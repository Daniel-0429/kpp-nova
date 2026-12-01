/* sendevt.c — send a lipc event with proper source name.
 * usage: sendevt <source> <event> [stringparam]
 * This is what lipc-send-event should do; its binary fails on this device. */
#include <openlipc.h>
#include <stdio.h>
#include <string.h>
int main(int argc, char **argv) {
    if (argc < 3) { printf("usage: %s <source> <event> [strparam]\n", argv[0]); return 1; }
    LIPC *l = LipcOpen("com.lab126.sendevt");  /* unique source name */
    if (!l) { printf("LipcOpenEx(%s) failed\n", argv[1]); return 2; }
    LIPCcode rc;
    if (argc >= 4) {
        LIPCevent *e = LipcNewEvent(l, argv[2]);
        if (!e) { printf("NewEvent failed\n"); LipcClose(l); return 3; }
        rc = LipcAddStringParam(e, argv[3]);
        if (rc == LIPC_OK) rc = LipcSendEvent(l, e);
        LipcEventFree(e);
    } else {
        rc = LipcCreateAndSendEvent(l, argv[2]);
    }
    printf("send rc=%d\n", rc);
    LipcClose(l);
    return rc;
}
