# Task: Rewrite rnshim2.c stub construction per the verified layout report

You are implementing code changes in /home/Daniel/workspace/opencode/ReactUI_on_K7.
Local files only. NO device access (the caller deploys and tests).

## Read these first (in order)

1. `reports/nativemodule_data_layout.md` — the VERIFIED memory layout + stub recipe
   (this is the spec you implement; trust it over any older docs)
2. `tools/rnshim2.c` — current shim, whose stub construction must be replaced
3. `reports/PLAN_S1.md` — background on the injection chain (DT_NEEDED verified)
4. `reports/v2_compat_report.md` — broader context (optional)

## Background (what happened so far, condensed)

We port KPP (Kindle React Native app, 5.13.7) onto stock 5.12 firmware. V2 mode
(`chromeReleaseVersion=2`) crashes because Amazon never shipped the V2 native
modules (`SidekickDataProvider` etc.). Our shim `rnshim2.so` is loaded via a
DT_NEEDED patch (replaces libKindleNDKStringShared.so slot — VERIFIED working on
device), interposes
`_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv`, calls the
real impl via dlsym(RTLD_NEXT), and appends one stub module to the returned
`std::vector<std::shared_ptr<NativeModuleInterface>>`.

On-device progress: hook fires, real module count read (7), stub appended
("INJECTED", count 7→8), but `ReactNative::ReactNativeC2` →
`NativeModule::triggerAggregateConstants` SIGILLs because our stub object was
built on a WRONG layout assumption ({vptr, Data*}, Data={vptr,callJS}).

## The corrected layout (from reports/nativemodule_data_layout.md — VERIFIED)

```c
struct NativeModule {          // 20 bytes, FLAT (no nested Data)
  void** vptr;                 // +0x00 -> real vtable symbol + 12 (0x2e1b68+12)
  void*  callJS;               // +0x04  (NULL is fine)
  void** vecBegin;             // +0x08  vector<MethodContainerInterface*>
  void** vecEnd;               // +0x0c  MUST be {0,0,0} empty vector
  void** vecCap;               // +0x10
};
```

Vtable slot n lives at `vptr[n]` (vptr = symbol addr + 12). Real slots:
0 callJSModule 0x76474 / 1 shutdown 0x76058 / 2 invokeJSCallback 0x766b0 /
3-5 pure / 6 getMethodDescriptors 0x76c9c / 7 triggerAggregateConstants 0x76e58 /
8 triggerAggregateMethods 0x762b4 / 9 invoke 0x768ac / 10 onShutdown 0x7606c.

Construction recipe (from the report §4):
```c
m = calloc(1, 20);
m->vptr = real_vtable_ptr;  // read from libReactNative.so data: vtable symbol
                            // _ZTVN11reactNative12nativeModule12NativeModuleE
                            // resolved via dlsym, then +12 bytes
m->callJS = NULL;
// +8/+0xc/+0x10 stay zero (calloc) = consistent empty vector
```

KEY SIMPLIFICATION vs old code: use the REAL vtable verbatim (no hand-built
copy, no slot patching). Method registration then flows through the REAL
`getMethodDescriptors`, which iterates the input vector of
MethodContainerInterface* — for an EMPTY vector it returns an empty method list
(safe, VERIFIED). So the stub starts with NO methods — which is fine for
step 1 (survive createInstance); registering GetCards comes after we see JS
stop crashing on null modules.

Destructor safety: with vec={0,0,0}, D1/D2/D0 are safe (they skip the loop and
delete NULL array = no-op... verify: D2 `delete`s begin unconditionally when
non-null — calloc'd 0 is fine). callJS is not owned.

## Implementation requirements for tools/rnshim3.c

Base it on tools/rnshim2.c, keep: DT_NEEDED loading context, the interposed
symbol, RTLD_NEXT chaining, lazy RN-ready probing (dlopen NOLOAD + retry cap
20 + permanent passthrough), logging to /mnt/us/kpp/rnshim.log, and the
`sdump_register_signal_handlers` no-op export (required because the DT_NEEDED
patch replaced libstackdump.so.1).

REPLACE the stub construction:
- DELETE the hand-built vtable copy block (11-slot copy, THUMB patching,
  stub_getdescs/stub_getconsts/stub_getmethods/stub_invoke/stub_onshutdown)
- DELETE make_stub_module() old body
- NEW: `setup_stub()` does:
  1. `h = dlopen("libReactNative.so", RTLD_NOLOAD|RTLD_NOW)`; fail → return 0
     (caller logs retry)
  2. `vtv = dlsym(h, "_ZTVN11reactNative12nativeModule12NativeModuleE")`;
     fail → log, return 0
  3. `g_real_vptr = (void**)((char*)vtv + 12);`  ← VERIFIED vptr value
  4. build stub: `void *m = calloc(1, 20); ((void**)m)[0] = g_real_vptr;`
     (fields 4/8/12/16 zero by calloc)
- NEW `make_stub_module()` returns that 20-byte object.
- The vector append stays 8-byte shared_ptr {stub_obj, NULL ctrl} as in
  rnshim2.c (that part was verified on device).
- KEEP the method-container registration for LATER: add a stub function
  `rnshim2_add_method_container(...)` with a TODO — for now empty vector
  (no methods) is correct per spec; do not invent container objects.
- Keep `lgf` logging: call #, real count, retry #, and one INJECTED line.
- Build line (header comment):
  `zig cc -target arm-linux-gnueabi.2.20 -shared -fPIC -O2 -Wl,--hash-style=sysv -Wl,-z,lazy -Itools/include -o tools/rnshim3.so tools/rnshim3.c -ldl`
  (hash-style=sysv + lazy are REQUIRED: the K7 glibc-2.20 loader rejects
  BIND_NOW/GNU_HASH .so — this bit us before).

## Deliverables

1. tools/rnshim3.c — compile it with the zig cc line; verify with
   llvm-readelf -d (no BIND_NOW/GNU_HASH) and llvm-nm -D (interposed symbol
   exported, sdump symbol exported)
2. Update reports/PLAN_S1.md: add section "S1.2-r2 — flat-layout stub"
   documenting the layout correction (20-byte flat object), the new recipe,
   and the exact on-device test procedure for the caller:
   - python patch: replace DT_NEEDED libKindleNDKStringShared.so -> rnshim3.so
     (repo has tools/patch_early.py to adapt)
   - copy rnshim3.so to /app/lib/rnshim2.so AND /mnt/us/kpp/rnshim2.so? NO —
     use fresh name /app/lib/rnshim3.so and patch a NEW binary copy
     KPPMainAppV1_r4 from the pristine extract binary
   - run V2 config, collect /mnt/us/kpp/rnshim.log + run log, expected
     outcomes A (survives to Hermes init — SUCCESS path: capture next JS error)
     / B (crash in triggerAggregate* — recipe wrong somewhere, capture backtrace)
3. Keep the report under ~60 lines of change notes.

Do NOT touch: device, tools/rnshim2.c (keep for reference), lipcfake.c, other
tools. Work only on tools/rnshim3.c, tools/patch_early.py (adapt it), reports/PLAN_S1.md.
