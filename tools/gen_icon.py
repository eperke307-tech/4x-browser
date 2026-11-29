#!/usr/bin/env python3
"""Generate Arch-inspired '4X' mascot icon (assets/4x_logo.ico & assets/4x_logo.png)."""

import os
from PIL import Image, ImageChops, ImageDraw


def cubic_bezier(p0, p1, p2, p3, steps=28):
    pts = []
    for i in range(steps + 1):
        t = i / steps
        mt = 1.0 - t
        x = (mt**3)*p0[0] + 3*(mt**2)*t*p1[0] + 3*mt*(t**2)*p2[0] + (t**3)*p3[0]
        y = (mt**3)*p0[1] + 3*(mt**2)*t*p1[1] + 3*mt*(t**2)*p2[1] + (t**3)*p3[1]
        pts.append((x, y))
    return pts


def arch_peak_points(s):
    """Return polygon points for an Arch-Linux-style curved peak in [0..256]*s space."""
    pts = []
    # Apex down left upper flank to inner-left notch
    pts += cubic_bezier((128*s, 22*s), (118*s, 48*s), (105*s, 78*s), (86*s, 112*s))
    # Signature Arch inward slash notch (left)
    pts.append((121*s, 127*s))
    pts.append((80*s, 121*s))
    # Sweeping lower-left leg out to left foot
    pts += cubic_bezier((80*s, 121*s), (62*s, 156*s), (45*s, 188*s), (30*s, 218*s))
    # Bottom-left arch curve into inner cutout
    pts += cubic_bezier((30*s, 218*s), (66*s, 196*s), (95*s, 186*s), (112*s, 184*s))
    pts += cubic_bezier((112*s, 184*s), (108*s, 148*s), (115*s, 124*s), (128*s, 124*s))
    # Inner cutout right side down to bottom-right arch curve
    pts += cubic_bezier((128*s, 124*s), (141*s, 124*s), (148*s, 148*s), (144*s, 184*s))
    pts += cubic_bezier((144*s, 184*s), (161*s, 186*s), (190*s, 196*s), (226*s, 218*s))
    # Sweeping lower-right leg up to right notch
    pts += cubic_bezier((226*s, 218*s), (211*s, 188*s), (194*s, 156*s), (176*s, 121*s))
    # Matching right inward slash notch
    pts.append((137*s, 127*s))
    pts.append((170*s, 112*s))
    # Right upper flank back to apex
    pts += cubic_bezier((170*s, 112*s), (151*s, 78*s), (138*s, 48*s), (128*s, 22*s))
    return pts


def draw_sharp_4(d, s, fill):
    # Crisp geometric '4' built from clean polygons (x: 82..121, y: 158..200)
    # Vertical stem
    d.polygon([
        (107*s, 158*s), (117*s, 158*s),
        (117*s, 200*s), (107*s, 200*s),
    ], fill=fill)
    # Diagonal slope
    d.polygon([
        (107*s, 158*s), (116*s, 158*s),
        (92*s, 189*s), (82*s, 189*s),
    ], fill=fill)
    # Horizontal bar
    d.polygon([
        (82*s, 181*s), (122*s, 181*s),
        (122*s, 190*s), (82*s, 190*s),
    ], fill=fill)


def draw_sharp_x(d, s, fill):
    # Crisp geometric 'X' built from two sharp diagonal bars (x: 134..173, y: 158..200)
    d.polygon([
        (134*s, 158*s), (146*s, 158*s),
        (173*s, 200*s), (161*s, 200*s),
    ], fill=fill)
    d.polygon([
        (161*s, 158*s), (173*s, 158*s),
        (146*s, 200*s), (134*s, 200*s),
    ], fill=fill)


def draw_arch_4x_master(size=512):
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    s = size / 256.0

    # Sleek dark rounded badge with Arch cyan border
    pad = int(10 * s)
    d.rounded_rectangle(
        [pad, pad, size - pad, size - pad],
        radius=int(54 * s),
        fill=(13, 19, 31, 255),
        outline=(23, 147, 209, 255),
        width=max(2, int(7 * s)),
    )

    # Draw full Arch peak in signature Arch Blue (#1793D1)
    peak = arch_peak_points(s)
    d.polygon(peak, fill=(23, 147, 209, 255))

    # Lighter cyan highlight facet on the left half of the peak (#38BDF8)
    peak_mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(peak_mask).polygon(peak, fill=255)
    left_mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(left_mask).polygon(
        [(0, 0), (128*s, 0), (128*s, 130*s), (105*s, 256*s), (0, 256*s)],
        fill=255,
    )
    facet_mask = ImageChops.multiply(peak_mask, left_mask)
    highlight = Image.new("RGBA", (size, size), (56, 189, 248, 255))
    img.paste(highlight, (0, 0), facet_mask)

    # Integrated dark badge across the lower arch holding crisp geometric "4X"
    d = ImageDraw.Draw(img)
    d.rounded_rectangle(
        [64*s, 145*s, 192*s, 213*s],
        radius=int(18 * s),
        fill=(13, 19, 31, 255),
        outline=(56, 189, 248, 255),
        width=max(2, int(5.5 * s)),
    )

    draw_sharp_4(d, s, (248, 250, 255, 255))
    draw_sharp_x(d, s, (56, 189, 248, 255))

    return img


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    assets = os.path.join(root, "assets")
    os.makedirs(assets, exist_ok=True)

    master = draw_arch_4x_master(512)
    preview_path = os.path.join(assets, "4x_logo.png")
    master.resize((256, 256), Image.Resampling.LANCZOS).save(preview_path)

    ico_path = os.path.join(assets, "4x_logo.ico")
    # Save compact 32x32 + 16x16 ICO (keeps exe footprint minimal!)
    i32 = master.resize((32, 32), Image.Resampling.LANCZOS)
    i16 = master.resize((16, 16), Image.Resampling.LANCZOS)
    i32.save(ico_path, format="ICO", append_images=[i16])

    print(f"Generated {preview_path}: {os.path.getsize(preview_path)} bytes")
    print(f"Generated {ico_path}: {os.path.getsize(ico_path)} bytes")


if __name__ == "__main__":
    main()
