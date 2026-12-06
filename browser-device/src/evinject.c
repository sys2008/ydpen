#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void ev(int fd, unsigned short type, unsigned short code, int value)
{
    struct input_event e;
    ssize_t n;

    memset(&e, 0, sizeof(e));
    e.type = type;
    e.code = code;
    e.value = value;
    n = write(fd, &e, sizeof(e));
    printf("write type=%u code=%u value=%d -> %ld errno=%d\n",
           type, code, value, (long)n, errno);
    usleep(60000);
}

int main(int argc, char **argv)
{
    int x = argc > 1 ? atoi(argv[1]) : 140;
    int y = argc > 2 ? atoi(argv[2]) : 463;
    int fd = open("/dev/input/event4", O_WRONLY);

    if (fd < 0) {
        perror("open");
        return 1;
    }
    ev(fd, EV_ABS, ABS_MT_SLOT, 0);
    ev(fd, EV_ABS, ABS_MT_TRACKING_ID, 0);
    ev(fd, EV_ABS, ABS_MT_POSITION_X, x);
    ev(fd, EV_ABS, ABS_MT_POSITION_Y, y);
    ev(fd, EV_ABS, ABS_MT_PRESSURE, 40);
    ev(fd, EV_KEY, BTN_TOUCH, 1);
    ev(fd, EV_SYN, SYN_REPORT, 0);
    usleep(120000);
    ev(fd, EV_ABS, ABS_MT_TRACKING_ID, -1);
    ev(fd, EV_KEY, BTN_TOUCH, 0);
    ev(fd, EV_SYN, SYN_REPORT, 0);
    close(fd);
    return 0;
}
