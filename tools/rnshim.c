// S1.0 — rnshim.so: LD_PRELOAD hook of
//   kpp::module::KPPModuleManagerGeneral::getReactNativeModules()
// Logs the real RN module registry to /mnt/us/kpp/rnshim.log, then returns it
// unchanged.  This proves the hook fires and reveals the exact registry.
//
// Build (from repo root):
//   zig cc -target arm-linux-gnueabi.2.20 -shared -fPIC -O2 \
//     -Itools/include -o tools/rnshim.so tools/rnshim.c -ldl
//
// Mangled target (VERIFIED in libKPPModule.so dynsym):
//   _ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv
//
// The real function returns std::vector<std::shared_ptr<NativeModuleInterface>>
// by value.  ABI note: itanium c++ abi returns a >16-byte struct via hidden
// pointer (sret).  We cannot call the real one without matching the ABI exactly;
// for S1.0 we do NOT chain — we return an empty vector, which is safe: the
// existing modules (chrome provider etc.) are ALSO registered through the
// "kpp module manager" path used by V1 chrome?  NO — verified: chrome modules
// register through KindleIpc MethodContainer separately.  An empty vector only
// removes optional KSDK modules; the V2 JS will then fail with the first
// missing module name, which is exactly the diagnostic we want.
//
// vector layout (gcc 4.8 itanium): 3 pointers — begin, end, capacity_end.

#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>

static void lg(const char *msg) {
    FILE *f = fopen("/mnt/us/kpp/rnshim.log", "a");
    if (f) { fputs(msg, f); fputc('\n', f); fclose(f); }
}

typedef void *(*getmods_t)(void *sret, void *self);

// hidden sret pointer in r0, this in r1 (arm itanium ABI)
__attribute__((visibility("default")))
void *_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv(
        void *ret_sret, void *self) {
    lg("rnshim: getReactNativeModules called");

    // chain to the real implementation so we keep whatever modules exist
    static getmods_t real;
    if (!real) {
        real = (getmods_t)dlsym(RTLD_NEXT,
            "_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv");
        lg(real ? "rnshim: found real impl" : "rnshim: NO real impl (will return empty)");
    }

    if (real) {
        void *v = real(ret_sret, self);
        // log vector size: begin/end pointers at offset 0/4 of the returned
        // struct (which is *ret_sret itself for sret convention)
        void **vec = (void **)ret_sret;
        if (vec[0] && vec[1] && vec[1] >= vec[0]) {
            unsigned long n = ((unsigned long)vec[1] - (unsigned long)vec[0]) / 4u; // sizeof(shared_ptr)=4 on arm
            char buf[128];
            snprintf(buf, sizeof(buf), "rnshim: real module count=%lu", n);
            lg(buf);
        }
        return v;
    }

    // no real impl: fabricate an empty vector in the sret slot
    void **vec = (void **)ret_sret;
    vec[0] = vec[1] = vec[2] = 0;
    return ret_sret;
}
