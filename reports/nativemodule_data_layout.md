# reactNative::nativeModule::NativeModule — memory layout & stub recipe

Source: `extract/pw3_5.13.7/rootfs_app/app/lib/libReactNative.so` (ARM32, dynsym present).
All addresses are file vaddrs. Everything below VERIFIED unless tagged INFERENCE.

## 1. Correction to the "known facts"

The prior assumption "object = [vptr, Data*], Data={vptr,CallJSInterface*}" is **wrong**.
The real object is flat, 20 bytes. Evidence:

- C2 ctor @0x7625c: `bl NativeModuleInterfaceC2` (0x760ec) on `this`, then stores 0 to `[this+8]`, `[this+0xc]`, `[this+0x10]`. No `_Znwj`, no Data allocation.
- Interface ctor @0x760ec: `[this+0] = vtable+8`, `[this+4] = 0`.
- D2 dtor @0x6c64c: `str r3,[r0],#20` (writes vptr, advances 20) and cleanup path ctor uses `add r0, r4, #20` → sizeof == 20.

## 2. Object layout (VERIFIED from ctor/dtor/triggerAggregateMethods)

```c
struct NativeModule {                     // size 0x14 (20 bytes)
  void**     vptr;         // +0x00 -> _ZTV...NativeModule + 12  (0x2e1b68+12)
  void*      callJS;       // +0x04  CallJSInterface*  (set via setCallJSInterface@0x76118: str r1,[r0,#4])
  MethodContainerInterface** vecBegin; // +0x08  vector<MethodContainerInterface*>
  MethodContainerInterface** vecEnd;   // +0x0c
  MethodContainerInterface** vecCap;   // +0x10
};
```
Note: `callJS` lives at +4 **in the same object**, not in a nested Data struct. The runtime log
"template Data=%p callJS=%p" was capturing the module ptr and its +4 field. callJS=nil simply
means `setCallJSInterface` was never called for that module (INFERENCE for the log mapping;
the setter itself is VERIFIED at 0x76118).

Vtable slots (given + VERIFIED against use sites):
- +0x00 callJSModule 0x76474, +0x04 shutdown 0x76058, +0x08 invokeJSCallback 0x766b0
- +0x0c/+0x10/+0x14 pure
- +0x18 getMethodDescriptors 0x76c9c   ← used by triggerAggregateMethods (`ldr r3,[r3,#0x18]` @0x762fc)
- +0x1c triggerAggregateConstants 0x76e58
- +0x20 triggerAggregateMethods 0x762b4, +0x24 invoke 0x768ac, +0x28 onShutdown 0x7606c

Base `NativeModuleInterface` vtable: shutdown @0x76058 does `str 0,[r0,#4]` then `bx [vptr+0x30]`
(slot 12 of the derived vtable — must be valid if base is used directly; for NativeModule stubs
the derived vtable supplies it).

## 3. Function behavior

### getMethodDescriptors @0x76c9c
Signature: `vector<MethodContainerInterface*>* getMethodDescriptors(vector* /*r1 out*/)` —
r7=r1 is the OUT vector (returned in r0), not "the module". Zeroes [r0..+8] (out vector),
reserves (size = ([r1+0xc]-[r1+8])/4, `_Znwj` count*8... element stride 4 via 0x7607c init loop),
then iterates `for p in [r1+8, r1+0xc)`: calls `p->getMethodName()` (PLT) and `p->getMethodType()`
(type 1→string A @GOT, 0→string B, else string C), builds std::string, pushes into out vector
via push_back inlines @0x76ad0/0x76b9c. Element: a std::string built from name.
**Stub implication:** the out vector gets real heap strings; ok. Input vector may be empty →
loop skipped, safe.

### triggerAggregateMethods @0x762b4 (VERIFIED)
```
r0 = this
sp+16..: zero MethodAggregator-ish vector; [sp+0x24] = [GOTobj] (saved for guard cmp)
blx this->vptr[+0x18]  (r0=this, r1=&local vector, r2=GOT fnptr = allocator-ish)  → getMethodDescriptors
bl NativeModuleInterface::retrieveMethods(0x76130) with r0=this, r1=&local, r2=alloc
swap: [this+8..+0x10] vector <-> local vector contents (move), destroy local
```
Requires: valid vptr with slot +0x18 callable with an out-vector; +8..+0x10 must be a
consistent empty vector (0/0/0 works — swap then dtor of local handles freeing).

### retrieveMethods @0x76130 (base, VERIFIED)
`r0=this, r1=agg-like, r2=allocfn`. Does `blx r8 (r1)` — i.e. r1 is a **callable/allocator
handle**, builds a std::string from returned (buf,len) via `_S_create/_S_copy_chars`,
sets `[r0] = empty-string-vptr+12` and returns it in r0. r1 passed through from
triggerAggregateMethods is the SAME &local-vector pointer passed to getMethodDescriptors —
INFERENCE: it is treated as a functor/allocator object in this ABI (works because the real
chain passes a consistent pair; for a stub, safest is to keep calling the real
retrieveMethods with exactly the arguments triggerAggregateMethods passes — i.e. call the real
triggerAggregateMethods and don't reimplement).

### triggerAggregateConstants @0x76e58 (VERIFIED)
```
r0 = sret (returned JsonContainer), r1 = ConstantAggregator& (r6)
JsonContainer::createJsonObject() on stack (r4=sp)
blx agg->vptr[+0x1c] (r0=agg, r1=&json)           // agg->appendConstants(json)
bl retrieveConstants(agg, json) @0x76120 →        // base impl: mov r0,r1; bx lr (returns the json arg)
[r6+20] (agg+0x14) = std::move(that JsonContainer)  // JsonContainer::operator=(move) @0x51c38 PLT
copy-construct JsonContainer into sret from agg+20  // @0x76ec0
```
**Key:** +0x14 (20) of the ConstantAggregator must be a valid JsonContainer. Base
retrieveConstants @0x76120 is trivial (returns 2nd arg).

### Destructors (VERIFIED @0x6c64c / 0x6c6bc)
- D2: restore vptr to base-vtable+8, call helper 0x6a4f8 (JsonContainer dtor — wait: called on
  `this` after vptr store; it iterates `[this+8]..[this+0xc]` calling `elem->vptr[4]` (slot1)
  on each non-null MethodContainerInterface*, then `delete [this+8]` (the array), then returns
  this. It does NOT delete elements' memory beyond their virtual dtor slot1, and does NOT free
  `[this+4]` (callJS) — plain pointer, no ownership.
- D1 == D2 (same addr 0x6c64c). D0: D1 then `operator delete(this)`.
- Helper 0x76214 (used by vector-swap cleanup) does the same loop + delete array.

## 4. Minimal stub recipe (pseudo-C)

```c
// vtable: 11-word table; entries 0..10 as listed above (must point at the REAL so functions)
static void* vt[12];  // vt[0]=0x76474 ... vt[10]=0x7606c; vt[11]=shutdown's blx target? see note
// object:
struct StubModule {
  void** vptr;              // = vt + 1  (vptr points at vt[0]... i.e. table where vt[-? ] )
```
Layout note: `vptr = &table[0]`, and slot n = vptr[n] since all uses do `ldr rX,[vptr,#n*4]`
(e.g. +0x18 slot6). The "+12" in the symbol table is the C++ ABI offset-to-top+RTTI preamble;
the .so itself stores `GOTvalue + 8/+12` — replicate: vptr must point at (real vtable symbol
address + 12) so slot0 lands on callJSModule. Simplest: **read the vptr value from the real .so
data at 0x2e1b68+12** and reuse it verbatim.

Construction:
```c
NativeModule* m = calloc(1, 20);
m->vptr  = real_vtable_ptr;   // from .so data, or hand-built table of the 11 real fn addrs
m->callJS = NULL;             // fine: callJSModule presumably guards/deref-later (INFERENCE);
                              // shutdown@0x76058 merely writes 0 to [this+4]
// +8/+0xc/+0x10 = 0,0,0 (empty vector) — exactly what the real ctor does
```
Allowed calls on such a stub (VERIFIED safe with zeroed vector):
- `shutdown` (writes 0 to +4), `onShutdown` (bx lr, nop)
- `triggerAggregateMethods`: needs vptr slot +0x18 = real getMethodDescriptors; out-vector
  built on stack by the callee; vector swap on empty vector OK.
- `getMethodDescriptors`: with r1 = a zeroed {0,0} vector → returns empty out vector.
- `triggerAggregateConstants`: needs the *aggregator* argument (r1) with working vptr slot
  +0x1c and a valid JsonContainer at agg+20. If you control the aggregator, stub its vtable so
  slot +0x1c ignores r1 and agg+20 points at a JsonContainer made by the real
  `JsonContainer::createJsonObject()`.

Danger points:
- Do NOT run D0/D1/D2 on a hand-built object unless +8/+0xc/+0x10 is either {0,0,0} or a
  malloc'ed array whose entries are NULL or objects with valid vtable slot +4; D2 `delete`s the
  begin pointer unconditionally when non-null.
- Never leave vector end/cap inconsistent (end<=cap, begin==end==cap==0 acceptable).
- callJS NULL: verify callJSModule@0x76474 handles null before invoking JS paths (not fully
  traced; 572 bytes — INFERENCE risk).
