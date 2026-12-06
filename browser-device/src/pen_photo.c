/*
 * pen_photo.c - headless still capture for the Youdao dictionary pen.
 *
 * The stock camera app uses the Rockchip ISP self-path (/dev/video30) and
 * ffmpeg to turn one NV12 frame into a JPEG.  ffmpeg on this firmware hangs
 * during startup, so this helper does the whole job itself:
 *
 *   V4L2 NV12 1920x1080 -> RGB -> rotate 90 deg CCW -> JPEG (1080x1920)
 *
 * It does not touch DRM, so it can run while the WPE browser is on screen.
 * The resulting file is written to /userdisk/Pictures and its path is printed
 * on stdout (the browser shim reads it).
 *
 * Build inside the Debian chroot:
 *   gcc -O2 -static -o pen_photo pen_photo.c -lm
 */

#define _GNU_SOURCE

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <linux/videodev2.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#define DEV_PATH "/dev/video30"
#define OUT_DIR "/userdisk/Pictures"

#define CAP_W 1920
#define CAP_H 1080
#define CROP_LEFT 0
#define CROP_TOP 306
#define CROP_W 3264
#define CROP_H 1836
#define WARMUP_FRAMES 8
#define JPEG_QUALITY 88

static int xioctl(int fd, unsigned long request, void *arg)
{
    int r;
    do {
        r = ioctl(fd, request, arg);
    } while (r < 0 && errno == EINTR);
    return r;
}

static void fourcc_str(uint32_t f, char s[5])
{
    s[0] = (char)(f & 0xff);
    s[1] = (char)((f >> 8) & 0xff);
    s[2] = (char)((f >> 16) & 0xff);
    s[3] = (char)((f >> 24) & 0xff);
    s[4] = 0;
}

static inline uint8_t clip(int v)
{
    return v < 0 ? 0 : (v > 255 ? 255 : (uint8_t)v);
}

/*
 * Capture one NV12 frame from the ISP self path.  Returns a malloc'ed buffer
 * (caller frees), the frame width/height and the row stride.
 */
static int capture_nv12(uint8_t **out_buf, size_t *out_len,
                        int *out_w, int *out_h, int *out_stride)
{
    int fd = -1;
    struct v4l2_capability cap;
    struct v4l2_format fmt;
    struct v4l2_requestbuffers req;
    struct v4l2_selection sel;
    struct v4l2_buffer buf;
    struct v4l2_plane planes[VIDEO_MAX_PLANES];
    void *maps[8];
    size_t map_len[8];
    int mplane = 0;
    uint32_t type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    int i, ret = -1;
    int w, h, stride;
    uint8_t *frame = NULL;
    size_t frame_len = 0;
    unsigned int queued = 0;
    int got = 0;

    memset(maps, 0, sizeof(maps));
    memset(map_len, 0, sizeof(map_len));

    fd = open(DEV_PATH, O_RDWR | O_NONBLOCK);
    if (fd < 0) {
        fprintf(stderr, "open %s: %s\n", DEV_PATH, strerror(errno));
        return -1;
    }

    memset(&cap, 0, sizeof(cap));
    if (xioctl(fd, VIDIOC_QUERYCAP, &cap) < 0) {
        fprintf(stderr, "VIDIOC_QUERYCAP: %s\n", strerror(errno));
        goto done;
    }
    if (cap.capabilities & V4L2_CAP_VIDEO_CAPTURE_MPLANE) {
        mplane = 1;
        type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    } else if (!(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE)) {
        fprintf(stderr, "not a capture device\n");
        goto done;
    }

    /* Crop the 4:3 sensor down to 16:9, exactly like the stock camera. */
    memset(&sel, 0, sizeof(sel));
    sel.type = type;
    sel.target = V4L2_SEL_TGT_CROP;
    sel.r.left = CROP_LEFT;
    sel.r.top = CROP_TOP;
    sel.r.width = CROP_W;
    sel.r.height = CROP_H;
    if (xioctl(fd, VIDIOC_S_SELECTION, &sel) < 0)
        fprintf(stderr, "S_SELECTION ignored: %s\n", strerror(errno));

    memset(&fmt, 0, sizeof(fmt));
    fmt.type = type;
    if (mplane) {
        fmt.fmt.pix_mp.width = CAP_W;
        fmt.fmt.pix_mp.height = CAP_H;
        fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
        fmt.fmt.pix_mp.field = V4L2_FIELD_ANY;
    } else {
        fmt.fmt.pix.width = CAP_W;
        fmt.fmt.pix.height = CAP_H;
        fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12;
        fmt.fmt.pix.field = V4L2_FIELD_ANY;
    }
    if (xioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
        fprintf(stderr, "S_FMT NV12: %s\n", strerror(errno));
        goto done;
    }
    if (xioctl(fd, VIDIOC_G_FMT, &fmt) < 0) {
        fprintf(stderr, "G_FMT: %s\n", strerror(errno));
        goto done;
    }

    if (mplane) {
        w = (int)fmt.fmt.pix_mp.width;
        h = (int)fmt.fmt.pix_mp.height;
        stride = (int)fmt.fmt.pix_mp.plane_fmt[0].bytesperline;
    } else {
        w = (int)fmt.fmt.pix.width;
        h = (int)fmt.fmt.pix.height;
        stride = (int)fmt.fmt.pix.bytesperline;
    }
    if (w <= 0 || h <= 0 || stride <= 0 || stride < w) {
        fprintf(stderr, "bad format %dx%d stride=%d\n", w, h, stride);
        goto done;
    }
    if (mplane && fmt.fmt.pix_mp.pixelformat != V4L2_PIX_FMT_NV12) {
        char f[5];
        fourcc_str(fmt.fmt.pix_mp.pixelformat, f);
        fprintf(stderr, "unexpected pixel format %s\n", f);
        goto done;
    }
    if (!mplane && fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_NV12) {
        char f[5];
        fourcc_str(fmt.fmt.pix.pixelformat, f);
        fprintf(stderr, "unexpected pixel format %s\n", f);
        goto done;
    }

    memset(&req, 0, sizeof(req));
    req.count = 4;
    req.type = type;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(fd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
        fprintf(stderr, "REQBUFS: %s\n", strerror(errno));
        goto done;
    }

    for (i = 0; i < (int)req.count && i < 8; i++) {
        memset(&buf, 0, sizeof(buf));
        memset(planes, 0, sizeof(planes));
        buf.type = type;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = (unsigned)i;
        if (mplane) {
            buf.m.planes = planes;
            buf.length = VIDEO_MAX_PLANES;
        }
        if (xioctl(fd, VIDIOC_QUERYBUF, &buf) < 0) {
            fprintf(stderr, "QUERYBUF: %s\n", strerror(errno));
            goto done;
        }
        map_len[i] = mplane ? planes[0].length : buf.length;
        maps[i] = mmap(NULL, map_len[i], PROT_READ | PROT_WRITE, MAP_SHARED,
                       fd, mplane ? (off_t)planes[0].m.mem_offset
                                  : (off_t)buf.m.offset);
        if (maps[i] == MAP_FAILED) {
            maps[i] = NULL;
            fprintf(stderr, "mmap: %s\n", strerror(errno));
            goto done;
        }
        if (mplane) {
            buf.length = 1;
            planes[0].length = (uint32_t)map_len[i];
        }
        if (xioctl(fd, VIDIOC_QBUF, &buf) < 0) {
            fprintf(stderr, "QBUF: %s\n", strerror(errno));
            goto done;
        }
        queued++;
    }

    if (xioctl(fd, VIDIOC_STREAMON, &type) < 0) {
        fprintf(stderr, "STREAMON: %s\n", strerror(errno));
        goto done;
    }

    for (i = 0; i < WARMUP_FRAMES + 1; i++) {
        struct pollfd pfd;
        size_t used;

        pfd.fd = fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        if (poll(&pfd, 1, 5000) <= 0) {
            fprintf(stderr, "poll frame %d: timeout\n", i);
            goto done;
        }

        memset(&buf, 0, sizeof(buf));
        memset(planes, 0, sizeof(planes));
        buf.type = type;
        buf.memory = V4L2_MEMORY_MMAP;
        if (mplane) {
            buf.m.planes = planes;
            buf.length = VIDEO_MAX_PLANES;
        }
        if (xioctl(fd, VIDIOC_DQBUF, &buf) < 0) {
            fprintf(stderr, "DQBUF: %s\n", strerror(errno));
            goto done;
        }

        used = mplane ? planes[0].bytesused : buf.bytesused;
        if (i == WARMUP_FRAMES) {
            size_t need = (size_t)stride * (size_t)h * 3 / 2;
            if (used < need)
                need = used;
            frame = malloc(need);
            if (!frame) {
                fprintf(stderr, "malloc frame: %s\n", strerror(errno));
                goto done;
            }
            memcpy(frame, maps[buf.index], need);
            frame_len = need;
            got = 1;
        }

        if (xioctl(fd, VIDIOC_QBUF, &buf) < 0) {
            fprintf(stderr, "QBUF recycle: %s\n", strerror(errno));
            goto done;
        }
    }

    if (!got)
        goto done;

    *out_buf = frame;
    *out_len = frame_len;
    *out_w = w;
    *out_h = h;
    *out_stride = stride;
    frame = NULL;
    ret = 0;

done:
    if (fd >= 0) {
        if (ret == 0 || queued > 0)
            (void)xioctl(fd, VIDIOC_STREAMOFF, &type);
        for (i = 0; i < 8; i++) {
            if (maps[i])
                munmap(maps[i], map_len[i]);
        }
        close(fd);
    }
    free(frame);
    return ret;
}

/* NV12 (limited range BT.601) -> packed RGB. */
static void nv12_to_rgb(const uint8_t *src, int w, int h, int stride,
                        uint8_t *rgb)
{
    const uint8_t *y_plane = src;
    const uint8_t *uv_plane = src + (size_t)stride * (size_t)h;
    int y, x;

    for (y = 0; y < h; y++) {
        const uint8_t *yrow = y_plane + (size_t)y * (size_t)stride;
        const uint8_t *uvrow = uv_plane + (size_t)(y / 2) * (size_t)stride;
        uint8_t *orow = rgb + (size_t)y * (size_t)w * 3;
        for (x = 0; x < w; x++) {
            int yy = yrow[x] - 16;
            int u = uvrow[(x / 2) * 2] - 128;
            int v = uvrow[(x / 2) * 2 + 1] - 128;
            int r = (298 * yy + 409 * v + 128) >> 8;
            int g = (298 * yy - 100 * u - 208 * v + 128) >> 8;
            int b = (298 * yy + 516 * u + 128) >> 8;
            orow[x * 3 + 0] = clip(r);
            orow[x * 3 + 1] = clip(g);
            orow[x * 3 + 2] = clip(b);
        }
    }
}

/* Rotate 90 degrees counter-clockwise: WxH -> HxW. */
static void rotate_ccw(const uint8_t *src, int w, int h, uint8_t *dst)
{
    int y, x;

    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            int dx = y;
            int dy = w - 1 - x;
            const uint8_t *s = src + ((size_t)y * (size_t)w + (size_t)x) * 3;
            uint8_t *d = dst + ((size_t)dy * (size_t)h + (size_t)dx) * 3;
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
        }
    }
}

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int make_output_path(char *out, size_t out_len, const char *requested)
{
    struct timespec ts;
    struct tm tm;
    char stamp[64];

    if (requested && requested[0]) {
        snprintf(out, out_len, "%s", requested);
        return 0;
    }

    mkdir(OUT_DIR, 0777);
    clock_gettime(CLOCK_REALTIME, &ts);
    localtime_r(&ts.tv_sec, &tm);
    strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", &tm);
    snprintf(out, out_len, "%s/PEN_%s_%03ld.jpg", OUT_DIR, stamp,
             ts.tv_nsec / 1000000);
    return 0;
}

int main(int argc, char **argv)
{
    uint8_t *nv12 = NULL;
    uint8_t *rgb = NULL;
    uint8_t *rot = NULL;
    size_t nv12_len = 0;
    int w = 0, h = 0, stride = 0;
    int out_w, out_h;
    char path[512];
    long long t0, t1, t2, t3;

    t0 = now_ms();
    if (capture_nv12(&nv12, &nv12_len, &w, &h, &stride) != 0) {
        fprintf(stderr, "capture failed\n");
        return 1;
    }
    t1 = now_ms();

    rgb = malloc((size_t)w * (size_t)h * 3);
    if (!rgb) {
        fprintf(stderr, "malloc rgb failed\n");
        free(nv12);
        return 1;
    }
    nv12_to_rgb(nv12, w, h, stride, rgb);
    free(nv12);
    nv12 = NULL;

    out_w = h;
    out_h = w;
    rot = malloc((size_t)out_w * (size_t)out_h * 3);
    if (!rot) {
        fprintf(stderr, "malloc rotate failed\n");
        free(rgb);
        return 1;
    }
    rotate_ccw(rgb, w, h, rot);
    free(rgb);
    rgb = NULL;
    t2 = now_ms();

    if (make_output_path(path, sizeof(path), argc > 1 ? argv[1] : NULL) != 0) {
        fprintf(stderr, "output path failed\n");
        free(rot);
        return 1;
    }

    if (!stbi_write_jpg(path, out_w, out_h, 3, rot, JPEG_QUALITY)) {
        fprintf(stderr, "jpeg encode failed: %s\n", path);
        free(rot);
        return 1;
    }
    t3 = now_ms();

    fprintf(stderr, "capture=%lldms convert=%lldms encode=%lldms %dx%d -> %dx%d\n",
            t1 - t0, t2 - t1, t3 - t2, w, h, out_w, out_h);
    printf("%s\n", path);
    fflush(stdout);
    free(rot);
    return 0;
}
