#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/input.h>
int main(void) {
    int fd = open("/dev/input/event1", O_RDONLY);
    if (fd < 0) { perror("open"); return 1; }
    struct input_event ev;
    while (read(fd, &ev, sizeof(ev)) == sizeof(ev)) {
        printf("type=%u code=%u value=%d\n", ev.type, ev.code, ev.value);
        fflush(stdout);
    }
    close(fd);
    return 0;
}
