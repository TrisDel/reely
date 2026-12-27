#!/usr/bin/env python3
"""reely's tiles, in layers like a TV's app icons: a background in two
colours with light falling on it from the top left, a drawing that stands
off it on a soft shadow and has a little volume, and a light upper edge.

    pip install cairosvg pillow
    python3 tools/tile.py TOP BOTTOM drawing.svg out.png          one tile
    python3 tools/tile.py --all icons/src icons/wide              every tile in tiles.json
    python3 tools/tile.py --sheet icons/wide sheet.png            side by side

The drawing is an SVG with viewBox="0 0 1040 640" and nothing behind it, in
the middle (about 300 to 740 across, 110 to 530 down), mostly white, with
the tile's own colour for details. An SVG that starts with <!-- full -->
brings its own background (a tile in two halves, say); the light, the
shadow and the edge still come from here.
"""
import io
import json
import sys
from pathlib import Path

import cairosvg
from PIL import Image, ImageChops, ImageDraw, ImageFilter

W, H, R = 1040, 640, 132
HEAD = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}">'


def svg(text):
    return Image.open(io.BytesIO(cairosvg.svg2png(text.encode(), output_width=W, output_height=H))).convert("RGBA")


def tile(top, bottom, drawing):
    text = Path(drawing).read_text()
    full = text.lstrip().startswith("<!-- full -->")
    if full:
        # Its own background: the drawing's lowest layer is the tile.
        back = svg(text.replace("<!--front-->", "<!--").replace("<!--/front-->", "-->"))
        front = svg(text.replace("<!--back-->", "<!--").replace("<!--/back-->", "-->"))
    else:
        back = svg(f'{HEAD}<defs><linearGradient id="g" x1="0" y1="0" x2=".35" y2="1"><stop offset="0" stop-color="#{top}"/>'
                   f'<stop offset="1" stop-color="#{bottom}"/></linearGradient></defs><rect width="{W}" height="{H}" fill="url(#g)"/></svg>')
        front = svg(text)
    # Light from the top left, and a little deeper at the bottom.
    light = svg(f'{HEAD}<defs><radialGradient id="l" cx=".28" cy="0" r="1.05"><stop offset="0" stop-color="#fff" stop-opacity=".22"/>'
                f'<stop offset=".55" stop-color="#fff" stop-opacity="0"/></radialGradient>'
                f'<linearGradient id="d" x1="0" y1="0" x2="0" y2="1"><stop offset=".55" stop-color="#000" stop-opacity="0"/>'
                f'<stop offset="1" stop-color="#000" stop-opacity=".22"/></linearGradient></defs>'
                f'<rect width="{W}" height="{H}" fill="url(#l)"/><rect width="{W}" height="{H}" fill="url(#d)"/></svg>')
    img = Image.alpha_composite(back, light)
    # The drawing on two shadows: a wide soft one, and a close one where it nearly touches.
    a = front.getchannel("A")
    for alpha, down, blur in ((0.42, 26, 26), (0.30, 7, 6)):
        s = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        s.putalpha(a.point(lambda v, k=alpha: int(v * k)))
        img = Image.alpha_composite(img, s.transform((W, H), Image.AFFINE, (1, 0, 0, 0, 1, -down)).filter(ImageFilter.GaussianBlur(blur)))
    # Volume: the drawing a touch darker at its foot, with light on its upper part.
    shade = svg(f'{HEAD}<defs><linearGradient id="v" x1="0" y1="0" x2="0" y2="1"><stop offset=".2" stop-color="#fff"/>'
                f'<stop offset=".85" stop-color="#dcdde3"/></linearGradient></defs><rect width="{W}" height="{H}" fill="url(#v)"/></svg>')
    lit = ImageChops.multiply(front.convert("RGB"), shade.convert("RGB")).convert("RGBA")
    lit.putalpha(a)
    img = Image.alpha_composite(img, lit)
    # The upper half of the glass catches the light; a thin bright edge.
    img = Image.alpha_composite(img, svg(
        f'{HEAD}<defs><linearGradient id="t" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity=".16"/>'
        f'<stop offset=".55" stop-color="#fff" stop-opacity="0"/></linearGradient>'
        f'<linearGradient id="e" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity=".34"/>'
        f'<stop offset=".5" stop-color="#fff" stop-opacity=".08"/><stop offset="1" stop-color="#fff" stop-opacity=".04"/></linearGradient></defs>'
        f'<rect width="{W}" height="{H}" fill="url(#t)"/>'
        f'<rect x="2.5" y="2.5" width="{W - 5}" height="{H - 5}" rx="{R - 2}" fill="none" stroke="url(#e)" stroke-width="5"/></svg>'))
    img.putalpha(svg(f'{HEAD}<rect width="{W}" height="{H}" rx="{R}" fill="#fff"/></svg>').getchannel("A"))
    return img


def sheet(paths):
    rows = (len(paths) + 5) // 6
    out = Image.new("RGB", (40 + 6 * 300, 40 + rows * 230), "#0b0c0f")
    draw = ImageDraw.Draw(out)
    for i, path in enumerate(paths):
        x, y = 40 + i % 6 * 300, 40 + i // 6 * 230
        small = Image.open(path).convert("RGBA").resize((260, 160), Image.LANCZOS)
        out.paste(small, (x, y), small)
        draw.text((x + 130, y + 184), Path(path).stem if Path(path).stem != "icon" else Path(path).parent.name, fill="#f2f2f4", anchor="mm", font_size=22)
    return out


if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) == 3 and a[0] == "--sheet":
        p = Path(a[1])
        sheet(sorted(p.glob("*.png")) or sorted(p.glob("*/icon.png"))).save(a[2])
    elif len(a) == 3 and a[0] == "--all":
        src, out = Path(a[1]), Path(a[2])
        for name, (top, bottom, *where) in json.loads((src / "tiles.json").read_text()).items():
            target = out / (where[0] if where else f"{name}.png")
            target.parent.mkdir(parents=True, exist_ok=True)
            tile(top, bottom, src / f"{name}.svg").save(target, optimize=False)
            print(target)
    elif len(a) == 4:
        tile(a[0], a[1], a[2]).save(a[3])
    else:
        print(__doc__)
        sys.exit(1)
