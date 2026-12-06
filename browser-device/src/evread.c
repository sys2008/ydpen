#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    int fd = open("/dev/input/event4", O_RDONLY | O_NONBLOCK);
    struct input_event e;
    time_t end = time(NULL) + 3;

    if (fd < 0) {
        perror("open");
        return 1;
    }
    while (time(NULL) < end) {
        ssize_t n = read(fd, &e, sizeof(e));
        if (n == sizeof(e))
            printf("type=%u code=%u value=%d\n", e.type, e.code, e.value);
        else
            usleep(10000);
    }
    close(fd);
    return 0;
}
