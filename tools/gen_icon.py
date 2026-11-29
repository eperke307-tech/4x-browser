#!/usr/bin/env python3
"""Generate cute minimalist kitty '4x' mascot icon (assets/4x_kitty.ico)."""

import os
from PIL import Image, ImageDraw, ImageFont

def draw_kitty_master(size=256):
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    s = size / 256.0

    # Rounded dark-navy badge with soft cyan border
    pad = int(10 * s)
    d.rounded_rectangle(
        [pad, pad, size - pad, size - pad],
        radius=int(56 * s),
        fill=(20, 25, 38, 255),
        outline=(88, 166, 255, 255),
        width=max(2, int(8 * s))
    )

    # Outer kitty ears (soft cream-white)
    left_ear = [(58*s, 118*s), (52*s, 42*s), (112*s, 78*s)]
    right_ear = [(198*s, 118*s), (204*s, 42*s), (144*s, 78*s)]
    d.polygon(left_ear, fill=(248, 250, 255, 255))
    d.polygon(right_ear, fill=(248, 250, 255, 255))

    # Inner pink ears
    left_inner = [(68*s, 106*s), (64*s, 60*s), (102*s, 84*s)]
    right_inner = [(188*s, 106*s), (192*s, 60*s), (154*s, 84*s)]
    d.polygon(left_inner, fill=(255, 148, 194, 255))
    d.polygon(right_inner, fill=(255, 148, 194, 255))

    # Cute chubby kitty head
    d.ellipse([48*s, 68*s, 208*s, 202*s], fill=(248, 250, 255, 255))

    # Rosy blush cheeks
    d.ellipse([60*s, 134*s, 88*s, 154*s], fill=(255, 168, 204, 180))
    d.ellipse([168*s, 134*s, 196*s, 154*s], fill=(255, 168, 204, 180))

    # Big cute eyes with white sparkle highlights
    for ex in (92*s, 164*s):
        r = 14*s
        d.ellipse([ex - r, 122*s - r, ex + r, 122*s + r], fill=(26, 31, 46, 255))
        sr = 5*s
        d.ellipse([ex - 6*s, 122*s - 8*s, ex - 6*s + 2*sr, 122*s - 8*s + 2*sr], fill=(255, 255, 255, 255))
        sr2 = 2.5*s
        d.ellipse([ex + 3*s, 122*s + 2*s, ex + 3*s + 2*sr2, 122*s + 2*s + 2*sr2], fill=(255, 255, 255, 220))

    # Tiny pink triangle nose
    nose = [(121*s, 138*s), (135*s, 138*s), (128*s, 147*s)]
    d.polygon(nose, fill=(255, 120, 175, 255))

    # Cute ':3' w-smile
    lw = max(2, int(4.5 * s))
    d.arc([109*s, 142*s, 129*s, 159*s], start=10, end=170, fill=(40, 48, 70, 255), width=lw)
    d.arc([127*s, 142*s, 147*s, 159*s], start=10, end=170, fill=(40, 48, 70, 255), width=lw)

    # Cute whiskers
    ww = max(1, int(3.5 * s))
    wcol = (140, 156, 185, 255)
    d.line([(34*s, 130*s), (68*s, 136*s)], fill=wcol, width=ww)
    d.line([(32*s, 146*s), (68*s, 146*s)], fill=wcol, width=ww)
    d.line([(222*s, 130*s), (188*s, 136*s)], fill=wcol, width=ww)
    d.line([(224*s, 146*s), (188*s, 146*s)], fill=wcol, width=ww)

    # Cute cyan "4x" collar badge at bottom center
    d.rounded_rectangle([94*s, 178*s, 162*s, 220*s], radius=int(18*s), fill=(88, 166, 255, 255), outline=(20, 25, 38, 255), width=max(2, int(4*s)))
    # Draw crisp geometric "4x" inside collar badge
    tc = (20, 25, 38, 255)
    tw = max(2, int(5.5 * s))
    # '4'
    d.line([(116*s, 188*s), (105*s, 203*s), (121*s, 203*s)], fill=tc, width=tw)
    d.line([(116*s, 188*s), (116*s, 211*s)], fill=tc, width=tw)
    # 'x'
    d.line([(132*s, 193*s), (147*s, 210*s)], fill=tc, width=tw)
    d.line([(147*s, 193*s), (132*s, 210*s)], fill=tc, width=tw)

    return img

def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    assets = os.path.join(root, "assets")
    cache = os.path.join(root, "tools", "cache")
    os.makedirs(assets, exist_ok=True)
    os.makedirs(cache, exist_ok=True)

    master = draw_kitty_master(512)
    preview_path = os.path.join(assets, "kitty_logo.png")
    master.resize((128, 128), Image.Resampling.LANCZOS).save(preview_path)

    ico_path = os.path.join(assets, "4x_kitty.ico")
    # Save compact 32x32 + 16x16 ICO (keeps exe footprint minimal!)
    i32 = master.resize((32, 32), Image.Resampling.LANCZOS)
    i16 = master.resize((16, 16), Image.Resampling.LANCZOS)
    i32.save(ico_path, format="ICO", append_images=[i16])

    print(f"Generated {ico_path}: {os.path.getsize(ico_path)} bytes")

if __name__ == "__main__":
    main()
