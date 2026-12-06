#include <stdio.h>
#include <stdlib.h>
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

int main(int argc, char **argv)
{
    int w, h, n, i, count;
    unsigned char *p;
    double sum = 0;
    int maxc = 0;

    if (argc < 2)
        return 2;
    p = stbi_load(argv[1], &w, &h, &n, 3);
    if (!p) {
        fprintf(stderr, "load failed: %s\n", argv[1]);
        return 1;
    }
    count = w * h;
    for (i = 0; i < count; i++) {
        int r = p[i * 3], g = p[i * 3 + 1], b = p[i * 3 + 2];
        int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
        int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
        int c = mx - mn;
        sum += c;
        if (c > maxc)
            maxc = c;
    }
    printf("%s %dx%d mean_chroma=%.2f max_chroma=%d samples=", argv[1], w, h,
           sum / count, maxc);
    for (i = 0; i < 5 && i < count; i++)
        printf("(%d,%d,%d) ", p[i * 3], p[i * 3 + 1], p[i * 3 + 2]);
    printf("\n");
    stbi_image_free(p);
    return 0;
}
