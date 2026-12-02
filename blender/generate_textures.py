"""
Generate high-resolution (4096x2824) silkscreen, pad cap, and 7-segment LED
textures for the Kutija K-77 Blender 3D hardware model.
"""
import os
import math
from PIL import Image, ImageDraw, ImageFont
from layout_spec import EFFECT_POSITIONS, PADS, BUTTONS, LED_WINDOW

OUT_DIR = os.path.join(os.path.dirname(__file__), "textures")
os.makedirs(OUT_DIR, exist_ok=True)

TEX_W = 4096
TEX_H = 2824  # matches 1.4504 aspect ratio

FONT_BOLD_ITALIC = "/usr/share/fonts/truetype/dejavu/DejaVuSans-BoldOblique.ttf"
FONT_COND_BOLD_ITALIC = "/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-BoldOblique.ttf"
FONT_COND_BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf"
FONT_BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"

ORANGE = (246, 130, 32, 255)
ORANGE_BRIGHT = (255, 142, 38, 255)
WHITE = (238, 240, 242, 255)
OFFWHITE = (218, 222, 226, 255)
DARK_TEXT = (24, 24, 26, 255)
REAR_ETCH = (115, 118, 122, 160)


def px(u: float, v: float):
    return int(round(u / 100.0 * TEX_W)), int(round(v / 100.0 * TEX_H))


def font(path: str, size_px: int):
    return ImageFont.truetype(path, size_px)


def draw_text_anchored(draw, text, u, v, fnt, fill, anchor="mm"):
    x, y = px(u, v)
    draw.text((x, y), text, font=fnt, fill=fill, anchor=anchor)


def draw_pill_label(draw, text, u, v, fnt, bg_color, text_color, pad_x=14, pad_y=6, radius=8, align="center"):
    x, y = px(u, v)
    bbox = draw.textbbox((0, 0), text, font=fnt)
    tw = bbox[2] - bbox[0]
    th = bbox[3] - bbox[1]
    if align == "center":
        x0 = x - tw // 2 - pad_x
        x1 = x + tw // 2 + pad_x
        tx = x
        anc = "mm"
    elif align == "left":
        x0 = x - pad_x
        x1 = x + tw + pad_x
        tx = x
        anc = "lm"
    else:  # right
        x0 = x - tw - pad_x
        x1 = x + pad_x
        tx = x
        anc = "rm"
    y0 = y - th // 2 - pad_y
    y1 = y + th // 2 + pad_y
    draw.rounded_rectangle([x0, y0, x1, y1], radius=radius, fill=bg_color)
    draw.text((tx, y), text, font=fnt, fill=text_color, anchor=anc)


def generate_chassis_silkscreen():
    img = Image.new("RGBA", (TEX_W, TEX_H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    # Fonts scaled for 4096x2824
    f_section = font(FONT_BOLD_ITALIC, 96)       # EFFECT, SAMPLING
    f_subhead = font(FONT_BOLD_ITALIC, 72)       # EDIT 2, EDIT 1, RECORD, PLAY/STOP
    f_med_it  = font(FONT_COND_BOLD_ITALIC, 54)  # BPM/VALUE, SONG, PLAYLIST, BPM, AUTO SYNC, FUNCTION
    f_small_o = font(FONT_COND_BOLD, 44)         # OUTPUT, INPUT, EFFECT, ON/OFF, PAD ENABLE, GRADE...
    f_tiny    = font(FONT_COND_BOLD, 34)         # EFFECT labels, COPY, DELETE, LOAD, SAVE...
    f_micro   = font(FONT_COND_BOLD, 28)         # INTERNAL/DATA CARD, MEASURE, BEAT, SAMPLE/SONG
    f_eff_a   = font(FONT_COND_BOLD, 34)
    f_eff_b   = font(FONT_COND_BOLD, 33)

    # --- Subtle molded rear-edge jack legends ---
    f_rear = font(FONT_COND_BOLD, 34)
    for lbl, u in [("PHONES", 9.6), ("OUTPUT", 23.8), ("DATA CARD", 35.0), ("INPUT", 76.0), ("MIDI IN", 86.0)]:
        draw_text_anchored(d, lbl, u, 6.8, f_rear, REAR_ETCH, "mm")

    # --- Top knobs labels ---
    draw_text_anchored(d, "OUTPUT", 71.1, 15.1, f_small_o, ORANGE, "lm")
    draw_text_anchored(d, "INPUT",  82.2, 15.1, f_small_o, ORANGE, "rm")
    draw_pill_label(d, "PEAK", 88.8, 22.0, font(FONT_COND_BOLD, 36), ORANGE, DARK_TEXT, pad_x=16, pad_y=6, radius=9)

    # --- EFFECT section (Left) ---
    draw_text_anchored(d, "EFFECT", 12.1, 15.9, f_section, ORANGE_BRIGHT, "mm")

    # Subtle radial tick marks around EFFECT selector dial
    cx, cy = px(15.0, 27.6)
    r_in = int(0.0144 / 0.290 * TEX_W)
    r_out = int(0.0155 / 0.290 * TEX_W)
    for idx, ang, bank_a, bank_b, lu, lv, align in EFFECT_POSITIONS:
        rad = math.radians(ang)
        x0 = cx + int(math.cos(rad) * r_in)
        y0 = cy - int(math.sin(rad) * r_in)
        x1 = cx + int(math.cos(rad) * r_out)
        y1 = cy - int(math.sin(rad) * r_out)
        d.line([(x0, y0), (x1, y1)], fill=ORANGE, width=6)

        anc_a = "mm" if align == "center" else ("lm" if align == "left" else "rm")
        draw_text_anchored(d, bank_a, lu, lv - 0.68, f_eff_a, ORANGE_BRIGHT, anc_a)
        draw_pill_label(
            d, bank_b, lu, lv + 0.88, f_eff_b,
            ORANGE, WHITE, pad_x=10, pad_y=4, radius=6, align=align
        )

    # EDIT 2 & left effect buttons
    draw_text_anchored(d, "EDIT 2", 8.9, 39.8, f_subhead, ORANGE_BRIGHT, "mm")
    draw_text_anchored(d, "A", 16.6, 41.4, font(FONT_COND_BOLD, 44), ORANGE_BRIGHT, "rm")
    draw_text_anchored(d, "B", 16.6, 43.9, font(FONT_COND_BOLD, 44), ORANGE_BRIGHT, "rm")
    draw_text_anchored(d, "EFFECT",     22.0, 40.1, f_small_o, ORANGE, "mm")
    draw_text_anchored(d, "ON/OFF",     22.0, 45.7, f_small_o, ORANGE, "mm")
    draw_text_anchored(d, "PAD ENABLE", 22.0, 51.3, f_small_o, ORANGE, "mm")
    draw_text_anchored(d, "EFFECT SYNC", 15.8, 56.3, font(FONT_COND_BOLD, 39), ORANGE, "mm")

    # EDIT 1 label
    draw_text_anchored(d, "EDIT 1", 7.4, 59.5, f_subhead, ORANGE_BRIGHT, "mm")

    # --- CENTRAL BAY SILKSCREEN (crisp white/silver on dark smoked acrylic) ---
    # SONG header with flanking lines
    draw_text_anchored(d, "SONG", 34.4, 24.4, f_med_it, WHITE, "mm")
    xL0, yS = px(29.3, 24.4)
    xL1, _  = px(31.6, 24.4)
    xR0, _  = px(37.2, 24.4)
    xR1, _  = px(39.4, 24.4)
    d.line([(xL0, yS), (xL1, yS)], fill=OFFWHITE, width=5)
    d.line([(xR0, yS), (xR1, yS)], fill=OFFWHITE, width=5)

    draw_text_anchored(d, "REC",       31.0, 27.3, f_tiny, WHITE, "mm")
    draw_text_anchored(d, "PLAY/STOP", 36.2, 27.3, f_tiny, WHITE, "mm")
    draw_text_anchored(d, "PLAYLIST",  34.4, 33.8, font(FONT_COND_BOLD_ITALIC, 46), WHITE, "mm")

    # TAP BPM rounded white outline box
    bx0, by0 = px(29.1, 39.8)
    bx1, by1 = px(39.6, 46.7)
    d.rounded_rectangle([bx0, by0, bx1, by1], radius=24, outline=OFFWHITE, width=7)
    # Break top line behind "TAP BPM" text
    mx0, my0 = px(30.4, 39.1)
    mx1, my1 = px(38.4, 41.8)
    d.rectangle([mx0, my0, mx1, my1], fill=(0, 0, 0, 0))
    draw_text_anchored(d, "TAP", 31.7, 40.6, font(FONT_COND_BOLD_ITALIC, 34), WHITE, "mm")
    draw_text_anchored(d, "BPM", 35.6, 40.7, font(FONT_BOLD_ITALIC, 54), WHITE, "mm")

    draw_text_anchored(d, "AUTO SYNC", 34.5, 48.6, font(FONT_COND_BOLD_ITALIC, 44), WHITE, "mm")

    # Display headers & brackets
    draw_text_anchored(d, "BPM/VALUE", 47.9, 24.0, font(FONT_COND_BOLD_ITALIC, 48), WHITE, "mm")

    # Brackets under 6-digit display: MEASURE | BEAT | SAMPLE/SONG
    y_br = px(0, 36.8)[1]
    y_tk = y_br - 16
    # Measure (u=43.8 .. 56.2)
    for (u_start, u_end, label) in [
        (43.8, 56.0, "MEASURE"),
        (56.8, 60.4, "BEAT"),
        (61.0, 69.0, "SAMPLE/SONG"),
    ]:
        xs, _ = px(u_start, 36.8)
        xe, _ = px(u_end, 36.8)
        xc = (xs + xe) // 2
        bbox = d.textbbox((0, 0), label, font=f_micro)
        tw = bbox[2] - bbox[0]
        gap = tw // 2 + 12
        d.line([(xs, y_tk), (xs, y_br), (max(xs, xc - gap), y_br)], fill=OFFWHITE, width=4)
        d.line([(min(xe, xc + gap), y_br), (xe, y_br), (xe, y_tk)], fill=OFFWHITE, width=4)
        d.text((xc, y_br), label, font=f_micro, fill=OFFWHITE, anchor="mm")

    # Middle bay labels
    draw_text_anchored(d, "COPY",   43.4, 40.6, f_tiny, WHITE, "rm")
    draw_text_anchored(d, "DELETE", 49.6, 40.6, f_tiny, WHITE, "rm")
    draw_text_anchored(d, "−",      60.6, 39.5, font(FONT_BOLD, 56), WHITE, "mm")
    draw_text_anchored(d, "+",      66.6, 39.5, font(FONT_BOLD, 56), WHITE, "mm")

    # EXIT white rounded badge
    draw_pill_label(d, "EXIT", 44.7, 47.3, font(FONT_COND_BOLD_ITALIC, 48), WHITE, DARK_TEXT, pad_x=22, pad_y=8, radius=14)

    # BACKUP header with flanking lines
    draw_text_anchored(d, "BACKUP", 56.6, 46.8, font(FONT_COND_BOLD_ITALIC, 42), WHITE, "mm")
    xb0, yb = px(50.8, 46.8)
    xb1, _  = px(53.4, 46.8)
    xb2, _  = px(59.8, 46.8)
    xb3, _  = px(62.4, 46.8)
    d.line([(xb0, yb), (xb1, yb)], fill=OFFWHITE, width=4)
    d.line([(xb2, yb), (xb3, yb)], fill=OFFWHITE, width=4)

    draw_text_anchored(d, "LOAD",               51.5, 48.8, f_micro, WHITE, "mm")
    draw_text_anchored(d, "SAVE",               55.0, 48.8, f_micro, WHITE, "mm")
    draw_text_anchored(d, "INTERNAL/DATA CARD", 59.6, 48.8, font(FONT_COND_BOLD, 25), WHITE, "mm")
    draw_text_anchored(d, "SPECIAL",            66.3, 48.5, font(FONT_COND_BOLD_ITALIC, 44), WHITE, "mm")

    # --- RIGHT SAMPLING SECTION ---
    draw_text_anchored(d, "SAMPLING", 81.4, 25.4, f_section, ORANGE_BRIGHT, "mm")
    draw_text_anchored(d, "GRADE", 76.3, 29.0, font(FONT_COND_BOLD, 40), ORANGE, "mm")
    draw_pill_label(d, "MONO", 80.6, 28.0, font(FONT_COND_BOLD, 34), ORANGE, DARK_TEXT, pad_x=10, pad_y=4, radius=6)
    draw_text_anchored(d, "STEREO", 80.6, 29.9, font(FONT_COND_BOLD, 34), ORANGE, "mm")
    draw_text_anchored(d, "RE-SAMPLE", 87.5, 29.0, font(FONT_COND_BOLD, 42), ORANGE, "mm")

    draw_text_anchored(d, "RECORD",    79.3, 37.3, font(FONT_BOLD_ITALIC, 62), ORANGE_BRIGHT, "mm")
    draw_text_anchored(d, "PLAY/STOP", 88.6, 37.3, font(FONT_BOLD_ITALIC, 60), ORANGE_BRIGHT, "mm")

    draw_text_anchored(d, "PAD ASSIGN", 77.8, 46.9, font(FONT_COND_BOLD, 38), ORANGE, "mm")
    draw_text_anchored(d, "CAPACITY",   83.8, 46.9, font(FONT_COND_BOLD, 32), ORANGE, "mm")
    draw_text_anchored(d, "ERASE",      87.8, 46.9, font(FONT_COND_BOLD, 32), ORANGE, "mm")
    draw_text_anchored(d, "OPTIMIZE",   91.8, 46.9, font(FONT_COND_BOLD, 32), ORANGE, "mm")

    # --- RIGHT FUNCTION SECTION ---
    draw_text_anchored(d, "FUNCTION", 90.5, 53.8, font(FONT_BOLD_ITALIC, 52), ORANGE_BRIGHT, "mm")
    draw_text_anchored(d, "PAD",  85.4, 57.5, font(FONT_COND_BOLD, 44), ORANGE, "rm")
    draw_text_anchored(d, "SONG", 85.4, 62.2, font(FONT_COND_BOLD, 44), ORANGE, "rm")

    out_path = os.path.join(OUT_DIR, "chassis_silkscreen.png")
    img.save(out_path)
    print("Saved", out_path)


def generate_pad_and_button_caps():
    """Generate crisp individual cap textures mapped onto the 3D pad & button tops."""
    # Pads (1..8, SOURCE, LOOP/MARK)
    for p in PADS:
        W, H = 1024, 512
        if p["id"] == "loop_mark":
            W, H = 1536, 384
        img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        d = ImageDraw.Draw(img)

        if p["id"] == "loop_mark":
            f = font(FONT_COND_BOLD, 118)
            d.text((W // 2, H // 2), "LOOP/MARK", font=f, fill=WHITE, anchor="mm")
        elif p["id"] == "source":
            f_src = font(FONT_BOLD_ITALIC, 112)
            f_top = font(FONT_COND_BOLD, 60)
            d.text((int(W * 0.44), int(H * 0.66)), "SOURCE", font=f_src, fill=WHITE, anchor="mm")
            d.text((int(W * 0.88), int(H * 0.28)), "SOURCE MIX", font=f_top, fill=OFFWHITE, anchor="rm")
        else:
            f_num = font(FONT_BOLD, 160)
            f_fn  = font(FONT_COND_BOLD, 62)
            d.text((int(W * 0.14), int(H * 0.44)), p["num"], font=f_num, fill=WHITE, anchor="mm")
            d.text((int(W * 0.89), int(H * 0.27)), p["top"], font=f_fn, fill=OFFWHITE, anchor="rm")
            d.text((int(W * 0.89), int(H * 0.76)), p["bot"], font=f_fn, fill=OFFWHITE, anchor="rm")

        out = os.path.join(OUT_DIR, f"cap_{p['id']}.png")
        img.save(out)

    # BANK 1 / 2 / 3 caps
    for i in (1, 2, 3):
        W, H = 512, 256
        img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        d = ImageDraw.Draw(img)
        f_b = font(FONT_COND_BOLD, 88)
        f_n = font(FONT_BOLD, 108)
        d.text((int(W * 0.42), H // 2), "BANK", font=f_b, fill=WHITE, anchor="mm")
        d.text((int(W * 0.80), H // 2), str(i), font=f_n, fill=WHITE, anchor="mm")
        img.save(os.path.join(OUT_DIR, f"cap_bank_{i}.png"))

    # RECORD orange bar cap
    W, H = 512, 256
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([int(W * 0.14), int(H * 0.41), int(W * 0.86), int(H * 0.59)], radius=18, fill=ORANGE_BRIGHT)
    img.save(os.path.join(OUT_DIR, "cap_record.png"))

    # SONG REC red dot cap
    W, H = 256, 256
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.ellipse([int(W * 0.30), int(H * 0.30), int(W * 0.70), int(H * 0.70)], fill=(235, 72, 38, 255))
    img.save(os.path.join(OUT_DIR, "cap_song_rec.png"))

    # PLAY/STOP embossed icon cap
    W, H = 512, 256
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    icon_col = (145, 148, 152, 210)
    # Play triangle
    d.polygon([(140, 88), (140, 168), (220, 128)], fill=icon_col)
    # Slash
    d.line([(245, 168), (285, 88)], fill=icon_col, width=12)
    # Stop square
    d.rectangle([305, 92, 375, 164], fill=icon_col)
    img.save(os.path.join(OUT_DIR, "cap_sample_play.png"))

    print("Saved pad and button cap textures.")


def draw_7seg_digit(draw, cx, cy, h, ch, lit_col, dim_col):
    """Draw one slanted 7-segment LED digit."""
    w = h * 0.50
    t = h * 0.115
    slant = 0.14  # authentic italic slant of LED digits

    def pt(x, y):
        # y measured downward from cy
        return (cx + x - y * slant, cy + y)

    def poly(pts, color):
        draw.polygon([pt(x, y) for x, y in pts], fill=color)

    hw = w * 0.5
    hh = h * 0.5
    g = t * 0.25

    segs = {
        "a": [(-hw+g+t*0.4, -hh), (hw-g-t*0.4, -hh), (hw-g-t*0.8, -hh+t), (-hw+g+t*0.8, -hh+t)],
        "g": [(-hw+g+t*0.5, -t*0.5), (hw-g-t*0.5, -t*0.5), (hw-g-t*0.1, 0), (hw-g-t*0.5, t*0.5), (-hw+g+t*0.5, t*0.5), (-hw+g+t*0.1, 0)],
        "d": [(-hw+g+t*0.8, hh-t), (hw-g-t*0.8, hh-t), (hw-g-t*0.4, hh), (-hw+g+t*0.4, hh)],
        "f": [(-hw, -hh+g+t*0.3), (-hw+t, -hh+g+t*0.8), (-hw+t, -g-t*0.4), (-hw, -g-t*0.1)],
        "b": [(hw-t, -hh+g+t*0.8), (hw, -hh+g+t*0.3), (hw, -g-t*0.1), (hw-t, -g-t*0.4)],
        "e": [(-hw, g+t*0.1), (-hw+t, g+t*0.4), (-hw+t, hh-g-t*0.8), (-hw, hh-g-t*0.3)],
        "c": [(hw-t, g+t*0.4), (hw, g+t*0.1), (hw, hh-g-t*0.3), (hw-t, hh-g-t*0.8)],
    }

    MAP = {
        "0": "abcdef",
        "1": "bc",
        "2": "abged",
        "3": "abgcd",
        "4": "fgbc",
        "5": "afgcd",
        "6": "afgecd",
        "7": "abc",
        "8": "abcdefg",
        "9": "abfgcd",
        "-": "g",
        " ": "",
    }
    active = MAP.get(ch, "")
    for name, pts in segs.items():
        poly(pts, lit_col if name in active else dim_col)


def generate_led_display(text="0011-1"):
    W, H = 1200, 420
    img = Image.new("RGBA", (W, H), (8, 4, 5, 255))
    d = ImageDraw.Draw(img)

    lit = (255, 22, 62, 255)
    dim = (38, 10, 15, 255)

    # 6 digits evenly spaced across the display window
    margin = 105
    step = (W - 2 * margin) / 5.0
    for i, ch in enumerate(text[:6]):
        cx = margin + i * step
        cy = H * 0.50
        draw_7seg_digit(d, cx, cy, H * 0.72, ch, lit, dim)

    out = os.path.join(OUT_DIR, "led_display_preview.png")
    img.save(out)
    print("Saved", out)


if __name__ == "__main__":
    generate_chassis_silkscreen()
    generate_pad_and_button_caps()
    generate_led_display("0011-1")
