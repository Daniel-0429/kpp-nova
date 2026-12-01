#define _GNU_SOURCE
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
#include <openlipc.h>

static void lg(const char *fmt, ...) __attribute__((format(printf,1,2)));
static void lg(const char *fmt, ...) {
    FILE *f = fopen("/mnt/us/kpp/lipc_fake.log", "a");
    if (!f) return;
    va_list ap; va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

typedef LIPCcode (*geti_t)(LIPC*, const char*, const char*, int*);
typedef LIPCcode (*seti_t)(LIPC*, const char*, const char*, int);
typedef LIPCcode (*gets_t)(LIPC*, const char*, const char*, char**);
typedef LIPCcode (*sets_t)(LIPC*, const char*, const char*, const char*);

static void lgf(const char *fmt, ...) {
    char buf[512];
    __builtin_va_list ap; __builtin_va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    __builtin_va_end(ap);
    lg(buf);
}
static int eq(const char *a, const char *b) { return a && b && !strcmp(a,b); }

/* Value for the faked appmgrd/activeView, read from a file so it can be
 * switched at runtime: /mnt/us/kpp/activeview  (default LEGACY_HOME) */
static const char *fake_active_view(void) {
    static char buf[128];
    FILE *f = fopen("/mnt/us/kpp/activeview", "r");
    if (!f) return "LEGACY_HOME";
    if (!fgets(buf, sizeof(buf), f)) { fclose(f); return "LEGACY_HOME"; }
    fclose(f);
    char *p = buf;
    while (*p == ' ' || *p == '\t') p++;
    size_t n = strlen(p);
    while (n && (p[n-1] == '\n' || p[n-1] == '\r' || p[n-1] == ' ')) p[--n] = 0;
    return n ? p : "LEGACY_HOME";
}

LIPCcode LipcGetStringProperty(LIPC *l, const char *s, const char *p, char **v) {
    static gets_t real;
    if (!real) real = (gets_t)dlsym(RTLD_NEXT, "LipcGetStringProperty");
    if (eq(s,"com.lab126.appmgrd") && eq(p,"activeView")) {
        const char *av = fake_active_view();
        if (v) *v = strdup(av);
        lgf("FAKE GETS appmgrd/activeView -> %s", av);
        return LIPC_OK;
    }
    // V2-on-5.12 compatibility defaults (services missing on 5.12):
    if (eq(s,"com.lab126.household") && eq(p,"getActiveProfileRoleAndName")) {
        if (v) *v = strdup("OWNER");
        lg("FAKE GETS household/getActiveProfileRoleAndName -> OWNER");
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.amazonRegistrationService") && eq(p,"GetDeviceName")) {
        if (v) *v = strdup("Kindle");
        lg("FAKE GETS regService/GetDeviceName -> Kindle");
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.quickactions") && eq(p,"getSyncState")) {
        if (v) *v = strdup("none");
        lg("FAKE GETS quickactions/getSyncState -> none");
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.chromebar") && eq(p,"lastChromeConfig")) {
        if (v) *v = strdup("{}");
        lg("FAKE GETS chromebar/lastChromeConfig -> {}");
        return LIPC_OK;
    }
    LIPCcode r = real(l,s,p,v);
    if (r != 0) lgf("MISS GETS %s/%s rc=%d", s?s:"?", p?p:"?", r);
    return r;
}

LIPCcode LipcGetIntProperty(LIPC *l, const char *s, const char *p, int *v) {
    static geti_t real;
    if (!real) real = (geti_t)dlsym(RTLD_NEXT, "LipcGetIntProperty");
    if (eq(s,"com.lab126.kaf") && eq(p,"currentDisplayMode")) {
        if (v) *v = 0;
        lg("FAKE GETI kaf/currentDisplayMode -> 0");
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.appmgrd") && eq(p,"backButtonState")) {
        if (v) *v = 0;
        lg("FAKE GETI appmgrd/backButtonState -> 0");
        return LIPC_OK;
    }
    if (eq(s,"com.lab126.btfd") && (eq(p,"isAudibleAvailable") || eq(p,"BTstate"))) {
        if (v) *v = 0;
        lgf("FAKE GETI btfd/%s -> 0", p);
        return LIPC_OK;
    }
    LIPCcode r = real(l,s,p,v);
    if (r != 0) lgf("MISS GETI %s/%s rc=%d", s?s:"?", p?p:"?", r);
    return r;
}

LIPCcode LipcSetIntProperty(LIPC *l, const char *s, const char *p, int val) {
    static seti_t real;
    if (!real) real = (seti_t)dlsym(RTLD_NEXT, "LipcSetIntProperty");
    LIPCcode r = real(l,s,p,val);
    if (r != 0) lg("MISS SETI %s/%s rc=%d", s?s:"?", p?p:"?", r);
    return r;
}

LIPCcode LipcSetStringProperty(LIPC *l, const char *s, const char *p, const char *val) {
    static sets_t real;
    if (!real) real = (sets_t)dlsym(RTLD_NEXT, "LipcSetStringProperty");

    /* 5.13.7 appmgrd has seekBackToView/startView; 5.12 does not.  KPP uses
     * them to switch the legacy (Java) app between Home and Library.  Pretend
     * success and drive the legacy home ourselves with its own `go` property,
     * so KPP's own bottom-bar tap handler completes and updates its UI. */
    if (eq(s,"com.lab126.appmgrd") && (eq(p,"seekBackToView") || eq(p,"startView"))) {
        const char *uri = val ? strstr(val, "app://") : NULL;
        lg("INTERCEPT appmgrd/%s value=%s uri=%s", p, val?val:"(null)", uri?uri:"(none)");
        if (uri) {
            char cmd[1024];
            snprintf(cmd, sizeof(cmd),
                     "LD_PRELOAD= nohup /mnt/us/kpp/KPP_Action.sh '%s' >/dev/null 2>&1 &", uri);
            system(cmd);
        }
        return LIPC_OK;
    }

    LIPCcode r = real(l,s,p,val);
    if (r != 0) lg("MISS SETS %s/%s rc=%d", s?s:"?", p?p:"?", r);
    return r;
}
