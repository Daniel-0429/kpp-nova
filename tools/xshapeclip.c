#include <X11/Xlib.h>
#include <X11/extensions/shape.h>
#include <stdlib.h>
#include <unistd.h>
int main(int argc, char **argv) {
    if (argc < 4) { write(2, "usage: id w h\n", 14); return 2; }
    Display *d = XOpenDisplay(NULL);
    if (!d) { write(2, "no display\n", 11); return 1; }
    Window w = (Window)strtoul(argv[1], NULL, 0);
    XRectangle r;
    r.x = 0; r.y = 0;
    r.width = (unsigned short)atoi(argv[2]);
    r.height = (unsigned short)atoi(argv[3]);
    XShapeCombineRectangles(d, w, ShapeBounding, 0, 0, &r, 1, ShapeSet, Unsorted);
    XShapeCombineRectangles(d, w, ShapeInput, 0, 0, &r, 1, ShapeSet, Unsorted);
    XFlush(d);
    write(2, "OK\n", 3);
    XCloseDisplay(d);
    return 0;
}
