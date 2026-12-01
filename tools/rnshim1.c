// S1.1 — rnshim1.so: inject a stub native module "SidekickDataProvider"
// (method GetCards, promise type) into the RN native-module vector that
// KPPMainAppV1 passes to ReactNative::createInstance().
//
// Hook point (VERIFIED exported, fired on device in S1.0):
//   _ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv
//   (kpp::module::KPPModuleManagerGeneral::getReactNativeModules())
// exported from libKPPModule.so; KPPMainAppV1's UND ref is interposed by this
// preload lib.  The returned value is
//   std::vector<std::shared_ptr<reactNative::nativeModule::NativeModuleInterface>>
// (sret hidden pointer in r0, this in r1; vector = {begin,end,cap}, 3 words).
// This vector is forwarded (moved) into
//   _ZN11reactNative11ReactNative14createInstanceEOSt6vectorISt10shared_ptrI...
// (ReactNative::createInstance(vector<shared_ptr<NativeModuleInterface>>, ...),
//  libReactNative.so 0x6b3a4) which feeds facebook::react::Instance /
// ModuleRegistry -> __fbGenNativeModule -> JS NativeModules.
//
// Injected module: we craft an object whose vptr is a copy of the *base*
// NativeModule vtable, with our own method-aggregator/invoke slots.
//
// Disassembly facts (libReactNative.so):
// * NativeModule layout: vptr@0, NativeModuleInterface::Data* @+4.
//   NativeModuleInterface::Data: { vptr@0 (= &_ZTVN11reactNative12nativeModule-
//   12NativeModuleE+12), CallJSInterface* @+4 }.
//   (NativeModuleInterface::shutdown @0x76058 stores 0 at [this+4];
//    callJSModule @0x76474 loads `this` from [this+4] and jumps its vtable.)
// * Vtable _ZTVN11reactNative12nativeModule12NativeModuleE @0x2e1b68, 60 bytes,
//   slots (offset from vptr = +12):
//    0 callJSModule          (0x76474)   1 shutdown        (0x76058)
//    2 invokeJSCallback      (0x766b0)   3 pure_virtual
//    4 pure_virtual          5 pure_virtual
//    6 getMethodDescriptors  (0x76c9c)   7 triggerAggregateConstants (0x76e58)
//    8 triggerAggregateMethods(0x762b4)  9 invoke            (0x768ac)
//   10 onShutdown            (0x7606c)
// * FullNativeModuleManager walks the aggregate with MethodAggregator
//   (ctor = std::string copy at 0x76430) and NativeModuleAdapter; the config
//   that reaches JS serializes methods as {name, type: "promise"|"async"|
//   "sync"} (strings at 0x244f46/0x244f4e/0x244f4f).
// * invokeJSCallback(this, cbid, params) calls
//   ((CallJSInterface*)(*(void**)this)[0x10/4])(this_jsi, cbid, params) —
//   we route our reply through OUR OWN Data block, whose callJSInterface slot
//   is copied from a real module at hook time (works, because the bridge sets
//   the same CallJSInterface on every module).
//
// Reply channel (INFERENCE, see reports/S1.1_notes.md): JS does
// NativeModules.SidekickDataProvider.GetCards() -> promise; we answer with
// invokeJSCallback(cbid, []) i.e. callbackId resolution with an empty array.
//
// Build:
//   zig cc -target arm-linux-gnueabi.2.20 -shared -fPIC -O2 \
//     -Itools/include -o tools/rnshim1.so tools/rnshim1.c -ldl
//
// Logs: /mnt/us/kpp/rnshim.log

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
#define VT_SLOT_AGGCONST    7
#define VT_SLOT_AGGMETHODS  8
#define VT_SLOT_INVOKE      9
#define VT_SLOT_ONSHUTDOWN 10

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

// ---- std::string (gcc 4.8 itanium, 32-bit) --------------------------------
// gcc >= 5 style layout: [ptr@0, size@4, union{cap|SSO buf}@8], 12 bytes.
#define SS_PTR(s)  (*(char **)(s))
#define SS_SIZE(s) (*(unsigned *)( (char *)(s) + 4 ))
#define SS_BUF(s)  ((char *)(s) + 8)
static int ss_is_long(const void *s) { return SS_SIZE(s) >= 8; }
static const char *ss_data(const void *s) {
    return ss_is_long(s) ? SS_PTR(s) : SS_BUF(s);
}
static unsigned ss_cap(const void *s) {
    return ss_is_long(s) ? SS_SIZE(s) : (SS_SIZE(s) << 1);
}

// ---- vtable type ----------------------------------------------------------
typedef void (*vfn)(void);          // slot pointer (thumb bit stripped later)
#define THUMB(x) ((unsigned)((unsigned)(x) | 1u))

// gcc 4.8 itanium std::string ctor(dest, const char* src, alloc)
typedef void *(*str_ctor_t)(void *dest, const char *src, void *alloc);
static str_ctor_t str_ctor;

// MethodAggregator ctor: (dest, std::string const& src)
typedef void *(*agg_ctor_t)(void *dest, const void *src);
static agg_ctor_t agg_ctor;

static void **g_real_vt;            // NativeModule vtable (at +12)
static void **g_stub_vt;            // our copy, 11 slots
static unsigned g_hooked;           // once-guard

// CallJSInterface* from a real module's Data block (populated on hook fire).
static void *g_data_template;

// Per-invoke log helper
static void log_invoke(const char *what, unsigned mid, long long cbid) {
    lgf("rnshim1: SidekickDataProvider %s moduleId=%u callbackId=%lld",
        what, mid, cbid);
}

// ---------------------------------------------------------------------------
// MethodAggregator subclass (returns our method string from its vt+8 slot).
// gcc-style object: vptr + in-place std::string.
// ---------------------------------------------------------------------------
static void **g_agg_vt_copy;        // copy of base MethodAggregator vtable
static void  *g_agg_method_str;     // our 12-byte std::string with "GetCards"

static void *agg_slot8_trampoline(void *sret, void *src) {
    // vtable slot 8: MethodAggregator::ctor(const MethodAggregator&) —
    // base impl would copy the base string; we must build the stub string.
    return agg_ctor(sret, g_agg_method_str);
}

// ---------------------------------------------------------------------------
// Stub module invoke: this(module, methodId(sret rc), JsonContainer args,
//                          cbid) — same 4-arg shape as NativeModule::invoke.
// We return an empty JsonContainer (sret) and reply via invokeJSCallback.
// JsonContainer is 12 bytes (JsonContainer.so _ZN...C2Ev writes [0],[4],[8]).
// A default-constructed JsonContainer is exactly what NativeModule::invoke
// returns on the unknown-method path (0x76a38), so this is a safe empty value.
// ---------------------------------------------------------------------------
static void *stub_invoke(void *sret /*rc*/, void *self, unsigned method_id,
                         void *args, long long cbid) {
    log_invoke("invoke", method_id, cbid);
    // Log args JSON if it is a heap std::string inside JsonContainer
    if (args) {
        // JsonContainer's string member starts at offset 0 (12 bytes)
        const char *s = ss_data(args);
        unsigned len = SS_SIZE(args);
        char buf[256];
        unsigned cl = len < 200 ? len : 200;
        memcpy(buf, s, cl); buf[cl] = 0;
        lgf("rnshim1: GetCards args(%u)=%s", len, buf);
    }
    // empty JsonContainer: zero 12 bytes (matches default ctor path 0x76a38)
    memset(sret, 0, 12);
    // fire the callback: route through OUR Data block so the reply reaches
    // the bridge even though FullNativeModuleManager may wrap `self`.
    if (g_data_template) {
        void **data = (void **)g_data_template;
        void *jsi = data[1];
        void **jsi_vt = (void **)*(void **)jsi;
        void (*cb)(void *, long long, void *) =
            (void (*)(void *, long long, void *))((unsigned)jsi_vt[2] & ~1u);
        char rjson[16];
        memset(rjson, 0, sizeof(rjson));
        unsigned *rp = (unsigned *)rjson;
        // JsonContainer(empty) default: ctor writes shared_ptr(0) + size.
        // default ctor (0xc880) ends with: [0]=ptr,[4]=?; we replicate the
        // unknown-path result: three zero words (sret of that path is
        // default-constructed JsonContainer).
        lg("rnshim1: replying invokeJSCallback(cbid, [])");
        cb(jsi, cbid, rp);
    }
    return sret;
}

// getMethodDescriptors(this(sret rc, MethodAggregator*), this_mod)
// REAL impl (0x76c9c) iterates [this->Data+8 .. +c) — a vector of
// MethodContainerInterface* — and for each builds {name(getMethodName),
// type(getMethodName→"promise"/0, "async"/1, else "sync")} as a
// vector<pair<string,string>> (12 bytes/entry: {string, string} — pairs are
// {std::string name@0, std::string type@12}, 24 bytes/entry? no: on 32-bit
// std::string is 12 bytes so pair = 24 bytes; entries appended via 0x76b9c).
// Our stub replicates the RESULT shape without MethodContainer objects:
//   rc = vector {begin,end,cap} with ONE pair {"GetCards","promise"}.
// We build both strings with _ZNSsC1EPKcRKSaIcE and append into a grown
// vector, exactly like the real impl does at 0x76dc8.
static void *stub_getdescs(void *sret, void *self) {
    lg("rnshim1: getMethodDescriptors -> GetCards(promise)");
    static str_ctor_t sctor;
    if (!sctor) sctor = (str_ctor_t)dlsym(RTLD_DEFAULT, "_ZNSsC1EPKcRKSaIcE");
    if (!sctor) { lg("rnshim1: no string ctor"); memset(sret,0,12); return sret; }

    // The allocator argument must be a valid std::allocator<char> object.
    // It is stateless; a zeroed static works (same as the real impl's
    // stack-constructed allocator).
    static char alloc[1];
    static const void *alloc_ptr = alloc;

    char name[12], type[12];
    memset(name, 0, 12); memset(type, 0, 12);
    sctor(name,  "GetCards", &alloc_ptr);
    sctor(type,  "promise",  &alloc_ptr);

    // pair<string,string> = 24 bytes; vector = {begin,end,cap}
    char *buf = (char *)malloc(24);
    memcpy(buf,      name, 12);
    memcpy(buf + 12, type, 12);
    void **vec = (void **)sret;
    vec[0] = buf;
    vec[1] = (char *)buf + 24;
    vec[2] = (char *)buf + 24;
    return sret;
}

// triggerAggregateConstants(this, ConstantAggregator&) — no-op
static void stub_aggconst(void *self, void *agg) {
    lg("rnshim1: triggerAggregateConstants (noop)");
}

// triggerAggregateMethods(this, MethodAggregator&) — append our methods
static void stub_aggmethods(void *self, void *agg) {
    lg("rnshim1: triggerAggregateMethods (append GetCards)");
    // append into the provided aggregator string — the base impl does
    // string append; we can't easily replicate without more ABI work, so
    // we only log. getMethodDescriptors (slot 6) is the authoritative path.
}

static void stub_shutdown(void *self)  { lg("rnshim1: shutdown"); }
static void stub_onshutdown(void *self){ lg("rnshim1: onShutdown"); }

// invokeJSCallback passthrough (same as base) — used by stub_invoke
static void stub_invokecb(void *self, long long cbid, void *params) {
    void **data = (void **)*(void **)((char *)self + 4);
    void *jsi = data[1];
    void **jsi_vt = (void **)*(void **)jsi;
    void (*cb)(void *, long long, void *) =
        (void (*)(void *, long long, void *))((unsigned)jsi_vt[2] & ~1u);
    cb(jsi, cbid, params);
}

// ---------------------------------------------------------------------------
// Build stub module: return NativeModuleInterface* (which is Data*).
// ---------------------------------------------------------------------------
static void *make_stub_module(void) {
    // Our object IS the NativeModuleInterface::Data block:
    //   [0]=vptr(Interface subtable = g_stub_vt+12), [1]=CallJSInterface*
    void **data = (void **)malloc(8);
    data[0] = (void *)((unsigned)g_stub_vt + 12);
    data[1] = g_data_template ? ((void **)g_data_template)[1] : 0;
    return (void *)data;
}

// ---------------------------------------------------------------------------
// Hook
// ---------------------------------------------------------------------------
typedef void *(*getmods_t)(void *sret, void *self);

__attribute__((visibility("default")))
void *_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv(
        void *ret_sret, void *self) {
    static getmods_t real;
    if (!real) {
        real = (getmods_t)dlsym(RTLD_NEXT,
            "_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv");
    }
    lgf("rnshim1: hook fired, real=%p", (void *)real);

    if (!real) {
        void **vec = (void **)ret_sret;
        vec[0] = vec[1] = vec[2] = 0;
        return ret_sret;
    }

    void *rv = real(ret_sret, self);
    void **vec = (void **)ret_sret;
    unsigned n = (vec[1] && vec[0] && vec[1] >= vec[0])
               ? (((unsigned long)vec[1] - (unsigned long)vec[0]) / 4u) : 0;
    lgf("rnshim1: real module count=%u", n);

    // one-time setup of vtables / strings / templates
    if (!g_hooked) {
        do {
            void *h = dlopen("libReactNative.so", RTLD_NOW | RTLD_NOLOAD);
            if (!h) h = dlopen("libReactNative.so", RTLD_NOW);
            if (!h) { lg("rnshim1: dlopen libReactNative.so FAILED"); break; }

            void *vtv = dlsym(h,
                "_ZTVN11reactNative12nativeModule12NativeModuleE");
            if (!vtv) { lg("rnshim1: no vtable sym"); break; }
            g_real_vt = (void **)vtv;
            g_stub_vt = (void **)malloc(11 * sizeof(void *));
            for (int i = 0; i < 11; i++) g_stub_vt[i] = g_real_vt[3 + i];
            g_stub_vt[VT_SLOT_GETDESCS]   = (void *)THUMB(stub_getdescs);
            g_stub_vt[VT_SLOT_AGGCONST]   = (void *)THUMB(stub_aggconst);
            g_stub_vt[VT_SLOT_AGGMETHODS] = (void *)THUMB(stub_aggmethods);
            g_stub_vt[VT_SLOT_INVOKE]     = (void *)THUMB(stub_invoke);
            g_stub_vt[VT_SLOT_ONSHUTDOWN] = (void *)THUMB(stub_onshutdown);
            lg("rnshim1: vtable copied+patched");

            // gcc-4.8 std::string ctor used by MethodAggregator ctor (0x76430
            // calls _ZNSsC1EPKcRKSaIcE)
            str_ctor = (str_ctor_t)dlsym(RTLD_DEFAULT, "_ZNSsC1EPKcRKSaIcE");
            // NOTE: 0x76430 was misidentified in S1.1 notes as a
            // "MethodAggregator ctor"; it is actually
            // MethodAggregator::append(const char*) — string-append helper.
            // Not needed for the fixed getMethodDescriptors.
            // MethodAggregator ctor is at 0x76430 (unnamed local symbol).
            // Resolve the libReactNative.so load base without dlinfo (not in
            // old glibc headers): walk /proc/self/maps.
            unsigned base = 0;
            FILE *mf = fopen("/proc/self/maps", "r");
            if (mf) {
                char line[512];
                while (fgets(line, sizeof(line), mf)) {
                    if (strstr(line, "libReactNative.so")) {
                        base = (unsigned)strtoul(line, 0, 16);
                        break;
                    }
                }
                fclose(mf);
            }
            if (base) {
                lgf("rnshim1: libReactNative base=0x%x", base);
            } else {
                lg("rnshim1: WARN libReactNative base not found");
            }
            if (!str_ctor) lg("rnshim1: WARN no _ZNSsC1EPKcRKSaIcE");

            (void)agg_slot8_trampoline;
            (void)g_agg_vt_copy;
            (void)g_agg_method_str;

            g_hooked = 1;
        } while (0);
    }

    // append stub module to the real vector
    if (g_hooked && g_data_template == 0 && n > 0) {
        // vector holds shared_ptr<NativeModule>: 8 bytes each {obj, ctrl}.
        // NativeModule object: [0]=vptr(NativeModule subtable), [4]=Data*
        // where Data = { vptr(Interface), CallJSInterface* }.
        // (Verified by shutdown@0x76058 zeroing [this+4] of Data.)
        void **sp0 = (void **)vec[0];
        void *nmod = sp0[0];              // NativeModule*
        void **nm = (void **)nmod;
        void *data = nm[1];               // NativeModuleInterface::Data*
        g_data_template = data;
        lgf("rnshim1: nmod=%p data=%p callJS=%p",
            nmod, data, data ? ((void **)data)[1] : 0);
    }

    if (g_hooked) {
        void *stub = make_stub_module();
        lgf("rnshim1: appending stub=%p vptr=%p", stub, stub ? ((void **)stub)[0] : 0);
        // vector emplace_back: need capacity; if end==cap grow by realloc
        if (vec[1] == vec[2]) {
            unsigned newcap = n ? n * 2 : 4;
            void *nb = realloc(vec[0], newcap * 4);
            if (!nb) { lg("rnshim1: realloc FAILED, skip inject"); return rv; }
            vec[0] = nb;
            vec[1] = (char *)nb + n * 4;
            vec[2] = (char *)nb + newcap * 4;
            lg("rnshim1: vector grown");
        }
        *(void **)vec[1] = stub;
        vec[1] = (char *)vec[1] + 4;
        lgf("rnshim1: SidekickDataProvider appended, count now %u",
            (((unsigned long)vec[1] - (unsigned long)vec[0]) / 4u));
    } else {
        lg("rnshim1: setup incomplete — returning real vector unchanged");
    }

    return rv;
}
