# L5 — Where `viewName: ERROR` comes from

## Call chain (KPPMainApp 5.13.7, ARM ELF32)

1. `appmgrd` (libappmgr.so.1.0) emits lipc event `com.lab126.appmgrd appStateChange`
   built by `send_state_event()` (@0xd1cc, `LipcCreateAndSendEventWithParameters`),
   payload string format `%s%s%d%s` = `procName, state, value(int), viewName`.
   The `viewName` field comes from `get_foreground_view()` (@0x9e94):
   `strdup(foregroundApp->view)` where foregroundApp is appmgrd's *internal history entry*,
   populated ONLY when the app replies to a go/start via lipc set-prop
   `goresult`/`startresult` whose payload is parsed by `parse_history_entry_payload()`
   (format `%d:%s%s/%s` = `layer:viewName[...]/uri`). appmgrd has no getcontext call here —
   the view name is whatever the app sent back in its goresult, or NULL.
2. KPPNativeModule `KPPChromeNativeModule::onModuleEvent` (@0xbfa38) receives the
   kpp-wrapped event, `dynamic_cast` to `AppStateChangeEvent` (fields: appId, eventType,
   value:int, viewName), calls `KPPChromeDataProvider::onAppStateChanged(appId,type,val,viewName)`
   (@0x110b1c), which logs the "Received app state changed event ... viewName:" line.
   viewName is used verbatim (no lookup in KPP) — "ERROR" is KPP's own sentinel when
   the event carried no/failed viewName (see NavigationInterface / lipc get failure).
3. Companion log line in STATE.md confirms it:
   `Failed to get lipc property: activeView for receiver: com.lab126.appmgrd`
   → KPP also lipc-GETs `com.lab126.appmgrd:activeView` (string property, appmgrd
   exports it via `get_appmgr_active_view` / `LipcRegisterStringProperty`).
   On 5.13.7 appmgrd registers `activeView`; on our 5.12 appmgrd the GET fails →
   KPP substitutes the literal "ERROR" for viewName — including for KPPMainApp's own `go`.

## Params the code expects on appStateChange
Hasharray/string params (order in `%s%s%d%s`): appId(procName), eventType(go/pause),
value(int 0/1), viewName(string, may be empty). No param named "viewName"/"context" is read
by KPP — viewName arrives pre-resolved; KPP additionally polls `appmgrd:activeView`.

## Answer to Q4 — the ONE thing to fake
Fake a **LIPC string property `activeView` on `com.lab126.appmgrd`** in the lipcfake
preload (plus, ideally, appmgrd-shaped `appStateChange` events with a 4th viewName field).
Expected value: a plain view-name string, i.e. the viewName KPP itself reports via
`goresult` payload (`"<layer>:<viewName>"`) — for KPPMainApp going foreground use its
home-booklet view (KPPNavigation `getHomeBookletViewName`/`KPP_HOME`), e.g. `KPP_HOME`.
Get returns: LipcGetStringProperty → char* (empty string also acceptable; must not
return a lipc error — that is exactly what triggers "ERROR").
