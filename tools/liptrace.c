#define _GNU_SOURCE
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
#include <openlipc.h>

static FILE *lf;
static void lg(const char *fmt, ...) __attribute__((format(printf,1,2)));
static void lg(const char *fmt, ...) {
    if (!lf) {
        lf = fopen("/mnt/us/kpp/lipc_trace.log", "a");
        if (!lf) return;
        setvbuf(lf, NULL, _IOLBF, 0);
    }
    va_list ap; va_start(ap, fmt);
    vfprintf(lf, fmt, ap);
    va_end(ap);
    fputc('\n', lf);
}

static int want(const char *svc, const char *prop, int rc) {
    if (rc != 0) return 1;
    if (!svc) return 0;
    if (strstr(svc, "winmgr") || strstr(svc, "appmgrd") ||
        strstr(svc, "chromebar") || strstr(svc, "kaf") ||
        strstr(svc, "KPPMainApp") || strstr(svc, "system"))
        return 1;
    (void)prop;
    return 0;
}

typedef LIPCcode (*geti_t)(LIPC*, const char*, const char*, int*);
typedef LIPCcode (*seti_t)(LIPC*, const char*, const char*, int);
typedef LIPCcode (*gets_t)(LIPC*, const char*, const char*, char**);
typedef LIPCcode (*sets_t)(LIPC*, const char*, const char*, const char*);

LIPCcode LipcGetIntProperty(LIPC *l, const char *s, const char *p, int *v) {
    static geti_t real;
    if (!real) real = (geti_t)dlsym(RTLD_NEXT, "LipcGetIntProperty");
    LIPCcode r = real(l, s, p, v);
    if (want(s, p, r)) lg("GETI  %-28s %-28s rc=%d val=%d", s?s:"?", p?p:"?", r, (r==0&&v)?*v:-999);
    return r;
}

LIPCcode LipcSetIntProperty(LIPC *l, const char *s, const char *p, int v) {
    static seti_t real;
    if (!real) real = (seti_t)dlsym(RTLD_NEXT, "LipcSetIntProperty");
    LIPCcode r = real(l, s, p, v);
    if (want(s, p, r)) lg("SETI  %-28s %-28s rc=%d val=%d", s?s:"?", p?p:"?", r, v);
    return r;
}

LIPCcode LipcGetStringProperty(LIPC *l, const char *s, const char *p, char **v) {
    static gets_t real;
    if (!real) real = (gets_t)dlsym(RTLD_NEXT, "LipcGetStringProperty");
    LIPCcode r = real(l, s, p, v);
    if (want(s, p, r)) lg("GETS  %-28s %-28s rc=%d val=%s", s?s:"?", p?p:"?", r, (r==0&&v&&*v)?*v:"");
    return r;
}

LIPCcode LipcSetStringProperty(LIPC *l, const char *s, const char *p, const char *v) {
    static sets_t real;
    if (!real) real = (sets_t)dlsym(RTLD_NEXT, "LipcSetStringProperty");
    LIPCcode r = real(l, s, p, v);
    if (want(s, p, r)) lg("SETS  %-28s %-28s rc=%d val=%s", s?s:"?", p?p:"?", r, v?v:"");
    return r;
}

LIPC *LipcOpen(const char *service) {
    static LIPC *(*real)(const char*);
    if (!real) real = (LIPC *(*)(const char*))dlsym(RTLD_NEXT, "LipcOpen");
    LIPC *r = real(service);
    lg("OPEN  %s -> %p", service?service:"?", (void*)r);
    return r;
}

LIPC *LipcOpenNoName(void) {
    static LIPC *(*real)(void);
    if (!real) real = (LIPC *(*)(void))dlsym(RTLD_NEXT, "LipcOpenNoName");
    LIPC *r = real();
    lg("OPENN -> %p", (void*)r);
    return r;
}

LIPCcode LipcSubscribeExt(LIPC *l, const char *s, const char *n, LipcEventCallback cb, void *d) {
    static LIPCcode (*real)(LIPC*, const char*, const char*, LipcEventCallback, void*);
    if (!real) real = (LIPCcode (*)(LIPC*, const char*, const char*, LipcEventCallback, void*))dlsym(RTLD_NEXT, "LipcSubscribeExt");
    LIPCcode r = real(l, s, n, cb, d);
    lg("SUB   %-28s %-28s rc=%d", s?s:"?", n?n:"(all)", r);
    return r;
}
