# L13 — ⋮ menu lock: `forcePreventContextMenuLaunchDuringAppStateChange`

Source: `redeploy/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc` (Hermes v76) → `/tmp/opencode/kpp.js`
(KPP top-chrome component; instance field on `this`, i.e. NOT React state — only direct assignment touches it).

## 1. All writes / reads
| line | op | verbatim condition |
|---|---|---|
| 140175→140676/678 | init | constructor state reset: `flag = false; forcePreventNotifyApp… = false` |
| 140293/294 | **SET true** | in `onAppStateChangedPendingHandler` (listener `DeviceEventEmitter('appStateChangePendingJS')`): if `payload.appId !== this.activeAppWindowId` → `this.hasDialogOpen = false`; then if `payload.eventType === APP_STATE_CHANGE_EVENT_GO` **and** `payload.suspendJSButtonCallback` → both `forcePrevent*` flags `= true`; then `this.activeAppWindowId = payload.appId` |
| 141594 | READ (block) | `onLaunchContextMenu`: block iff `!(false === flag)` **or** `hasDialogOpen === true` → logs "forcePreventContextMenuLaunchDuringAppStateChange is true, hence prevent the launch…" |
| 141271 | **CLEAR** | only clear in bundle: in `updateStateForChromeConfigChange(cfg)`, branch `if (cfg.contextMenuList !== undefined)` → `flag = false` and `contextMenuDelayAfterShowTimeout = true` |
| 141257 | clear (other) | same fn, branch `if (cfg.navBarConfig !== undefined)` → clears only `forcePreventNotifyApp…` |

Note: `onKPPChromeBatchData` → `onBatchDataReceivedHandler` (140537) never clears it.

## 2. Normal 5.13.7 clearing trigger
Not the home-footer, not a timer — only `updateStateForChromeConfigChange(cfg)` clears it, invoked from two listeners:
- `'KPPChrome_configChanged'` → `updateStateForChromeConfigChange(payload)`
- `'ChromeAndKPPAppConfig'` → `if (payload.chromeConfig) updateStateForChromeConfigChange(payload.chromeConfig)`

Entry guard: proceed only if at least one of `navBarConfig | contextMenuList | bottomChromeConfig` is defined.
So normal flow = native pushes a chrome-config update **containing contextMenuList** after resume. Bug path: after switching to settings/browser, native sends `appStateChangePendingJS {eventType:'go', suspendJSButtonCallback:true}` and no later config push ⇒ flag stays true. `isHomeSelectedInChromeFooter` only affects footer state (140452-140556).

## 3. Can we emit an event? YES
```js
DeviceEventEmitter.emit('KPPChrome_configChanged', { contextMenuList: <array> })
// or: emit('ChromeAndKPPAppConfig', { chromeConfig: { contextMenuList: <array> } })
```
Payload = bare chromeConfig object; only requirement is `contextMenuList !== undefined`. Entries `{id, ...}`; handlers wrap each with `onClick → NativeModules.KPPChromeDataProvider.handleContextMenuAction(entry.id)`.
`[]` works but empties the visible menu — instead pass the real list, e.g. `NativeModules.NavigationModule.getChromeConfig().contextMenuList` or a copy of state `chromeConfig.contextMenuList`.
Second gate: `hasDialogOpen` must be false (cleared by `appStateChangePendingJS` with a *different* appId, or by `onDismissContextMenuWindow`, 141501).
`rnshim8 sendJSEvent('KPPChrome_configChanged', …)` reaches the same JS listener (DeviceEventEmitter.emit dispatches to local subscribers).

## 4. Fallback: minimal hbc patch idea (not applied)
A. Targeted: in `onLaunchContextMenu` make the `false === flag` result irrelevant — change the conditional branch after `JStrictEqual(false, flag)` into unconditional `Jmp` to the launch case (56), or flip the compare to `JStrictNotEqual`.
B. Cheaper (2 bytes): in `onAppStateChangedPendingHandler`'s GO branch one `true` const feeds both flags (`140293`); replace that `LoadConstTrue` with `LoadConstFalse` ⇒ lock never set (also drops the nav-bar notify guard).
