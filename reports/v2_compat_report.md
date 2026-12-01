# KPP "V2" (React home) on 5.12 — LD_PRELOAD shim feasibility analysis

Date: 2026-11-22 · Source: local extract only (`extract/pw3_5.13.7/`, `rootfs_full` = full PW3 5.13.7 rootfs, `rootfs_app` = `/app` subset).
Every claim is tagged **VERIFIED** (found in the extract) or **INFERENCE**.

---

## 0. Headline finding (changes the plan)

**The 5.13.7 firmware for PW3 never runs "V2".** There is no `KPPMainAppV2` binary in this rootfs.

- `rootfs_full/app/bin/` contains only `KPPMainAppV1` (+ symlink `KPPMainApp → KPPMainAppV1`). **VERIFIED**
- `rootfs_full/app/tools/switchChrome.sh` literally does: `echo "Always use kpp chrome version 1"` then writes `chromeReleaseVersion=1`. **VERIFIED**
- `rootfs_full/etc/upstart/filesystems_setup.conf` lines 42–55: symlink selection `chromeReleaseVersion==1 → KPPMainAppV1, else → KPPMainAppV2` — the V2 branch exists but the binary to point at is absent. **VERIFIED**
- It also guards with `f_board != malbec` — V2 is for a newer board (malbec), not PW3/wario. **VERIFIED** (string; semantics INFERENCE)

The single `KPPMainApp.js.hbc` (md5 `767a5fea…`, identical in `rootfs_app` and `rootfs_full`) contains **both** the V1 and V2 JS code paths (`chromeReleaseVersion`, `java chrome v2`, `SidekickDataProvider`, `GetCards` strings all present in the hbc). **VERIFIED**

Consequence: **on 5.13.7 the native side of the V2 interface is not shipped.** There is no binary in this extract that registers a `SidekickDataProvider` native module or implements `GetCards`. Any shim we write is not "forwarding to a 5.13.7 implementation" — we would be **inventing** the V2 native contract from the JS strings alone.

---

## 1. Where is KPPWindow implemented?

| Question | Answer | Evidence |
|---|---|---|
| Implementation | `KPPWindow` is a **React Native view class** inside `libReactNative.so` — a GTK top-level window (`KPPWindowUIViewManager`, `KPPWindowUIView`, `KPPWindowUIDecoratorImplGTK`, `KPPWindowUIAccessibilityImplEink`, mangled types `N11reactNative12nativeModule9uiManager…KPPWindow…`). It is **not** created by pillow/winmgr and is not a lipc service. | **VERIFIED**: `strings rootfs_app/app/lib/libReactNative.so` → `KPPWindow`, `KPPWindow component does not accept commandId`, `KPPWindowUIDecoratorImplInterface::setWinMgrProps / setWindowType / setModality / setTitle / setHide / setLightbox / createFlashTrigger`, `gtk_window_new` etc. |
| "KPPWindow" elsewhere | Only in `libReactNative.so` and the hbc bundles (`KPPMainApp.js.hbc`, `AaMenuFrontEnd.js.hbc`, `OOBEFrontEnd.js.hbc`, `DemoApp.js`). Zero hits in `rootfs_full/bin`, `rootfs_full/usr/{bin,lib}`, pillow, winmgr. | **VERIFIED** (grep across rootfs_full + rootfs_app) |
| winmgr connection | KPPWindow *talks to* `com.lab126.winmgr` via lipc (`libwinMgrUtils.so.1` in `/app/lib`, `setWinMgrProps`, `com.lab126.winmgr` string in `KPPMainAppV1`), but winmgr does not implement it. | **VERIFIED** (strings), role INFERENCE |
| Why "null" on 5.12 | The Hermes error `Cannot read property 'GetCards' of null` means a JS-side **native module object** is null (RN `NativeModules.<name>` unregistered), not that the KPPWindow view is null. `GetCards` appears **only** in `KPPMainApp.js.hbc` (1 occurrence, offset 0x37bea) — **no binary in the entire extract contains `GetCards` or `SidekickDataProvider`** (checked `/app/bin`, `/app/lib/*.so`, `rootfs_full/usr/lib` 886 libs, `rootfs_full/bin`, `rootfs_full/usr/bin`). | **VERIFIED** (grep -rl over whole extract) |

**INFERENCE (strong):** the JS resolves something like `NativeModules.SidekickDataProvider.GetCards` (or a module consumed by the `KPPWindow` render tree) and that module is not registered by `KPPMainAppV1`'s native module list. The native modules actually registered by `KPPMainAppV1` (from RTTI/method-container symbols) are: `KPPSettings::KPPSettingsNativeModule`, `KPPNavigation::NavigationModule`, `KPPFastMetrics::KPPFastMetricsNativeModule`, `kpp::app::ApplicationModule`, `KPPChrome::KPPChromeDataProvider`, `KPPChrome::KPPChromeSearchModule`, plus RN core (`NativeAnimatedModule`, `WebSocketModule`, …). A `SidekickDataProvider` native module is **absent** — it belongs to the never-shipped V2 native side. That is exactly why V1 chrome works on 5.12 and V2 dies at first home render.

---

## 2. What does the JS expect around GetCards?

From `KPPMainApp.js.hbc` string table (Hermes strings are concatenated; offsets are byte offsets in the file):

| String | Offset | Note |
|---|---|---|
| `GetCards` | 0x37bea | the failing call, 1 occurrence |
| `SidekickDataProvider` | 0x38376 | appears immediately after `renderSecondaryChromeIfNeeded` |
| `SidekickCard`, `SidekickCardCarousel`, `SideKickSection`, `SideKickActionService`, `SideKickItemCover`, `sidekickDownloadProgress`, `onCcdbChangeEventForSidekickCards`, `onBadgeableImageSidekick` | various | card UI surface |
| `GetLibraryData` | 0x391a9 | library data call, same pattern |
| `totalAvailableCardCount`, `cardList`, `_renderHomeCard`, `seeMoreBookCountGetAction…` | — | card aggregation |

**VERIFIED**: all strings present in hbc. **INFERENCE**: `GetCards` is a method of the `SidekickDataProvider` native module; the expected return is a card array consumed by templates `template_2/5/9/12/13/14/17/18/20/21/26/49` and `Template OOBE` (template ids all present in hbc, **VERIFIED** counts: 12×12? — exact per-template counts in §4 table).

Probable call sequence at startup (INFERENCE from string adjacency + RN conventions):
1. `KPPChromeDataProvider.getInitialKPPChromeData` → chrome config (navBarConfig, bottomChromeConfig, quick settings) — **VERIFIED strings** `getInitialKPPChromeData` (0x3ba99), `navBarConfig`, `bottomChromeConfig`, `NavBarConfigChange`, `ChromeConfigChangedEvent`, `ChromeAndKPPAppConfig`.
2. `SidekickDataProvider.GetCards` → home card list ← **the crash**.
3. `GetLibraryData` + `LibraryBookDataProvider/LibrarySearchDataProvider` → "From Your Library" card.

---

## 3. What feeds GetCards on 5.13.7?

**Nothing in this firmware implements it.** VERIFIED: no `GetCards`/`SidekickDataProvider` in any binary or lib of `rootfs_full`.

Related verified data plumbing that *does* exist (used by V1 home/library):

| Data source | Evidence |
|---|---|
| Library DB: `/var/local/cc.db`, `/var/local/ksdk.library.settings.db`, `/var/local/LIBRARY_CONFIG`, `/var/local/token/activeprofile.txt` | **VERIFIED** strings in `libKSDKLibrary.so` |
| Library services via lipc: `com.lab126.appmgrd`, `com.lab126.coverArtService`, `com.lab126.ksdkCoverArt`, `com.lab126.kppstorage`, `com.lab126.KSDKLibrary.Actions/Downloads`, `com.lab126.ksdkMembership`, `com.lab126.readnow`, `com.lab126.household`, `com.lab126.amazonRegistrationService` | **VERIFIED** strings in `libKSDKLibrary.so` |
| KSDK library model: `ksdk::library::LibraryImpl` ctor takes `LibraryStorage, DownloadStateProvider, CollectionsManager, LibraryViewModel, FreeTimeService, MycdService, MembershipService, CoverArtService, InBookSearchService` | **VERIFIED** symbols in `libKSDKLibrary.so` |
| Merch/campaign ("Sidekick" cards on real V2 devices): only trace is Java-side `com/amazon/kindle/apps/content/view/decorator/SidekickCoverViewBadgeDecorator.class` in `/opt/amazon/ebook/lib/app_utilities.jar` (old pillow home, campaign badge drawing) and `com.lab126.cmm` (todo/merch handler registered in `/app/registry/kppmainapp.install` as lipcId `com.lab126.cmm`) | **VERIFIED** |

**INFERENCE**: on a real V2 device (malbec board), `GetCards` is answered by a native module backed by merch/cmm campaign data + read-now + library items. On 5.13.7/PW3 that module was never shipped, so there is no native reference implementation to mimic — only the JS-side expectations (template ids, card field names like `_template_49_recommended_asin`, `cover_request_page_count`, `totalAvailableCardCount`, `is_series`, `book_type`…).

---

## 4. Next likely failure points after stubbing GetCards

Native modules registered by `KPPMainAppV1` (**VERIFIED** RTTI symbols): `KPPSettingsNativeModule` (+ `QuickSettingsDataProvider`), `NavigationModule`, `KPPFastMetricsNativeModule`, `ApplicationModule`, `KPPChromeDataProvider`, `KPPChromeSearchModule`.

JS-side module/provider names in the hbc (**VERIFIED strings**; which are truly `NativeModules.*` is **INFERENCE** unless also found in binaries):

| Name in hbc | Class | 5.12 availability | Risk after GetCards stub |
|---|---|---|---|
| `KPPChromeDataProvider` / `getInitialKPPChromeData` / `navBarConfig` / `bottomChromeConfig` | (a) chrome | In `KPPMainAppV1` binary | Low — works in V1 today |
| `NavigationModule` (`navigateToView`, `BackButtonStateChange`) | (a) chrome | In binary | Low |
| `QuickSettingsDataProvider` (KPPSettings) | (a) chrome | In binary (`N11KPPSettings…QuickSettingsDataProvider`) | Low |
| `KPPFastMetrics` | (a) | In binary | Low |
| `KPPChromeSearchModule`, `KPPChromeSearchResultsModule` | (a) | In binary | Low |
| `SidekickDataProvider.GetCards` | (c) V2-only | **absent everywhere** | The current crash; stub target #1 |
| `LibraryBookDataProvider`, `LibrarySearchDataProvider`, `GetLibraryData`, `MYCDDataProvider`, `FreeTimeLibraryDataProvider`, `InBookSearchDataProvider`, `PickCollectionDataProvider`, `AddOrRemoveToCollectionService`, `PickCollectionService` | (b) data | backed by `libKSDKLibrary.so` + `cc.db` + lipc services | Medium: 5.12 has `stored`/`appmgrd`/kv-equivalents (Juno stack), but KSDK expects the 5.13 lipc property set; profile/freetime (`getChildProfile`, `getSelectedProfile`, `isKidsProfile`, `FreetimeServiceProvider`) may fail |
| `RainyDayDataProvider/RainyDayService` (airplane/wifi error cards) | (b) | partial (powerd/wifid exist on 5.12) | Medium-low |
| `QuickSettingsDataProvider` JS-named variant (wifi/bt/battery/warmth strings) | (b) | 5.12 services differ (no warmth on K7!) | Medium — K7 has no warm light; strings `warmthSchedule`, `setWarmth…` present |
| `ShelveToGoodreads*`, `ShareGoodReads*`, store actions (`view_in_store`, `buy_this_book_now`) | (b) | requires registration/store lipc | Low for render (only on tap) |
| `SpecialOffers` / `com.lab126.cmm` merch | (c) | mcsd exists on 5.12 but content ecosystem differs | Low for render |

Startup-order guess (**INFERENCE**): chrome data → GetCards → library data → quick settings subscription. So the first post-stub crash is most likely in the library-data call (`GetLibraryData` / `LibraryBookDataProvider`) or the profile/household lipc properties (`activeProfileRole` from `com.lab126.household`, `isRegistered` from `com.lab126.amazonRegistrationService` — both **VERIFIED** as lipc reads in `libKSDKLibrary.so`, and `com.lab126.household` does exist on 5.12 INFERENCE).

---

## 5. Verdict

### Is a staged shim feasible?

**Partially — but the goal must be re-scoped.** The V2 native side does not exist in 5.13.7, so "shim V2 onto 5.12" really means "write a new, minimal native module layer matching the JS contract, delivered via LD_PRELOAD into `KPPMainAppV1`". Each stage can produce visible improvement:

| Stage | Deliverable | Feasible? | Shim surface |
|---|---|---|---|
| S0 | V1 chrome already renders on 5.12 (done previously) | done | — |
| S1 | V2 home frame renders: empty/static cards, nav bar, footer | **plausible** | stub 1 module + its methods: `SidekickDataProvider.GetCards` → `[]`/static JSON; possibly 1–2 more getters on the same module (`totalAvailableCardCount` etc.). ~3–8 methods, 1 module. **This is the cheap experiment.** |
| S2 | Home renders with real library data (covers) | hard | `GetLibraryData`/`LibraryBookDataProvider` path: must map 5.12 `cc.db`/`stored` data into KSDK `LibraryItem` JSON (fields: asin, title, author, cover path, `book_type`, `cdeType`, download state, badges). Cover art needs `com.lab126.coverArtService`-equivalent or direct image paths. **Estimate: 15–40 methods, plus a data adapter** — this is the "days of work" part, and KSDK's exact JSON schema must be reverse-engineered from `libKSDKLibrary.so` RTTI/strings. |
| S3 | Full home (merch cards, goodreads, freetime, quick settings) | not recommended | dozens of modules; 5.13-only services; 256 MB RAM device; diminishing returns |

### Bottom line

- **S1 is worth one focused day**: extend `tools/lipcfake.c`-style shim (or better: a shim that hooks the RN native-module registration in `libReactNative.so`/`KPPMainAppV1`) to register a `SidekickDataProvider` module returning an empty card list. If the home frame then renders, we have proof the whole approach scales; if the JS then crashes on the *next* null module, the error message tells us exactly which one to stub next (the Hermes errors are self-documenting).
- **S2 feasibility is currently unknown** until S1 tells us the real crash sequence; the data schema is the risk, not the mechanism.
- The key unknown to resolve empirically: *how* RN native modules get registered in this build (`__fbGenNativeModule`/`FullNativeModulesBuilder` symbols exist in `libReactNative.so`, **VERIFIED**) — the shim must hook that path, not lipc. `lipcfake` alone cannot fix this because `GetCards` is not reached through lipc.

### Method note / limitations
- Hermes hbc strings were extracted with `strings -a -t d`; offsets are file offsets. String adjacency in Hermes is not semantic, so "near GetCards" evidence was used only as corroboration, never as proof.
- The exact set of `NativeModules.*` references in JS could be pinned precisely by disassembling the hbc (hermes bytecode tools) — recommended before starting S1.
