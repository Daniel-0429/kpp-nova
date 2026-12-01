# L9 — configureChrome schema (from 5.13.7 KPPMainApp + 5.13.7 Java jars)

## 1. Wire format (KPP C++ side, `KPPChrome::Config::ChromebarConfigurationListener::onConfigureChrome(std::string)`)

LIPC: set string property `configureChrome` on source `com.lab126.chromebar`.
Value = JSON string. Parser: `ChromeConfigJsonParserUtils` / `KPPChrome::Configuration::UI::toJson`.
Top-level: `{ "topNavBar": {...}, "bottomChromeConfig": {...}?, "inBookButtonsConfig"?, "secondaryButtonsConfig"? }`
KPP rejects with `"… is missing topNavBar. Cannot update chrome"`.

`topNavBar` fields found in binary:
- `template` — e.g. `"title"`, `"search"` (case-sensitive; bad value → default)
- `title` (string), `subtitle`, `secondaryTitle`
- `buttons` / `buttonsConfig` — array of button objects:
  `{ "id": "KPP_*", "imageSrc": "file://KPPUIChrome/<Name>.svg", "action": "app://…", "isEnabled": true, "state": … }`
- `secondaryButtons` / `secondaryButtonsConfig`
- `searchBar` — `{ "focused": bool, "searchState", "searchString", "searchBarHintText", "searchProviders":[{label, website}], "searchMoreButtons" }`
- `systemMenu` — `{ "enabled": bool, "items": [{…group}], "handling" }`
- `clientParams`, `requestId`

Button/action IDs (native constants): `KPP_CLOSE KPP_MORE KPP_SEARCH KPP_REFRESH KPP_BACK KPP_BACK_APP KPP_FORWARD_APP KPP_STORE KPP_CLOSE_TO_PREVIOUS_VIEW KPP_EXIT_BOOK`; actions are app URLs (`app://com.lab126.booklet.settings`, `app://com.lab126.store/?source=pillow&action=search&query={searchTerm}`, `app://com.lab126.browser`, …). Overflow-menu IDs: `chrome.header.overflow.menu.settings|browser|goodreads|legal|kindle_special_offers`.

Forwarding: after validation KPP logs `onKPPChromeConfigAndKPPAppUpdated: chrome config:` and pushes the SAME parsed config to the RN JS side (event `ChromeConfigChangedEvent` / `ChromeAndKPPAppConfig` in KPPMainApp.js.hbc). So the JS-visible shape equals the LIPC JSON shape.

## 2. Who sends it on 5.13.7 (Java side)

- `kaf.jar` → `com.amazon.kindle.restricted.device.impl.ChromeImplementation` + `controller/ChromeBarController` + `ChromeBarLipcPropertyProvider`: composes `org.json.simple.JSONObject` `{appId, buttons[], searchBar, searchProviders, chromeState, chromeStatus, clientParams, notifyApp, replyLipcSrc}` and sets `configureChrome` on `com.lab126.chromebar`. This is the generic KAF chrome path — the **Store booklet** (KAF/webkit booklet) sends through it.
- `Reader-utils.jar` → `com.amazon.ebook.booklet.reader.utils.JSONUtils` (`sendTopChromeTemplateToKppChrome`, `sendKppChromeSecondaryButtons`, `sendContextMenuToKppChrome`, `KppChromeButton` enum = KPP_BACK/KPP_CLOSE/KPP_MORE/KPP_SEARCH/KPP_EXIT_BOOK…). Logs `"READERACTION - Chrome Config payload to K++ Chrome = "`.
- Gating: `com.amazon.kindle.util.KPPChromeUtils` (`kaf.jar`) reads `/var/local/CHROME_CONFIG`, `KPPChromeEnabledApps`, `chromeReleaseVersion`; `isKPPChromeEnabledForApp(appId)` decides whether the sender emits KPP chrome or legacy Pillow chrome.

## 3. Verdict: Settings (Java, 5.12/5.13.7)

- 5.13.7 `settings-*.jar` are **resource-only** bundles (strings/labels, `*.kpp.min.size` keys); zero occurrences of `configureChrome`/`navBarConfig`/`buttonsConfig`. No ChromeImplementation call for Settings.
- ⇒ **Settings does NOT send configureChrome.** On stock 5.13.7 the Settings toolbar is synthesized by KPP itself: `ChromeConfigDefaultUtils::getDefaultTitleTopNavBarConfig` / `getDefaultChromeConfigurationIfNeeded` (`appIDToJSONMap` contains `com.lab126.booklet.settings` → `app://com.lab126.booklet.settings`). Log lines: "Using default title configuration for configured app … until the application sends a configureChrome request".
- On 5.12 the same holds (no Java sender), but 5.12 has no KPP chrome consuming it — hence the legacy Java toolbar you see.

## 4. Replayable default Settings JSON (structure from KPP's own default-title template; exact SVG/action strings taken from KPP binary, not invented)

```json
{
  "topNavBar": {
    "template": "title",
    "title": "Settings",
    "buttons": [
      { "id": "KPP_CLOSE", "imageSrc": "file://KPPUIChrome/Close.svg", "action": "app://com.lab126.booklet.home", "isEnabled": true },
      { "id": "KPP_MORE",  "imageSrc": "file://KPPUIChrome/More.svg",  "action": "chrome.header.overflow.menu.settings", "isEnabled": true }
    ],
    "systemMenu": { "enabled": true }
  }
}
```
Notes: title text is localized by KPP (default config uses appID → title mapping, not a literal string); safest replay = send this via our JS event channel (`ChromeConfigChangedEvent`/`onKPPChromeConfigAndKPPAppUpdated` payload shape = the same `topNavBar` object). Verify exact default on device by lipc-spying `com.lab126.chromebar` on a 5.13.7 unit, or dump `getDefaultTitleTopNavBarConfig` in a disassembler — the 15-min box ran out before full disasm of that function.
