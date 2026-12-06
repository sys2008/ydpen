// 最小 V4L2 抓帧工具：capture /dev/videoX [w h] [out.png]
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <poll.h>
#include <linux/videodev2.h>

// 直接链接 libz.so.1（系统没装 zlib-dev）
extern unsigned long crc32(unsigned long, const unsigned char *, unsigned int);
extern unsigned long compressBound(unsigned long);
extern int compress2(unsigned char *, unsigned long *, const unsigned char *, unsigned long, int);

static void fourcc_str(uint32_t f, char s[5]) {
    s[0] = f & 0xff; s[1] = (f >> 8) & 0xff; s[2] = (f >> 16) & 0xff; s[3] = (f >> 24) & 0xff; s[4] = 0;
}

static int write_png(const char *path, const uint8_t *rgb, int w, int h) {
    size_t rawlen = (size_t)h * (1 + (size_t)w * 3);
    uint8_t *raw = malloc(rawlen);
    if (!raw) return -1;
    for (int y = 0; y < h; y++) {
        uint8_t *row = raw + (size_t)y * (1 + (size_t)w * 3);
        row[0] = 0;
        memcpy(row + 1, rgb + (size_t)y * w * 3, (size_t)w * 3);
    }
    unsigned long clen = compressBound(rawlen);
    uint8_t *comp = malloc(clen);
    if (!comp || compress2(comp, &clen, raw, rawlen, 6) != 0) { free(raw); free(comp); return -1; }

    FILE *fp = fopen(path, "wb");
    if (!fp) { free(raw); free(comp); return -1; }
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    fwrite(sig, 1, 8, fp);
    uint8_t ihdr[25] = {0, 0, 0, 13, 'I','H','D','R'};
    ihdr[8] = w >> 24; ihdr[9] = w >> 16; ihdr[10] = w >> 8; ihdr[11] = w;
    ihdr[12] = h >> 24; ihdr[13] = h >> 16; ihdr[14] = h >> 8; ihdr[15] = h;
    ihdr[16] = 8; ihdr[17] = 2; ihdr[18] = 0; ihdr[19] = 0; ihdr[20] = 0;
    uint32_t c = crc32(0, ihdr + 4, 17);
    ihdr[21] = c >> 24; ihdr[22] = c >> 16; ihdr[23] = c >> 8; ihdr[24] = c;
    fwrite(ihdr, 1, 25, fp);

    uint8_t *chunk = malloc(12 + clen);
    uint32_t len = clen;
    chunk[0] = len >> 24; chunk[1] = len >> 16; chunk[2] = len >> 8; chunk[3] = len;
    memcpy(chunk + 4, "IDAT", 4);
    memcpy(chunk + 8, comp, clen);
    c = crc32(0, chunk + 4, 4 + clen);
    chunk[8 + clen] = c >> 24; chunk[9 + clen] = c >> 16; chunk[10 + clen] = c >> 8; chunk[11 + clen] = c;
    fwrite(chunk, 1, 12 + clen, fp);

    uint8_t iend[12] = {0,0,0,0,'I','E','N','D', 0xae,0x42,0x60,0x82};
    fwrite(iend, 1, 12, fp);
    fclose(fp);
    free(chunk); free(comp); free(raw);
    return 0;
}

static inline uint8_t clip(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s /dev/videoX [w h] [out.png]\n", argv[0]); return 2; }
    const char *dev = argv[1];
    int w = argc > 3 ? atoi(argv[2]) : 0;
    int h = argc > 3 ? atoi(argv[3]) : 0;
    const char *out = argc > 4 ? argv[4] : "/tmp/cap.png";

    int fd = open(dev, O_RDWR | O_NONBLOCK);
    if (fd < 0) { perror("open"); return 1; }

    struct v4l2_capability cap;
    memset(&cap, 0, sizeof cap);
    if (ioctl(fd, VIDIOC_QUERYCAP, &cap) < 0) { perror("QUERYCAP"); return 1; }
    printf("driver=%s card=%s caps=0x%x\n", cap.driver, cap.card, cap.capabilities);

    int mplane = 0;
    uint32_t type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (cap.capabilities & V4L2_CAP_VIDEO_CAPTURE_MPLANE) { mplane = 1; type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE; }
    else if (!(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE)) { fprintf(stderr, "not a capture device\n"); return 1; }

    printf("formats:\n");
    for (int i = 0;; i++) {
        struct v4l2_fmtdesc fdsc; memset(&fdsc, 0, sizeof fdsc);
        fdsc.index = i; fdsc.type = type;
        if (ioctl(fd, VIDIOC_ENUM_FMT, &fdsc) < 0) break;
        char f[5]; fourcc_str(fdsc.pixelformat, f);
        printf("  [%d] %s (%s)\n", i, f, fdsc.description);
        for (int j = 0;; j++) {
            struct v4l2_frmsizeenum fs; memset(&fs, 0, sizeof fs);
            fs.index = j; fs.pixel_format = fdsc.pixelformat;
            if (ioctl(fd, VIDIOC_ENUM_FRAMESIZES, &fs) < 0) break;
            if (fs.type == V4L2_FRMSIZE_TYPE_DISCRETE)
                printf("       %ux%u\n", fs.discrete.width, fs.discrete.height);
            else {
                printf("       step %ux%u .. %ux%u\n", fs.stepwise.min_width, fs.stepwise.min_height,
                       fs.stepwise.max_width, fs.stepwise.max_height);
                break;
            }
        }
    }

    if (w <= 0 || h <= 0) {
        // 未指定尺寸时用当前格式
        struct v4l2_format gf; memset(&gf, 0, sizeof gf); gf.type = type;
        if (ioctl(fd, VIDIOC_G_FMT, &gf) == 0) {
            if (mplane) { w = gf.fmt.pix_mp.width; h = gf.fmt.pix_mp.height; }
            else { w = gf.fmt.pix.width; h = gf.fmt.pix.height; }
            char f[5]; fourcc_str(mplane ? gf.fmt.pix_mp.pixelformat : gf.fmt.pix.pixelformat, f);
            printf("current: %dx%d %s\n", w, h, f);
        }
    }

    struct v4l2_format fmt; memset(&fmt, 0, sizeof fmt);
    fmt.type = type;
    if (mplane) {
        fmt.fmt.pix_mp.width = w; fmt.fmt.pix_mp.height = h;
        fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
        fmt.fmt.pix_mp.field = V4L2_FIELD_ANY;
    } else {
        fmt.fmt.pix.width = w; fmt.fmt.pix.height = h;
        fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12;
        fmt.fmt.pix.field = V4L2_FIELD_ANY;
    }
    if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0) {
        perror("S_FMT NV12");
        memset(&fmt, 0, sizeof fmt); fmt.type = type;
        if (ioctl(fd, VIDIOC_G_FMT, &fmt) < 0) { perror("G_FMT"); return 1; }
    }
    uint32_t pf;
    if (mplane) {
        w = fmt.fmt.pix_mp.width; h = fmt.fmt.pix_mp.height;
        pf = fmt.fmt.pix_mp.pixelformat;
    } else {
        w = fmt.fmt.pix.width; h = fmt.fmt.pix.height;
        pf = fmt.fmt.pix.pixelformat;
    }
    char fs[5]; fourcc_str(pf, fs);
    printf("using: %dx%d %s%s\n", w, h, fs, mplane ? " (mplane)" : "");

    struct v4l2_requestbuffers req; memset(&req, 0, sizeof req);
    req.count = 4; req.type = type; req.memory = V4L2_MEMORY_MMAP;
    if (ioctl(fd, VIDIOC_REQBUFS, &req) < 0) { perror("REQBUFS"); return 1; }

    void *bufs[8] = {0}; size_t lens[8] = {0};
    for (unsigned i = 0; i < req.count; i++) {
        struct v4l2_buffer b; memset(&b, 0, sizeof b);
        struct v4l2_plane planes[VIDEO_MAX_PLANES]; memset(planes, 0, sizeof planes);
        b.type = type; b.memory = V4L2_MEMORY_MMAP; b.index = i;
        if (mplane) { b.m.planes = planes; b.length = VIDEO_MAX_PLANES; }
        if (ioctl(fd, VIDIOC_QUERYBUF, &b) < 0) { perror("QUERYBUF"); return 1; }
        lens[i] = mplane ? planes[0].length : b.length;
        bufs[i] = mmap(NULL, lens[i], PROT_READ | PROT_WRITE, MAP_SHARED, fd, mplane ? planes[0].m.mem_offset : b.m.offset);
        if (bufs[i] == MAP_FAILED) { perror("mmap"); return 1; }
        if (mplane) { b.length = 1; planes[0].length = lens[i]; }
        if (ioctl(fd, VIDIOC_QBUF, &b) < 0) { perror("QBUF"); return 1; }
    }

    if (ioctl(fd, VIDIOC_STREAMON, &type) < 0) { perror("STREAMON"); return 1; }

    struct pollfd pfd = {.fd = fd, .events = POLLIN};
    int pr = poll(&pfd, 1, 5000);
    if (pr <= 0) { fprintf(stderr, "poll: %s\n", pr == 0 ? "timeout" : strerror(errno)); return 1; }

    struct v4l2_buffer b; memset(&b, 0, sizeof b);
    struct v4l2_plane planes[VIDEO_MAX_PLANES]; memset(planes, 0, sizeof planes);
    b.type = type; b.memory = V4L2_MEMORY_MMAP;
    if (mplane) { b.m.planes = planes; b.length = VIDEO_MAX_PLANES; }
    if (ioctl(fd, VIDIOC_DQBUF, &b) < 0) { perror("DQBUF"); return 1; }
    size_t used = mplane ? planes[0].bytesused : b.bytesused;
    printf("got frame %zu bytes, index %u\n", used, b.index);
    ioctl(fd, VIDIOC_STREAMOFF, &type);

    uint8_t *src = bufs[b.index];
    uint8_t *rgb = malloc((size_t)w * h * 3);
    if (!rgb) return 1;

    if (pf == V4L2_PIX_FMT_NV12 || pf == V4L2_PIX_FMT_NV21) {
        const uint8_t *Y = src, *UV = src + (size_t)w * h;
        int swap = (pf == V4L2_PIX_FMT_NV21);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int yy = Y[y * w + x];
                int u = UV[(y / 2) * w + (x / 2) * 2 + (swap ? 1 : 0)] - 128;
                int v = UV[(y / 2) * w + (x / 2) * 2 + (swap ? 0 : 1)] - 128;
                int c = yy - 16, d = u, e = v;
                int r = (298 * c + 409 * e + 128) >> 8;
                int g = (298 * c - 100 * d - 208 * e + 128) >> 8;
                int bb = (298 * c + 516 * d + 128) >> 8;
                uint8_t *p = rgb + ((size_t)y * w + x) * 3;
                p[0] = clip(r); p[1] = clip(g); p[2] = clip(bb);
            }
        }
    } else if (pf == V4L2_PIX_FMT_YUYV) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x += 2) {
                const uint8_t *p = src + ((size_t)y * w + x) * 2;
                int y0 = p[0], u = p[1] - 128, y1 = p[2], v = p[3] - 128;
                int c0 = y0 - 16, c1 = y1 - 16;
                uint8_t *q = rgb + ((size_t)y * w + x) * 3;
                q[0] = clip((298*c0 + 409*v + 128) >> 8);
                q[1] = clip((298*c0 - 100*u - 208*v + 128) >> 8);
                q[2] = clip((298*c0 + 516*u + 128) >> 8);
                q[3] = clip((298*c1 + 409*v + 128) >> 8);
                q[4] = clip((298*c1 - 100*u - 208*v + 128) >> 8);
                q[5] = clip((298*c1 + 516*u + 128) >> 8);
            }
    } else if (pf == V4L2_PIX_FMT_MJPEG || pf == V4L2_PIX_FMT_JPEG) {
        FILE *fp = fopen(out, "wb"); fwrite(src, 1, used, fp); fclose(fp);
        printf("saved raw JPEG to %s\n", out); return 0;
    } else if (pf == V4L2_PIX_FMT_RGB24) {
        memcpy(rgb, src, (size_t)w * h * 3);
    } else {
        fprintf(stderr, "unsupported format %s, saving raw\n", fs);
        FILE *fp = fopen(out, "wb"); fwrite(src, 1, used, fp); fclose(fp);
        return 0;
    }

    if (write_png(out, rgb, w, h) == 0) printf("saved %s\n", out);
    else perror("write_png");
    return 0;
}
