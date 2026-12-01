# L11 — Which HomeLoad template renders a book-cover tile (cover + title + author)

Src: `redeploy/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc` (Hermes v76), decompiled to `/tmp/kpp_dec.js`
(`hermes_dec.decompilation.hbc_decompiler.main()`).

## 1. `_cardTemplateFactory` (Fn#4287, ~147614–147945) — branches actually compared
Switch key = **`card.Template`** (capital T). Every case compares `ALL_CARDS_NAME.<Name>`, and the table
initialises each key to its own literal string (149738–149775), so the accepted values are exactly these 15:

| `Template` value | element | renders |
|---|---|---|
| `TemplateWelcomeUnregisteredCard` | TemplateWelcomeUnregistered | welcome pane |
| `TemplateOOBECard` | TemplateOOBE | image + title + desc + buttons |
| `TemplateFromYourLibraryCard` | TemplateLibrary | horizontal library covers (no title/author text) |
| `Template2Card` / `5Card` / `9Card` / `12Card` / `13Card` / `14Card` / `17Card` | Template2/5/9/12/13/14/17 | text / mixed showler cards |
| **`Template18Card`** | **Template18** | **horizontal row of book tiles: cover + title + author** ✅ |
| `Template20Card` | Template20 | 3 covers + friend profile images (`cardData.length===3`) |
| `Template21Card` | Template21 | covers + profiles (2nd variant) |
| `Template26Card` | Template26 | text/link card |
| `Template49Card` | Template49 | store card: category chips + 5 covers/page |
| no match | — | `LoadConstNull` → card renders nothing |

The strings `Template20BookCover` / `Template18BookCover` are **style keys** in `SideKickTemplateStyles`
(lower-case `template20BookCover`, `template18BookCover`, `template18FirstBookCover`); they are not
`Template` values. That was the source of the earlier "no book templates" error.

## 2. Best candidate `Template18Card` — exact field reads
`isDataValid(cardItem)` (172944–173010) requires all of (strict `!== undefined`):
`cardItem.title`, `cardItem.cardData`, `cardItem.titleActionsUrl`, `cardItem.templateId`.
Render (`parseImages`, 172900–173230) additionally needs:
- `cardItem.campaignId` … only used to build `testID`
- `cardItem.itemsCount` … loop bound; absent/0 → **zero tiles** (must be ≥1)
- per tile `cardItem.cardData[i]`: `.asin`, `.asinType`, `.asinBadgeType`, `.imagePath`, `.booktitle`, `.author`
`cardData[i].booktitle` is **lower-case** (not `Title`); tile component = `BadgeableSideKickCover`
→ `BadgeableImageSidekick`: `source:{uri: 'file://' + item.imagePath}`, title = 2 lines bold, author = 1 line
(if `author` is null the author Text is skipped). Card height 230 dp, `pageSize = 5`, horizontal scroll.

`TemplateFromYourLibraryCard` (if you must use it): `cardItem.libraryItems.libraryItems[]` +
`cardItem.libraryCount`; each item: `cover_image_path`, `title`, `author`, `type`, `badges`, `uuid`
(`uri = 'file://' + cover_image_path`). It paints **cover+badges only** — title is only an accessibility label,
author is used by actions, no caption text — and `componentDidUpdate` can call `LibraryDataProvider`.

## 3. Grid or list?
Home is a **vertical list of full-width cards**, not a grid: `_renderHomeCards` (147540–147614) maps
`cardList` into a `Fragment` inside one `View{key:'paddedView', height:maxPageHeightDimension}`.
No `numColumns` / `cardsPerRow` / `columnWrapperStyle` anywhere on the home path. Each card scrolls
horizontally by itself (Template18: 5 tiles/page).
Columns exist only in the **Library view**: `itemsPerRow: 4` (landscape) / `3` (portrait) with
`pageSize 12/9` (177244–177256), `LibraryTemplateStyles.libraryGridBookCover` = 140×216 dp (166480).
Those items come from `NativeModules.LibraryDataProvider.GetLibraryData`, not from `HomeLoad`, so a true
cover grid cannot be produced by a HomeLoad payload. Closest = Template18 (or 49) tile row, and it does
depend on item fields only for content, not for column count.

## 4. FINAL minimal card (one real book, pasted as JSON string in C)
```json
{"cards":[{"CardId":"11111111-2222-3333-4444-555555555555","Template":"Template18Card","CardData":{"title":"From Your Library","templateId":"Template18","titleActionsUrl":"","campaignId":"l11","itemsCount":1,"cardData":[{"asin":"B07VCVXPT","asinType":"EBOK","asinBadgeType":"","imagePath":"/mnt/us/system/thumbnails/thumbnail_B07VCVXPT_EBOK_portrait.jpg","booktitle":"Kindle User's Guide, 17th Edition","author":"Amazon"}]}}]}
```
**URI form:** pass the **bare absolute path, no scheme** — the JS does `'file://' + imagePath`
(`format_cover_image_source`, 154975; `BadgeableImageSidekick`, 167230), producing
`file:///mnt/us/system/thumbnails/thumbnail_B07VCVXPT_EBOK_portrait.jpg` (three slashes).
Do **not** put `file:///…` in the payload for Template18 — you would get `file://file:///mnt/…`.
(OOBE's `CardImagePath` is different: it is used verbatim as `uri`, so there you must pass `file:///…`.)

## 5. Anything else needed (`sections` / `visibleCategories` / `categoryList`)?
No. `_parseHomeLoadData` (Fn#4276) reads only `event.cards` (non-empty array) → `state.cardList`.
`sections`, `visibleCategories`, `categoryList`, `GenreList` belong to the Library/store views and are
not consulted by the home card list. One card = one row; emit one `Template18Card` per book if you want
one tile per row.
