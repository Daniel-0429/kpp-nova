# L12 — Template18 tile tap → open book (src: `/tmp/kpp_dec.js`)

## 1. What handles the tap
`Template18.parseImages` (Fn#4923 ~172950–173230) renders `BadgeableSideKickCover` (Fn#4781 →
`BadgeableImageSidekick` ~167218) with **only** `asin, asinBadgeType, asinType, imagePath, bookTitle,
author, openBookActionsModal`; no `onPress` passed. Tile's own handler = `onSingleTapAction` (~167250):
```
SideKickActionService.getInstance().ExecuteAction(
  'com.amazon.home.sidekick-item-cover',            // ActionSourceId.SideKickItemCover
  'com.amazon.home.actions.view_in_store',          // ActionId.viewInStoreActionId
  { asin })                                         // ← hardcoded, not from data
```
`getInstance()` (Fn#4769) does `new NativeModules.HomeActionExecutor(...)`; `ExecuteAction` →
`new NativeModules.ActionExecutor` (Fn#4505). **Both modules are absent on this device**
(`reports/getcards_paths.md` §4), so the onPress throws and the UI shows nothing → "tap does nothing".
Card header (`Template18Title`) onPress → `redirectToWebView(cardItem.titleActionsUrl)` (Fn#4753)
= same `SideKickActionService.ExecuteAction(SideKickItemCover, 'com.amazon.home.actions.web_view_url_redirect', {webViewURL})`
— same missing native module. Long-press → `openBookActionsModal(asin, author, bookTitle, imagePath, asinBadgeType, asinType, item)`.

## 2. Per-ITEM keys honoured = exactly six
`asin, asinBadgeType, asinType, imagePath, booktitle, author` (mapped to `bookTitle`).
There is **no** per-item `action | url | tapUrl | detailActionsUrl | titleActionsUrl | onPress` read anywhere
in Template18/49/5/9/20/21 paths. `titleActionsUrl` exists **only at card level** and only fires on the
card header text, never on a cover. `cardData` element extra keys are silently ignored.

## 3. How KPP opens a book (and what does *not* exist)
- JS action ids here: only `view_in_store`, `view_on_goodreads`, `web_view_url_redirect`, `add_to_gooread_shelf`
  (`com.amazon.home.actions.*`). **No `read_now` / `com.amazon.home.actions.read_now`.**
- Library path: `ActionService.GetActions(ItemCover,{uuid})` + `ExecuteAction(...,'com.amazon.library.actions.open_book',[libraryItem])`
  (Fn#4491/4495, ~155300/155400) — same absent `ActionExecutor`.
- No `app://com.lab126.booklet.reader` literal in JS. Native `libKSDKLibrary.so` has `com.lab126.booklet.reader`,
  `com.lab126.readnow`, `openBook`, `uuid`, `ActionsBridge::LibraryOpenBookActionLipc` / `...WithLocationActionLipc`
  → opening a book is a KSDK/LIPC op, not a URL a HomeLoad payload can carry.
- Apps *are* opened by `app://`: `redirectToWebView('app://com.lab126.store')` (Fn#4408, line 152635) → `web_view_url_redirect` accepts `app://`.

## 4. Recipe
**Reality check:** with data only, the cover tap is unreachable (handler hardcoded + native executor absent).
Two steps, cheapest first:
1. **No data change needed for tap** — implement `HomeActionExecutor.ExecuteAction(source, action, args)` in
   rnshim and map `com.amazon.home.actions.view_in_store` + `{asin}` to lipc:
   `lipc-set-prop com.lab126.appmgrd start 'app://com.lab126.booklet.reader/?asin=<UUID>'`
   (same call with `web_view_url_redirect`/`{webViewURL}` for the header link; fall back to
   `com.lab126.readnow`/`openBook` uuid if appmgrd rejects `?query` on 5.12).
2. **Optional data delta** to give a second, visible hit target (header text) and to keep every item
   self-describing — card-level only, identical for all items:
```json
{"cards":[{"CardId":"11111111-2222-3333-4444-555555555555","Template":"Template18Card","CardData":{"title":"From Your Library","templateId":"Template18","titleActionsUrl":"app://com.lab126.booklet.reader/?asin=<UUID>","campaignId":"l12","itemsCount":1,"cardData":[{"asin":"<UUID>","asinType":"EBOK","asinBadgeType":"","imagePath":"/mnt/us/kpp/covers/<UUID>.png","booktitle":"...","author":"..."}]}}]}
```
Item objects stay exactly as today (`asin` reused as uuid by the shim). **URL form:**
`app://com.lab126.booklet.reader/?asin=<UUID>` (fallback `...reader/?location=/mnt/us/documents/<file>`).
