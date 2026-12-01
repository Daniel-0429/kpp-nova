# PLAN_covers.md — Procedural covers: design rationale + RN integration (T3)

Status: prototype complete. Deliverables:
- `tools/gen_covers.py` — standalone Python 3, stdlib-only generator (PIL optional, SVG fallback)
- `reports/covers.json` — schema `kpp.covers/1`, one entry per book
- `reports/covers_preview.png` — 600×900-per-cover montage, 10 samples incl. CJK titles

## 1. Design rationale

The complaint about the stock Kindle home is real covers: low-res scans, inconsistent
typography, OCR-gray junk from sideloaded files (e.g. `mmexport1795246831971`). We replace
all covers with generated ones — deterministic, minimal, "Penguin paperback" style:

- **White field, thin double frame** — reads as "book" instantly on e-ink; no large dark
  areas (dark fills ghost/dither on 16-gray panels).
- **One tinted geometric motif block** (upper ~30%): circle / diagonals / bands / half-arc,
  selected by `sha256(title)[2]`. Pure geometry — no images, so it renders crisp at any
  resolution and costs nothing in bandwidth.
- **Serif title, auto-wrapped and auto-sized** (52px ≤28 chars, else 40px, max 6 lines),
  author below a short rule at the bottom. Generous whitespace — classy, not busy.
- **CJK handled first-class**: the title is split on spaces but hard-broken by *measured*
  width (PIL `textlength`), so `认知天性 (彼得·C·布朗 …)` wraps cleanly. Any string with
  CJK chars switches the font per-line/per-string to Noto Sans CJK SC — this must be
  matched device-side (see §4).
- Junk titles like `mmexport1795246831971` still get a handsome cover — that's the point.

### Colors vs. e-ink

- Hue comes from a **curated 12-hue palette** (`PALETTE`, indexed by `sha256(title)[0]`),
  not raw hash % 360: raw hashing produced clusters of near-identical greens. Fixed
  S≈0.42, L≈0.62 (muted, print-like).
- The K7 panel is grayscale, so hue is effectively invisible on-device. It's kept in the
  schema for phone/desktop thumbnails and future color devices.
- What actually matters on-device is **`gray_level`**: `sha256(title)[1] % 8`, rendered as
  one of 8 gray values (`255 * (1 - 0.85*(7-g)/7)`) applied to the motif block in the
  e-ink PNG variant. 8 steps ≈ the panel's usable ramp; adjacent levels stay distinguishable
  and nothing approaches dithering territory. Covers are validated grayscale-first.

## 2. JSON schema (kpp.covers/1)

```json
{
  "schema": "kpp.covers/1",
  "covers": [
    {
      "uuid": "renzhi-tianxing",        // = p_uuid from cc.db Entries
      "title": "认知天性 (…)",           // j_titles[0].display
      "author": "彼得·C·布朗",           // j_credits[0].name.display ("" if empty)
      "hue": 300,                        // degrees, curated palette
      "gray_level": 7,                   // 0..7, e-ink gray step
      "motif": "diagonal"                // circle | diagonal | bands | arc
    }
  ]
}
```

Schema is intentionally flat and additive; the RN side only ever consumes
`uuid` + the cover URI, so later fields can be added without compat breaks.

## 3. Device-side flow (S2′)

1. A shell/python script on the Kindle dumps
   `SELECT p_uuid, j_titles, j_credits FROM Entries WHERE p_type='Entry:Item'` from
   `/var/local/cc.db` and maps to the schema above (take `[0]` of each JSON array;
   author may be empty).
2. The same script (or `gen_covers.py` pushed to device — it's stdlib-only) renders
   **once per book** into `/mnt/us/kpp/covers/<uuid>.png` at 600×900 (2× the ~300×450
   home slot → crisp on the 167-ppi panel, cheap dithering). Regenerate only when the
   uuid set changes.
3. `GetCards` returns card JSON with e.g.
   `"cover": {"uri": "file:///mnt/us/kpp/covers/<uuid>.png", "w": 600, "h": 900}`.
   The RN `<Image>` in the home grid points `source` at that URI; missing file →
   render a fallback flat card client-side (title-only, same frame style).

## 4. Fonts on device

- The preview PNG used **DejaVu Serif** (latin) + **Noto Sans CJK SC Light**
  (`/usr/share/fonts/noto-cjk/NotoSansCJK-Light.ttc`) — both present on the dev box,
  so CJK rendered correctly with no tofu.
- The K7 ships CJK fonts for the reader (check `/usr/share/fonts`/`/mnt/us/fonts` during
  S2′; likely a Noto CJK or WenQuanYi ttc). The device-side renderer must resolve fonts in
  this order: CJK-capable ttc when the string contains any char > U+2E7F, else the serif;
  final fallback DejaVu. If no CJK font existed, the design still degrades acceptably
  (boxes are at least deterministic), but at least one is expected on-device.

## 5. RN integration notes (later phase)

- Covers are **pre-rendered PNGs, not runtime-drawn** — RN/JS on K7 has no fast canvas;
  `file://` URIs are the same mechanism used elsewhere in the prototype UI.
- Grid slot aspect ratio 2:3; `resizeMethod="cover"` with a white background avoids
  letterbox flicker on e-ink refreshes.
- `hue`/`motif` are unused on-device today but let us re-render or theme without re-reading
  `cc.db` (the JSON is the single source of truth).
