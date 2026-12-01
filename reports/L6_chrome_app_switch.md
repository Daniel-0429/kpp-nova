# L6: KPP top-chrome switch on app foreground (PW3 5.13.7)

## 1. Trigger path in `KPPChromeDataProvider::onAppStateChanged` (0x110b1c)
All chrome-switch logic lives in this one function; the relevant chain:
- `eventType=="go"` → virtual call [vtable+0x74] → `updateAppId(appId)` (0x109104) at 0x110e9c.
- If appId changed: compares appId against `com.lab126.booklet.home` (0x110fa4) and
  `com.lab126.KPPMainApp` (0x110fe8) → both hit "App is already configured, no need
  to set any pending state" (skip).
- Otherwise, **the decisive branch at 0x111560**:
  `r0 = configurationExpectedFromApp(appId)` (0xd8c6c)
  - **false** → 0x111660: log "App <id> is not configured for KPP chrome. Will look
    for default configuration based on app ID" → `getDefaultChromeConfigurationIfNeeded(appId)`
    (0xdd51c). If result `isValue()` (0x111710): `setConfigForAppWhichIsNotExpectingConfiguration(json, true)`
    (0x11196c) **+ `sendJSEvent("appStateChangePendingJS", {appId, eventType})`** (0x1119f4).
    If empty: logError "<id> is empty. Cannot update chrome" → **no chrome update**.
  - **true** → `isTemporaryConfigApplicable(appId)` (0xd8b74): if true →
    `getTemporaryChromeConfigurationForConfiguredApp` → `setTemporaryConfigForApp` +
    same `appStateChangePendingJS` JS event (0x11186c / 0x1118f4).

## 2. viewName vs appId
The decision is **appId-only**. `viewName` (arg r10) is only compared to 0/1/-1 at
0x110d70–0x110d84 for go-success handling; **no code compares viewName==ERROR** or uses
it to pick the toolbar. Our viewName:ERROR is NOT what blocks the switch.

## 3. Why the AUTO activeView fake failed + minimal fix
The toolbar choice does not consult `activeView` on appStateChange — it consults the
appId plus two lists fed by `NavigationModule::getChromeConfigHelperStatic()` (a JSON
with key `"configuredApp"`, plus a temporary-config list). Strings baked into
`populateconfiguredAppsListWithTemporaryConfig` (0xd8078) are:
`com.lab126.booklet.discovery, com.lab126.store, com.lab126.browser,
com.lab126.booklet.reader, com.lab126.booklet.periodicals, com.lab126.booklet.vocabbuilder`
(+ LEGACY_RECENT etc.). `com.lab126.booklet.settings` is handled via the "not
configured" default-config path using template `chrome.header.overflow.menu.settings`
(0x22bd10) — which exists in 5.13.7's helper JSON but evidently not in our 5.12 one
(default JSON empty → "Cannot update chrome").

**Minimal fix**: make the JSON read by `getChromeConfigHelperStatic()` on 5.12 contain
a `configuredApp`/default entry for `com.lab126.booklet.settings` with a topNavBar
(title "设置" + overflow `chrome.header.overflow.menu.settings`). Sending
`appStateChangePendingJS` alone is not the goal — that JS event is KPP→JS, and the JS
side will render whatever config lands in the config-changed path.

## NOT checked (out of scope per caller)
- Where `getChromeConfigHelperStatic()` JSON actually comes from (file vs lipc vs
  compiled-in) — only the key name `configuredApp` was confirmed.
- `getDefaultChromeConfigurationIfNeeded` internals (0xdd51c) beyond call site.
- Whether 5.13.7's KAF settings app additionally sends `configureChrome`.
