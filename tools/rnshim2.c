// S1.1-r2 — rnshim2.so: inject a stub native module "SidekickDataProvider"
// (method GetCards, promise type) into the RN native-module vector that
// KPPMainAppV1 passes to ReactNative::createInstance().
//
// Same interposed symbol as rnshim1:
//   _ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv
//   (kpp::module::KPPModuleManagerGeneral::getReactNativeModules())
// exported from libKPPModule.so; KPPMainAppV1's UND ref is interposed by this
// preload lib.  Returned value:
//   std::vector<std::shared_ptr<reactNative::nativeModule::NativeModuleInterface>>
// (sret hidden pointer in r0, this in r1; vector = {begin,end,cap}).
//
// CHANGES vs rnshim1.c (T1, lazy fail-safe init):
//   * NO dlopen at load/setup time beyond RTLD_NOLOAD probe, NO /proc/self/maps,
//     NO base-address arithmetic — the 0x76430 "agg_ctor" path is deleted
//     entirely (it was a misidentified function, not needed).
//   * Every hook invocation:
//       1. dlsym(RTLD_NEXT) the real impl; NULL -> log once, return empty
//          vector (same behavior as rnshim1).
//       2. dlopen("libReactNative.so", RTLD_NOLOAD|RTLD_NOW); NULL -> log
//          "rnshim2: RN not ready, retry N", return the REAL vector UNCHANGED
//          (no injection).  After 20 failed attempts, injection is permanently
//          disabled (pure passthrough) — see retry-cap note below.
//       3. RN loaded -> build stub module (vtable-craft) and append.
//   * Every failure inside setup logs and degrades to passthrough; no crash.
//
// ABI facts (from PLAN_S1.md / S1.1 disassembly, libReactNative.so):
//   * Vector element: std::shared_ptr<NativeModuleInterface> = 8 bytes on
//     arm32: { NativeModuleInterface* obj@0, ctrl block* @+4 }.
//     (rnshim1 assumed 4-byte entries — WRONG; fixed here.)
//   * NativeModuleInterface* IS the NativeModuleInterface::Data*:
//     Data = { vptr@0 (= &_ZTVN11reactNative12nativeModule12NativeModuleE+12),
//              CallJSInterface* @+4 }.
//   * Our stub object = an 8-byte Data block:
//       [0] = (void**)g_stub_vt + 12      (our patched interface vtable)
//       [1] = real module's CallJSInterface*  (copied from first real module)
//     The shared_ptr entry appended is {stub_data, NULL}.  NULL ctrl = the
//     shared_ptr is non-owning: no refcount is ever incremented/decremented on
//     a control block we don't own, so the vector's teardown cannot double-free
//     or under-count the real module's ctrl block.
//   * Vtable _ZTVN11reactNative12nativeModule12NativeModuleE, slots (vptr=+12):
//      0 callJSModule          1 shutdown         2 invokeJSCallback
//      3..5 pure_virtual       6 getMethodDescriptors
//      7 triggerAggregateConstants                8 triggerAggregateMethods
//      9 invoke               10 onShutdown
//   * invokeJSCallback(this, cbid, params) calls
//     ((CallJSInterface*)(*(void**)this)[0x10/4])(this_jsi, cbid, params) —
//     we route our reply through OUR Data block, whose callJS slot is copied
//     from a real module at hook time.
//
// Build:
//   zig cc -target arm-linux-gnueabi.2.20 -shared -fPIC -O2 \
//     -Itools/include -o tools/rnshim2.so tools/rnshim2.c -ldl
//
// Logs: /mnt/us/kpp/rnshim.log (invocation counter, retry counter, module
// count per call, one "INJECTED" line on first successful injection).

#include <dlfcn.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <stddef.h>

#define VT_SLOT_CALLJS      0
#define VT_SLOT_SHUTDOWN    1
#define VT_SLOT_INVOKECB    2
#define VT_SLOT_GETDESCS    6
#define VT_SLOT_GETCONSTS   7   // retrieveConstants(this, ConstantAggregator&)
#define VT_SLOT_GETMETHODS  8   // retrieveMethods(this, MethodAggregator&)
#define VT_SLOT_INVOKE      9
#define VT_SLOT_ONSHUTDOWN 10

#define RETRY_CAP 20

static void lg(const char *msg) {
    FILE *f = fopen("/mnt/us/kpp/rnshim.log", "a");
    if (f) { fputs(msg, f); fputc('\n', f); fclose(f); }
}

// retrieveConstants(this, ConstantAggregator&) — no-op: JS gets no constants.
// (Real impl at 0x76e58 calls the slot-7 virtual on `this` and merges; ours
// must not delegate to the real vtable because it walks Data storage we
// don't have — that was the SIGILL.)
static void stub_getconsts(void *self, void *agg) {
    lg("rnshim2: retrieveConstants (noop)");
}

// retrieveMethods(this, MethodAggregator&) — no-op: getMethodDescriptors
// (slot 6) is the authoritative method list path used by the bridge.
static void stub_getmethods(void *self, void *agg) {
    lg("rnshim2: retrieveMethods (noop)");
}

static void lgf(const char *fmt, ...) {
    char buf[512];
    __builtin_va_list ap; __builtin_va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    __builtin_va_end(ap);
    lg(buf);
}

// ---- std::string (gcc 4.8 itanium, 32-bit) --------------------------------
#define SS_PTR(s)  (*(char **)(s))
#define SS_SIZE(s) (*(unsigned *)( (char *)(s) + 4 ))
#define SS_BUF(s)  ((char *)(s) + 8)
static const char *ss_data(const void *s) {
    return SS_SIZE(s) >= 8 ? SS_PTR(s) : SS_BUF(s);
}

// ---- vtable helpers -------------------------------------------------------
#define THUMB(x) ((unsigned)((unsigned)(x) | 1u))

// gcc 4.8 itanium std::string ctor(dest, const char* src, alloc)
typedef void *(*str_ctor_t)(void *dest, const char *src, void *alloc);

static void **g_stub_vt;            // our vtable copy, 11 slots
static void  *g_data_template;      // Data block from first real module
static unsigned g_invocations;      // total hook invocations
static unsigned g_retries;          // RN-not-ready attempts so far
static unsigned g_disabled;         // 1 = permanent passthrough
static unsigned g_injected_once;    // 0/1, for the single INJECTED line

// Per-invoke log helper
static void log_invoke(const char *what, unsigned mid, long long cbid) {
    lgf("rnshim2: SidekickDataProvider %s moduleId=%u callbackId=%lld",
        what, mid, cbid);
}

// ---------------------------------------------------------------------------
// Stub module invoke: this(module, methodId(sret rc), JsonContainer args,
//                          cbid) — same 4-arg shape as NativeModule::invoke.
// JsonContainer is 12 bytes; a zeroed 12-byte sret matches the real impl's
// unknown-method default-constructed path (0x76a38).
// ---------------------------------------------------------------------------
static void *stub_invoke(void *sret /*rc*/, void *self, unsigned method_id,
                         void *args, long long cbid) {
    log_invoke("invoke", method_id, cbid);
    if (args) {
        const char *s = ss_data(args);
        unsigned len = SS_SIZE(args);
        char buf[256];
        unsigned cl = len < 200 ? len : 200;
        memcpy(buf, s, cl); buf[cl] = 0;
        lgf("rnshim2: GetCards args(%u)=%s", len, buf);
    }
    memset(sret, 0, 12);
    if (g_data_template) {
        void **data = (void **)g_data_template;
        void *jsi = data[1];
        if (jsi) {
            void **jsi_vt = (void **)*(void **)jsi;
            void (*cb)(void *, long long, void *) =
                (void (*)(void *, long long, void *))((unsigned)jsi_vt[2] & ~1u);
            char rjson[16];
            memset(rjson, 0, sizeof(rjson));
            lg("rnshim2: replying invokeJSCallback(cbid, [])");
            cb(jsi, cbid, rjson);
        }
    }
    return sret;
}

// getMethodDescriptors(this(sret rc), self)
// Builds rc = vector {begin,end,cap} with ONE pair {"GetCards","promise"}
// (pair<string,string> = 24 bytes on arm32).  Both strings are built with
// _ZNSsC1EPKcRKSaIcE and a valid allocator pointer; a zeroed static allocator
// object is fine (std::allocator<char> is stateless).
static void *stub_getdescs(void *sret, void *self) {
    lg("rnshim2: getMethodDescriptors -> GetCards(promise)");
    static str_ctor_t sctor;
    if (!sctor) sctor = (str_ctor_t)dlsym(RTLD_DEFAULT, "_ZNSsC1EPKcRKSaIcE");
    if (!sctor) { lg("rnshim2: no string ctor"); memset(sret, 0, 12); return sret; }

    static char alloc[1];
    static const void *alloc_ptr = alloc;

    char name[12], type[12];
    memset(name, 0, 12); memset(type, 0, 12);
    sctor(name,  "GetCards", &alloc_ptr);
    sctor(type,  "promise",  &alloc_ptr);

    char *buf = (char *)malloc(24);
    if (!buf) { lg("rnshim2: getdescs malloc failed"); memset(sret, 0, 12); return sret; }
    memcpy(buf,      name, 12);
    memcpy(buf + 12, type, 12);
    void **vec = (void **)sret;
    vec[0] = buf;
    vec[1] = (char *)buf + 24;
    vec[2] = (char *)buf + 24;
    return sret;
}

static void stub_onshutdown(void *self){ lg("rnshim2: onShutdown"); }

// ---------------------------------------------------------------------------
// Build stub module: return NativeModuleInterface* (== Data*), 8 bytes:
//   [0] = vptr (interface subtable = g_stub_vt+12)
//   [1] = CallJSInterface* copied from a real module
// ---------------------------------------------------------------------------
static void *make_stub_module(void) {
    void **data = (void **)malloc(8);
    if (!data) return 0;
    data[0] = (void *)((unsigned)g_stub_vt + 12);
    data[1] = g_data_template ? ((void **)g_data_template)[1] : 0;
    return (void *)data;
}

// ---------------------------------------------------------------------------
// One-time setup, attempted lazily.  Returns 1 on success.
// Any failure: log, return 0 (caller degrades to passthrough).
// ---------------------------------------------------------------------------
static int setup_stub(void) {
    void *h = dlopen("libReactNative.so", RTLD_NOLOAD | RTLD_NOW);
    if (!h) return 0;                    // caller logs the retry

    void *vtv = dlsym(h, "_ZTVN11reactNative12nativeModule12NativeModuleE");
    if (!vtv) { lg("rnshim2: no vtable sym"); return 0; }

    void **real_vt = (void **)vtv;
    void **vt = (void **)malloc(16 * sizeof(void *));
    if (!vt) { lg("rnshim2: vtable malloc failed"); return 0; }
    for (int i = 0; i < 16; i++) vt[i] = real_vt[3 + i];
    // vptr = vt+12 (vtable header of 3 words), so virtual slot N lives at
    // vt[3+N].  rnshim1 had the same off-by-3 bug (masked by earlier crashes).
    vt[3 + VT_SLOT_GETDESCS]   = (void *)THUMB(stub_getdescs);
    // slots 7/8 (retrieveConstants/retrieveMethods) DELEGATE to the real
    // vtable: the real impls build the aggregates properly (we can't fake
    // JsonContainer ctors safely). With correct 3+N indexing they now run
    // against our Data block just like any other module.
    vt[3 + VT_SLOT_INVOKE]     = (void *)THUMB(stub_invoke);
    vt[3 + VT_SLOT_ONSHUTDOWN] = (void *)THUMB(stub_onshutdown);
    g_stub_vt = vt;
    lg("rnshim2: vtable copied+patched");

    void *sc = dlsym(RTLD_DEFAULT, "_ZNSsC1EPKcRKSaIcE");
    if (!sc) lg("rnshim2: WARN no _ZNSsC1EPKcRKSaIcE (getdescs will degrade)");

    lg("rnshim2: setup complete, RN ready");
    return 1;
}

// ---------------------------------------------------------------------------
// Hook
// ---------------------------------------------------------------------------
typedef void *(*getmods_t)(void *sret, void *self);

// libstackdump.so.1 was replaced by this shim in DT_NEEDED, so we must
// provide the one symbol KPPMainAppV1 imports from it (a debug helper —
// a no-op is fine for our purposes).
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
        if (!real) lg("rnshim2: real impl NOT found via RTLD_NEXT (once)");
    }
    lgf("rnshim2: call #%u real=%p", g_invocations, (void *)real);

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
    lgf("rnshim2: real module count=%u", n);

    // Permanently disabled?  Pure passthrough.
    if (g_disabled) return rv;

    // Grab the Data template from the first real module (cheap, idempotent).
    if (!g_data_template && n > 0) {
        void **sp0 = (void **)vec[0];
        void *nmod = sp0[0];              // NativeModule*
        if (nmod) {
            void **nm = (void **)nmod;
            void *data = nm[1];           // NativeModuleInterface::Data*
            if (data) {
                g_data_template = data;
                lgf("rnshim2: nmod=%p data=%p callJS=%p",
                    nmod, data, ((void **)data)[1]);
            }
        }
    }

    // Lazy setup: probe whether RN is already loaded.  If not, return the
    // real vector UNCHANGED and count the retry.
    if (!g_stub_vt) {
        if (!setup_stub()) {
            g_retries++;
            lgf("rnshim2: RN not ready, retry %u", g_retries);
            if (g_retries >= RETRY_CAP) {
                g_disabled = 1;
                lg("rnshim2: retry cap reached — injection permanently disabled, pure passthrough");
            }
            return rv;                    // real vector untouched
        }
    }

    // Inject: append one 8-byte shared_ptr {stub_data, NULL}.
    void *stub = make_stub_module();
    if (!stub) { lg("rnshim2: stub malloc failed, skip inject"); return rv; }
    lgf("rnshim2: appending stub=%p vptr=%p",
        stub, stub ? ((void **)stub)[0] : 0);

    if (vec[1] == vec[2]) {               // need capacity
        unsigned newcap = n ? n * 2 : 4;
        void *nb = realloc(vec[0], newcap * 8);
        if (!nb) { lg("rnshim2: realloc FAILED, skip inject"); return rv; }
        vec[0] = nb;
        vec[1] = (char *)nb + n * 8;
        vec[2] = (char *)nb + newcap * 8;
        lg("rnshim2: vector grown");
    }
    ((void **)vec[1])[0] = stub;          // shared_ptr obj  = our Data*
    ((void **)vec[1])[1] = 0;             // shared_ptr ctrl = NULL (non-owning)
    vec[1] = (char *)vec[1] + 8;
    lgf("rnshim2: SidekickDataProvider appended, count now %u",
        (unsigned)(((unsigned long)vec[1] - (unsigned long)vec[0]) / 8u));

    if (!g_injected_once) {
        g_injected_once = 1;
        lg("rnshim2: INJECTED");
    }
    return rv;
}
