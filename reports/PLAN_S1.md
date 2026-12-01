# S1 — Hook RN module registry and inject a stub `SidekickDataProvider`

## Goal
Make KPP V2 (`chromeReleaseVersion=2`) get past
`TypeError: Cannot read property 'GetCards' of null` by injecting a native
module named `SidekickDataProvider` with `GetCards` returning `[]`.
Every later Hermes error names the next missing module — that is our roadmap.

## How RN modules are registered here (VERIFIED via symbol table)

`KPPMainAppV1` calls `_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv`
(`kpp::module::KPPModuleManagerGeneral::getReactNativeModules()`) which returns
`std::vector<std::shared_ptr<reactNative::nativeModule::NativeModuleInterface>>`
(the vector's `_M_emplace_back_aux` is imported from `libKPPModule.so`).

## Hook strategy (LD_PRELOAD)

LD_PRELOAD symbol interposition: define
`kpp::module::KPPModuleManagerGeneral::getReactNativeModules()` in our shim.
It is exported from `libKPPModule.so`; the loader binds `KPPMainAppV1`'s
UND reference to our definition first.  Our implementation:
1. `dlsym(RTLD_NEXT, ...)` the real one, call it → real module vector.
2. Append our own `NativeModuleInterface` subclass instance.
3. Return the combined vector.

## Writing our module

Problem: `NativeModuleInterface` is abstract with a big vtable; we cannot
compile against its header (we do not have headers).  Instead we implement the
vtable by hand — fragile but contained.

### Pragmatic alternative (chosen for S1a)
Instead of faking a full `NativeModuleInterface` implementation in C++, patch
at a higher level: hook `getReactNativeModules()` to return the real vector
unchanged, but ALSO hook `NativeModule::invoke(...)`? — no; too invasive.

**Chosen approach — module name replay via method descriptors:**
RN in this build resolves `NativeModules.X` from the module registry where
each module exposes `getMethodDescriptors()` (string map of method names) and
`invoke(methodId, args, callId)`.  The JS error happens because the module
named `SidekickDataProvider` is not in the registry at all.

So our shim subclasses nothing: we craft a minimal C++ object whose vtable
matches `NativeModuleInterface`'s layout (we can dump the vtable layout from
`libReactNative.so`/`libKPPModule.so` RTTI typeinfo at runtime via
`dlsym("_ZTVN11reactNative12nativeModule12NativeModuleE")`), overriding only:
- `getMethodDescriptors()` → returns one descriptor: `GetCards`
- `invoke(methodId, args, callId)` → `GetCards` → send empty array back via
  `NativeModuleInterface::callJSModule(...)` or the invoke-callback path
- everything else → delegate to the base `NativeModule` vtable slots we
  dlsym'd (shared no-op semantics: shutdown/onShutdown no-op etc.)

## Milestones

- **S1.0** — build a preload .so that hooks `getReactNativeModules`, logs the
  real module list (names) to `/mnt/us/kpp/rnshim.log`.  Run V2 once.
  → proves the hook point fires and shows the exact registry contents.
- **S1.1** — add stub module `SidekickDataProvider` (vtable-crafted) with
  `GetCards` → `[]`.  Run V2 → capture next Hermes error.
- **S1.2+** — iterate: each run names the next missing module; stub it
  (empty data) until the home frame renders.  Cap this loop at ~6 modules;
  if the 7th appears, re-scope.
- **S2'** — `GetCards` returns real entries generated from `/var/local/cc.db`
  (`Entries` table: `j_titles`, `j_credits`; VERIFIED schema) with
  procedurally generated covers (title + author text on hashed solid colour).
  Delivered through the same stub module — no KSDK, no coverArtService.

## Safety
- Only files under /mnt/us/kpp are modified; CHROME_CONFIG backed up at
  /var/local/CHROME_CONFIG.bak; ReactUI_Off.sh restores V1.
- If KPP crashes, watchdog + ReactUI_On recover the hybrid.

## S1.1 — implemented (2026-11-22)

Deliverable: `tools/rnshim1.c` → `tools/rnshim1.so`
(build line at the top of the file; imports verified to be glibc-2.4-era
only — no libstdc++ dependency, compiles clean with the zig cc line).

### Chosen hook point (unchanged from S1.0, VERIFIED on device)

```
_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv
  kpp::module::KPPModuleManagerGeneral::getReactNativeModules()
```

The vector it returns —
`std::vector<std::shared_ptr<reactNative::nativeModule::NativeModuleInterface>>`
(sret in r0, this in r1; `{begin,end,cap}` 3-pointer layout) — is forwarded
**unchanged** into

```
_ZN11reactNative11ReactNative14createInstanceEOSt6vectorISt10shared_ptrI...
  ReactNative::createInstance(vector<shared_ptr<NativeModuleInterface>>, ...)
```
(libReactNative.so @ 0x6b3a4, disassembled: it only moves the vector into an
`InitParams` and calls `ReactNative::createInstance(InitParams)` @ PLT
0x50dd4).  Downstream: facebook::react::Instance → ModuleRegistry →
`__fbGenNativeModule` (JSINativeModules.cpp string @ 0x2987e7) → JS
`NativeModules`.  **No GOT patching is needed** — injecting into the vector
upstream reaches JS directly.  (The cxxreact symbols `ModuleRegistry::*`,
`__fbGenNativeModule` are *not* exported — stripped — so a plan-B GOT
overwrite was prepared but is unnecessary.)

### ABI / module object layout (from disassembly, VERIFIED)

* `NativeModule` layout: vptr@0, `NativeModuleInterface::Data*` @+4.
  Data = `{ vptr@0, CallJSInterface* @+4 }`
  (`NativeModuleInterface::shutdown` @0x76058 zeroes `[this+4]`;
   `callJSModule` @0x76474 loads `this` from `[this+4]` and calls its vtable).
* `NativeModuleInterface` vtable (exported:
  `_ZTVN11reactNative12nativeModule12NativeModuleE` @ 0x2e1b68, 60 bytes,
  vptr = vt+12), slots:
  | # | slot | addr |
  |---|------|------|
  | 0 | callJSModule | 0x76474 |
  | 1 | shutdown | 0x76058 |
  | 2 | invokeJSCallback | 0x766b0 |
  | 3-5 | pure_virtual | |
  | 6 | getMethodDescriptors | 0x76c9c |
  | 7 | triggerAggregateConstants | 0x76e58 |
  | 8 | triggerAggregateMethods | 0x762b4 |
  | 9 | invoke | 0x768ac |
  | 10 | onShutdown | 0x7606c |
* `getMethodDescriptors` produces a
  `MethodContainerInterface*` vector by calling per-method
  `getMethodName()` (PLT 0x50ae0) and `getMethodType()` (PLT 0x50c18);
  type 0 → `"promise"` (0x244f46), type 1 → `"async"` (0x244f4e), else
  `"sync"` (0x244f4f).  The JS config therefore serialises
  `{name, type}` per method.
* `NativeModule::invoke` (0x768ac) returns a **JsonContainer (12 bytes) by
  sret** and takes `(this, methodId, JsonContainer args, cbid)`; unknown
  method → default-constructed (zeroed) JsonContainer @0x76a38.
* `MethodAggregator` ctor @0x76430 = `std::string(dest, const char* src,
  alloc)` copy — gcc-4.8 `std::string` layout: `{ptr,size,cap|SSO}` 12 bytes.

### Reply channel (INFERENCE — on-device test will confirm)

* JS side: bundle contains `GetCards`, `SidekickDataProvider`,
  `SidekickCardCarousel`, `sideKickTemplate*` strings.
* Bridge: `Synchronous native -> JS calls are currently not supported`
  (Instance.cpp string) → no sync return; `nativeCallSyncHook` exists but
  methods of type `promise`/`async` resolve via callback ids
  (`invokeCallbackAndReturnFlushedQueue`, `callbackId` strings).
* Native→JS path chosen: `NativeModuleInterface::invokeJSCallback(cbid,
  params)` — exported, and its impl (0x766b0) calls
  `CallJSInterface` vtable slot 2 `(jsi, cbid, params)`.
* **Decision**: stub `GetCards` is registered as type `promise`
  (getMethodType → 0 ⇒ "promise"); on invoke we call
  `invokeJSCallback(cbid, [])` with an empty JsonContainer → the JS promise
  resolves with an empty array (RN callback-id convention).
  Evidence tag: **INFERENCE** (method type enum order 0=promise/1=async read
  off 0x76d88; empty-array payload semantics unverified).

### On-device test procedure (for the caller)

```sh
# 1. deploy
scp tools/rnshim1.so root@kindle:/mnt/us/kpp/rnshim1.so

# 2. enable V2 (CHROME_CONFIG was backed up to /var/local/CHROME_CONFIG.bak in S1.0)
awk -F= -v OFS='=' '!/^chromeReleaseVersion/{print} /^chromeReleaseVersion/{print $1"=2"}' /var/local/CHROME_CONFIG.bak > /var/local/CHROME_CONFIG

# 3. run V2 with the shim (keep S1.0 preload out; rnshim1 supersedes it)
LD_PRELOAD=/mnt/us/kpp/rnshim1.so /usr/bin/KPPMainApp 2>&1 | tee /mnt/us/kpp/run_v2s11.log
#    (or restart via the existing ReactUI flow with the preload env)

# 4. collect
cat /mnt/us/kpp/rnshim.log     # hook trace + injected module + invokes
cat /mnt/us/kpp/run_v2s11.log  # JS-side Hermes errors (next missing module)
```

Expected outcomes:
* **A (success path)** — `rnshim.log` shows
  `real module count=14` → `SidekickDataProvider appended, count now 15`,
  later `getMethodDescriptors -> GetCards(promise)` and, once the home view
  loads, `invoke moduleId=0 callbackId=…` + `replying invokeJSCallback`.
  Hermes moves past `GetCards of null` — the next error (if any) names the
  next missing module → proceed to S1.2.
* **B (injected but not visible to JS)** — appended OK, but JS still errors
  `GetCards of null`: the JS-facing list is built elsewhere (e.g.
  `FullNativeModuleManager` filters by type_info, or the kpp vector is not
  the vector JS sees).  Next step: log `type_info` name of each real module
  (read `shared_ptr` → vptr-4 → typeinfo name) and check whether our object
  is filtered; consider plan-B GOT patch of `ReactNative::createInstance`.
* **C (crash on inject)** — process dies before Hermes errors: our vtable
  slot mismatch; grab the address from the crash log against the slot table
  above and re-verify (esp. slots 3–5 pure_virtuals being reached).

### Status update
- [x] S1.1 stub module implemented (`tools/rnshim1.so` built clean)
- [ ] S1.1 on-device verification (pending caller run)

## Status
- [x] S1.0 hook point identified (this doc)
- [x] S1.0 shim built & fired on device — **hook point VERIFIED working**:
      `getReactNativeModules` intercepted, real impl chained, registry has
      **14 modules** (see /mnt/us/kpp/rnshim.log on device).
- [ ] S1.1 stub module injected
- [ ] S1.2 home frame renders
- [ ] S2' generated covers

## S1.0 findings (2026-11-22)
1. LD_PRELOAD hook of `_ZN3kpp6module23KPPModuleManagerGeneral21getReactNativeModulesEv`
   works: real impl found via RTLD_NEXT, chained cleanly, vector ABI (sret,
   3-pointer layout) confirmed.  tools/rnshim.c is the reference.
2. `SidekickDataProvider` is NOT in the 14-module registry → injecting there
   is pointless.  JS resolves `NativeModules.X` via the **JS↔native module
   config path** (`__fbGenNativeModule` / `ModuleRegistry::getModules` in
   libReactNative.so, VERIFIED symbols exist).
3. S1.1 must therefore hook the RN bridge module-list construction, not the
   kpp module manager.  Approach: intercept `ModuleRegistry` construction or
   the function that serialises the module config JSON to JS, and append a
   hand-crafted entry for `SidekickDataProvider` whose `invoke` answers
   `GetCards` with `[]`.
4. V2 with empty-shim run: JS still crashes `GetCards of null`, screen white
   (expected).  V1 restored after test via ReactUI_On.sh (kpp pid changes,
   config reset to chromeReleaseVersion=1).

## S1.2-r2 — flat-layout stub (2026-11-22)

The S1.2 SIGILL in `NativeModule::triggerAggregateConstants` was caused by a
WRONG object layout ({vptr, Data*}, Data={vptr,callJS}).  Correct layout
VERIFIED in `reports/nativemodule_data_layout.md`: the object is FLAT, 20 bytes:
`{vptr@0 -> vtable sym +12, callJS@4, vec<MethodContainerInterface*>{begin,end,cap}@8..16}`.
New recipe (tools/rnshim3.c): `dlsym(_ZTVN11reactNative12nativeModule12NativeModuleE)`,
`g_real_vptr = vtv + 12`, stub = `calloc(1,20)` with only `[0]=g_real_vptr` —
the REAL vtable verbatim (no copy, no slot patching); {0,0,0} vector = consistent
empty → real `getMethodDescriptors` returns an empty method list (safe); D1/D2/D0
safe on zeroed vector; callJS not owned.  No methods on the stub yet: step 1 is
surviving `createInstance`; `rnshim2_add_method_container()` TODO placeholder
kept for GetCards later.  Same interposed symbol, RTLD_NEXT chaining, 8-byte
shared_ptr {stub, NULL} append, NOLOAD probing (cap 20 → passthrough),
`sdump_register_signal_handlers` no-op.  Build line requires
`-Wl,--hash-style=sysv -Wl,-z,lazy` (glibc-2.20 loader rejects BIND_NOW/GNU_HASH).

### On-device test procedure (for the caller)

```sh
# 1. build+patch (local, already done): rnshim3.so + KPPMainAppV1_r4
# 2. deploy
scp tools/rnshim3.so root@kindle:/app/lib/rnshim3.so
scp tools/KPPMainAppV1_r4 root@kindle:/app/bin/KPPMainAppV1_r4  # fresh copy, pristine extract
# 3. enable V2 config, then run KPPMainAppV1_r4 (LD_PRELOAD NOT needed:
#    DT_NEEDED slot libKindleNDKStringShared.so -> rnshim3.so)
# 4. collect /mnt/us/kpp/rnshim.log + run log
```

Expected outcomes:
* **A (success)** — log: `real module count=7` → `flat stub appended, count now 8`
  → `INJECTED`; process survives `triggerAggregate*` to Hermes init.  Capture
  the next JS error (next missing module) → success path, proceed.
* **B (crash)** — dies inside `triggerAggregate*`: recipe wrong somewhere;
  capture backtrace/core from ~/Books and compare against the vtable slot table.

## Next session entry points

- reports/v2_compat_report.md  (full RE analysis)
- tools/rnshim1.c              (S1.1 shim, layout-fixed, hook verified in S1.0)
- S1.1 findings (above) — S1.2 = hook ModuleRegistry config path, NOT the vector
1. shared_ptr layout fix: vector entries are 8-byte shared_ptr{NativeModule*,ctrl};
   NativeModule = {vptr, Data*}, Data = {vptr, CallJSInterface*}.  Fixing this
   removed the malloc corruption — process survives to QuickSettings init.
2. BUT: getMethodDescriptors fix + append did NOT reach JS — Systrace shows 23
   modules, no Sidekick; JS still reports GetCards of null.  There is a filter
   between the kpp module vector and the RN ModuleRegistry (whitelist in the
   bridge).  S1.2 must hook ModuleRegistry-level config construction
   (FullNativeModulesBuilder / __fbGenNativeModule path), NOT the vector.
3. Hook reliability: when V2 is launched via setsid+upstart env, LD_PRELOAD
   sometimes does not fire (log empty).  Launch from an interactive shell with
   the full env inline (as done in run.log pid 22017) for deterministic hooks.
4. Rollback works: ReactUI_Off + CHROME_CONFIG restore + ReactUI_On fully
   recovers the hybrid after any V2 crash (verified multiple times).
5. Core dumps: V2 crashes drop core files into ~/Books (visible on home).
   Safe to delete; also the "Collecting Debug Info" dialog appears — CLOSE it.
