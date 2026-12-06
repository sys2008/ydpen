#include <linux/input.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>

static void ev(int fd, unsigned short type, unsigned short code, int value) {
    struct input_event e;
    memset(&e, 0, sizeof(e));
    e.type = type; e.code = code; e.value = value;
    if (write(fd, &e, sizeof(e)) != sizeof(e)) perror("write");
}

int main(int argc, char **argv) {
    const char *dev = "/dev/input/event4";
    int fd = open(dev, O_WRONLY);
    if (fd < 0) { perror("open"); return 1; }

    int x = (argc > 1) ? atoi(argv[1]) : 100;
    int y = (argc > 2) ? atoi(argv[2]) : 100;
    int mode = (argc > 3) ? atoi(argv[3]) : 0; /* 0=tap 1=swipe-up 2=swipe-down */
    /* 屏幕旋转：raw_x → app_y，raw_y → 反向 app_x。
       所以“手指上下滑”要改 raw_x。 */
    int drawx = 0, drawy = 0;
    if (mode == 1) drawx = -60;      /* app 上滑 */
    else if (mode == 2) drawx = 60;  /* app 下滑 */

    ev(fd, EV_KEY, BTN_TOUCH, 1);
    ev(fd, EV_ABS, ABS_MT_SLOT, 0);
    ev(fd, EV_ABS, ABS_MT_TRACKING_ID, 0);
    ev(fd, EV_ABS, ABS_MT_POSITION_X, x);
    ev(fd, EV_ABS, ABS_MT_POSITION_Y, y);
    ev(fd, EV_ABS, ABS_MT_TOUCH_MAJOR, 8);
    ev(fd, EV_ABS, ABS_MT_PRESSURE, 40);
    ev(fd, EV_SYN, SYN_REPORT, 0);
    usleep(40000);

    for (int i = 1; i <= 8; i++) {
        ev(fd, EV_ABS, ABS_MT_POSITION_X, x + drawx * i / 8);
        ev(fd, EV_ABS, ABS_MT_POSITION_Y, y + drawy * i / 8);
        ev(fd, EV_SYN, SYN_REPORT, 0);
        usleep(15000);
    }

    ev(fd, EV_ABS, ABS_MT_TRACKING_ID, -1);
    ev(fd, EV_KEY, BTN_TOUCH, 0);
    ev(fd, EV_SYN, SYN_REPORT, 0);
    close(fd);
    printf("injected mode=%d at %d,%d\n", mode, x, y);
    return 0;
}
