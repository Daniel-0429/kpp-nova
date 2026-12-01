# L3 — HomeLoad listener + payload schema (original bundle, Hermes v76)

Src: `redeploy/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc` → `/tmp/opencode/orig.disasm` (md5 `288cd647…`, same as prior `KPPMainApp.disasm`).

## 1. Registration — raw `RCTDeviceEventEmitter.emit` reaches it: **YES**
- **Fn#4274 @0xc5fec** (HomeStore ctor): `this.onHomeLoad = new NativeEventEmitter()`
  (PutById slot 20, id 5998; `Construct` with **0 user args**. Same for
  `onCacheEventChange`=5838, `onCardUpdateRealTime`=5844.)
- **Fn#4292 @0xc6e65** (`componentDidMount`, 115 B): `GetCards()` (UIDataProvider=4636,
  GetCards=5566) → then `this.onHomeLoad.addListener('HomeLoad'(str 1992),
  this._parseHomeLoadData(4766))` (onHomeLoad=5998, addListener=75), then
  `CacheChangeEvent`(1648) / `ModifiedCard`(1312). **Fn#4293** = `componentWillUnmount`.
- **NativeEventEmitter module = Fn#1524**; ctor **Fn#1525 @0x7c6a6** compiles to
  `super(RCTDeviceEventEmitter.sharedSubscriber)` (id 7165, env slot 7) — the arg is
  *unconditional*, so `new NativeEventEmitter()` still binds the **shared** vendor.
- **Fn#1527 @0x7c6da** (`addListener`): `if (this._nativeModule != null) this._nativeModule.addListener(t)`
  then `EventEmitter.prototype.addListener.call(this, …)`. `_nativeModule` (7119) is
  **never assigned anywhere in this bundle** → branch skipped, and **no `supportedEvents`
  allow-list on this path** (`_supportedEvents` belongs to the AppState module, not this emitter).
  Native log already shows `RCTDeviceEventEmitter.emit` → **same registry → deliverable**.

## 2. `_parseHomeLoadData` — **Fn#4276 @0xc6171** (153 B)
Reads **only** `event.cards` (string_id **4299** at 0x03/0x12/0x2d/0x38/0x62/0x87);
never touches individual card fields.
- 0x0b: `if (cards === undefined) return;` · 0x1d: `if (!cards.length) return;` → **empty array = silent no-op**
- 0x33: `_constructPaginationMetaData(cards)` (5760) → `this.slidingWindow`,
  `totalAvailableCardCount`, `pageSize = count / slidingWindow.length`, `reMountStatus=false`
- 0x4a: `cards.map(Fn#4277)` — Fn#4277 @0xc620a stamps **`Timestamp`** = `new Date().getMilliseconds()` (3968)
- 0x56: `processCardsToBeMarkImpressioned(this._cardsRenderedOnPage, 0, cards)` (6625)
- 0x75: `this.offset = 0` · 0x7b–0x92: `setState({ currentPage: 0 (5601), cardList: cards (7649) })`

`event` = **`{cards:[…]}` — the listener's first arg is the object itself.**
NOT `{payload:{cards}}`, NOT a bare array. (`JsonContainer(std::string)` = rapidjson parse,
so rnshim8's JSON text does become an object.) Only gate: non-empty `cards` array.

## 3. Render gate (pure RN — no `Eink`, no library provider needed)
- **Fn#4296 @0xc7110** `render()`: `slidingWindow[state.currentPage]` undefined → **returns null**
  (0x17–0x25); `pageSize` falsy → null (0x33). Else `View` + `_renderHomeCards()` + pagination
  props. No native module on this path.
- **Fn#4285 @0xc667b** `_renderHomeCards`: `cardList` undefined / `length===0` → returns undefined.
- **Fn#4287 @0xc67f6** `_cardTemplateFactory(card)`: switch on **`card.Template`** (id **3547**,
  capital T!) vs `ALL_CARDS_NAME` (values equal their own names): `TemplateFromYourLibraryCard,
  Template2Card, Template5Card, Template9Card, Template12Card, Template13Card, Template14Card,
  Template17Card, Template18Card, Template20Card, Template21Card, Template26Card, Template49Card,
  TemplateOOBECard, TemplateWelcomeUnregisteredCard`. **No match → `LoadConstNull; Ret` (0x150).**
- Each case: `createElement(TemplateXX, { key, cardItem: card.CardData (6491), uiMode })` →
  **`CardData` is the body**; fields live *inside* it, not at top level.
- `TemplateOOBECard._isDataValid` (Fn#4374) requires `CardData.CardTitle`(6497),
  `CardDescription`(4354), `CardImagePath`(5505), **non-empty** `CardButtons`(6487); else
  `console.error(… template OOBE)` + null.
- Avoid `TemplateFromYourLibraryCard`: Fn#4410 calls `NativeModules.LibraryDataProvider.GetLibraryData`
  (4657/5731), absent → TypeError. Avoid `CardId` containing `Sidekick-`: Fn#4364 then calls
  `NativeModules.SidekickDataProvider.MarkImpression` (5634/6626), absent → TypeError.

### MINIMAL CARD JSON (paste as emit payload)
```json
{"cards":[{"CardId":"l3-test-1","Template":"TemplateOOBECard","CardData":{"CardTitle":"L3 TEST","CardDescription":"home-load ok","CardImagePath":"app://com.lab126.store/x.png","CardButtons":[{"ButtonName":"Open"}]}}]}
```

### Ordering / timing
- `GetCards()` runs **before** `addListener` in `componentDidMount` — an emit synchronous with
  (or earlier than) mount is lost. Keep rnshim8's `sleep(2)*12` retries; painted chrome ≠ mounted store.
- `Timestamp` is stamped after parse → re-emitting the same payload is safe.

### Most likely cause of the blank body
rnshim8 sends `{"cards":[{"CardId":"l3test","title":"L3 TEST"}]}` — no **`Template`** (and wrong-case
`title`). `_cardTemplateFactory` returns **null** for every card → `_renderHomeCards` = `[null]` →
empty body, **no throw** = exactly the symptom. If the payload above still renders nothing, the
listener never ran: emit `CardId:"Sidekick-x"` once and check for a TypeError to distinguish
"payload not an object" from "no listener".
