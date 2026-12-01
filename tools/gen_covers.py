#!/usr/bin/env python3
"""Procedural book-cover generator for the K7 React UI home (T3).

Design goals:
- Clean, minimal "Penguin paperback" aesthetic that reads well on a
  6" 167-ppi e-ink display (grayscale-first, high contrast, thin rules).
- Deterministic: same title -> same hue / gray level / motif, always.
- Stdlib only; PIL is used for the raster preview if available, otherwise
  a pure-SVG preview is written instead.

Outputs (into reports/):
  covers.json        uuid -> {title, author, hue, gray_level, motif, ...}
  covers_preview.png 600px grid montage (raster, with real CJK if found)
  covers_preview.svg fallback montage when PIL is missing

Usage:
  python3 tools/gen_covers.py [input.json]
  input.json: list of {"uuid":..., "title":..., "author":...} (uuid optional).
  Without an argument the embedded sample rows from the device db are used.

Schema note: this JSON is the single source of truth for the device-side
pre-render step (S2'): a script on the Kindle renders
/mnt/us/kpp/covers/<uuid>.png for each entry and GetCards points imageSrc
at the matching file:// URI. See reports/PLAN_covers.md.
"""

import hashlib
import json
import math
import os
import sys

# ---------------------------------------------------------------- config ---

COVER_W, COVER_H = 600, 900          # design resolution (2x of ~300x450)
GRID_COLS = 4                        # preview montage columns
MONTAGE_COVER = 300                  # per-cover size in montage

SAMPLES = [
    {"uuid": "ku-guide-17",  "title": "Kindle User's Guide, 17th Edition", "author": "Amazon"},
    {"uuid": "renzhi-tianxing", "title": "认知天性 (彼得·C·布朗 亨利·L·罗迪格三世 马克·A·麦克丹尼尔 著)", "author": "彼得·C·布朗"},
    {"uuid": "mmexport-1795246831971", "title": "mmexport1795246831971", "author": "Unknown"},
    {"uuid": "oxford-dict",  "title": "Oxford Dictionary of English", "author": "Oxford"},
    {"uuid": "sample-5", "title": "The Design of Everyday Things", "author": "Donald A. Norman"},
    {"uuid": "sample-6", "title": "三体", "author": "刘慈欣"},
    {"uuid": "sample-7", "title": "Thinking, Fast and Slow", "author": "Daniel Kahneman"},
    {"uuid": "sample-8", "title": "A Brief History of Time", "author": "Stephen Hawking"},
    {"uuid": "sample-9", "title": "人类简史：从动物到上帝", "author": "尤瓦尔·赫拉利"},
    {"uuid": "sample-10", "title": "Zen and the Art of Motorcycle Maintenance", "author": "Robert M. Pirsig"},
]

MOTIFS = ("circle", "diagonal", "bands", "arc")

CJK_FONT_CANDIDATES = [
    "/usr/share/fonts/noto-cjk/NotoSansCJK-Light.ttc",
    "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
]

LATIN_FONT_CANDIDATES = [
    "/usr/share/fonts/dejavu/DejaVuSerif.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf",
    "/usr/share/fonts/dejavu/DejaVuSerif-Bold.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSerif-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
]

# ------------------------------------------------------------- derivation ---


def hash_hex(s: str) -> bytes:
    return hashlib.sha256(s.encode("utf-8")).digest()


# Curated palette: 12 tasteful, muted hues (Penguin/Two Rivers press feel).
# E-ink never shows these directly; they matter for app UI thumbnails and for
# choosing *distinct* gray levels on grayscale e-ink.
PALETTE = [12, 36, 62, 95, 130, 162, 192, 210, 240, 268, 300, 335]


def derive(title: str) -> dict:
    """Stable visual identity from the title alone."""
    h = hash_hex(title)
    hue = PALETTE[h[0] % len(PALETTE)]     # curated hue index (H in degrees)
    gray = h[1] % 8                        # 8-level e-ink gray, 0=black
    motif = MOTIFS[h[2] % len(MOTIFS)]
    return {"hue": hue, "gray_level": gray, "motif": motif}


def build_entry(e: dict) -> dict:
    title = e["title"]
    author = e.get("author", "") or ""
    d = derive(title)
    return {
        "uuid": e.get("uuid") or hash_hex(title).hex()[:16],
        "title": title,
        "author": author,
        "hue": d["hue"],
        "gray_level": d["gray_level"],
        "motif": d["motif"],
    }


# ------------------------------------------------------------- svg cover ---


def hsv_to_rgb(h, s, v):
    c = v * s
    x = c * (1 - abs((h / 60) % 2 - 1))
    m = v - c
    r, g, b = (
        (c, x, 0) if h < 60 else
        (x, c, 0) if h < 120 else
        (0, c, x) if h < 180 else
        (0, x, c) if h < 240 else
        (x, 0, c) if h < 300 else
        (c, 0, x)
    )
    return (round((r + m) * 255), round((g + m) * 255), round((b + m) * 255))


def esc(s):
    return (s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;"))


def cover_svg(entry, w=COVER_W, h=COVER_H):
    """Minimal, classy cover. Ink-on-paper: white field, one tinted band
    region carrying the hashed motif, thin double frame, serif type."""
    hue, gray = entry["hue"], entry["gray_level"]
    r, g, b = hsv_to_rgb(hue, 0.42, 0.62)
    tint = f"rgb({r},{g},{b})"
    # e-ink gray ramp: 8 levels mapped to 0..~85% black
    grayv = round(255 * (1 - 0.85 * (7 - gray) / 7))
    parts = []
    parts.append(f'<rect width="{w}" height="{h}" fill="#ffffff"/>')
    # motif region: generous whitespace below, art block in upper half
    ax0, ay0, aw, ah = w * 0.12, h * 0.10, w * 0.76, h * 0.30
    m = entry["motif"]
    if m == "circle":
        parts.append(f'<circle cx="{ax0+aw/2}" cy="{ay0+ah/2}" r="{ah/2}" fill="{tint}"/>')
        parts.append(f'<circle cx="{ax0+aw/2}" cy="{ay0+ah/2}" r="{ah/3.4}" fill="#ffffff"/>')
    elif m == "diagonal":
        n = 6
        for i in range(n):
            x = ax0 + aw * i / n
            parts.append(f'<line x1="{x:.0f}" y1="{ay0+ah}" x2="{x+ah:.0f}" y2="{ay0}" '
                         f'stroke="{tint}" stroke-width="{aw/n*0.35:.0f}"/>')
    elif m == "bands":
        n = 5
        for i in range(n):
            bh = ah / (2 * n - 1)
            parts.append(f'<rect x="{ax0:.0f}" y="{ay0 + 2*i*bh:.0f}" width="{aw:.0f}" height="{bh:.0f}" fill="{tint}"/>')
    else:  # arc: half-rings clipped to the motif block (open side down)
        cx, cy = ax0 + aw / 2, ay0 + ah
        for rr in (ah * 0.95, ah * 0.65, ah * 0.35):
            parts.append(f'<path d="M {cx-rr:.0f} {cy:.0f} A {rr:.0f} {rr:.0f} 0 0 1 {cx+rr:.0f} {cy:.0f}" '
                         f'fill="none" stroke="{tint}" stroke-width="{ah*0.10:.0f}"/>')
        parts.append(f'<line x1="{ax0}" y1="{cy:.0f}" x2="{ax0+aw}" y2="{cy:.0f}" stroke="{tint}" stroke-width="6"/>')
    # thin double frame
    parts.append(f'<rect x="18" y="18" width="{w-36}" height="{h-36}" fill="none" stroke="#222" stroke-width="4"/>')
    parts.append(f'<rect x="30" y="30" width="{w-60}" height="{h-60}" fill="none" stroke="#222" stroke-width="1.5"/>')
    # title: wrapped manually, auto-sized by length
    lines = wrap_text(entry["title"], 22 if len(entry["title"]) <= 28 else 16)
    size = 52 if len(entry["title"]) <= 28 else 40
    ty = h * 0.52
    lh = size * 1.35
    for line in lines[:6]:
        parts.append(f'<text x="{w/2}" y="{ty:.0f}" font-family="Georgia, \'Noto Serif CJK SC\', serif" '
                     f'font-size="{size}" fill="#111" text-anchor="middle">{esc(line)}</text>')
        ty += lh
    # rule + author at bottom
    ay = h - 170
    parts.append(f'<line x1="{w*0.30:.0f}" y1="{ay}" x2="{w*0.70:.0f}" y2="{ay}" stroke="#222" stroke-width="2"/>')
    if entry["author"]:
        parts.append(f'<text x="{w/2}" y="{ay+52}" font-family="Georgia, \'Noto Sans CJK SC\', sans-serif" '
                     f'font-size="34" fill="#333" text-anchor="middle">{esc(entry["author"])}</text>')
    return "\n".join(parts), grayv


def wrap_text(text, max_chars):
    """Char-count wrap; CJK chars count double since they're full-width."""
    words, lines, cur = [], [], ""
    for word in text.split(" "):
        w = word if any(ord(c) > 0x2E7F for c in word) else word
        if cur and _len(cur + " " + w) > max_chars:
            lines.append(cur)
            cur = w
        else:
            cur = (cur + " " + w).strip()
    if cur:
        lines.append(cur)
    return lines or [text]


def _len(s):
    return sum(2 if ord(c) > 0x2E7F else 1 for c in s)


# ----------------------------------------------------------- PIL preview ---


def load_fonts():
    from PIL import ImageFont
    serif = cjk = None
    for p in LATIN_FONT_CANDIDATES:
        if os.path.exists(p):
            serif = p
            break
    for p in CJK_FONT_CANDIDATES:
        if os.path.exists(p):
            cjk = p
            break
    return serif, cjk


def _fits(draw, text, path, size, maxw):
    from PIL import ImageFont
    f = ImageFont.truetype(path, size)
    return draw.textlength(text, font=f) <= maxw, f


def render_cover_png(entry, serif, cjk, size=(COVER_W, COVER_H)):
    """Rasterize one cover. Same layout as the SVG; motif drawn with PIL.
    Uses the CJK font when the text contains CJK, else the serif."""
    from PIL import Image, ImageDraw, ImageFont
    W, H = size
    scale = W / COVER_W
    img = Image.new("RGB", (W, H), "#ffffff")
    d = ImageDraw.Draw(img)
    hue, gray = entry["hue"], entry["gray_level"]
    tint = hsv_to_rgb(hue, 0.42, 0.62)
    grayv = round(255 * (1 - 0.85 * (7 - gray) / 7))

    def font_for(text, px):
        path = cjk if any(ord(c) > 0x2E7F for c in text) else serif
        if path is None:
            return None
        return ImageFont.truetype(path, int(px * scale))

    # motif block
    ax0, ay0, aw, ah = int(W * 0.12), int(H * 0.10), int(W * 0.76), int(H * 0.30)
    m = entry["motif"]
    if m == "circle":
        cx, cy, r = ax0 + aw // 2, ay0 + ah // 2, ah // 2
        d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=tint)
        d.ellipse([cx - r * 2 // 3, cy - r * 2 // 3, cx + r * 2 // 3, cy + r * 2 // 3], fill="#ffffff")
    elif m == "diagonal":
        step = aw // 6
        for i in range(6):
            x = ax0 + step * i
            d.line([(x, ay0 + ah), (x + ah, ay0)], fill=tint, width=int(step * 0.35))
    elif m == "bands":
        bh = ah // 9
        for i in range(5):
            d.rectangle([ax0, ay0 + 2 * i * bh, ax0 + aw, ay0 + 2 * i * bh + bh], fill=tint)
    else:
        cx, cy = ax0 + aw // 2, ay0 + ah
        for rr, wd in ((ah * 0.95, ah * 0.10), (ah * 0.65, ah * 0.10), (ah * 0.35, ah * 0.10)):
            # upper half-arc only (PIL pieslice with 180..360 = top semicircle), clipped to block
            d.arc([cx - rr, cy - rr, cx + rr, cy + rr], start=180, end=360,
                  fill=tint, width=max(2, int(wd * scale)))
        d.line([(ax0, cy), (ax0 + aw, cy)], fill=tint, width=max(2, int(6 * scale)))

    # title with measured auto-wrap (handles CJK widths correctly)
    maxw = W * 0.80
    size = 52 if len(entry["title"]) <= 28 else 40
    f = font_for(entry["title"], size)
    lines = []
    if f is not None:
        for word in entry["title"].split(" "):
            cand = (lines[-1] + " " + word) if lines else word
            if lines and d.textlength(cand, font=f) > maxw:
                lines.append(word)
            else:
                if lines:
                    lines[-1] = cand
                else:
                    lines.append(word)
        # hard-break overlong CJK runs
        fixed = []
        for ln in lines:
            while d.textlength(ln, font=f) > maxw:
                k = len(ln)
                while k > 1 and d.textlength(ln[:k], font=f) > maxw:
                    k -= 1
                fixed.append(ln[:k])
                ln = ln[k:]
            fixed.append(ln)
        lines = fixed[:6]

    ty = H * 0.52
    lh = size * 1.35 * scale
    for ln in lines:
        d.text((W / 2, ty), ln, font=f, fill="#111111", anchor="ma")
        ty += lh

    # rule + author
    ay = int(H - 170 * scale)
    d.line([(W * 0.30, ay), (W * 0.70, ay)], fill="#222222", width=max(1, int(2 * scale)))
    if entry["author"]:
        fa = font_for(entry["author"], 34) or font_for(entry["author"], 34)
        if fa is not None:
            # author may need shrink-to-fit
            while d.textlength(entry["author"], font=fa) > maxw and fa.size > 20 * scale:
                fa = ImageFont.truetype(fa.path, fa.size - 4)
            d.text((W / 2, ay + 30 * scale), entry["author"], font=fa, fill="#333333", anchor="ma")

    # frames
    d.rectangle([18 * scale, 18 * scale, W - 18 * scale, H - 18 * scale], outline="#222222", width=max(1, int(4 * scale)))
    d.rectangle([30 * scale, 30 * scale, W - 30 * scale, H - 30 * scale], outline="#222222", width=1)
    return img, grayv


def build_png_preview(entries, out_path):
    from PIL import Image
    serif, cjk = load_fonts()
    cell_w = MONTAGE_COVER
    cell_h = int(MONTAGE_COVER * COVER_H / COVER_W)
    pad = 12
    cols = GRID_COLS
    rows = math.ceil(len(entries) / cols)
    montage = Image.new("RGB", (cols * cell_w + pad * (cols + 1),
                                rows * cell_h + pad * (rows + 1)), "#e8e6e0")
    gray_notes = []
    for i, e in enumerate(entries):
        img, grayv = render_cover_png(e, serif, cjk)
        img = img.resize((cell_w, cell_h), Image.LANCZOS)
        cx = pad + (i % cols) * (cell_w + pad)
        cy = pad + (i // cols) * (cell_h + pad)
        montage.paste(img, (cx, cy))
        gray_notes.append({"uuid": e["uuid"], "gray_level": e["gray_level"], "gray_v": grayv})
    montage.save(out_path)
    return gray_notes


def build_svg_preview(entries, out_path):
    cw, ch = MONTAGE_COVER, int(MONTAGE_COVER * COVER_H / COVER_W)
    pad = 12
    cols = GRID_COLS
    rows = math.ceil(len(entries) / cols)
    W = cols * cw + pad * (cols + 1)
    H = rows * ch + pad * (rows + 1)
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">']
    out.append(f'<rect width="{W}" height="{H}" fill="#e8e6e0"/>')
    for i, e in enumerate(entries):
        cx = pad + (i % cols) * (cw + pad)
        cy = pad + (i // cols) * (ch + pad)
        inner, _ = cover_svg(e)
        out.append(f'<g transform="translate({cx},{cy}) scale({cw/COVER_W:.4f})">{inner}</g>')
    out.append("</svg>")
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(out))


# ------------------------------------------------------------------ main ---


def main():
    argv = sys.argv[1:]
    if argv:
        with open(argv[0], "r", encoding="utf-8") as f:
            raw = json.load(f)
        raw = raw if isinstance(raw, list) else raw.get("books", raw)
    else:
        raw = SAMPLES

    entries = [build_entry(e) for e in raw]

    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    rep = os.path.join(root, "reports")
    os.makedirs(rep, exist_ok=True)

    out = {
        "schema": "kpp.covers/1",
        "note": "uuid is p_uuid from cc.db Entries; hue/gray_level/motif are derived "
                "from sha256(title). Device-side S2' script renders each entry to "
                "/mnt/us/kpp/covers/<uuid>.png (8-level-gray e-ink version); GetCards "
                "points imageSrc at file:///mnt/us/kpp/covers/<uuid>.png.",
        "covers": entries,
    }
    covers_path = os.path.join(rep, "covers.json")
    with open(covers_path, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=2)

    try:
        from PIL import Image  # noqa: F401
        notes = build_png_preview(entries, os.path.join(rep, "covers_preview.png"))
        out_img = "covers_preview.png"
    except ImportError:
        build_svg_preview(entries, os.path.join(rep, "covers_preview.svg"))
        notes = [{"uuid": e["uuid"], "gray_level": e["gray_level"]} for e in entries]
        out_img = "covers_preview.svg"

    serif, cjk = load_fonts()
    print(f"wrote {covers_path} ({len(entries)} covers)")
    print(f"wrote reports/{out_img}")
    print(f"latin font: {serif or 'NONE (system default)'}")
    print(f"CJK font:   {cjk or 'NONE - preview will show tofu boxes; device renderer should ship/use Noto Sans CJK SC'}")
    for n in notes:
        print(f"  {n['uuid']:<20} hue={entries[[x['uuid'] for x in entries].index(n['uuid'])]['hue']:>3} "
              f"gray={n['gray_level']} motif={entries[[x['uuid'] for x in entries].index(n['uuid'])]['motif']}")


if __name__ == "__main__":
    main()
