# L7 — JS-side toolbar switch (KPPMainApp.js.hbc, hermes-dec)

Method: `hbc-decompiler` (hermes-dec) → /tmp/opencode/kpp.js.

## Q1 — `appStarted` handler
The string `appStarted` does NOT exist in the bundle. The JS side receives app-start
data via `DeviceEventEmitter.addListener('onKPPChromeBatchData', onBatchDataReceivedHandler)`
(KPPChromeBatchDataEvent, module 418). The batch payload carries `appStartedParams`:
`{activeAppID, viewParams:{view,...}, activeProfile, lastBookOpen, recentSearches,
searchConfig, focusSearchBar, searchBarURL, showSearchWindow, isHomeSelectedInChromeFooter}`.
`onBatchDataReceivedHandler` (setState fn, ~kpp.js:140405-140520) stores:
- `state.viewSettings = {activeAppID, viewParams}` (merged into DefaultViewSettings)
- `state.isKPPAppOpen = isKPPApp(appStartedParams.activeAppID)` (`isKPPApp` = id.startsWith('KPP_'))
- `ChromeGlobalStatusUtils.setActiveAppID(activeAppID)`, `setIsHomeSelectedInChromeFooter(...)`
- `state.forceToUseSystemBackButtonEnable`
`params.view` itself is `appStartedParams.viewParams.view`; stored in `state.viewSettings.viewParams`;
read by `getActiveAppOrView()` (returns `viewParams.view` if set, else `activeAppID`) and passed
to `navigation._setActiveAppOrView(...)` and as `params` prop to KPP view components.

## Q2 — `renderSecondaryChromeIfNeeded`
NOT a generic app-toolbar switch. Its whole body (~kpp.js:142786-142890):
```js
renderSecondaryChromeIfNeeded() {
  if (isReaderOpen(this.state.viewSettings.activeAppID))   // == LEGACY_APPNAME_TO_APPID.READER
    return <ReaderToolBar key='reader_toolbar' bookTitle={chromeConfig.navBarConfig.bookTitle}
             secondaryButtonsConfig={...} activeAppID={...} .../>;
  return null;
}
```
The main top toolbar is `renderTopChrome` → `<ChromeHeader navBarConfig={state.chromeConfig.navBarConfig} .../>`
(rendered inside `KPPWindow windowType='topChrome'`). There is no "home vs app variant"
branch keyed on activeAppID: the variant is entirely data-driven by `navBarConfig`
(template/title/secondaryTitle/buttonsConfig) which comes from the chrome config events.
(`renderTopChromeView` is unrelated — it renders the search window's top bar.)

## Q3 — secondary toolbar title
Rendered at kpp.js:194297: `<Text testID='chrome.title.secondary.text'>{this.navBarSecondaryTitle}</Text>`
where navBarTitle/navBarSecondaryTitle resolve from `chromeConfig.navBarConfig.title /
.secondaryTitle` (DefaultChromeConfig template: `{template:'title', title:'', secondaryTitle:'',
bookTitle:'', buttonsConfig:[], secondaryButtonsConfig:[], inBookButtonsConfig:[]}`).
It is set by the native config events, NOT by appStarted:
- `DeviceEventEmitter 'KPPChrome_configChanged'` (ChromeConfigChangedEvent) → `updateStateForChromeConfigChange(chromeConfig)`
- `DeviceEventEmitter 'ChromeAndKPPAppConfig'` → `updateStateForChromeConfigChange(payload.chromeConfig)`
  and `setState({kppAppConfig: payload.appConfig})` (kppAppConfig.sourceModule is matched against
  viewParams.view to pass appConfigData to the view).

## Q4 — Conclusion: GO
The toolbar content is purely event-driven from native. Emitting an existing
DeviceEventEmitter event through the rnshim8 sendJSEvent channel is enough:
- Event: `ChromeAndKPPAppConfig`
- Minimal payload: `{"chromeConfig":{"navBarConfig":{"template":"title","title":"Settings","secondaryTitle":"","buttonsConfig":[],"secondaryButtonsConfig":[],"inBookButtonsConfig":[]}},"appConfig":{"sourceModule":"<view>"}}`
  (or just `{"chromeConfig":{"navBarConfig":{...}}}` if appConfig is omitted — handler skips nulls).
This replaces navBarConfig → ChromeHeader re-renders with title + buttons (⋮ via a
buttonsConfig entry). Also useful: event `onKPPChromeBatchData` with
`{"appStartedParams":{"activeAppID":"KPP_MAINAPP","viewParams":{"view":"..."}}}`
to update viewSettings/isKPPAppOpen/footer state. Caveat: "Settings" title text must be
provided by us; JS only renders what the config says.
