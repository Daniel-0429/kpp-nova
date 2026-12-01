#include <X11/Xlib.h>
#include <stdlib.h>
#include <unistd.h>
int main(int argc, char **argv) {
    if (argc < 2) { write(2, "usage: xmapshow id\n", 19); return 2; }
    Display *d = XOpenDisplay(NULL);
    if (!d) { write(2, "no display\n", 11); return 1; }
    Window w = (Window)strtoul(argv[1], NULL, 0);
    XMapRaised(d, w);
    XSync(d, False);
    write(2, "OK\n", 3);
    XCloseDisplay(d);
    return 0;
}
