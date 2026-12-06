/*
 * pen_preview.c - camera live-preview JPEG streamer + gallery thumbnailer
 *
 * Modes:
 *   pen_preview preview <out.jpg>            stream camera frames to <out.jpg>
 *                                            (atomic rename, until killed)
 *   pen_preview thumb <in> <out> <maxdim>    make a small JPEG thumbnail
 *
 * Build inside the Debian chroot:
 *   gcc -O2 -static -o pen_preview pen_preview.c stb_image_write.h stb_image.h -lm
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
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define DEV_PATH "/dev/video30"
#define CAP_W 1920
#define CAP_H 1080
#define CROP_LEFT 0
#define CROP_TOP 306
#define CROP_W 3264
#define CROP_H 1836
#define WARMUP_FRAMES 6
#define PREVIEW_W 360
#define PREVIEW_H 640
#define PREVIEW_QUALITY 74
#define THUMB_QUALITY 74

static int xioctl(int fd, unsigned long request, void *arg)
{
    int r;
    do {
        r = ioctl(fd, request, arg);
    } while (r < 0 && errno == EINTR);
    return r;
}

static inline uint8_t clip(int v)
{
    return v < 0 ? 0 : (v > 255 ? 255 : (uint8_t)v);
}

/* NV12 limited-range BT.601 -> RGB for a single sampled pixel. */
static void nv12_pixel(const uint8_t *frame, int stride, int w, int h,
                       int x, int y, uint8_t rgb[3])
{
    const uint8_t *yp = frame + (size_t)y * (size_t)stride + (size_t)x;
    int uvx = x & ~1; /* NV12 interleaves U,V for each 2x2 block */
    const uint8_t *vp = frame + (size_t)stride * (size_t)h +
                        (size_t)(y / 2) * (size_t)stride + (size_t)uvx;
    int yy = *yp - 16;
    int u = vp[0] - 128;
    int v = vp[1] - 128;
    int r, g, b;

    /* Slight chroma boost: the tiny preview otherwise looks washed out. */
    u = (u * 5) / 4;
    v = (v * 5) / 4;
    r = (298 * yy + 409 * v + 128) >> 8;
    g = (298 * yy - 100 * u - 208 * v + 128) >> 8;
    b = (298 * yy + 516 * u + 128) >> 8;
    rgb[0] = clip(r);
    rgb[1] = clip(g);
    rgb[2] = clip(b);
}

struct camera {
    int fd;
    uint32_t type;
    int mplane;
    int w, h, stride;
    void *maps[8];
    size_t map_len[8];
    unsigned queued;
};

static void camera_close(struct camera *cam)
{
    int i;

    if (cam->fd >= 0) {
        (void)xioctl(cam->fd, VIDIOC_STREAMOFF, &cam->type);
        for (i = 0; i < 8; i++) {
            if (cam->maps[i])
                munmap(cam->maps[i], cam->map_len[i]);
        }
        close(cam->fd);
    }
    memset(cam, 0, sizeof(*cam));
    cam->fd = -1;
}

static int camera_open(struct camera *cam)
{
    struct v4l2_capability cap;
    struct v4l2_format fmt;
    struct v4l2_requestbuffers req;
    struct v4l2_selection sel;
    struct v4l2_buffer buf;
    struct v4l2_plane planes[VIDEO_MAX_PLANES];
    int i;

    memset(cam, 0, sizeof(*cam));
    cam->fd = -1;
    cam->type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

    cam->fd = open(DEV_PATH, O_RDWR | O_NONBLOCK);
    if (cam->fd < 0) {
        fprintf(stderr, "open %s: %s\n", DEV_PATH, strerror(errno));
        return -1;
    }

    memset(&cap, 0, sizeof(cap));
    if (xioctl(cam->fd, VIDIOC_QUERYCAP, &cap) < 0) {
        fprintf(stderr, "QUERYCAP: %s\n", strerror(errno));
        goto fail;
    }
    if (cap.capabilities & V4L2_CAP_VIDEO_CAPTURE_MPLANE) {
        cam->mplane = 1;
        cam->type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    } else if (!(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE)) {
        fprintf(stderr, "not a capture device\n");
        goto fail;
    }

    memset(&sel, 0, sizeof(sel));
    sel.type = cam->type;
    sel.target = V4L2_SEL_TGT_CROP;
    sel.r.left = CROP_LEFT;
    sel.r.top = CROP_TOP;
    sel.r.width = CROP_W;
    sel.r.height = CROP_H;
    (void)xioctl(cam->fd, VIDIOC_S_SELECTION, &sel);

    memset(&fmt, 0, sizeof(fmt));
    fmt.type = cam->type;
    if (cam->mplane) {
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
    if (xioctl(cam->fd, VIDIOC_S_FMT, &fmt) < 0 ||
        xioctl(cam->fd, VIDIOC_G_FMT, &fmt) < 0) {
        fprintf(stderr, "set/get format: %s\n", strerror(errno));
        goto fail;
    }

    if (cam->mplane) {
        cam->w = (int)fmt.fmt.pix_mp.width;
        cam->h = (int)fmt.fmt.pix_mp.height;
        cam->stride = (int)fmt.fmt.pix_mp.plane_fmt[0].bytesperline;
    } else {
        cam->w = (int)fmt.fmt.pix.width;
        cam->h = (int)fmt.fmt.pix.height;
        cam->stride = (int)fmt.fmt.pix.bytesperline;
    }
    if (cam->w <= 0 || cam->h <= 0 || cam->stride < cam->w) {
        fprintf(stderr, "bad format %dx%d stride=%d\n",
                cam->w, cam->h, cam->stride);
        goto fail;
    }

    memset(&req, 0, sizeof(req));
    req.count = 4;
    req.type = cam->type;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(cam->fd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
        fprintf(stderr, "REQBUFS: %s\n", strerror(errno));
        goto fail;
    }

    for (i = 0; i < (int)req.count && i < 8; i++) {
        memset(&buf, 0, sizeof(buf));
        memset(planes, 0, sizeof(planes));
        buf.type = cam->type;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = (unsigned)i;
        if (cam->mplane) {
            buf.m.planes = planes;
            buf.length = VIDEO_MAX_PLANES;
        }
        if (xioctl(cam->fd, VIDIOC_QUERYBUF, &buf) < 0) {
            fprintf(stderr, "QUERYBUF: %s\n", strerror(errno));
            goto fail;
        }
        cam->map_len[i] = cam->mplane ? planes[0].length : buf.length;
        cam->maps[i] = mmap(NULL, cam->map_len[i], PROT_READ | PROT_WRITE,
                            MAP_SHARED, cam->fd,
                            cam->mplane ? (off_t)planes[0].m.mem_offset
                                        : (off_t)buf.m.offset);
        if (cam->maps[i] == MAP_FAILED) {
            cam->maps[i] = NULL;
            fprintf(stderr, "mmap: %s\n", strerror(errno));
            goto fail;
        }
        if (cam->mplane) {
            buf.length = 1;
            planes[0].length = (uint32_t)cam->map_len[i];
        }
        if (xioctl(cam->fd, VIDIOC_QBUF, &buf) < 0) {
            fprintf(stderr, "QBUF: %s\n", strerror(errno));
            goto fail;
        }
        cam->queued++;
    }

    if (xioctl(cam->fd, VIDIOC_STREAMON, &cam->type) < 0) {
        fprintf(stderr, "STREAMON: %s\n", strerror(errno));
        goto fail;
    }
    return 0;

fail:
    camera_close(cam);
    return -1;
}

/* Grab one frame into a freshly allocated NV12 buffer. */
static int camera_grab(struct camera *cam, uint8_t **out)
{
    struct v4l2_buffer buf;
    struct v4l2_plane planes[VIDEO_MAX_PLANES];
    struct pollfd pfd;
    size_t need, used;
    uint8_t *frame;

    pfd.fd = cam->fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    if (poll(&pfd, 1, 5000) <= 0)
        return -1;

    memset(&buf, 0, sizeof(buf));
    memset(planes, 0, sizeof(planes));
    buf.type = cam->type;
    buf.memory = V4L2_MEMORY_MMAP;
    if (cam->mplane) {
        buf.m.planes = planes;
        buf.length = VIDEO_MAX_PLANES;
    }
    if (xioctl(cam->fd, VIDIOC_DQBUF, &buf) < 0)
        return -1;

    used = cam->mplane ? planes[0].bytesused : buf.bytesused;
    need = (size_t)cam->stride * (size_t)cam->h * 3 / 2;
    if (used < need)
        need = used;
    frame = malloc(need);
    if (frame) {
        memcpy(frame, cam->maps[buf.index], need);
        *out = frame;
    }

    if (cam->mplane) {
        buf.length = 1;
        planes[0].length = (uint32_t)cam->map_len[buf.index];
    }
    if (xioctl(cam->fd, VIDIOC_QBUF, &buf) < 0)
        return -1;
    return frame ? 0 : -1;
}

/* Build a portrait preview image directly from NV12 (rotate CCW + downscale). */
static uint8_t *make_preview(const uint8_t *frame, int w, int h, int stride,
                             int *out_w, int *out_h)
{
    uint8_t *rgb = malloc((size_t)PREVIEW_W * PREVIEW_H * 3);
    int ox, oy;

    if (!rgb)
        return NULL;
    for (oy = 0; oy < PREVIEW_H; oy++) {
        /* Same 90 CCW rotation as pen_photo.c:
           dest(x,y) = source(w-1-y, x), scaled to preview size. */
        int sx = w - 1 - (oy * w / PREVIEW_H);
        for (ox = 0; ox < PREVIEW_W; ox++) {
            int sy = ox * h / PREVIEW_W;
            int ax[2], ay[2], i, j, k;
            unsigned acc[3] = {0, 0, 0};
            uint8_t *d = rgb + ((size_t)oy * PREVIEW_W + (size_t)ox) * 3;

            /* 2x2 box filter: nearest-neighbour at this scale aliases badly. */
            ax[0] = sx;
            ax[1] = sx > 0 ? sx - 1 : sx;
            ay[0] = sy;
            ay[1] = sy + 1 < h ? sy + 1 : sy;
            for (i = 0; i < 2; i++) {
                for (j = 0; j < 2; j++) {
                    uint8_t c[3];
                    nv12_pixel(frame, stride, w, h, ax[i], ay[j], c);
                    for (k = 0; k < 3; k++)
                        acc[k] += c[k];
                }
            }
            d[0] = (uint8_t)(acc[0] / 4);
            d[1] = (uint8_t)(acc[1] / 4);
            d[2] = (uint8_t)(acc[2] / 4);
        }
    }
    *out_w = PREVIEW_W;
    *out_h = PREVIEW_H;
    return rgb;
}

static int write_jpeg_atomic(const char *out, const uint8_t *rgb, int w, int h,
                             int quality)
{
    char tmp[512];
    int fd, ok;

    snprintf(tmp, sizeof(tmp), "%s.tmp.%d", out, (int)getpid());
    ok = stbi_write_jpg(tmp, w, h, 3, rgb, quality);
    if (!ok)
        return -1;
    fd = open(tmp, O_RDONLY);
    if (fd >= 0) {
        /* fsync not needed for preview; rename is enough */
        close(fd);
    }
    if (rename(tmp, out) != 0) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

static int run_preview(const char *out)
{
    struct camera cam;
    uint8_t *frame = NULL;
    uint8_t *rgb;
    int i, pw, ph;

    if (camera_open(&cam) != 0)
        return 1;
    for (i = 0; i < WARMUP_FRAMES; i++) {
        if (camera_grab(&cam, &frame) != 0) {
            camera_close(&cam);
            return 1;
        }
        free(frame);
        frame = NULL;
    }
    for (;;) {
        if (camera_grab(&cam, &frame) != 0)
            break;
        rgb = make_preview(frame, cam.w, cam.h, cam.stride, &pw, &ph);
        free(frame);
        frame = NULL;
        if (rgb) {
            (void)write_jpeg_atomic(out, rgb, pw, ph, PREVIEW_QUALITY);
            free(rgb);
        }
    }
    camera_close(&cam);
    return 1;
}

static int run_thumb(const char *in, const char *out, int maxdim)
{
    int w = 0, h = 0, ow, oh, x, y;
    uint8_t *src, *dst;

    src = stbi_load(in, &w, &h, NULL, 3);
    if (!src || w <= 0 || h <= 0) {
        fprintf(stderr, "stbi_load failed: %s\n", in);
        return 1;
    }
    if (maxdim <= 0)
        maxdim = 240;
    if (w > h) {
        ow = maxdim;
        oh = h * maxdim / w;
    } else {
        oh = maxdim;
        ow = w * maxdim / h;
    }
    if (ow < 1) ow = 1;
    if (oh < 1) oh = 1;

    dst = malloc((size_t)ow * (size_t)oh * 3);
    if (!dst) {
        stbi_image_free(src);
        return 1;
    }
    for (y = 0; y < oh; y++) {
        int sy = y * h / oh;
        for (x = 0; x < ow; x++) {
            int sx = x * w / ow;
            const uint8_t *s = src + ((size_t)sy * (size_t)w + (size_t)sx) * 3;
            uint8_t *d = dst + ((size_t)y * (size_t)ow + (size_t)x) * 3;
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
        }
    }
    stbi_image_free(src);
    if (!stbi_write_jpg(out, ow, oh, 3, dst, THUMB_QUALITY)) {
        fprintf(stderr, "thumb encode failed: %s\n", out);
        free(dst);
        return 1;
    }
    free(dst);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "preview"))
        return run_preview(argv[2]);
    if (argc >= 5 && !strcmp(argv[1], "thumb"))
        return run_thumb(argv[2], argv[3], atoi(argv[4]));
    fprintf(stderr, "usage: pen_preview preview <out.jpg> | "
                    "thumb <in> <out> <maxdim>\n");
    return 2;
}
