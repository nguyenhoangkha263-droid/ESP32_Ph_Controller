# -*- coding: utf-8 -*-
"""Ve cac luu do cho bao cao DATN (Pillow). Chay: python tools/make_flowcharts.py -> tmp/flow/*.png"""
import os
from PIL import Image, ImageDraw, ImageFont

OUT = os.path.join(os.path.dirname(__file__), '..', 'tmp', 'flow')
os.makedirs(OUT, exist_ok=True)
SS = 2            # sieu lay mau
FS = 30           # co chu (px, truoc SS)
FONT = ImageFont.truetype('C:/Windows/Fonts/times.ttf', FS * SS)
FONT_S = ImageFont.truetype('C:/Windows/Fonts/times.ttf', int(FS * 0.85) * SS)
INK = (64, 64, 64)
FILLS = {
    'proc': (242, 242, 242), 'term': (242, 242, 242), 'dec': (255, 240, 204),
    'ok': (226, 239, 218), 'err': (252, 228, 214), 'io': (222, 234, 246), 'note': (255, 255, 255),
    'state': (222, 234, 246),
}


def tsize(lines, font=FONT):
    w = 0
    for ln in lines:
        b = font.getbbox(ln)
        w = max(w, b[2] - b[0])
    lh = int(FS * SS * 1.22)
    return w, lh * len(lines), lh


class Node:
    def __init__(self, kind, text, x, y, w=None, h=None, fill=None):
        self.kind, self.lines = kind, text.split('\n')
        tw, th, self.lh = tsize(self.lines)
        if kind == 'dec':
            W = int(tw * 1.55) + 50 * SS
            H = int(th * 1.75) + 34 * SS
        else:
            W = tw + 44 * SS
            H = th + 30 * SS
        self.w = (w * SS) if w else W
        self.h = (h * SS) if h else H
        self.x, self.y = x * SS, y * SS
        self.fill = FILLS.get(fill or kind)
        self.dashed = (kind == 'note')

    def a(self, side, d=0):
        d *= SS
        return {'t': (self.x + d, self.y - self.h // 2), 'b': (self.x + d, self.y + self.h // 2),
                'l': (self.x - self.w // 2, self.y + d), 'r': (self.x + self.w // 2, self.y + d)}[side]


class Chart:
    def __init__(self):
        self.nodes, self.edges = [], []

    def n(self, kind, text, x, y, **kw):
        nd = Node(kind, text, x, y, **kw)
        self.nodes.append(nd)
        return nd

    def e(self, a, sa, b, sb, label=None, via=None, da=0, db=0, lpos=None, dashed=False):
        p0, p1 = a.a(sa, da), b.a(sb, db)
        pts = [p0]
        if via:
            pts += [(vx * SS, vy * SS) for vx, vy in via]
        else:
            if sa in 'bt' and sb in 'bt' and p0[0] != p1[0]:
                my = (p0[1] + p1[1]) // 2
                pts += [(p0[0], my), (p1[0], my)]
            elif sa in 'lr' and sb in 'lr' and p0[1] != p1[1]:
                mx = (p0[0] + p1[0]) // 2
                pts += [(mx, p0[1]), (mx, p1[1])]
            elif sa in 'bt' and sb in 'lr' and p0[0] != p1[0] and p0[1] != p1[1]:
                pts += [(p0[0], p1[1])]
            elif sa in 'lr' and sb in 'bt' and p0[0] != p1[0] and p0[1] != p1[1]:
                pts += [(p1[0], p0[1])]
        pts.append(p1)
        self.edges.append((pts, label, lpos, dashed))

    def render(self, name, margin=30):
        xs, ys = [], []
        for nd in self.nodes:
            xs += [nd.x - nd.w // 2, nd.x + nd.w // 2]
            ys += [nd.y - nd.h // 2, nd.y + nd.h // 2]
        for pts, *_ in self.edges:
            for px, py in pts:
                xs.append(px); ys.append(py)
        x0, y0 = min(xs) - margin * SS, min(ys) - margin * SS
        W, H = max(xs) + margin * SS - x0, max(ys) + margin * SS - y0
        img = Image.new('RGB', (int(W), int(H)), 'white')
        d = ImageDraw.Draw(img)
        sh = lambda p: (p[0] - x0, p[1] - y0)
        # canh
        for pts, label, lpos, dashed in self.edges:
            P = [sh(p) for p in pts]
            for i in range(len(P) - 1):
                if dashed:
                    self._dash(d, P[i], P[i + 1])
                else:
                    d.line([P[i], P[i + 1]], fill=INK, width=3 * SS)
            # mui ten
            (ax, ay), (bx, by) = P[-2], P[-1]
            L = 15 * SS
            if abs(bx - ax) < 1:
                s = 1 if by > ay else -1
                d.polygon([(bx, by), (bx - 8 * SS, by - s * L), (bx + 8 * SS, by - s * L)], fill=INK)
            else:
                s = 1 if bx > ax else -1
                d.polygon([(bx, by), (bx - s * L, by - 8 * SS), (bx - s * L, by + 8 * SS)], fill=INK)
            if label:
                if lpos:
                    lx, ly = lpos[0] * SS - x0, lpos[1] * SS - y0
                else:
                    sx, sy = P[0]
                    nx, ny = P[1]
                    tw0 = tsize([label.split('\n')[0]], FONT_S)[0]
                    if abs(nx - sx) < 1:      # canh doc
                        lx, ly = sx + 14 * SS, (sy + 8 * SS if ny > sy else sy - 36 * SS)
                    else:                      # canh ngang
                        lx = sx + 14 * SS if nx > sx else sx - 14 * SS - tw0
                        ly = sy - 36 * SS
                labs = label.split('\n')
                tw = max(tsize([s], FONT_S)[0] for s in labs)
                lh = int(FS * SS * 0.95)
                d.rectangle([lx - 3 * SS, ly - 2 * SS, lx + tw + 3 * SS, ly + lh * len(labs)], fill='white')
                for k, s in enumerate(labs):
                    d.text((lx, ly + k * lh), s, font=FONT_S, fill=(0, 0, 0))
        # nut
        for nd in self.nodes:
            cx, cy = nd.x - x0, nd.y - y0
            l, t, r, b = cx - nd.w / 2, cy - nd.h / 2, cx + nd.w / 2, cy + nd.h / 2
            if nd.kind == 'dec':
                poly = [(cx, t), (r, cy), (cx, b), (l, cy)]
                d.polygon(poly, fill=nd.fill, outline=INK, width=2 * SS)
            elif nd.kind == 'term':
                d.rounded_rectangle([l, t, r, b], radius=nd.h / 2, fill=nd.fill, outline=INK, width=2 * SS)
            elif nd.kind == 'note':
                self._dashrect(d, l, t, r, b)
            else:
                d.rounded_rectangle([l, t, r, b], radius=18 * SS, fill=nd.fill, outline=INK, width=2 * SS)
            ty = cy - nd.lh * len(nd.lines) / 2
            for ln in nd.lines:
                tw = FONT.getbbox(ln)
                d.text((cx - (tw[2] - tw[0]) / 2 - tw[0], ty + 2 * SS), ln, font=FONT, fill=(0, 0, 0))
                ty += nd.lh
        img = img.resize((int(W / SS), int(H / SS)), Image.LANCZOS)
        path = os.path.join(OUT, name + '.png')
        img.save(path)
        print(name, img.size)
        return path

    @staticmethod
    def _dash(d, p, q, on=14, off=9):
        import math
        L = math.hypot(q[0] - p[0], q[1] - p[1])
        if L == 0:
            return
        ux, uy = (q[0] - p[0]) / L, (q[1] - p[1]) / L
        t = 0
        while t < L:
            t2 = min(t + on * SS, L)
            d.line([(p[0] + ux * t, p[1] + uy * t), (p[0] + ux * t2, p[1] + uy * t2)], fill=INK, width=3 * SS)
            t += (on + off) * SS

    def _dashrect(self, d, l, t, r, b):
        for p, q in (((l, t), (r, t)), ((r, t), (r, b)), ((r, b), (l, b)), ((l, b), (l, t))):
            self._dash(d, p, q, 10, 7)


