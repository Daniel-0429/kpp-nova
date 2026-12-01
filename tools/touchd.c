#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/input.h>

static void logmsg(const char *msg) {
    FILE *f = fopen("/mnt/us/kpp/touchd.log", "a");
    if (f) { fprintf(f, "%s\n", msg); fclose(f); }
}

int main(int argc, char **argv) {
    const char *dev = "/dev/input/event1";
    const char *homecmd = "echo HOME >> /mnt/us/kpp/touchd_test.log";
    const char *libcmd  = "echo LIBRARY >> /mnt/us/kpp/touchd_test.log";
    int threshold = 710, split = 300;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--dev") && i+1 < argc) dev = argv[++i];
        else if (!strcmp(argv[i], "--home") && i+1 < argc) homecmd = argv[++i];
        else if (!strcmp(argv[i], "--library") && i+1 < argc) libcmd = argv[++i];
        else if (!strcmp(argv[i], "--threshold") && i+1 < argc) threshold = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--split") && i+1 < argc) split = atoi(argv[++i]);
    }
    int fd = open(dev, O_RDONLY);
    if (fd < 0) { logmsg("open failed"); return 1; }
    logmsg("touchd started");

    int x = -1, y = -1, sx = -1, sy = -1, touching = 0;
    struct input_event ev;
    while (read(fd, &ev, sizeof(ev)) == sizeof(ev)) {
        if (ev.type == EV_ABS) {
            if (ev.code == ABS_MT_POSITION_X) x = ev.value;
            else if (ev.code == ABS_MT_POSITION_Y) y = ev.value;
            if (touching && sx < 0 && x >= 0 && y >= 0) { sx = x; sy = y; }
        } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
            if (ev.value == 1) {
                touching = 1; sx = (x >= 0 ? x : -1); sy = (y >= 0 ? y : -1);
            } else if (ev.value == 0 && touching) {
                if (sy >= threshold) {
                    char b[256];
                    snprintf(b, sizeof(b), "tap x=%d y=%d -> %s", sx, sy, (sx < split ? "HOME" : "LIB"));
                    logmsg(b);
                    system(sx < split ? homecmd : libcmd);
                }
                touching = 0; sx = sy = -1;
            }
        }
    }
    close(fd);
    return 0;
}
