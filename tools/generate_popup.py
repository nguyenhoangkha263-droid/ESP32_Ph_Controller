#!/usr/bin/env python3
import os
import struct
from PIL import Image, ImageDraw, ImageFont

def rgb_to_rgb565_be(r, g, b):
    val = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
    return struct.pack(">H", val)

def generate():
    W, H = 240, 142
    S = 2  # 2x supersampling for high-quality antialiasing
    font_p = "C:/Windows/Fonts/segoeuib.ttf"
    
    font_title = ImageFont.truetype(font_p, 13 * S)
    font_btn   = ImageFont.truetype(font_p, 13 * S)

    # 1. Base card
    img = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    # Gradient background (#11213b -> #081324)
    for y in range(H * S):
        ratio = y / (H * S)
        r = int(17 * (1 - ratio) + 8 * ratio)
        g = int(33 * (1 - ratio) + 19 * ratio)
        b = int(59 * (1 - ratio) + 36 * ratio)
        d.line([(0, y), (W * S, y)], fill=(r, g, b, 255))

    # Mask to rounded rectangle radius = 14*S
    mask = Image.new("L", (W * S, H * S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, W * S - 1, H * S - 1], radius=14 * S, fill=255)

    card = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))
    card.paste(img, (0, 0), mask=mask)
    d_card = ImageDraw.Draw(card)

    # Glowing Cyan border
    d_card.rounded_rectangle([1 * S, 1 * S, W * S - 1 - 1 * S, H * S - 1 - 1 * S],
                             radius=13 * S, outline=(0, 229, 255, 220), width=int(1.5 * S))
    d_card.rounded_rectangle([0, 0, W * S - 1, H * S - 1],
                             radius=14 * S, outline=(0, 140, 200, 100), width=1 * S)

    # Header Title: "CONFIRM SETPOINT" (Moi: Mau xanh duong)
    title_text = "CONFIRM SETPOINT"
    tx = (W * S) // 2
    ty = int(18 * S)
    d_card.text((tx, ty + 1 * S), title_text, font=font_title, anchor="mm", fill=(0, 15, 40, 200))
    d_card.text((tx, ty), title_text, font=font_title, anchor="mm", fill=(45, 165, 255, 255)) # Xanh duong (Electric Blue)

    # Recessed Value Plate: (30, 35, 180, 48) - Chi hien thi con so pH, khong co chu "TARGET pH"
    rx, ry, rw, rh = 30 * S, 35 * S, 180 * S, 48 * S
    plate = Image.new("RGBA", (rw, rh), (0, 0, 0, 0))
    d_plate = ImageDraw.Draw(plate)
    # Background #060e19 voi vien tinh te
    d_plate.rounded_rectangle([0, 0, rw - 1, rh - 1], radius=8 * S, fill=(6, 14, 25, 255), outline=(28, 54, 88, 255), width=1 * S)
    card.paste(plate, (rx, ry), mask=plate)

    # Buttons: CONFIRM (Xanh duong dam) & EXIT (Do nhat)
    btn_w = 92 * S
    btn_h = 34 * S
    by = int(93 * S)

    # CONFIRM button: Dark Blue (Xanh duong dam)
    bx1 = int(22 * S)
    btn_ok = Image.new("RGBA", (btn_w, btn_h), (0, 0, 0, 0))
    d_ok = ImageDraw.Draw(btn_ok)
    for y in range(btn_h):
        ratio = y / btn_h
        r = int(21 * (1 - ratio) + 12 * ratio)
        g = int(88 * (1 - ratio) + 52 * ratio)
        b = int(186 * (1 - ratio) + 125 * ratio)
        d_ok.line([(0, y), (btn_w, y)], fill=(r, g, b, 255))
    mask_btn = Image.new("L", (btn_w, btn_h), 0)
    ImageDraw.Draw(mask_btn).rounded_rectangle([0, 0, btn_w - 1, btn_h - 1], radius=7 * S, fill=255)
    btn_ok_c = Image.new("RGBA", (btn_w, btn_h), (0, 0, 0, 0))
    btn_ok_c.paste(btn_ok, (0, 0), mask=mask_btn)
    d_ok_c = ImageDraw.Draw(btn_ok_c)
    # Vien Cyan sang tinh te
    d_ok_c.rounded_rectangle([0, 0, btn_w - 1, btn_h - 1], radius=7 * S, outline=(56, 189, 248, 220), width=1 * S)
    # Chu CONFIRM nam chinh xac o trung tam nut bang anchor='mm'
    d_ok_c.text((btn_w // 2, btn_h // 2 + 1 * S), "CONFIRM", font=font_btn, anchor="mm", fill=(0, 20, 60, 180))
    d_ok_c.text((btn_w // 2, btn_h // 2), "CONFIRM", font=font_btn, anchor="mm", fill=(255, 255, 255, 255))
    card.paste(btn_ok_c, (bx1, by), mask=btn_ok_c)

    # EXIT button: Light Red (Mau do nhat)
    bx2 = int(126 * S)
    btn_ex = Image.new("RGBA", (btn_w, btn_h), (0, 0, 0, 0))
    d_ex = ImageDraw.Draw(btn_ex)
    for y in range(btn_h):
        ratio = y / btn_h
        r = int(235 * (1 - ratio) + 205 * ratio)
        g = int(95 * (1 - ratio) + 50 * ratio)
        b = int(95 * (1 - ratio) + 50 * ratio)
        d_ex.line([(0, y), (btn_w, y)], fill=(r, g, b, 255))
    btn_ex_c = Image.new("RGBA", (btn_w, btn_h), (0, 0, 0, 0))
    btn_ex_c.paste(btn_ex, (0, 0), mask=mask_btn)
    d_ex_c = ImageDraw.Draw(btn_ex_c)
    # Vien do hong phan nhe
    d_ex_c.rounded_rectangle([0, 0, btn_w - 1, btn_h - 1], radius=7 * S, outline=(255, 180, 180, 220), width=1 * S)
    # Chu EXIT nam chinh xac o trung tam nut bang anchor='mm'
    d_ex_c.text((btn_w // 2, btn_h // 2 + 1 * S), "EXIT", font=font_btn, anchor="mm", fill=(60, 10, 10, 180))
    d_ex_c.text((btn_w // 2, btn_h // 2), "EXIT", font=font_btn, anchor="mm", fill=(255, 255, 255, 255))
    card.paste(btn_ex_c, (bx2, by), mask=btn_ex_c)

    # Downsample card to 1x
    final_card = card.resize((W, H), Image.Resampling.LANCZOS).convert("RGB")
    final_card.save("tmp/popup_card.png")
    print(f"Generated tmp/popup_card.png ({W}x{H})")

    # 2. Render digits 0-9 and '.' in Segoe UI Bold 24pt
    DIGIT_W, DIGIT_H = 14, 22
    DOT_W, DOT_H = 7, 22
    BG_COLOR = (6, 14, 25) # Background of recessed plate

    font_val_hi = ImageFont.truetype(font_p, 24 * S)
    
    digits_rgb = []
    for digit in range(10):
        ch = str(digit)
        c_img = Image.new("RGBA", (DIGIT_W * S, DIGIT_H * S), (*BG_COLOR, 255))
        cd = ImageDraw.Draw(c_img)
        # Centered vertically and horizontally in slot
        cd.text((DIGIT_W * S // 2, DIGIT_H * S // 2), ch, font=font_val_hi, anchor="mm", fill=(255, 255, 255, 255))
        d_1x = c_img.resize((DIGIT_W, DIGIT_H), Image.Resampling.LANCZOS).convert("RGB")
        digits_rgb.append(d_1x)

    # Dot '.'
    c_img = Image.new("RGBA", (DOT_W * S, DOT_H * S), (*BG_COLOR, 255))
    cd = ImageDraw.Draw(c_img)
    # For dot '.', align near baseline (near bottom)
    cd.text((DOT_W * S // 2, int(DIGIT_H * S * 0.72)), ".", font=font_val_hi, anchor="mm", fill=(255, 255, 255, 255))
    dot_1x = c_img.resize((DOT_W, DOT_H), Image.Resampling.LANCZOS).convert("RGB")

    # 3. Export to C header: src/ui_popup.h
    out_h = "src/ui_popup.h"
    with open(out_h, "w", encoding="utf-8") as f:
        f.write("/* Tu dong sinh boi tools/generate_popup.py - Khong sua truc tiep */\n")
        f.write("#pragma once\n#include <stdint.h>\n\n")
        f.write(f"#define POPUP_W {W}\n")
        f.write(f"#define POPUP_H {H}\n")
        f.write("#define POPUP_X ((320 - POPUP_W) / 2)\n")
        f.write("#define POPUP_Y ((240 - POPUP_H) / 2)\n")
        f.write(f"#define POPUP_DIGIT_W {DIGIT_W}\n")
        f.write(f"#define POPUP_DIGIT_H {DIGIT_H}\n")
        f.write(f"#define POPUP_DOT_W   {DOT_W}\n")
        f.write(f"#define POPUP_DOT_H   {DOT_H}\n\n")

        # Card image bytes
        card_pixels = list(final_card.getdata())
        f.write(f"static const uint8_t popup_card_img[{W * H * 2}] __attribute__((aligned(4))) = {{\n")
        for i, (r, g, b) in enumerate(card_pixels):
            b_be = rgb_to_rgb565_be(r, g, b)
            f.write(f"0x{b_be[0]:02X},0x{b_be[1]:02X},")
            if (i + 1) % 16 == 0:
                f.write("\n")
        f.write("\n};\n\n")

        # Digits
        f.write(f"static const uint8_t popup_digits[10][{DIGIT_W * DIGIT_H * 2}] __attribute__((aligned(4))) = {{\n")
        for digit in range(10):
            f.write(f"    /* Digit '{digit}' */\n    {{")
            pix = list(digits_rgb[digit].getdata())
            for i, (r, g, b) in enumerate(pix):
                b_be = rgb_to_rgb565_be(r, g, b)
                f.write(f"0x{b_be[0]:02X},0x{b_be[1]:02X},")
                if (i + 1) % 16 == 0:
                    f.write("\n     ")
            f.write("},\n")
        f.write("};\n\n")

        # Dot
        f.write(f"static const uint8_t popup_dot[{DOT_W * DOT_H * 2}] __attribute__((aligned(4))) = {{\n    ")
        pix = list(dot_1x.getdata())
        for i, (r, g, b) in enumerate(pix):
            b_be = rgb_to_rgb565_be(r, g, b)
            f.write(f"0x{b_be[0]:02X},0x{b_be[1]:02X},")
            if (i + 1) % 16 == 0:
                f.write("\n    ")
        f.write("\n};\n")

    print(f"Exported {out_h} successfully")

if __name__ == "__main__":
    generate()
