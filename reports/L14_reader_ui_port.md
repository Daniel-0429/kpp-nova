# L14 — Can we port 5.13.7's reader UI to 5.12.2.2 by bind-mounting jars?

Scope: local 5.13.7 extract + `/tmp/lib512.txt` (548 names). No device access. Verdict at §5.

## 0. Architecture finding (drives everything)
Reader UI on 5.13.7 is **still Java/agui — there is no React/JS in any reader jar** (only `.class` + `.png/.gif`; 0 `.js/.hbc`).
The *look* comes from two halves:
- **Renderer (already on device)**: 5.13.7 `KPPMainAppV1` renders the reader top-chrome from a JSON template; it talks back over lipc source `com.lab126.reader.KPPBridge`. We already run this build.
- **Emitter (5.12 native, 5.13.7 swapped)**: Java builds the template (`Reader-utils` `JSONUtils.sendTopChromeTemplateToKppChrome`, `sendKppChromeSecondaryButtons`, `sendContextMenuToKppChrome`, `KppChromeButton` enum) and gates it via `ReaderSDK.jar` `KPPChromeUtils.isKPPChromeEnabled*` (prefs key `KPPChromeEnabledApps`). 5.12 predates KPP entirely → it emits nothing, so its reader paints the old Java bars.

## 1. Reader jar inventory (5.13.7 lib = strict superset of 5.12: 548 shared, **39 added, 0 removed**)
39 added = `EInkFastMetricService`, `EInkKindleCurator`(+10 lang), `EInkReadNowService`(+10), `EInkTTSReader`(+11 + `_assets`), `kids`, `KPPKAFServiceHelper`, `MobileWeblabSdk`.
**No reader-UI jar is 5.13.7-only** — every reader jar exists in 5.12 under the same name, i.e. these are in-place upgrades, not additions. `ReaderSDK*/Reader-utils/Reader-plugin/displaycontroller/kafui/Mobi*/PDF/HTML/Topaz/YJ` "-de/-fr/-zh…" variants are **resource-only** bundles (3–41 files each).

| jar | 5.13.7 bytes | classes | role | in 5.12 |
|---|---|---|---|---|
| Reader-assets | 3 528 912 | 0 (276 png + 1 gif) | reader/chrome icons (`chromefootercarat.png`…) | yes |
| ReaderSDK-impl | 1 917 008 | 1047 | `ChromeBarController`, `ChromeBarReaderView`, `ReaderMainPanel`, `ContentPanel`, all dialogs (`FontResizeDialog`, `GotoDialogImpl`, `MoreMenuDialog`…) | yes |
| displaycontroller | 842 723 | 609 | pagination/layout engine **+ `control/util/kpp/{KPPChromeConfigManager,TopNavBarConfig,ButtonConfig,KPPChromeConfigConstants}`** | yes |
| kafui | 794 880 | 460 | "Kindle Look and Feel" widgets (`KToolBar`, `HeaderBar`) | yes |
| Reader-plugin | 651 531 | 412 | reader booklet/action services, KPP bridge registration | yes |
| MobipocketCoreReader | 519 305 | 255 | MOBI engine | yes |
| YJReader-impl | 421 203 | 290 | YJ engine | yes |
| ReaderSDK | 373 032 | 390 | **API** incl. `booklet/reader/utils/KPPChromeUtils`, `sdk/ui/ReaderChromeAction$ChromeBarType` | yes |
| Reader-utils | 291 747 | 219 | `JSONUtils` (KPP templates), screeninfo, security | yes |
| PDFReader-impl | 225 350 | 141 | yes |
| HTMLReader-impl | 156 253 | 66 | yes |
| MobiReader-impl | 132 328 | 72 | yes |
| ReaderContentSDK | 109 363 | 100 | yes |
| TopazReader-impl | 65 794 | 34 | yes |
| reader-commons | 39 892 | 56 | yes |
| mobi8 / kiwi / Mobi-drawing / ReaderClock | 30–657 K | 25–291 | engines/helpers | yes |
Reader stack total ≈ **9.85 MB / 16 jars**.

## 2. How different are they? (size anchor available; content diff not)
Locally we can only anchor 5.13.7: `kafui`, `displaycontroller`, `kaf`, `utilities` all carry `Implementation-Version: 075.376300`, `Created-At: 20210731-0*`; 5.12.2.2 is build `038-juno_120202_…-379151` (different numbering → no shortcut). Reader jars themselves are Plexus/Gradle bundles with **no** version attribute.
Growth proxy inside 5.13.7 that 5.12 cannot have: 4 `ChromeBar*` classes, `lpr/bottomsheet/*`, `KPPChromeUtils`, `ReaderChromeAction$ChromeBarType`, 276 chrome pngs.
Exact 5.12 jars I need to diff properly (`unzip -l` + `javap`): **ReaderSDK.jar, ReaderSDK-impl.jar, Reader-utils.jar, Reader-plugin.jar, Reader-assets.jar, displaycontroller.jar, kafui.jar**, then `kaf.jar`/`utilities.jar`/`app_utilities.jar` only if a `NoSuchMethod` shows up.

## 3. API-coupling risk (measured, not guessed)
- **KPP chrome API is inside `ReaderSDK.jar`** — the shared API jar. Swapping it touches **50 consumer jars**: Xray(34), LanguageLayer(39), EndActions(32), ReadingTimer(32), ReaderSharingService(27), BookMentions, AuthorProfiles, corrections, translator, wikipedia, ACXReaderPlugin, app_utilities…
- `ReaderSDK-impl` ↔ format impls are **bidirectionally coupled to internals**: Mobi/PDF/HTML/Topaz/YJ reference `impl/ContentPanel`, `impl/ReaderSDKImpl`, `impl/ReaderStateData`, `impl/ReaderUIImpl`, `impl/annotation/*` (8–21 classes each). New SDK-impl + old format impl ⇒ `NoSuchMethod/NoClassDefFound` at book open.
- `Reader-utils` is the most-referenced helper jar (Xray 15, wikipedia 17, EndActions 24, translator 15, ReaderSharing 17…).
- Hard **5.13.7-only** dependency found: `ReaderSDK-impl` → `com/amazon/kindle/fastmetrics/restricted/{ReadingSession,FastMetricsException}` which live only in **EInkFastMetricService.jar** (absent in 5.12) → that jar must be added too (or the classes already exist in 5.12's `DeviceEngagementMetrics`/`kaf` — verify).
- Reader jars do **not** reference `KPPKAFServiceHelper`, `MobileWeblabSdk`, `EInkTTSReader` (safe). Reverse dep: `KPPKAFServiceHelper` → `Reader-plugin` `buyfromcontent/service/PriceInfo` (keep both or neither).

## 4. Minimal viable sets + bind mounts
- **S1 "chrome only" (6 jars)**: ReaderSDK, ReaderSDK-impl, Reader-utils, Reader-plugin, Reader-assets, EInkFastMetricService (+ `ReaderSDK-impl-<locale>`, `Reader-plugin-<locale>` if new keys). Gives KPP top/bottom bars, dialogs, icons. **Will not** change pagination or font metrics.
- **S2 "lockstep family" (+9 = 15)**: ReaderContentSDK, reader-commons, MobiReader-impl, PDFReader-impl, HTMLReader-impl, TopazReader-impl, YJReader-impl, MobipocketCoreReader, mobi8 — required whenever S1's SDK API moved.
- **S3 "layout/typography" (+4 = 19)**: displaycontroller, displaycontroller-assets, kafui, kafui-resources — this is what changes page geometry & widget metrics, but displaycontroller pulls `kaf.jar`(115 refs) and `app_utilities`(59) → likely +kaf/utilities.

```
L=/mnt/us/kpp/lib5137            # staged copies, /mnt/us is rw
for j in ReaderSDK.jar ReaderSDK-impl.jar Reader-utils.jar Reader-plugin.jar \
         Reader-assets.jar EInkFastMetricService.jar; do
  mount --bind "$L/$j" /opt/amazon/ebook/lib/$j     # file-on-file bind, non-persistent
done
# reader classes are already loaded by cvm -> must restart the Java framework
lipc-set-prop com.lab126.appmgrd stop com.lab126.booklet.reader 2>/dev/null
stop framework; start framework        # or reboot (mounts vanish, files revert)
```
Open risks: (a) OSGi/felix bundle cache in `/var/local` may serve the old bundle → clear cache dir; (b) 5.12 `appmgrd`/`winmgr` already lack KPP window APIs (STATE.md §130) → reader window may not map; (c) no checksum manifest found in `opt/amazon/ebook/config` → no signature gate expected.

## 5. VERDICT: **B — plausible but a ~15-jar cascade, not 1–3 jars**
Decisive evidence:
1. The KPP-chrome entry points (`KPPChromeUtils`, `ReaderChromeAction$ChromeBarType`) live in **ReaderSDK.jar**, the API jar with **50 consumer bundles**; reader UI cannot be upgraded without touching an API jar.
2. New `ReaderSDK-impl` is **internally coupled** to all five format impls (ContentPanel/ReaderSDKImpl/ReaderStateData) → they must move together, so ≥11 jars minimum.
3. A 5.13.7-only jar (`EInkFastMetricService`) is a hard class dependency of ReaderSDK-impl → the "3 jars" story is already false.
4. The requested visual parity includes page layout/typography → `displaycontroller` + `kafui`, i.e. S3, which drags `kaf.jar`/`app_utilities`.
Not C: nothing here is whole-frame/GTK work; the React renderer already exists and only speaks lipc/JSON to Java.
To promote B→A: compare the 5.12 jars listed in §2 with `javap -p` against 5.13.7; if `ReaderSDK.jar`, `Reader-utils.jar` public signatures are unchanged and S1's 6 jars satisfy the linker, S1 alone buys the toolbar/dialog look.
