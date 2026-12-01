# L3 — `_cardTemplateFactory` accepted templates + minimal paint card
Src: `redeploy/kpp/app/KPPMainApp/js/KPPMainApp.js.hbc` (original, Hermes v76); `/tmp/opencode/orig.disasm`.
Fn#4287 @0xc67f6 (1359 B), ALL_CARDS_NAME @0xc81b4 (Fn#4337).

## 1. Dispatch key and accepted values (V)
- Reads **`card.Template`** (string id 3547, capital T) at `0x03`. No other key.
- Each case compares against **`ALL_CARDS_NAME.<Name>`**, and the table initialises every key to its own
  literal string (`PutById obj, LoadConstString(sameId)`), so `Template` must be exactly one of the 15
  literals below. No match → `LoadConstNull; Ret` (0x150) → `_renderHomeCards` yields `null` → blank body.
| `card.Template` value | React component (element) | createElement props |
|---|---|---|
| `TemplateWelcomeUnregisteredCard` | `TemplateWelcomeUnregistered` | key, uiMode, cardItem |
| `TemplateOOBECard` | `TemplateOOBE` | key, uiMode, cardItem |
| `TemplateFromYourLibraryCard` | `TemplateLibrary` | key, uiMode, cardItem, navigation (**needs LibraryDataProvider — avoid**) |
| `Template2Card` | `Template2` | key, uiMode, cardItem |
| `Template5Card` | `Template5` | key, uiMode, cardItem |
| `Template9Card` | `Template9` | key, uiMode, cardItem |
| `Template12Card` | `Template12` | key, uiMode, cardItem |
| `Template13Card` | `Template13` | key, uiMode, cardItem |
| `Template14Card` | `Template14` | key, uiMode, cardItem |
| `Template17Card` | `Template17` | key, uiMode, cardItem |
| `Template18Card` | `Template18` | key, uiMode, cardItem |
| `Template20Card` | `Template20` | key, uiMode, cardItem |
| `Template21Card` | `Template21` | key, uiMode, cardItem |
| `Template26Card` | `Template26` | key, uiMode, cardItem |
| `Template49Card` | `Template49` | key, uiMode, cardItem |

Note: `TemplateTitleButtonShowlerCard` is in the string table but **not** in this switch; `TemplateBookCard` /
`TemplateCollectionCard` / `TemplateStoreCard` do **not** exist in this bundle.
## 2. Chosen: `TemplateOOBECard` (pure RN, no optional native module)
`_renderHomeCards` map reads **`card.CardId`** (React `key`) and passes **`card.CardData`** as `cardItem`.
`TemplateOOBE._isDataValid` (Fn#4374) requires all of (strict `!== undefined`), and `CardButtons.length>0`:

| field (verbatim) | where | required |
|---|---|---|
| `CardId` | card | yes (React key; must not start with `Sidekick-`) |
| `Template` | card | yes (`"TemplateOOBECard"`) |
| `CardData` | card | yes (object) |
| `CardTitle` | CardData | yes (also rendered as Text) |
| `CardDescription` | CardData | yes (also rendered as Text) |
| `CardImagePath` | CardData | yes (non-empty; becomes `Image source.uri`) |
| `CardButtons` | CardData | yes (non-empty array) |
| `ButtonName` | CardButtons[i] | yes |

OOBE render (Fn#4383) reads nothing else. `_oobeButtonsOnPress` (Fn#4375) only `setState`s — no navigation,
no `ActionExecutor`. No `Eink`, `LibraryBookDataProvider`, `UIDataProvider` on this path.

## 3. Image / button / native requirements
- **Image:** JS does no scheme validation/resolution; it only passes `source:{uri: CardData.CardImagePath}`.
  Any non-empty string satisfies `_isDataValid`, and the Text siblings paint even if the image fails to decode.
  Use an `app://` path (app asset scheme) or an existing `file://` path; `https://` also passes through.
- **Buttons:** `ButtonName` is only collected/compared (`"Open"` is a harmless no-op). No handler needed.
- **Native:** none. `SidekickDataProvider.MarkImpression` is only hit when `CardId` contains `Sidekick-`.

## 4. FINAL MINIMAL CARD (paste into a C string; escape the quotes)
```json
{"cards":[{"CardId":"l3-test-1","Template":"TemplateOOBECard","CardData":{"CardTitle":"L3 TEST","CardDescription":"home-load ok","CardImagePath":"app://com.lab126.store/oobe.png","CardButtons":[{"ButtonName":"Open"}]}}]}
```

If still blank: missing `card.Template`, missing `CardImagePath`, or empty `CardButtons` — all silently → `null`.
