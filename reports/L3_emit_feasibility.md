# L3 — emit `HomeLoad` from an existing native module (no new C++ object)

Date 2026-11-23 · local only · `extract/pw3_5.13.7/rootfs_app/app/lib/libReactNative.so`
(the requested path `…/rootfs_app/lib/` does not exist; the lib lives one level deeper, md5-identical to `redeploy/kpp/app/lib/`).

## 1. Verified slot map (V) — `_ZTV…NativeModuleE` @ 0x2e1b68, `vptr = +8 = 0x2e1b70`
Read from `.rel.dyn` (file content is zero; every slot is an `R_ARM_ABS32`).
`[+0]=offset-to-top(0)`, `[+4]=&_ZTIN…NativeModuleE`, so **slot0 = symbol+8**, not symbol+0.

| slot | off | symbol |
|---|---|---|
| 0 | +0x08 | `NativeModuleInterface::callJSModule(Ss const&, Ss const&, JsonContainer&&)` @0x76474 |
| 1 | +0x0c | `__cxa_pure_virtual` |
| 2 | +0x10 | `__cxa_pure_virtual` |
| 3 | +0x14 | `NativeModuleInterface::shutdown()` @0x76058 |
| 4 | +0x18 | `NativeModuleInterface::invokeJSCallback(long long, JsonContainer&&)` @0x766b0 |
| 5,6,7 | +0x1c..24 | `__cxa_pure_virtual` |
| 8 | +0x28 | `NativeModule::getMethodDescriptors() const` @0x76c9c |
| 9 | +0x2c | `NativeModule::triggerAggregateConstants()` @0x76e58 |
| 10 | +0x30 | `NativeModule::triggerAggregateMethods()` @0x762b4 |
| 11 | +0x34 | `NativeModule::invokeEx(JsonContainer&&, long long)` @0x768ac |
| 12 | +0x38 | `NativeModule::onShutdown()` @0x7606c |

**Correction:** the old map is symbol-indexed (forgot the 8-byte header) — subtract 2. slot0=callJSModule is right; 1/2/3/4 are pure/shutdown/invokeJSCallback. A second vtable at +0x44 (typeinfo `NativeModuleInterface`) repeats the same first 5 slots.

## 2. The emit path does not need the vtable at all (V)
`_ZN…NativeModuleInterface11sendJSEventERKSsON5utils4json13JsonContainerE` @0x76f00 is an **exported, non-virtual** `T` symbol: `void sendJSEvent(const std::string& name, JsonContainer&& args)`.
Disassembly: it only needs `this` (used for one virtual call `[vptr+0]`), requires `args.getType()==Object` (else logError+abort), builds `[name,args]`, then `callJSModule("RCTDeviceEventEmitter","emit", …)` (rodata @0x244f9e / @0x244fb4 confirmed). No object construction, no `g_real_vptr` needed — any real module pointer works as `this`.
`callJS: this->[+4]` is NULL → `callJSModule` only logs "…null NativeModule". The framework installs it for **every** module: libReactNative has exactly one caller of `setCallJSInterface` (@0x77b28) which loops the `vector<shared_ptr<NativeModuleInterface>>` (8-byte stride) and installs one shared interface. The shim's `[1]==NULL` is a *pre-init* snapshot. Also (V): the app itself ships `QuickSettingsDataProvider::sendJSEventCallback` = 1-insn tail-call to `sendJSEvent` — a live production emit path.

## 3. Building the args is trivial (V) — no folly, and no hand-built JsonContainer
`libJsonContainer.so`: `JsonContainer::JsonContainer(std::string const&)` @0x14354 **parses JSON with rapidjson** (`GenericReader::ParseValue`). `sizeof(JsonContainer)==12` (vptr + shared_ptr). `std::string` is **libstdc++** (GCC 4.9 Linaro, `DT_NEEDED libstdc++.so.6`), so `_ZNSsC1EPKcRKSaIcE` works — no SSO hand-assembly needed.

## 4. hbc side (V, strings + RN semantics)
`KPPMainApp.js.hbc` contains `RCTDeviceEventEmitter`, `DeviceEventEmitter` (adjacent, suffix-shared) and `NativeEventEmitter`; `_parseHomeLoadData` sits immediately before `HomeLoad` in the string table. In RN, `DeviceEventEmitter` and `new NativeEventEmitter(x)` both subscribe to `RCTDeviceEventEmitter.sharedSubscriber`, and `RCTDeviceEventEmitter.emit` is exactly the channel `sendJSEvent` drives ⇒ **either registration form is reachable**. No dependency on how `onHomeLoad` was created.

## 5. Minimal test (drop into the existing shim; no new files in tools/)
Call after bridge start (e.g. first `GetCards`/registration hook fire + ~2 s), so `[mod+4]` is installed and the HomeStore ctor has run.
```c
typedef void (*send_t)(void*, const void*, void*);
typedef void (*ss_ctor_t)(void*, const char*, const void*);
typedef void (*jc_ctor_t)(void*, const void*);
typedef void (*dtor_t)(void*);
#define SYM(n) dlsym(RTLD_DEFAULT, n)
void emit_homeload(void) {
  void *m = g_real_module;
  if (!m || !*(void**)((char*)m + 4)) return;              /* callJS not installed yet */
  send_t  send   = (send_t) SYM("_ZN11reactNative12nativeModule21NativeModuleInterface11sendJSEventERKSsON5utils4json13JsonContainerE");
  ss_ctor_t ssC  = (ss_ctor_t) SYM("_ZNSsC1EPKcRKSaIcE");
  jc_ctor_t jcC  = (jc_ctor_t) SYM("_ZN5utils4json13JsonContainerC1ERKSs");
  char nm[24] __attribute__((aligned(4))), js[256] __attribute__((aligned(4)));
  char jc[16] __attribute__((aligned(4))); int a = 0;       /* sizeof(JsonContainer)=12 */
  memset(jc, 0, sizeof jc);
  ssC(nm, "HomeLoad", &a);
  ssC(js, "{\"cards\":[{\"CardId\":\"l3test\",\"title\":\"L3 TEST\"}]}", &a);
  jcC(jc, js);                                              /* rapidjson parse */
  send(m, nm, jc);
  ((dtor_t)SYM("_ZN5utils4json13JsonContainerD1Ev"))(jc);
  ((dtor_t)SYM("_ZNSsD1Ev"))(js); ((dtor_t)SYM("_ZNSsD1Ev"))(nm);
}
```
Event name (exact): `HomeLoad`. Payload = the object itself (listener receives `{cards:[…]}` as its 1st arg).
Expected: `_parseHomeLoadData` (Fn#4276) runs → stamps `Timestamp` → `setState({cardList})` → home body paints **one** card ("L3 TEST"); the `…'GetCards' of null` log may still appear (unrelated, 2 sites). Emit twice (t=+2 s, +5 s) to de-risk listener timing; if V2 aborts before the HomeStore ctor completes there is no listener — then pair with the operand patch (Path A) first.

## Verdict: **GO**
Single blocker if anything: `[mod+4]` must be non-NULL at call time (the guard above makes a miss a silent no-op instead of an abort). Everything else is 30 lines of C, one dlsym'd function, `{cards:[…]}` as JSON text.
Residual (I, unverified offline): threading — `CallJSInterface` is designed to be called from native-module threads, but if the emit is silently dropped, retry from the JS thread hook.
