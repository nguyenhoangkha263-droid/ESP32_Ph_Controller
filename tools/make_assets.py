#!/usr/bin/env python3
"""
TFT 3.2 inch (320x240) UI asset generator - Swimming Pool pH Control.

Dau vao : UI/*.png (16 trang thiet ke 1536x1024)
Dau ra  : assets/*.bin (anh nen RGB565 big-endian), src/ui_images.c (anh nen),
          src/ui_data.c + src/ui_assets.h (sprite so, sprite toggle, sprite "swap", toa do nut),
          tmp/*.png (anh preview de kiem tra).

Pipeline (giong project cu): Lanczos -> Unsharp nhe -> Bayer 8x8 ordered dither -> RGB565.
Anh nen giu NGUYEN pixel cua anh mau (ke ca so mac dinh va trang thai mac dinh).
Khi gia tri / trang thai thay doi, firmware ve de sprite da duoc tao san tu day:
  - sprite so    : moi o chu so x 10 chu so (+ dau cham / dau hai cham), nen da duoc "xoa" (inpaint) san.
  - sprite toggle ON/OFF : cat tu chinh anh mau.
  - sprite swap  : 2 trang thai (RUNNING/STOPPED, SUFFICIENT/LOW) cat tu cac the co san.
"""

import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

SW, SH = 320, 240
SRC_W, SRC_H = 1536, 1024
KX = SRC_W / SW  # 4.8
KY = SRC_H / SH  # 4.2667

OUT_ASSETS, OUT_SRC, OUT_TMP = "assets", "src", "tmp"
FONT = "C:/Windows/Fonts/segoeuib.ttf"

# (file, ten bien C, stem, key, ten enum). Thu tu = chi so trang.
PAGES = [
    ("Page 0.png", "img_p0", "page0", "p0", "P0"),
    ("Page 1.png", "img_p1", "page1", "p1", "P1"),
    ("Auto_Mode_Page_1.png", "img_auto1", "auto1", "a1", "AUTO1"),
    ("Auto_Mode_Page_2.png", "img_auto2", "auto2", "a2", "AUTO2"),
    ("Auto_Mode_Page_3.png", "img_auto3", "auto3", "a3", "AUTO3"),
    ("Manual_Mode_Page_1.png", "img_man1", "man1", "m1", "MAN1"),
    ("Manual_Mode_Page_2.png", "img_man2", "man2", "m2", "MAN2"),
    ("Manual_Mode_Page_3.png", "img_man3", "man3", "m3", "MAN3"),
    ("sensor_setup.png", "img_setup", "setup", "ss", "SETUP"),
    ("timer_sensor_measure.png", "img_timer", "timer", "tm", "TIMER"),
    ("alert_ph_high.png", "img_alert0", "alert0", "al0", "ALERT0"),
    ("alert_ph_low.png", "img_alert1", "alert1", "al1", "ALERT1"),
    ("alert_no_water_flow.png", "img_alert2", "alert2", "al2", "ALERT2"),
    ("alert_balance_tank_empty.png", "img_alert3", "alert3", "al3", "ALERT3"),
    ("alert_chemical_ph+_empty.png", "img_alert4", "alert4", "al4", "ALERT4"),
    ("alert_chemical_ph-_empty.png", "img_alert5", "alert5", "al5", "ALERT5"),
]
PAGE_IDX = {p[3]: i for i, p in enumerate(PAGES)}
PAGE_ENUM = {p[3]: p[4] for p in PAGES}

# ---------------------------------------------------------------- truong so
# y = (top, bottom) cua chu so; segs = (x0, x1) tung ky tu (toa do anh 1536x1024).
# kind: 0 = pH, 1 = nhiet do, 2 = luu luong, 3 = dong ho mm:ss
PH_HDR = [(390, 459), (467, 490), (508, 581), (597, 663)]
TEMP_HDR = [(1139, 1189), (1198, 1249), (1253, 1269), (1282, 1332)]
FIELDS = [
    dict(page="p0", kind=0, y=(320, 398), segs=[(448, 505), (512, 526), (542, 596), (613, 665)], pat="d.dd", df="7.25"),
    dict(page="p0", kind=1, y=(395, 470), segs=[(876, 929), (941, 995), (1002, 1015), (1032, 1082)], pat="dd.d", df="37.5"),
    dict(page="p1", kind=0, y=(395, 473), segs=[(389, 448), (453, 468), (482, 540), (554, 613)], pat="d.dd", df="7.25"),
    dict(page="p1", kind=1, y=(500, 614), segs=[(864, 949), (965, 1042), (1044, 1071), (1090, 1168)], pat="dd.d", df="37.5"),
    dict(page="a1", kind=0, y=(337, 440), segs=PH_HDR, pat="d.dd", df="7.25"),
    dict(page="a1", kind=1, y=(342, 421), segs=TEMP_HDR, pat="dd.d", df="37.5"),
    dict(page="a1", kind=4, y=(552, 603), segs=[(1072, 1108), (1117, 1128), (1140, 1173), (1182, 1220)], pat="d.dd", df="7.50"),
    dict(page="a2", kind=0, y=(337, 440), segs=PH_HDR, pat="d.dd", df="7.25"),
    dict(page="a2", kind=1, y=(342, 421), segs=TEMP_HDR, pat="dd.d", df="37.5"),
    dict(page="a2", kind=2, y=(708, 768), segs=[(1221, 1260), (1263, 1307), (1315, 1328), (1341, 1384)], pat="dd.d", df="12.5", pady=6),
    dict(page="a3", kind=0, y=(337, 440), segs=PH_HDR, pat="d.dd", df="7.25"),
    dict(page="a3", kind=1, y=(342, 421), segs=TEMP_HDR, pat="dd.d", df="37.5"),
    dict(page="m1", kind=0, y=(337, 440), segs=PH_HDR, pat="d.dd", df="7.25"),
    dict(page="m1", kind=1, y=(342, 421), segs=TEMP_HDR, pat="dd.d", df="37.5"),
    dict(page="m2", kind=0, y=(337, 440), segs=PH_HDR, pat="d.dd", df="7.25"),
    dict(page="m2", kind=1, y=(342, 421), segs=TEMP_HDR, pat="dd.d", df="37.5"),
    dict(page="m2", kind=2, y=(741, 790), segs=[(987, 1010), (1022, 1056), (1067, 1078), (1089, 1123)], pat="dd.d", df="12.5", pady=6),
    dict(page="m3", kind=0, y=(337, 440), segs=PH_HDR, pat="d.dd", df="7.25"),
    dict(page="m3", kind=1, y=(342, 421), segs=TEMP_HDR, pat="dd.d", df="37.5"),
    dict(page="tm", kind=3, y=(471, 563), segs=[(614, 677), (694, 729), (755, 773), (792, 854), (866, 929)], pat="dd:dd", df="01:30", colon=(493, 561)),
]
PAD_X, PAD_Y = 10, 12  # le (px anh goc) quanh vung chu so
FIELD_CH = 5


def ph5(segs):
    """4 o (d . d d) -> 5 o (h d . d d) cung be rong tong: thu nho chu so de hien thi toi da 14.00."""
    a, b = segs[0][0], segs[-1][1]
    dot_w = segs[1][1] - segs[1][0]
    gap = 0.03 * (b - a)
    dw = (b - a - dot_w - 4 * gap) / 4.0
    out, x = [], float(a)
    for i in range(5):
        w = dot_w if i == 2 else dw
        out.append((int(round(x)), int(round(x + w))))
        x += w + gap
    return out


for _f in FIELDS:
    if _f["kind"] == 0:
        _f["segs"] = ph5(_f["segs"])
        _f["pat"] = "hd.dd"
        _f["df"] = "07.25"

# ------------------------------------------------------------------ toggle
# bbox vien thuoc (x0, y0, x1, y1) tren trang, anh goc 1536x1024.
# hit: vung cam ung (toa do anh goc). group chon donor cho trang thai doi nghich.
TOGGLES = [
    dict(name="PUMP_CIRC", page="m1", bbox=(170, 755, 415, 830), on=True, group="pump", hit=(131, 569, 468, 850)),
    dict(name="PUMP_INC", page="m1", bbox=(644, 755, 887, 830), on=False, group="pump", hit=(600, 569, 930, 850)),
    dict(name="PUMP_DEC", page="m1", bbox=(1111, 755, 1359, 830), on=False, group="pump", hit=(1062, 569, 1405, 850)),
    dict(name="BUZZER", page="m2", bbox=(1221, 771, 1416, 839), on=False, group="buzz", hit=(1190, 569, 1460, 850)),
    dict(name="LIGHT_RED", page="m3", bbox=(1060, 751, 1370, 831), on=False, group="light", hit=(985, 569, 1440, 850)),
    dict(name="LIGHT_GREEN", page="m3", bbox=(163, 751, 478, 831), on=True, group="light", hit=(100, 569, 545, 850)),
    dict(name="LIGHT_YELLOW", page="m3", bbox=(618, 751, 919, 831), on=False, group="light", hit=(550, 569, 985, 850)),
]
TOG_MARGIN = 10
# toggle dung lam mau cho trang thai doi nghich (chi so trong TOGGLES)
DONOR_ON = {"pump": 0, "light": 5, "buzz": 0}
DONOR_OFF = {"pump": 1, "light": 4, "buzz": 1}

# ------------------------------------------------------------------- swap
# Vung 2 trang thai: states[0], states[1] = vung nguon (cung kich thuoc) dung lam hinh cho trang thai do.
# Pump : 0 = STOPPED, 1 = RUNNING        Tank : 0 = SUFFICIENT, 1 = LOW LEVEL
PUMP_ROW = {"c": (135, 754, 405, 830), "i": (485, 754, 755, 830), "d": (827, 754, 1097, 830)}
A3_TANK = {"i": (120, 618, 520, 846), "d": (568, 618, 968, 846), "b": (1016, 618, 1416, 846)}
M2_TANK = {"i": (110, 638, 360, 842), "d": (389, 638, 639, 842), "b": (661, 638, 911, 842)}
SWAPS = [
    dict(name="APUMP_CIRC", page="a2", rect=PUMP_ROW["c"], src=(PUMP_ROW["i"], PUMP_ROW["c"]), default=1),
    dict(name="APUMP_INC", page="a2", rect=PUMP_ROW["i"], src=(PUMP_ROW["i"], PUMP_ROW["c"]), default=0),
    dict(name="APUMP_DEC", page="a2", rect=PUMP_ROW["d"], src=(PUMP_ROW["i"], PUMP_ROW["c"]), default=0),
    dict(name="ATANK_INC", page="a3", rect=A3_TANK["i"], src=(A3_TANK["i"], A3_TANK["d"]), default=0),
    dict(name="ATANK_DEC", page="a3", rect=A3_TANK["d"], src=(A3_TANK["i"], A3_TANK["d"]), default=1),
    dict(name="ATANK_BAL", page="a3", rect=A3_TANK["b"], src=(A3_TANK["i"], A3_TANK["d"]), default=0),
    dict(name="MTANK_INC", page="m2", rect=M2_TANK["i"], src=(M2_TANK["i"], M2_TANK["d"]), default=0),
    dict(name="MTANK_DEC", page="m2", rect=M2_TANK["d"], src=(M2_TANK["i"], M2_TANK["d"]), default=1),
    dict(name="MTANK_BAL", page="m2", rect=M2_TANK["b"], src=(M2_TANK["i"], M2_TANK["d"]), default=0),
]
SWAP_MARGIN = 6

# -------------------------------------------------------------------- nut
# (page, id, rect nhin thay, rect cam ung) - toa do anh goc 1536x1024
NAV_L = (0, 880, 330, 1024)
NAV_R = (1200, 880, 1536, 1024)
NAV_L_VIS = (36, 897, 300, 983)
NAV_R_VIS = (1233, 897, 1500, 983)
BUTTONS = [
    ("p1", "AUTO", (221, 721, 671, 903), (200, 700, 690, 915)),
    ("p1", "MANUAL", (892, 721, 1314, 903), (870, 700, 1335, 915)),
    ("p1", "HOME", (43, 921, 129, 1007), (0, 905, 230, 1024)),
    ("p1", "ABOUT", (1407, 921, 1500, 1007), (1306, 905, 1536, 1024)),
    ("a1", "HOME", NAV_L_VIS, NAV_L),
    ("a1", "NEXT", NAV_R_VIS, NAV_R),
    ("a2", "BACK", NAV_L_VIS, NAV_L),
    ("a2", "NEXT", NAV_R_VIS, NAV_R),
    ("a3", "BACK", NAV_L_VIS, NAV_L),
    ("a3", "HOME", NAV_R_VIS, NAV_R),
    ("m1", "HOME", NAV_L_VIS, NAV_L),
    ("m1", "NEXT", NAV_R_VIS, NAV_R),
    ("m2", "BACK", NAV_L_VIS, NAV_L),
    ("m2", "NEXT", NAV_R_VIS, NAV_R),
    ("m3", "BACK", NAV_L_VIS, NAV_L),
    ("m3", "HOME", NAV_R_VIS, NAV_R),
    ("ss", "BACK", (54, 846, 554, 969), (30, 820, 570, 1000)),
    ("ss", "READY", (986, 846, 1483, 969), (970, 820, 1506, 1000)),
]
BTN_IDS = ["AUTO", "MANUAL", "MEASURE", "HOME", "ABOUT", "BACK", "NEXT", "READY"]


def h2s(r):
    """Rect anh goc 1536x1024 (x0,y0,x1,y1) -> (x, y, w, h) px man hinh."""
    x0, y0, x1, y1 = r
    sx0, sx1 = int(round(x0 / KX)), int(round(x1 / KX))
    sy0, sy1 = int(round(y0 / KY)), int(round(y1 / KY))
    sx0, sy0 = max(0, sx0), max(0, sy0)
    sx1, sy1 = min(SW, sx1), min(SH, sy1)
    return (sx0, sy0, sx1 - sx0, sy1 - sy0)


# ---------------------------------------------------------- xu ly anh
def bayer(n):
    m = np.array([[0]])
    while m.shape[0] < n:
        m = np.block([[4 * m, 4 * m + 2], [4 * m + 3, 4 * m + 1]])
    return m


B8 = (bayer(8) + 0.5) / 64.0


def to565(rgb, x0=0, y0=0):
    """rgb uint8 (h,w,3) dat tai (x0,y0) tren man hinh -> uint16 RGB565 (Bayer theo toa do tuyet doi)."""
    h, w = rgb.shape[:2]
    ys = (np.arange(h) + y0) % 8
    xs = (np.arange(w) + x0) % 8
    t = B8[np.ix_(ys, xs)]
    s = rgb.astype(np.float32)
    r = np.clip(np.floor(s[:, :, 0] * 31 / 255.0 + t), 0, 31).astype(np.uint16)
    g = np.clip(np.floor(s[:, :, 1] * 63 / 255.0 + t), 0, 63).astype(np.uint16)
    b = np.clip(np.floor(s[:, :, 2] * 31 / 255.0 + t), 0, 31).astype(np.uint16)
    return (r << 11) | (g << 5) | b


def decode565(v):
    r = (v >> 11) & 31
    g = (v >> 5) & 63
    b = v & 31
    return np.stack([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)], axis=2).astype(np.uint8)


UNSHARP = ImageFilter.UnsharpMask(radius=0.8, percent=60, threshold=2)


def full_page(im):
    s = im.resize((SW, SH), Image.LANCZOS).filter(UNSHARP)
    return to565(np.asarray(s))


def render_crop(arr, srect, edit=None):
    """Render vung man hinh srect=(sx0,sy0,sx1,sy1) tu mang hi-res arr, giong het full_page.
    edit(crop, hx0, hy0) co the sua crop (float32, toa do hi-res) truoc khi thu nho."""
    sx0, sy0, sx1, sy1 = srect
    P = 4
    px0, py0, px1, py1 = max(0, sx0 - P), max(0, sy0 - P), min(SW, sx1 + P), min(SH, sy1 + P)
    hx0 = max(0, int(math.floor(px0 * KX)) - 12)
    hy0 = max(0, int(math.floor(py0 * KY)) - 12)
    hx1 = min(SRC_W, int(math.ceil(px1 * KX)) + 12)
    hy1 = min(SRC_H, int(math.ceil(py1 * KY)) + 12)
    crop = arr[hy0:hy1, hx0:hx1].astype(np.float32)
    if edit is not None:
        crop = edit(crop, hx0, hy0)
    img = Image.fromarray(np.clip(crop + 0.5, 0, 255).astype(np.uint8))
    box = (px0 * KX - hx0, py0 * KY - hy0, px1 * KX - hx0, py1 * KY - hy0)
    s = img.resize((px1 - px0, py1 - py0), Image.LANCZOS, box=box).filter(UNSHARP)
    a = np.asarray(s)[sy0 - py0 : sy1 - py0, sx0 - px0 : sx1 - px0]
    return to565(a, sx0, sy0)


def inpaint(arr, x0, y0, x1, y1):
    """Xoa vung [x0,x1)x[y0,y1) bang noi suy Coons tu vien ngoai (nen toi, muot)."""
    x0, y0 = max(x0, 4), max(y0, 4)
    x1, y1 = min(x1, SRC_W - 4), min(y1, SRC_H - 4)
    h, w = y1 - y0, x1 - x0
    left = arr[y0:y1, x0 - 4 : x0 - 1].mean(axis=1)
    right = arr[y0:y1, x1 + 1 : x1 + 4].mean(axis=1)
    top = arr[y0 - 4 : y0 - 1, x0:x1].mean(axis=0)
    bot = arr[y1 + 1 : y1 + 4, x0:x1].mean(axis=0)
    wx = np.linspace(0, 1, w, dtype=np.float32)[None, :, None]
    wy = np.linspace(0, 1, h, dtype=np.float32)[:, None, None]
    horiz = left[:, None, :] * (1 - wx) + right[:, None, :] * wx
    vert = top[None, :, :] * (1 - wy) + bot[None, :, :] * wy
    c00, c01 = left[0], right[0]
    c10, c11 = left[-1], right[-1]
    bil = (c00 * (1 - wx) + c01 * wx) * (1 - wy) + (c10 * (1 - wx) + c11 * wx) * wy
    arr[y0:y1, x0:x1] = horiz + vert - bil


# ------------------------------------------------------------ chu so
class FieldGen:
    """Sinh sprite chu so cho 1 truong, cung kieu voi anh mau."""

    def __init__(self, f, orig):
        self.f = f
        y0, y1 = f["y"]
        self.y0, self.y1 = y0, y1
        self.H = y1 - y0 + 1
        segs = f["segs"]
        self.cx = [(a + b) / 2.0 for a, b in segs]
        # o (slot) tinh theo px man hinh, lien tiep nhau
        edges = [segs[0][0] - PAD_X]
        for i in range(1, len(segs)):
            edges.append((segs[i - 1][1] + segs[i][0]) / 2.0)
        edges.append(segs[-1][1] + PAD_X)
        self.sx_edges = [int(round(e / KX)) for e in edges]
        py = f.get("pady", PAD_Y)
        self.sy0 = int(math.floor((y0 - py) / KY))
        self.sy1 = int(math.ceil((y1 + py) / KY))
        self.slots = [(self.sx_edges[i], self.sy0, self.sx_edges[i + 1], self.sy1) for i in range(len(segs))]
        # mau theo hang lay tu anh mau
        reg = orig[y0 : y1 + 1, segs[0][0] : segs[-1][1] + 1]
        mask = reg.min(axis=2) > 170
        rows = np.full((self.H, 3), np.nan, dtype=np.float32)
        for r in range(self.H):
            if mask[r].any():
                rows[r] = reg[r][mask[r]].mean(axis=0)
        idx = np.arange(self.H)
        ok = ~np.isnan(rows[:, 0])
        for c in range(3):
            rows[:, c] = np.interp(idx, idx[ok], rows[ok, c])
        k = np.ones(5) / 5.0
        for c in range(3):
            p = np.pad(rows[:, c], 2, mode="edge")
            rows[:, c] = np.convolve(p, k, mode="valid")
        self.rowcol = rows
        self._gb = {}
        self._off = {}
        self._fit_font()
        self.glow_gain, self.glow_sig, self.glow_col = 0.6, 0.06, np.array([90, 190, 255], np.float32)

    def _fit_font(self):
        f200 = ImageFont.truetype(FONT, 200)
        l, t, r, b = f200.getbbox("7", anchor="ls")
        size = 200.0 * self.H / (b - t)
        self.size4 = int(round(size * 4))
        self.f4 = ImageFont.truetype(FONT, self.size4)
        ratios = []
        for ch, (a, b2) in zip(self.f["df"], self.f["segs"]):
            if ch in "1.:":
                continue
            m = self._glyph_big(ch)
            ratios.append(((b2 - a + 1) * 4.0) / m.size[0])
        self.wx = float(np.median(ratios))
        self.dot_scale = 1.0
        if "." in self.f["pat"]:
            m = self._glyph_big(".")
            dot_seg = self.f["segs"][self.f["pat"].index(".")]
            self.dot_scale = (dot_seg[1] - dot_seg[0] + 1) * 4.0 / m.size[0]

    def _glyph_big(self, ch):
        if ch in self._gb:
            return self._gb[ch]
        S = self.size4
        im = Image.new("L", (S * 2, S * 2), 0)
        d = ImageDraw.Draw(im)
        bl = int(S * 1.3)
        d.text((S // 2, bl), ch, font=self.f4, fill=255, anchor="ls")
        a = np.asarray(im)
        ys, xs = np.nonzero(a > 0)
        r0, r1, c0, c1 = ys.min(), ys.max(), xs.min(), xs.max()
        m = im.crop((int(c0), int(r0), int(c1) + 1, int(r1) + 1))
        self._gb[ch] = m
        self._off[ch] = (int(bl - r0), int(r1 + 1 - bl))
        return m

    def glyph_mask(self, ch, slot):
        m = self._glyph_big(ch)
        top_off, _ = self._off[ch]
        if ch == ":":
            a, b = self.f["segs"][slot]
            ct, cb = self.f["colon"]
            w, h = b - a + 1, cb - ct + 1
            mm = np.asarray(m.resize((w, h), Image.LANCZOS)).astype(np.float32) / 255.0
            return mm, -w / 2.0, -float(self.y1 + 1 - ct)
        if ch == ".":
            sx = sy = self.dot_scale / 4.0
        else:
            sx, sy = self.wx / 4.0, 1.0 / 4.0
        w = max(1, int(round(m.size[0] * sx)))
        h = max(1, int(round(m.size[1] * sy)))
        mm = np.asarray(m.resize((w, h), Image.LANCZOS)).astype(np.float32) / 255.0
        return mm, -w / 2.0, -top_off * sy

    def compose(self, crop, hx0, hy0, slot, ch):
        mm, ox, oy = self.glyph_mask(ch, slot)
        cx = self.cx[slot]
        yb = self.y1 + 1
        gx = int(round(cx + ox)) - hx0
        gy = int(round(yb + oy)) - hy0
        H, W = crop.shape[:2]
        canvas = np.zeros((H, W), np.float32)
        h, w = mm.shape
        xa, ya = max(0, gx), max(0, gy)
        xb, yb2 = min(W, gx + w), min(H, gy + h)
        if xb > xa and yb2 > ya:
            canvas[ya:yb2, xa:xb] = mm[ya - gy : yb2 - gy, xa - gx : xb - gx]
        return self._shade(crop, canvas, hy0)

    def _shade(self, crop, mask, hy0):
        sig = max(1.0, self.glow_sig * self.H)
        m8 = Image.fromarray((mask * 255).astype(np.uint8))
        glow = np.asarray(m8.filter(ImageFilter.GaussianBlur(sig))).astype(np.float32) / 255.0
        g = np.clip(glow * self.glow_gain * 2.0, 0, 1)[:, :, None]
        out = crop * (1 - g) + self.glow_col[None, None, :] * g
        core = np.asarray(m8.filter(ImageFilter.GaussianBlur(0.5))).astype(np.float32) / 255.0
        rr = np.clip(np.arange(crop.shape[0]) + hy0 - self.y0, 0, self.H - 1)
        col = self.rowcol[rr][:, None, :]
        return out * (1 - core[:, :, None]) + col * core[:, :, None]

    def clean_box(self):
        return (
            int(math.floor(self.sx_edges[0] * KX)),
            int(math.floor(self.sy0 * KY)),
            int(math.ceil(self.sx_edges[-1] * KX)),
            int(math.ceil(self.sy1 * KY)),
        )


def tune_glow(fg, clean, orig):
    """Chon he so glow/mau gan nhat voi anh mau (so sanh hi-res tren chuoi mac dinh)."""
    x0, y0, x1, y1 = fg.clean_box()
    ref = orig[y0:y1, x0:x1].astype(np.float32)
    best = None
    for gain in (0.2, 0.4, 0.6, 0.9):
        for sigf in (0.04, 0.07, 0.11):
            for col in ((60, 150, 255), (100, 200, 255), (160, 230, 255)):
                fg.glow_gain, fg.glow_sig, fg.glow_col = gain, sigf, np.array(col, np.float32)
                crop = clean[y0:y1, x0:x1].copy()
                for i, ch in enumerate(fg.f["df"]):
                    crop = fg.compose(crop, x0, y0, i, ch)
                err = float(np.abs(crop - ref).mean())
                if best is None or err < best[0]:
                    best = (err, gain, sigf, col)
    fg.glow_gain, fg.glow_sig, fg.glow_col = best[1], best[2], np.array(best[3], np.float32)
    return best


# -------------------------------------------------------- toggle / swap
def box_srect(bbox, m):
    x0, y0, x1, y1 = bbox
    return (
        max(0, int(math.floor((x0 - m) / KX))),
        max(0, int(math.floor((y0 - m) / KY))),
        min(SW, int(math.ceil((x1 + m) / KX))),
        min(SH, int(math.ceil((y1 + m) / KY))),
    )


def variant(tarr, tbox, darr, dbox, m):
    """Render vung tbox cua tarr sau khi dan hinh dbox cua darr (co dan/co) len tren."""
    srect = box_srect(tbox, m)
    x0, y0, x1, y1 = tbox
    tgt = (x0 - m, y0 - m, x1 + m, y1 + m)
    d = dbox
    dsrc = Image.fromarray(darr[d[1] - m : d[3] + m, d[0] - m : d[2] + m])
    dres = np.asarray(dsrc.resize((tgt[2] - tgt[0], tgt[3] - tgt[1]), Image.LANCZOS)).astype(np.float32)

    def edit(crop, hx0, hy0):
        ya, xa = tgt[1] - hy0, tgt[0] - hx0
        crop[ya : ya + dres.shape[0], xa : xa + dres.shape[1]] = dres
        return crop

    return srect, render_crop(tarr, srect, edit)


def make_toggle_sprites(origs):
    out = []
    for t in TOGGLES:
        arr = origs[t["page"]]
        srect = box_srect(t["bbox"], TOG_MARGIN)
        own = render_crop(arr, srect)  # trang thai mac dinh = pixel goc
        d = TOGGLES[(DONOR_OFF if t["on"] else DONOR_ON)[t["group"]]]
        _, other = variant(arr, t["bbox"], origs[d["page"]], d["bbox"], TOG_MARGIN)
        out.append((srect, {"on": own, "off": other} if t["on"] else {"on": other, "off": own}))
    return out


def make_swap_sprites(origs):
    out = []
    font_badge_a3 = ImageFont.truetype(FONT, 25)
    font_badge_m2 = ImageFont.truetype(FONT, 22)
    for s in SWAPS:
        arr = origs[s["page"]]
        srect = None
        imgs = []
        if s["name"] == "ATANK_BAL":
            srect = box_srect(s["rect"], SWAP_MARGIN)
            im0 = render_crop(arr, srect)
            x0, y0, x1, y1 = s["rect"]
            card_b = Image.fromarray(arr[y0:y1, x0:x1].copy())
            dx0, dy0, dx1, dy1 = A3_TANK["d"]
            card_d = Image.fromarray(arr[dy0:dy1, dx0:dx1])
            red_pill = card_d.crop((35, 160, 365, 222))
            card_b.paste(red_pill, (35, 160))
            d_a3 = ImageDraw.Draw(card_b)
            # Xoa sach se toan bo chu cu LOW LEVEL (x=105..350)
            d_a3.rectangle([105, 165, 350, 215], fill=(6, 23, 46))
            # Ve chu moi HIGH LEVEL mau vang
            d_a3.text((228, 190), "HIGH LEVEL", font=font_badge_a3, anchor="mm", fill=(251, 191, 46))
            arr_high = arr.copy()
            arr_high[y0:y1, x0:x1] = np.asarray(card_b)
            im1 = render_crop(arr_high, srect)
            imgs = [im0, im1]
        elif s["name"] == "MTANK_BAL":
            srect = box_srect(s["rect"], SWAP_MARGIN)
            im0 = render_crop(arr, srect)
            x0, y0, x1, y1 = s["rect"]
            card_b = Image.fromarray(arr[y0:y1, x0:x1].copy())
            dx0, dy0, dx1, dy1 = M2_TANK["d"]
            card_d = Image.fromarray(arr[dy0:dy1, dx0:dx1])
            red_pill = card_d.crop((15, 145, 235, 198))
            card_b.paste(red_pill, (15, 145))
            d_m2 = ImageDraw.Draw(card_b)
            # Xoa sach se toan bo chu cu LOW LEVEL (x=70..230)
            d_m2.rectangle([70, 150, 230, 194], fill=(6, 23, 46))
            # Ve chu moi HIGH LEVEL mau vang
            d_m2.text((150, 172), "HIGH LEVEL", font=font_badge_m2, anchor="mm", fill=(251, 191, 46))
            arr_high = arr.copy()
            arr_high[y0:y1, x0:x1] = np.asarray(card_b)
            im1 = render_crop(arr_high, srect)
            imgs = [im0, im1]
        else:
            for st in s["src"]:
                srect, im = variant(arr, s["rect"], arr, st, SWAP_MARGIN)
                imgs.append(im)
        out.append((srect, imgs))
    return out


# --------------------------------------------------------------- slider
# Thanh pH Set Point tren Auto 1 (7.00 .. 8.00). Nen duoc xoa nui + phan to mau (tile lai thanh trong),
# firmware ve lai bang 2 dai (trong / da to) + nui co alpha.
SL_X0, SL_X1, SL_Y0, SL_Y1 = 120, 1420, 636, 730  # vung dai (anh goc)
SL_PX0, SL_PXW = 171.0, 1190.0  # x tam nui (anh goc) tai 7.00 va be rong 7.00 -> 8.00
SL_KC = (769.0, 687.0)  # tam nui trong anh mau (7.50)
SL_KRECT = (152, 152, 169, 171)  # o nui tren man hinh (17 x 19), cot 160 la tam
SL_TICK = SL_PXW / 12.0
SL_HIT = (100, 620, 1440, 760)


def build_slider(arr_u8):
    """Sua arr_u8 (nen Auto 1) thanh dang thanh trong; tra ve sprite."""
    src = arr_u8.astype(np.float32)
    W = SL_X1 - SL_X0
    E = np.empty((SL_Y1 - SL_Y0, W, 3), np.float32)
    for x in range(SL_X0, SL_X1):
        if x < 230:
            s = 1534 - x
        elif x >= 880:
            s = x
        else:
            s = x + int(round(math.ceil((880 - x) / SL_TICK) * SL_TICK))
        E[:, x - SL_X0] = src[SL_Y0:SL_Y1, s]
    F = E.copy()
    for x in range(SL_X0, SL_X1):
        F[645 - SL_Y0 : 712 - SL_Y0, x - SL_X0] = src[645:712, min(x, 715)]
    arrE, arrF = src.copy(), src.copy()
    arrE[SL_Y0:SL_Y1, SL_X0:SL_X1] = E
    arrF[SL_Y0:SL_Y1, SL_X0:SL_X1] = F
    sr = (int(SL_X0 // KX), int(SL_Y0 // KY), int(math.ceil(SL_X1 / KX)), int(math.ceil(SL_Y1 / KY)))
    sp_e, sp_f = render_crop(arrE, sr), render_crop(arrF, sr)
    sp_k = render_crop(src, SL_KRECT)
    kx0, ky0, kx1, ky1 = SL_KRECT
    alpha = np.zeros((ky1 - ky0, kx1 - kx0), np.uint8)
    for j in range(alpha.shape[0]):
        for i in range(alpha.shape[1]):
            d = math.hypot((kx0 + i + 0.5) * KX - SL_KC[0], (ky0 + j + 0.5) * KY - SL_KC[1])
            alpha[j, i] = int(round(min(1.0, max(0.0, (42.0 - d) / 8.0)) * 255))
    arr_u8[SL_Y0:SL_Y1, SL_X0:SL_X1] = np.clip(E + 0.5, 0, 255).astype(np.uint8)
    return dict(rect=sr, empty=sp_e, full=sp_f, knob=sp_k, alpha=alpha)


def slider_preview(base, sl, v):
    """Ghep thanh o gia tri v len mang RGB565 base (giong firmware)."""
    sx0, sy0, sx1, sy1 = sl["rect"]
    xs = int((SL_PX0 + (v - 7.0) * SL_PXW) // KX)
    buf = sl["empty"].copy()
    cols = np.arange(sx0, sx1) < xs
    buf[:, cols] = sl["full"][:, cols]
    rgb = decode565(buf).astype(np.float32)
    kx0, ky0, kx1, ky1 = SL_KRECT
    left, top = xs - 8 - sx0, ky0 - sy0
    a = (sl["alpha"].astype(np.float32) / 255.0)[:, :, None]
    k = decode565(sl["knob"]).astype(np.float32)
    reg = rgb[top : top + ky1 - ky0, left : left + kx1 - kx0]
    rgb[top : top + ky1 - ky0, left : left + kx1 - kx0] = k * a + reg * (1 - a)
    base[sy0:sy1, sx0:sx1] = to565(rgb.astype(np.uint8), sx0, sy0)


# --------------------------------------------------------------- xuat C
def c_bytes(name, a565):
    b = a565.astype(">u2").tobytes()
    lines = [f"static const uint8_t {name}[{len(b)}] __attribute__((aligned(4))) = {{"]
    for i in range(0, len(b), 32):
        lines.append(",".join(str(x) for x in b[i : i + 32]) + ",")
    lines.append("};")
    return "\n".join(lines) + "\n"


def gname(fi, si, ch):
    return f"f{fi}_s{si}_{'p' if ch == '.' else 'c' if ch == ':' else ch}"


def main():
    os.makedirs(OUT_ASSETS, exist_ok=True)
    os.makedirs(OUT_TMP, exist_ok=True)

    origs, base565, page_bytes = {}, {}, {}
    for fn, sym, stem, key, _ in PAGES:
        print(f"[*] {fn} -> {stem}")
        im = Image.open(os.path.join("UI", fn)).convert("RGB")
        assert im.size == (SRC_W, SRC_H), im.size
        origs[key] = np.asarray(im).copy()
        slider = None
        if key == "a1":
            slider = build_slider(origs[key])
            im = Image.fromarray(origs[key])
            slider_sprites = slider
        v = full_page(im)
        base565[key] = v
        raw = v.astype(">u2").tobytes()
        with open(os.path.join(OUT_ASSETS, f"{stem}.bin"), "wb") as f:
            f.write(raw)
        page_bytes[sym] = raw
        Image.fromarray(decode565(v)).save(os.path.join(OUT_TMP, f"{stem}_preview.png"))

    # ---- sprite so
    clean = {}
    for f in FIELDS:
        if f["page"] not in clean:
            clean[f["page"]] = origs[f["page"]].astype(np.float32)
    fgens = []
    for f in FIELDS:
        fg = FieldGen(f, origs[f["page"]])
        inpaint(clean[f["page"]], *fg.clean_box())
        fgens.append(fg)
    for fg in fgens:
        e = tune_glow(fg, clean[fg.f["page"]], origs[fg.f["page"]])
        print(f"    tune {fg.f['page']} {fg.f['df']}: err={e[0]:.1f} gain={e[1]} sig={e[2]} col={e[3]}")

    field_sprites = []
    for fg in fgens:
        arr = clean[fg.f["page"]]
        per_slot = []
        for si, srect in enumerate(fg.slots):
            d = {}
            pc = fg.f["pat"][si]
            for ch in pc if pc in ".:" else ("01" if pc == "h" else "0123456789"):
                d[ch] = render_crop(arr, srect, lambda crop, hx0, hy0, si=si, ch=ch, fg=fg: fg.compose(crop, hx0, hy0, si, ch))
            per_slot.append(d)
        field_sprites.append(per_slot)

    toggle_sprites = make_toggle_sprites(origs)
    swap_sprites = make_swap_sprites(origs)

    # ---- C: anh nen
    with open(os.path.join(OUT_SRC, "ui_images.c"), "w", encoding="utf-8") as f:
        f.write('/* Tu dong sinh boi tools/make_assets.py - khong sua tay */\n#include "ui_assets.h"\n\n')
        for sym, raw in page_bytes.items():
            f.write(f"const uint8_t {sym}[{len(raw)}] __attribute__((aligned(4))) = {{\n")
            for i in range(0, len(raw), 32):
                f.write(",".join(str(x) for x in raw[i : i + 32]) + ",\n")
            f.write("};\n\n")

    # ---- C: sprite + bang du lieu
    with open(os.path.join(OUT_SRC, "ui_data.c"), "w", encoding="utf-8") as f:
        f.write('/* Tu dong sinh boi tools/make_assets.py - khong sua tay */\n#include "ui_assets.h"\n\n')
        for fi, per_slot in enumerate(field_sprites):
            for si, d in enumerate(per_slot):
                for ch, a in d.items():
                    f.write(c_bytes(gname(fi, si, ch), a))
        for ti, (srect, sp) in enumerate(toggle_sprites):
            f.write(c_bytes(f"t{ti}_off", sp["off"]))
            f.write(c_bytes(f"t{ti}_on", sp["on"]))
        for wi, (srect, imgs) in enumerate(swap_sprites):
            f.write(c_bytes(f"w{wi}_0", imgs[0]))
            f.write(c_bytes(f"w{wi}_1", imgs[1]))
        f.write(c_bytes("sl_empty", slider_sprites["empty"]))
        f.write(c_bytes("sl_full", slider_sprites["full"]))
        f.write(c_bytes("sl_knob", slider_sprites["knob"]))
        al = slider_sprites["alpha"].flatten()
        f.write("static const uint8_t sl_alpha[%d] = {%s};\n" % (len(al), ",".join(str(int(x)) for x in al)))

        f.write("\nconst ui_field_t ui_fields[UI_FIELD_COUNT] = {\n")
        for fi, fg in enumerate(fgens):
            ff = fg.f
            f.write("    {\n")
            f.write(f"        .page = UI_PAGE_{PAGE_ENUM[ff['page']]}, .kind = {ff['kind']}, .pat = \"{ff['pat']}\", .def = \"{ff['df']}\",\n")
            f.write("        .slot = {" + ", ".join("{%d, %d, %d, %d}" % (s[0], s[1], s[2] - s[0], s[3] - s[1]) for s in fg.slots) + "},\n")
            f.write("        .glyph = {\n")
            for si, d in enumerate(field_sprites[fi]):
                ptrs = [gname(fi, si, c) if c in d else "0" for c in "0123456789"]
                ptrs.append(gname(fi, si, "." if "." in d else ":") if ("." in d or ":" in d) else "0")
                f.write("            {" + ", ".join(ptrs) + "},\n")
            f.write("        },\n    },\n")
        f.write("};\n\n")

        f.write("const ui_toggle_t ui_toggles[UI_TOG_COUNT] = {\n")
        for ti, (t, (srect, sp)) in enumerate(zip(TOGGLES, toggle_sprites)):
            f.write(
                "    {.page = UI_PAGE_%s, .r = {%d, %d, %d, %d}, .hit = {%d, %d, %d, %d}, .def_on = %d, .img = {t%d_off, t%d_on}},\n"
                % (PAGE_ENUM[t["page"]], srect[0], srect[1], srect[2] - srect[0], srect[3] - srect[1], *h2s(t["hit"]), 1 if t["on"] else 0, ti, ti)
            )
        f.write("};\n\n")

        f.write("const ui_swap_t ui_swaps[UI_SW_COUNT] = {\n")
        for wi, (s, (srect, imgs)) in enumerate(zip(SWAPS, swap_sprites)):
            f.write(
                "    {.page = UI_PAGE_%s, .def = %d, .r = {%d, %d, %d, %d}, .img = {w%d_0, w%d_1}},\n"
                % (PAGE_ENUM[s["page"]], s["default"], srect[0], srect[1], srect[2] - srect[0], srect[3] - srect[1], wi, wi)
            )
        f.write("};\n\n")

        sr = slider_sprites["rect"]
        kx0, ky0, kx1, ky1 = SL_KRECT
        hx, hy, hw, hh = h2s(SL_HIT)
        f.write(
            "const ui_slider_t ui_slider = {.page = UI_PAGE_AUTO1, .r = {%d, %d, %d, %d}, .hit = {%d, %d, %d, %d},\n"
            "    .empty = sl_empty, .full = sl_full, .knob = sl_knob, .alpha = sl_alpha,\n"
            "    .kw = %d, .kh = %d, .kdx = -8, .ky = %d, .x0 = %.1ff, .w = %.1ff};\n\n"
            % (sr[0], sr[1], sr[2] - sr[0], sr[3] - sr[1], hx, hy, hw, hh, kx1 - kx0, ky1 - ky0, ky0, SL_PX0, SL_PXW)
        )

        f.write("const ui_button_t ui_buttons[UI_BTN_COUNT] = {\n")
        for page, bid, vis, hit in BUTTONS:
            f.write(
                "    {.page = UI_PAGE_%s, .id = UI_BTN_%s, .r = {%d, %d, %d, %d}, .hit = {%d, %d, %d, %d}},\n"
                % (PAGE_ENUM[page], bid, *h2s(vis), *h2s(hit))
            )
        f.write("};\n")

    with open(os.path.join(OUT_SRC, "ui_assets.h"), "w", encoding="utf-8") as f:
        f.write("/* Tu dong sinh boi tools/make_assets.py - khong sua tay */\n#pragma once\n#include <stdint.h>\n\n")
        f.write("#define UI_SCREEN_W 320\n#define UI_SCREEN_H 240\n#define UI_FRAME_BYTES (UI_SCREEN_W * UI_SCREEN_H * 2)\n\n")
        f.write("enum {\n" + "".join(f"    UI_PAGE_{p[4]},\n" for p in PAGES) + "    UI_PAGE_COUNT\n};\n")
        f.write("extern const uint8_t " + ", ".join(f"{p[1]}[]" for p in PAGES) + ";\n\n")
        f.write("typedef struct { int16_t x, y, w, h; } ui_rect_t;\n\n")
        f.write("/* Truong so: pat 'd' = chu so, '.' / ':' = dau. glyph[o][0..9] = chu so, glyph[o][10] = dau cham / hai cham */\n")
        f.write("enum { UI_KIND_PH, UI_KIND_TEMP, UI_KIND_FLOW, UI_KIND_TIMER, UI_KIND_SETPOINT };\n")
        f.write("#define UI_FIELD_CH %d\n#define UI_FIELD_COUNT %d\n" % (FIELD_CH, len(FIELDS)))
        f.write("typedef struct {\n    uint8_t page, kind;\n    char pat[UI_FIELD_CH + 1];\n    char def[UI_FIELD_CH + 1];\n")
        f.write("    ui_rect_t slot[UI_FIELD_CH];\n    const uint8_t *glyph[UI_FIELD_CH][11];\n} ui_field_t;\n")
        f.write("extern const ui_field_t ui_fields[UI_FIELD_COUNT];\n\n")
        f.write("/* Toggle. img[0] = OFF, img[1] = ON */\n")
        for i, t in enumerate(TOGGLES):
            f.write(f"#define UI_TOG_{t['name']} {i}\n")
        f.write("#define UI_TOG_COUNT %d\n" % len(TOGGLES))
        f.write("typedef struct {\n    uint8_t page, def_on;\n    ui_rect_t r, hit;\n    const uint8_t *img[2];\n} ui_toggle_t;\n")
        f.write("extern const ui_toggle_t ui_toggles[UI_TOG_COUNT];\n\n")
        f.write("/* Vung 2 trang thai. Pump: img[0] = STOPPED, img[1] = RUNNING. Tank: img[0] = SUFFICIENT, img[1] = LOW LEVEL */\n")
        for i, s in enumerate(SWAPS):
            f.write(f"#define UI_SW_{s['name']} {i}\n")
        f.write("#define UI_SW_COUNT %d\n" % len(SWAPS))
        f.write("typedef struct {\n    uint8_t page, def;\n    ui_rect_t r;\n    const uint8_t *img[2];\n} ui_swap_t;\n")
        f.write("extern const ui_swap_t ui_swaps[UI_SW_COUNT];\n\n")
        f.write("/* Thanh pH Set Point (Auto 1): dai r = [x, y, w, h] gom track + nui; x nui (anh goc 1536) = x0 + (v - 7.00) * w */\n")
        f.write("#define UI_SLIDER_MIN_X100 700\n#define UI_SLIDER_MAX_X100 800\n")
        f.write("typedef struct {\n    uint8_t page;\n    ui_rect_t r, hit;\n    const uint8_t *empty, *full, *knob, *alpha;\n    int16_t kw, kh, kdx, ky;\n    float x0, w;\n} ui_slider_t;\n")
        f.write("extern const ui_slider_t ui_slider;\n\n")
        f.write("enum { " + ", ".join(f"UI_BTN_{b}" for b in BTN_IDS) + " };\n")
        f.write("#define UI_BTN_COUNT %d\n" % len(BUTTONS))
        f.write("typedef struct {\n    uint8_t page, id;\n    ui_rect_t r, hit;\n} ui_button_t;\n")
        f.write("extern const ui_button_t ui_buttons[UI_BTN_COUNT];\n")

    # ---- preview QA: nen + sprite gia tri khac + trang thai dao + vung cam ung
    alt = {0: "14.00", 1: "36.8", 2: "13.7", 3: "08:42", 4: "7.18"}
    slider_preview(base565["a1"], slider_sprites, 7.18)
    for key in PAGE_IDX:
        v = base565[key].copy()
        has = False
        for fi, fg in enumerate(fgens):
            if fg.f["page"] != key:
                continue
            has = True
            txt = alt[fg.f["kind"]]
            for si, srect in enumerate(fg.slots):
                v[srect[1] : srect[3], srect[0] : srect[2]] = field_sprites[fi][si][txt[si]]
        for t, (srect, sp) in zip(TOGGLES, toggle_sprites):
            if t["page"] == key:
                has = True
                v[srect[1] : srect[3], srect[0] : srect[2]] = sp["off"] if t["on"] else sp["on"]
        for s, (srect, imgs) in zip(SWAPS, swap_sprites):
            if s["page"] == key:
                has = True
                v[srect[1] : srect[3], srect[0] : srect[2]] = imgs[1 - s["default"]]
        btns = [b for b in BUTTONS if b[0] == key]
        if has:
            Image.fromarray(decode565(v)).resize((640, 480), Image.LANCZOS).save(os.path.join(OUT_TMP, f"alt_{key}.png"))
        if btns:
            im = Image.fromarray(decode565(base565[key])).resize((640, 480), Image.LANCZOS)
            d = ImageDraw.Draw(im)
            for _, bid, vis, hit in btns:
                x, y, w, h = h2s(hit)
                d.rectangle([x * 2, y * 2, (x + w) * 2 - 1, (y + h) * 2 - 1], outline=(255, 0, 0))
                x, y, w, h = h2s(vis)
                d.rectangle([x * 2, y * 2, (x + w) * 2 - 1, (y + h) * 2 - 1], outline=(255, 255, 0))
                d.text((x * 2 + 3, y * 2 + 3), bid, fill=(255, 255, 255))
            im.save(os.path.join(OUT_TMP, f"hit_{key}.png"))

    print(f"[+] Xong. Anh nen: {sum(len(r) for r in page_bytes.values())} byte")


if __name__ == "__main__":
    main()
