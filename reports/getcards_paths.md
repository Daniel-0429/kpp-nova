# GetCards: three candidate paths — feasibility, ranked

Date 2026-11-23 · local extract only (`extract/pw3_5.13.7/rootfs_app`, md5-identical to `redeploy/kpp/app`).
Tags: **V** = verified against files here (incl. real Hermes disassembly), **I** = inference.

## 0. Two facts that change the question (V)
1. The failing expression is **not** `SidekickDataProvider.GetCards`. Disassembly of `KPPMainApp.js.hbc` (Hermes v76;
   `hbc-disassembler` from `hermes-dec`, installed locally) shows exactly two sites, both `NativeModules.UIDataProvider.GetCards()`:
   `Fn#4292 @0xc6e65` (HomeStore ctor, bc 0x0e) and `Fn#4295 @0xc702a` (bc 0xd2, remount). `UIDataProvider`=id 4636, `GetCards`=5566.
2. **GetCards' return value is discarded at both sites** (`Call1 r1,r1,r2`, r1 never read). Data reaches the UI only via device
   events registered in that same ctor: `onHomeLoad.addListener('HomeLoad', this._parseHomeLoadData)` plus `CacheChangeEvent`,
   `ModifiedCard`; `_parseHomeLoadData` (Fn#4276) reads **`event.cards[]`**, stamps `Timestamp`, then `setState({cardList, …})`.

⇒ "Make GetCards return real library data" cannot work as stated. The real contract is
`GetCards() { emitDeviceEvent('HomeLoad', {cards:[…]}) }`.

## 1. Ranking
| rank | path | verdict |
|---|---|---|
| **1** | **A. JS bytecode operand patch** | recommended; ~10 min, reversible, verified locally |
| 2 | D. Emit `HomeLoad` for real cards (needs A) | only route to real data; schema work = days |
| 3 | B. Repurpose an existing native module | possible, strictly worse than A (2 object patches + arity risk) |
| — | C. "LibraryBookDataProvider shows books anyway" | **false** (§4) |

## 2. Path A — exact minimal change (V, verified end-to-end locally)
Hermes stores property names as string-table ids inside the instruction. `GetById` is 6 bytes: `opcode, dst, obj, cacheIdx,
u16 stringId`. Changing only the 2-byte `stringId` keeps every instruction, function header, offset and size identical — no
string-table edit, no length constraint. Target pair — both are 0-arg calls the JS itself makes in the working V1 path (V):
`NavigationModule` (id 5682) + `getActiveAppID` (id 5370, invoked with `Call1`).

| offset | old → new | meaning |
|---|---|---|
| 0xc6e77 | 0x121c → 0x1632 | `UIDataProvider` → `NavigationModule` |
| 0xc6e7d | 0x15be → 0x14fa | `GetCards` → `getActiveAppID` |
| 0xc7100 / 0xc7106 | same two values | second site |

PC-side patch (executed here; output parses and disassembles cleanly):
```sh
cp redeploy/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc /tmp/opencode/patched.hbc
python3 - <<'EOF'
import hashlib
p='/tmp/opencode/patched.hbc'; d=bytearray(open(p,'rb').read())
for off,val in [(0xc6e77,0x1632),(0xc6e7d,0x14FA),(0xc7100,0x1632),(0xc7106,0x14FA)]:
    d[off:off+2]=val.to_bytes(2,'little')
d[-20:]=hashlib.sha1(d[:-20]).digest()        # REQUIRED — see R1
open(p,'wb').write(d)
EOF
hbc-file-parser /tmp/opencode/patched.hbc | head -6             # header parses
hbc-disassembler /tmp/opencode/patched.hbc /tmp/p.disasm         # Fn#4292 now shows NavigationModule/getActiveAppID
```
Verified result: size unchanged (1481970); exactly **8 bytecode bytes + the 20-byte trailer** differ
(`cmp -l`); patched md5 `497b220ba9e91a3388bad38913d40379`; `GetCards`/`UIDataProvider` no longer appear in
the patched disassembly. Deploy — **V**: `device/ReactUI_On.sh` bind-mounts `/mnt/us/kpp/app`→`/app`;
`libReactNative.so` contains `.hbc`; `KPPMainAppV1`'s default bundle arg is `/app/KPPMainApp/js/KPPMainApp.js`,
so this one file *is* the bundle:
```sh
scp root@kindle:/mnt/us/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc /tmp/orig.hbc   # 767a5fea… pristine copy
scp /tmp/opencode/patched.hbc root@kindle:/mnt/us/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc
# chromeReleaseVersion=2, ReactUI_On, read /mnt/us/kpp/run.log
```
Expected: `… 'GetCards' of null` disappears and the home tree mounts with an **empty** card list (nav/footer chrome paints); any next null module names itself the same way.

## 3. Risks for A
- **R1 trailer (V):** the hbc ends with `sha1(file[:-20])`; hermes-dec asserts it, so a bare 4×2-byte edit
  fails integrity checks. Recompute it; whether this loader verifies it is unproven — do not assume it doesn't.
- **R2 scope:** the patch also affects V1 runs of the same bundle. Harmless (**V**: only these 2 sites use the names;
  V1 never evaluates them), but state it. **R3 no data (V):** nothing emits `HomeLoad` ⇒ blank home body — that is S1.
- **R4 next-null (I):** ~17 of the ~24 KPP module names are absent (§4); the home may touch one after mount.
- **R5 redeploy (V):** `redeploy/flatten_kpp.py` re-copies `redeploy/kpp/app`; patch that copy too.
Rollback: restore `/tmp/orig.hbc` (md5 `767a5fea69aa0c1916bd61553aa95544`), then V1 per STATE.md §2.14
(`chromeReleaseVersion=1` + `ReactUI_On`). Nothing else is modified.

## 4. Path C — does the library section survive on its own? **No** (V)
- `TemplateFromYourLibraryCard` / `fromYourLibraryText` / `_renderLibraryBadgeableBooks` are emitted by
  `_cardTemplateFactory` for the **`library` template** (Fn#4421), driven by `state.cardList` — which only
  `_parseHomeLoadData` fills from `HomeLoad`. No event ⇒ no library section.
- `NativeModules.LibraryBookDataProvider` (24 sites) is the **Library view** API (`FetchItems`, `SelectItem`,
  `SetGroup`, `SetFilter`, `GetLibraryMode`, `RequestCoverArt`, …), all unguarded; it exists nowhere natively
  and is not in the home render path.
- Inventory (**V**, ~139 `NativeModules.*` sites): present — `application`, `KPPFastMetrics`, `NavigationModule`,
  `KPPChromeDataProvider`, `KPPChromeSearchModule`, `KPPChromeSearchResultsModule`, `QuickSettingsDataProvider` (7 = the
  shim's `real module count=7`) + RN core (`I18N`, `DeviceInfo`, `UIManager`, `Platform`). Absent (~17) — the 4 library/
  mycd/freetime providers, `LibraryDataProvider`(+`GetLibraryData`), `LibrarySearchDataProvider`, `InBookSearchDataProvider`,
  `PickCollectionDataProvider`, `AddOrRemoveToCollectionDataProvider`, `ShelveToGoodreadsDataProvider`, `RainyDayDataProvider`,
  `PurchaseStateHandler`, `FollowAuthorStateHandler`, `SidekickDataProvider`, `ActionExecutor`, `HomeActionExecutor`,
  `SystemStatus`, `UIDataProvider`. `SidekickDataProvider`'s 3 sites are guarded (length check, `MarkImpression`) ⇒ not
  fatal; `ActionExecutor`/`HomeActionExecutor` are `new NativeModules.X(...)` ⇒ fatal if an action ever executes.

## 5. Path B — repurposing an existing module (why not first)
- **Where the JS name comes from (V):** the `NativeModule` object has no name field; the key is the virtual
  `getName()` at **vtable+0x0c** (std::string-returning, 96-byte body built from a rodata literal). Decoded
  literals: `application`, `KPPFastMetrics`, `Chrome`, `KPPChromeSearchModule`, `KPPChromeSearchResultsModule`,
  `KPPChromeDataProvider`, `NavigationModule`, `BookWidgets`, `Settings`, `QuickSettingsDataProvider`
  (`getModuleName()` at +0x10 returns the same strings; `KPPChromeNativeModule` returns `Chrome` and JS never
  asks for `Chrome`, so JS keys come from `getName()` — **I**, strong). So aliasing is possible by patching one
  module's `getName` slot or its 14-byte rodata literal in RAM; no new object enters the vector, so the walk
  that aborts today is untouched — B's only real merit.
- **But `GetCards` must exist too:** `KPPFastMetrics` is the only 14-char name (`UIDataProvider` = 14) and its
  **only** method is `emit(Ss, JsonContainer)` (`emit`=4 bytes ⇒ no same-length rename). You would also patch a
  `MethodContainer`'s `getMethodName()` slot — then call a 2-arg method with 0 args, which `fillParamsTuple`
  rejects (JS exception; the call site has no try/catch ⇒ same crash, new message). `NavigationModule` /
  `KPPChromeDataProvider` are 16/21 chars (no in-place rename) and both are load-bearing for V1 chrome.
- Verdict: two object-level patches + arity mismatch vs. four operand bytes — use B only if "no file on the user partition may change" is absolute, and expect to stub a method container as well.

## 6. Path D — the only route to real books (after A)
Emit `HomeLoad` with `{cards:[{CardId, template, _template_…}, …]}` using the card fields of templates
2/5/9/12/13/14/17/18/20/21/26 and the `library` template (`libraryListArray`, `libraryCount`, cover paths).
Data can come from `cc.db`/`libKSDKLibrary`, but the *shape* must satisfy the JS templates — days, not hours. A
preload can emit it via `NativeModuleInterface::sendJSEvent` (or the bridge device-event emitter); once A is in,
it does **not** need `GetCards` implemented at all.
