#!/usr/bin/env python3
"""Draws the application icon and writes src/app/app.ico (16, 24, 32, 48 and 256 px).

The artwork is original and drawn here from primitives (no stock art, no fonts): a glossy blue
rounded tile in the style of Windows 7 utility icons, a white heartbeat line (a "check-up") and a
green badge with a check mark. Every size is rendered from the same description at 8x and
reduced with a high-quality filter; the small sizes use a simplified variant (no gloss, heavier
strokes) so they stay legible. Requires Pillow:  python3 tools/make_icon.py [output.ico]
"""
import io
import struct
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

SIZES = (16, 24, 32, 48, 256)
SCALE = 8


def lerp(a, b, t):
    return tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))


def rounded_mask(size, radius):
    m = Image.new("L", (size, size), 0)
    ImageDraw.Draw(m).rounded_rectangle((0, 0, size - 1, size - 1), radius, fill=255)
    return m


def render(px):
    n = px * SCALE
    simple = px <= 24
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))

    # Tile: vertical gradient, deep blue at the bottom, lighter at the top.
    margin = int(n * 0.04)
    inner = n - 2 * margin
    top, bottom = (92, 170, 235), (18, 74, 150)
    tile = Image.new("RGBA", (inner, inner))
    d = ImageDraw.Draw(tile)
    for y in range(inner):
        d.line((0, y, inner, y), fill=lerp(top, bottom, y / (inner - 1)) + (255,))
    mask = rounded_mask(inner, int(inner * 0.20))
    img.paste(tile, (margin, margin), mask)

    # Thin dark border and light inner edge, as on Aero-era icons.
    border = Image.new("RGBA", (inner, inner), (0, 0, 0, 0))
    bd = ImageDraw.Draw(border)
    w = max(2, n // 64)
    bd.rounded_rectangle((0, 0, inner - 1, inner - 1), int(inner * 0.20), outline=(8, 40, 90, 255), width=w)
    bd.rounded_rectangle((w, w, inner - 1 - w, inner - 1 - w), int(inner * 0.20) - w, outline=(190, 225, 250, 150), width=max(1, w // 2))
    img.alpha_composite(border, (margin, margin))

    if not simple:  # Glass highlight on the upper half.
        gloss = Image.new("RGBA", (inner, inner), (0, 0, 0, 0))
        gd = ImageDraw.Draw(gloss)
        gd.ellipse((-inner * 0.25, -inner * 0.85, inner * 1.25, inner * 0.52), fill=(255, 255, 255, 70))
        gloss.putalpha(ImageChops.multiply(gloss.getchannel("A"), mask))
        img.alpha_composite(gloss, (margin, margin))

    # Heartbeat line.
    pts = [(0.12, 0.52), (0.30, 0.52), (0.38, 0.34), (0.47, 0.70), (0.55, 0.22), (0.62, 0.52), (0.88, 0.52)]
    pts = [(int(n * x), int(n * y)) for x, y in pts]
    stroke = int(n * (0.095 if simple else 0.07))
    line = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    ld = ImageDraw.Draw(line)
    ld.line(pts, fill=(255, 255, 255, 255), width=stroke, joint="curve")
    for p in (pts[0], pts[-1]):
        r = stroke // 2
        ld.ellipse((p[0] - r, p[1] - r, p[0] + r, p[1] + r), fill=(255, 255, 255, 255))
    shadow = line.filter(ImageFilter.GaussianBlur(n * 0.012)).point(lambda v: v * 0.5 if v else 0)
    shadow = Image.merge("RGBA", (Image.new("L", (n, n), 0),) * 3 + (shadow.getchannel("A"),))
    img.alpha_composite(shadow, (0, int(n * 0.012)))
    img.alpha_composite(line)

    # Green badge with a check mark, bottom right.
    r = int(n * (0.25 if simple else 0.21))
    cx, cy = int(n * 0.74), int(n * 0.74)
    badge = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    bdw = ImageDraw.Draw(badge)
    bdw.ellipse((cx - r - w, cy - r - w, cx + r + w, cy + r + w), fill=(255, 255, 255, 255))
    for i in range(2 * r):
        bdw.line((cx - r, cy - r + i, cx + r, cy - r + i), fill=lerp((120, 214, 98), (30, 148, 52), i / (2 * r - 1)) + (255,))
    clip = Image.new("L", (n, n), 0)
    ImageDraw.Draw(clip).ellipse((cx - r, cy - r, cx + r, cy + r), fill=255)
    ring = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    ring.paste(badge, (0, 0), clip)
    base = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    ImageDraw.Draw(base).ellipse((cx - r - w, cy - r - w, cx + r + w, cy + r + w), fill=(255, 255, 255, 255))
    base.alpha_composite(ring)
    img.alpha_composite(base)
    ck = ImageDraw.Draw(img)
    cw = max(2, int(r * 0.30))
    check = [(cx - r * 0.50, cy + r * 0.02), (cx - r * 0.12, cy + r * 0.42), (cx + r * 0.52, cy - r * 0.38)]
    ck.line([(int(x), int(y)) for x, y in check], fill=(255, 255, 255, 255), width=cw, joint="curve")
    for x, y in (check[0], check[2]):
        ck.ellipse((x - cw / 2, y - cw / 2, x + cw / 2, y + cw / 2), fill=(255, 255, 255, 255))

    return img.resize((px, px), Image.LANCZOS)


def dib(img):
    """32-bit BGRA DIB for an ICO entry (bottom-up rows, AND mask all zero: alpha does the work)."""
    w, h = img.size
    px = img.load()
    rows = bytearray()
    for y in range(h - 1, -1, -1):
        for x in range(w):
            r, g, b, a = px[x, y]
            rows += bytes((b, g, r, a))
    mask_row = ((w + 31) // 32) * 4
    header = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, len(rows) + mask_row * h, 0, 0, 0, 0)
    return header + bytes(rows) + bytes(mask_row * h)


def write_ico(path):
    entries = []
    for s in SIZES:
        img = render(s)
        if s >= 256:
            buf = io.BytesIO()
            img.save(buf, "PNG", optimize=True)
            entries.append((s, buf.getvalue()))
        else:
            entries.append((s, dib(img)))
    out = bytearray(struct.pack("<HHH", 0, 1, len(entries)))
    offset = 6 + 16 * len(entries)
    for s, data in entries:
        out += struct.pack("<BBBBHHII", 0 if s >= 256 else s, 0 if s >= 256 else s, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    for _, data in entries:
        out += data
    with open(path, "wb") as f:
        f.write(out)
    return len(out)


if __name__ == "__main__":
    target = sys.argv[1] if len(sys.argv) > 1 else "src/app/app.ico"
    print(f"wrote {target} ({write_ico(target)} bytes, sizes {SIZES})")
    render(256).save("/tmp/icon-256.png")
    for s in (16, 32, 48):
        render(s).resize((s * 8, s * 8), Image.NEAREST).save(f"/tmp/icon-{s}-x8.png")
