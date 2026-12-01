#define _GNU_SOURCE
/* lipcspy — log the exact configureChrome payload the Java reader sends.
 *
 * Build:
 *   zig cc -target arm-linux-gnueabi.2.20 -shared -fPIC -O2 \
 *     -Wl,--hash-style=sysv -Wl,-z,lazy -Itools/include \
 *     -o tools/lipcspy.so tools/lipcspy.c -ldl
 *
 * Use inside a QEMU Kindle guest:
 *   echo /mnt/us/lipcspy.so > /etc/ld.so.preload
 *   stop framework; start framework        # or reboot
 *   # open a book, then:
 *   grep configureChrome /mnt/us/lipcspy.log
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <dlfcn.h>
#include <openlipc.h>

static void spylog(const char *fmt, ...) {
    FILE *f = fopen("/mnt/us/lipcspy.log", "a");
    if (!f) f = fopen("/tmp/lipcspy.log", "a");
    if (!f) return;
    va_list ap; va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void *resolve(const char *name) {
    void *f = dlsym(RTLD_NEXT, name);
    if (!f) {
        void *h = dlopen("liblipc.so.1", RTLD_LAZY | RTLD_GLOBAL);
        if (h) f = dlsym(h, name);
    }
    return f;
}

LIPCcode LipcSetStringProperty(LIPC *l, const char *s, const char *p, const char *val) {
    static LIPCcode (*real)(LIPC*, const char*, const char*, const char*);
    if (!real) real = (LIPCcode (*)(LIPC*, const char*, const char*, const char*))resolve("LipcSetStringProperty");
    if (s && p && (!strcmp(p, "configureChrome") || !strcmp(s, "com.lab126.chromebar")))
        spylog("SETS %s/%s = %s", s, p, val ? val : "(null)");
    if (!real) { spylog("NO-REAL LipcSetStringProperty"); return 1; }
    return real(l, s, p, val);
}

LIPCcode LipcSetIntProperty(LIPC *l, const char *s, const char *p, int val) {
    static LIPCcode (*real)(LIPC*, const char*, const char*, int);
    if (!real) real = (LIPCcode (*)(LIPC*, const char*, const char*, int))resolve("LipcSetIntProperty");
    if (s && p && (!strcmp(s, "com.lab126.chromebar")))
        spylog("SETI %s/%s = %d", s, p, val);
    if (!real) { spylog("NO-REAL LipcSetIntProperty"); return 1; }
    return real(l, s, p, val);
}
