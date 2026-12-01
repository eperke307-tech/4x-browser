#!/usr/bin/env python3
"""Generate clean, macOS Tahoe Liquid Glass '4X' browser icon assets (PNG, ICO, ICNS)."""

import io
import os
import struct
from PIL import Image, ImageDraw


def draw_sharp_4(d, s, fill):
    # Clean Swiss geometric '4' (left half of monogram)
    d.polygon([(112*s, 72*s), (128*s, 72*s), (128*s, 184*s), (112*s, 184*s)], fill=fill)
    d.polygon([(112*s, 72*s), (127*s, 72*s), (68*s, 150*s), (52*s, 150*s)], fill=fill)
    d.polygon([(52*s, 138*s), (138*s, 138*s), (138*s, 154*s), (52*s, 154*s)], fill=fill)


def draw_sharp_x(d, s, fill):
    # Clean Swiss geometric 'X' (right half of monogram, crisp Arctic blue)
    d.polygon([(142*s, 96*s), (160*s, 96*s), (206*s, 184*s), (188*s, 184*s)], fill=fill)
    d.polygon([(188*s, 96*s), (206*s, 96*s), (160*s, 184*s), (142*s, 184*s)], fill=fill)


def draw_tahoe_4x_master(size=512):
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    s = size / 256.0
    pad = int(12 * s)
    r = int(56 * s)

    # Frosted dark-obsidian Tahoe squircle base
    d.rounded_rectangle(
        [pad, pad, size - pad, size - pad],
        radius=r,
        fill=(14, 18, 28, 255),
    )

    # Subtle top glass specular band (Liquid Glass sheen, no cheesy neon)
    sheen = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    sd = ImageDraw.Draw(sheen)
    sd.rounded_rectangle(
        [pad + int(2*s), pad + int(2*s), size - pad - int(2*s), int(size * 0.48)],
        radius=r,
        fill=(255, 255, 255, 18),
    )
    mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(mask).rounded_rectangle(
        [pad, pad, size - pad, size - pad],
        radius=r,
        fill=255,
    )
    sheen_alpha = sheen.split()[3]
    from PIL import ImageChops
    sheen.putalpha(ImageChops.multiply(sheen_alpha, mask))
    img = Image.alpha_composite(img, sheen)

    # Crisp 1px-feel translucent glass border
    d = ImageDraw.Draw(img)
    d.rounded_rectangle(
        [pad, pad, size - pad, size - pad],
        radius=r,
        outline=(255, 255, 255, 58),
        width=max(2, int(4 * s)),
    )

    # Subtle inner shadow/accent line
    d.rounded_rectangle(
        [pad + int(4*s), pad + int(4*s), size - pad - int(4*s), size - pad - int(4*s)],
        radius=max(8, r - int(4*s)),
        outline=(125, 211, 252, 32),
        width=max(1, int(2 * s)),
    )

    # Minimalist geometric '4X' monogram
    draw_sharp_4(d, s, (244, 247, 252, 255))
    draw_sharp_x(d, s, (125, 211, 252, 255))

    return img


def build_icns(master, out_path):
    entries = []
    for chunk_type, px in [(b"ic07", 128), (b"ic08", 256)]:
        im = master.resize((px, px), Image.Resampling.LANCZOS)
        buf = io.BytesIO()
        im.save(buf, format="PNG", optimize=True)
        data = buf.getvalue()
        entries.append(chunk_type + struct.pack(">I", 8 + len(data)) + data)
    body = b"".join(entries)
    with open(out_path, "wb") as f:
        f.write(b"icns" + struct.pack(">I", 8 + len(body)) + body)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    assets = os.path.join(root, "assets")
    os.makedirs(assets, exist_ok=True)

    master = draw_tahoe_4x_master(512)

    png_path = os.path.join(assets, "4x_logo.png")
    master.resize((256, 256), Image.Resampling.LANCZOS).save(png_path, format="PNG", optimize=True)

    ico_path = os.path.join(assets, "4x_logo.ico")
    master.save(ico_path, format="ICO", sizes=[(32, 32), (16, 16)])

    icns_path = os.path.join(assets, "4x_logo.icns")
    build_icns(master, icns_path)

    print(f"Generated {png_path} ({os.path.getsize(png_path)} bytes)")
    print(f"Generated {ico_path} ({os.path.getsize(ico_path)} bytes)")
    print(f"Generated {icns_path} ({os.path.getsize(icns_path)} bytes)")


if __name__ == "__main__":
    main()
