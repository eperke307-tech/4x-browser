#!/usr/bin/env python3
"""Generate sleek Arch-inspired '4X' logo assets (PNG, ICO, ICNS)."""

import io
import os
import struct
from PIL import Image, ImageChops, ImageDraw, ImageFilter


def cubic_bezier(p0, p1, p2, p3, steps=32):
    pts = []
    for i in range(steps + 1):
        t = i / steps
        mt = 1.0 - t
        x = (mt**3)*p0[0] + 3*(mt**2)*t*p1[0] + 3*mt*(t**2)*p2[0] + (t**3)*p3[0]
        y = (mt**3)*p0[1] + 3*(mt**2)*t*p1[1] + 3*mt*(t**2)*p2[1] + (t**3)*p3[1]
        pts.append((x, y))
    return pts


def arch_peak_points(s):
    pts = []
    pts += cubic_bezier((128*s, 20*s), (117*s, 46*s), (104*s, 78*s), (85*s, 112*s))
    pts.append((121*s, 127*s))
    pts.append((79*s, 121*s))
    pts += cubic_bezier((79*s, 121*s), (61*s, 156*s), (44*s, 189*s), (29*s, 219*s))
    pts += cubic_bezier((29*s, 219*s), (66*s, 196*s), (95*s, 186*s), (112*s, 184*s))
    pts += cubic_bezier((112*s, 184*s), (108*s, 148*s), (115*s, 124*s), (128*s, 124*s))
    pts += cubic_bezier((128*s, 124*s), (141*s, 124*s), (148*s, 148*s), (144*s, 184*s))
    pts += cubic_bezier((144*s, 184*s), (161*s, 186*s), (190*s, 196*s), (227*s, 219*s))
    pts += cubic_bezier((227*s, 219*s), (212*s, 189*s), (195*s, 156*s), (177*s, 121*s))
    pts.append((137*s, 127*s))
    pts.append((171*s, 112*s))
    pts += cubic_bezier((171*s, 112*s), (152*s, 78*s), (139*s, 46*s), (128*s, 20*s))
    return pts


def draw_sharp_4(d, s, fill):
    d.polygon([(106*s, 157*s), (117*s, 157*s), (117*s, 200*s), (106*s, 200*s)], fill=fill)
    d.polygon([(106*s, 157*s), (116*s, 157*s), (91*s, 189*s), (81*s, 189*s)], fill=fill)
    d.polygon([(81*s, 181*s), (122*s, 181*s), (122*s, 190*s), (81*s, 190*s)], fill=fill)


def draw_sharp_x(d, s, fill):
    d.polygon([(134*s, 157*s), (146*s, 157*s), (174*s, 200*s), (162*s, 200*s)], fill=fill)
    d.polygon([(162*s, 157*s), (174*s, 157*s), (146*s, 200*s), (134*s, 200*s)], fill=fill)


def draw_arch_4x_master(size=512):
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    s = size / 256.0

    # Deep midnight squircle badge with Arch cyan border
    pad = int(10 * s)
    d.rounded_rectangle(
        [pad, pad, size - pad, size - pad],
        radius=int(56 * s),
        fill=(10, 15, 26, 255),
        outline=(23, 147, 209, 255),
        width=max(2, int(7 * s)),
    )

    # Subtle ambient cyan glow behind the peak
    glow = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse([52*s, 44*s, 204*s, 196*s], fill=(56, 189, 248, 52))
    glow = glow.filter(ImageFilter.GaussianBlur(radius=18 * s))
    badge_mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(badge_mask).rounded_rectangle(
        [pad + int(4*s), pad + int(4*s), size - pad - int(4*s), size - pad - int(4*s)],
        radius=int(52 * s),
        fill=255,
    )
    img.paste(glow, (0, 0), ImageChops.multiply(glow.split()[3], badge_mask))

    # Full Arch peak in classic Arch Blue (#1793D1)
    d = ImageDraw.Draw(img)
    peak = arch_peak_points(s)
    d.polygon(peak, fill=(23, 147, 209, 255))

    # Left bright cyan facet (#56CCF2)
    peak_mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(peak_mask).polygon(peak, fill=255)
    left_mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(left_mask).polygon(
        [(0, 0), (128*s, 0), (128*s, 130*s), (105*s, 256*s), (0, 256*s)],
        fill=255,
    )
    facet_mask = ImageChops.multiply(peak_mask, left_mask)
    highlight = Image.new("RGBA", (size, size), (72, 202, 255, 255))
    img.paste(highlight, (0, 0), facet_mask)

    # Crisp dark pill holding bold geometric "4X"
    d = ImageDraw.Draw(img)
    d.rounded_rectangle(
        [63*s, 144*s, 193*s, 213*s],
        radius=int(18 * s),
        fill=(10, 15, 26, 255),
        outline=(72, 202, 255, 255),
        width=max(2, int(5.5 * s)),
    )

    draw_sharp_4(d, s, (248, 250, 255, 255))
    draw_sharp_x(d, s, (72, 202, 255, 255))
    return img


def write_icns(master, path):
    chunks = []
    for ostype, dim in ((b"ic07", 128), (b"ic08", 256)):
        buf = io.BytesIO()
        master.resize((dim, dim), Image.Resampling.LANCZOS).save(buf, format="PNG")
        data = buf.getvalue()
        chunks.append(ostype + struct.pack(">I", 8 + len(data)) + data)
    body = b"".join(chunks)
    with open(path, "wb") as f:
        f.write(b"icns" + struct.pack(">I", 8 + len(body)) + body)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    assets = os.path.join(root, "assets")
    os.makedirs(assets, exist_ok=True)

    master = draw_arch_4x_master(512)
    png_path = os.path.join(assets, "4x_logo.png")
    master.resize((256, 256), Image.Resampling.LANCZOS).save(png_path)

    ico_path = os.path.join(assets, "4x_logo.ico")
    i32 = master.resize((32, 32), Image.Resampling.LANCZOS)
    i16 = master.resize((16, 16), Image.Resampling.LANCZOS)
    i32.save(ico_path, format="ICO", append_images=[i16])

    icns_path = os.path.join(assets, "4x_logo.icns")
    write_icns(master, icns_path)

    print(f"Generated {png_path}: {os.path.getsize(png_path)} bytes")
    print(f"Generated {ico_path}: {os.path.getsize(ico_path)} bytes")
    print(f"Generated {icns_path}: {os.path.getsize(icns_path)} bytes")


if __name__ == "__main__":
    main()
