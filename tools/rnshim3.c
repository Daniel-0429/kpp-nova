// S1.2-r2 — rnshim3.so: inject a stub native module built per the VERIFIED
// flat layout (reports/nativemodule_data_layout.md).
//
//   struct NativeModule {            // 20 bytes, FLAT (no nested Data)
//     void** vptr;                   // +0x00 -> real vtable symbol + 12
//     void*  callJS;                 // +0x04  (NULL is fine)
//     void** vecBegin;               // +0x08  vector<MethodContainerInterface*>
//     void** vecEnd;                 // +0x0c  {0,0,0} = consistent empty vector
//     void** vecCap;                 // +0x10
//   };
//
// KEY SIMPLIFICATION vs rnshim2.c: use the REAL vtable verbatim — no hand-built
// copy, no slot patching, no THUMB stubs.  Method registration flows through
// the REAL getMethodDescriptors, which for an EMPTY input vector returns an
// empty method list (safe, VERIFIED).  The stub starts with NO methods — fine
// for step 1 (survive createInstance / triggerAggregate*); registering
// GetCards comes after JS stops crashing on null modules (see
// rnshim2_add_method_container TODO below).
//
// Same interposed symbol and DT_NEEDED context as rnshim2:
//   _ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv
// chained via dlsym(RTLD_NEXT); shared_ptr entry appended is 8 bytes
// {stub_obj, NULL ctrl} (non-owning; VERIFIED on device with rnshim2).
// Also exports sdump_register_signal_handlers (no-op) because the DT_NEEDED
// patch replaced libstackdump.so.1's slot.
//
// Lazy RN-ready probing: dlopen(RTLD_NOLOAD) + retry cap 20, then permanent
// passthrough.  Logs to /mnt/us/kpp/rnshim.log.
//
// Build (hash-style=sysv + -z lazy REQUIRED: K7 glibc-2.20 loader rejects
// BIND_NOW / GNU_HASH .so):
//   zig cc -target arm-linux-gnueabi.2.20 -shared -fPIC -O2 -Wl,--hash-style=sysv -Wl,-z,lazy -Itools/include -o tools/rnshim3.so tools/rnshim3.c -ldl

#include <dlfcn.h>
#include <openlipc.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define RETRY_CAP 20

static void lg(const char *msg) {
    FILE *f = fopen("/mnt/us/kpp/rnshim.log", "a");
    if (f) { fputs(msg, f); fputc('\n', f); fclose(f); }
}



static void lgf(const char *fmt, ...) {
    char buf[512];
    __builtin_va_list ap; __builtin_va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    __builtin_va_end(ap);
    lg(buf);
}
// ---- lipc event subscription guard ----------------------------------------
// V2 subscribes to lipc events that do not exist on 5.12; liblipc returns an
// error and KindleIpc::LipcWrapper::listenToEventImpl abort()s the process.
// We interpose the subscribe APIs: log the request, and if the C API fails,
// return LIPC_OK anyway (the app will just never receive those events).
LIPCcode LipcSubscribe(LIPC *lipc, const char *service) {
    static void *real;
    if (!real) real = dlsym(RTLD_NEXT, "LipcSubscribe");
    if (getenv("RNSHIM_FAKE_SUBSCRIBE")) {
        lgf("SUBSCRIBE-GUARD: LipcSubscribe(%s) faked unconditionally", service);
        return LIPC_OK;
    }
    LIPCcode rc = ((LIPCcode (*)(LIPC*, const char*))real)(lipc, service);
    if (rc != LIPC_OK) {
        lgf("SUBSCRIBE-GUARD: LipcSubscribe(%s) rc=%d -> faked OK", service, rc);
        return LIPC_OK;
    }
    return rc;
}

LIPCcode LipcSubscribeExt(LIPC *lipc, const char *service, const char *name,
                          LipcEventCallback callback, void *data) {
    static void *real;
    if (!real) real = dlsym(RTLD_NEXT, "LipcSubscribeExt");
    if (getenv("RNSHIM_FAKE_SUBSCRIBE")) {
        lgf("SUBSCRIBE-GUARD: Ext(%s/%s) faked unconditionally",
            service, name?name:"(all)");
        return LIPC_OK;
    }
    LIPCcode rc;
    if (name)
        rc = ((LIPCcode (*)(LIPC*, const char*, const char*, LipcEventCallback, void*))
              real)(lipc, service, name, callback, data);
    else
        rc = ((LIPCcode (*)(LIPC*, const char*))real)(lipc, service);
    if (rc != LIPC_OK) {
        lgf("SUBSCRIBE-GUARD: Ext(%s/%s) rc=%d -> faked OK",
            service, name?name:"(all)", rc);
        return LIPC_OK;
    }
    return rc;
}

LIPCcode LipcSubscribeExtMulti(LIPC *lipc, const char *service, const char *name,
                               LipcEventCallback callback, void *data) {
    static void *real;
    if (!real) real = dlsym(RTLD_NEXT, "LipcSubscribeExtMulti");
    LIPCcode rc = ((LIPCcode (*)(LIPC*, const char*, const char*, LipcEventCallback, void*))
                   real)(lipc, service, name, callback, data);
    if (rc != LIPC_OK) {
        lgf("SUBSCRIBE-GUARD: Multi(%s/%s) rc=%d -> faked OK", service, name?name:"(all)", rc);
        return LIPC_OK;
    }
    return rc;
}

// slot 7 replacement: triggerAggregateConstants(sret, ConstantAggregator&)
// The real impl merge-walks the aggregator (needs module storage we don't
// fake).  We just build a valid empty JsonContainer into sret.
static void *stub_aggconst_sret(void *sret, void *self, void *agg) {
    static void *(*createJsonObject)(void *);
    if (!createJsonObject)
        createJsonObject = (void *(*)(void *))dlsym(RTLD_DEFAULT,
            "_ZN5utils4json13JsonContainer16createJsonObjectEv");
    if (createJsonObject) createJsonObject(sret);
    lg("rnshim3: aggconst stubbed (empty json)");
    return sret;
}
// slot 9 replacement: invoke(this(sret rc), methodId, JsonContainer args, cbid)
// Log everything; return a default (empty) JsonContainer exactly like the real
// unknown-method path (0x76a38: JsonContainer ctor into sret).
static void *rnshim_stub_invoke(void *sret, void *self, unsigned mid,
                                void *args, long long cbid) {
    lgf("rnshim3: invoke moduleId=%u callbackId=%lld", mid, cbid);
    if (args) {
        const char *s = (const char *)args;
        char buf[128];
        unsigned cl = 0;
        while (cl < 100 && s[cl]) { buf[cl] = s[cl]; cl++; }
        buf[cl] = 0;
        lgf("rnshim3: invoke args=%s", buf);
    }
    static void *(*jc_ctor)(void *);
    if (!jc_ctor)
        jc_ctor = (void *(*)(void *))dlsym(RTLD_DEFAULT,
            "_ZN5utils4json13JsonContainerC1Ev");
    if (jc_ctor) jc_ctor(sret);
    else memset(sret, 0, 12);
    return sret;
}

static void **g_real_vptr;          // real vtable ptr (captured from a real module)
static unsigned g_have_real_vptr;   // 1 once captured
static unsigned g_invocations;      // total hook invocations
static unsigned g_retries;          // RN-not-ready attempts so far
static unsigned g_disabled;         // 1 = permanent passthrough
static unsigned g_injected_once;    // 0/1, for the single INJECTED line

// ---------------------------------------------------------------------------
// One-time setup (lazy).  Returns 1 on success, 0 on failure (caller logs
// the retry / degrades to passthrough).
// ---------------------------------------------------------------------------
static int setup_stub(void) {
    void *h = dlopen("libReactNative.so", RTLD_NOLOAD | RTLD_NOW);
    if (!h) return 0;                                   // caller logs retry

    void *vtv = dlsym(h, "_ZTVN11reactNative12nativeModule12NativeModuleE");
    if (!vtv) { lg("rnshim3: no vtable sym"); return 0; }

    // VERIFIED vptr value comes from the FIRST REAL MODULE at runtime (the
    // ctor computes it via GOT: vptr = mem32[0x303720]+8, NOT the symbol+12).
    // Log it; if we have it, reuse for the stub. Fallback: symbol+12.
    g_real_vptr = (void **)((char *)vtv + 12);
    lgf("rnshim3: real vptr(sym+12)=%p (will prefer real-module value)",
        (void *)g_real_vptr);
    return 1;
}

// ---------------------------------------------------------------------------
// Build stub module: flat object + OWN vtable copy built from the REAL
// vtable as resolved in RAM (the .so file bytes are reloc-zeroed).  Override:
//   slot 7 triggerAggregateConstants: real impl walks agg internals our stub
//          can't satisfy -> replace with createJsonObject(sret) + return.
//   slot 9 invoke: ours (GetCards later); real one would deref method vector.
// All other slots keep real implementations (safe on the zeroed object).
static void *make_stub_module(void) {
    void *m = calloc(1, 32);
    if (!m) return 0;
    void **vtp = (void **)calloc(1, 16 * sizeof(void *));
    if (!vtp) { free(m); return 0; }
    for (int i = 0; i < 16; i++) vtp[i] = g_real_vptr[i];
    // vptr = vtp+2  →  virtual slot n lives at vtp[2+n]
    vtp[7] = (void *)stub_aggconst_sret;  // thumb
    vtp[9] = (void *)rnshim_stub_invoke;
    ((void **)m)[0] = vtp;   // g_real_vptr already points at slot0
    // replicate ctor: JsonContainer at +0x14
    static void *(*createJsonObject)(void *);
    if (!createJsonObject)
        createJsonObject = (void *(*)(void *))dlsym(RTLD_DEFAULT,
            "_ZN5utils4json13JsonContainer16createJsonObjectEv");
    if (createJsonObject) createJsonObject((char *)m + 20);
    return m;
}

// ---------------------------------------------------------------------------
// TODO(later): register a MethodContainerInterface* (e.g. GetCards/promise)
// into the stub's +8/+0xc/+0x10 vector — or better, into a per-instance
// container passed to getMethodDescriptors.  Per the verified layout report,
// an EMPTY method vector is the correct, safe state for step 1; do NOT invent
// container objects until JS stops crashing on null modules and we can build
// a real MethodContainerInterface-compatible object.
// ---------------------------------------------------------------------------
__attribute__((unused))
static void rnshim2_add_method_container(void *module, void *container) {
    /* TODO: push container into ((void***)module)[2..4] vector (grow via realloc).
       Not implemented for S1.2-r2 — empty vector is correct per spec. */
    (void)module; (void)container;
}

// ---------------------------------------------------------------------------
// Hook
// ---------------------------------------------------------------------------
typedef void *(*getmods_t)(void *sret, void *self);

// libstackdump.so.1 was replaced by this shim in DT_NEEDED, so we must
// provide the one symbol KPPMainAppV1 imports from it (debug helper — no-op).
__attribute__((visibility("default")))
void sdump_register_signal_handlers(void) { }

__attribute__((visibility("default")))
void *_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv(
        void *ret_sret, void *self) {
    static getmods_t real;
    g_invocations++;

    if (!real) {
        real = (getmods_t)dlsym(RTLD_NEXT,
            "_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv");
        if (!real) lg("rnshim3: real impl NOT found via RTLD_NEXT (once)");
    }
    lgf("rnshim3: call #%u real=%p", g_invocations, (void *)real);

    if (!real) {
        void **vec = (void **)ret_sret;
        vec[0] = vec[1] = vec[2] = 0;
        return ret_sret;
    }

    void *rv = real(ret_sret, self);
    void **vec = (void **)ret_sret;
    unsigned n = (vec[0] && vec[1] && vec[1] >= vec[0])
               ? (unsigned)(((unsigned long)vec[1] - (unsigned long)vec[0]) / 8u)
               : 0;
    lgf("rnshim3: real module count=%u", n);

    if (g_disabled) return rv;

    // Lazy setup: probe whether RN is already loaded.  If not, return the
    // real vector UNCHANGED and count the retry.  (setup_stub only verifies
    // RN presence; the real vptr is captured from a real module below.)
    if (!g_have_real_vptr) {
        void *h = dlopen("libReactNative.so", RTLD_NOLOAD | RTLD_NOW);
        if (!h) {
            g_retries++;
            lgf("rnshim3: RN not ready, retry %u", g_retries);
            if (g_retries >= RETRY_CAP) {
                g_disabled = 1;
                lg("rnshim3: retry cap reached — injection permanently disabled, pure passthrough");
            }
            return rv;
        }
    }

    // Capture the REAL module's vptr from the first real module (flat 20-byte
    // object: [0]=vptr, [1]=callJS, [2..4]=method vector). This is the true
    // runtime value the ctor computed via GOT (symbol+12 was wrong).
    if (!g_have_real_vptr && n > 0) {
        void **sp0 = (void **)vec[0];
        void *nmod = sp0[0];
        if (nmod) {
            void **nm = (void **)nmod;
            g_real_vptr = nm[0];
            g_have_real_vptr = 1;
            lgf("rnshim3: REAL module vptr=%p callJS=%p vec={%p,%p,%p}",
                nm[0], nm[1], nm[2], nm[3], nm[4]);
            {   // dump the real vtable as seen in RAM (first 14 slots)
                char b[320]; int o = 0;
                void **rvp = (void **)nm[0];
                o += snprintf(b+o, sizeof(b)-o, "rnshim3: real vtable slots:");
                for (int i = 0; i < 14 && o < (int)sizeof(b)-16; i++)
                    o += snprintf(b+o, sizeof(b)-o, " [%d]=%p", i, rvp[i]);
                lg(b);
            }
        }
    }

    // Inject: append one 8-byte shared_ptr {stub_obj, NULL ctrl}.
    void *stub = make_stub_module();
    if (!stub) { lg("rnshim3: stub calloc failed, skip inject"); return rv; }
    lgf("rnshim3: appending stub=%p vptr=%p", stub, g_real_vptr);

    if (vec[1] == vec[2]) {               // need capacity
        unsigned newcap = n ? n * 2 : 4;
        void *nb = realloc(vec[0], newcap * 8);
        if (!nb) { lg("rnshim3: realloc FAILED, skip inject"); return rv; }
        vec[0] = nb;
        vec[1] = (char *)nb + n * 8;
        vec[2] = (char *)nb + newcap * 8;
        lg("rnshim3: vector grown");
    }
    ((void **)vec[1])[0] = stub;          // shared_ptr obj  = our 20-byte stub
    ((void **)vec[1])[1] = 0;             // shared_ptr ctrl = NULL (non-owning)
    vec[1] = (char *)vec[1] + 8;
    lgf("rnshim3: flat stub appended, count now %u",
        (unsigned)(((unsigned long)vec[1] - (unsigned long)vec[0]) / 8u));

    if (!g_injected_once) {
        g_injected_once = 1;
        lg("rnshim3: INJECTED");
    }
    return rv;
}
