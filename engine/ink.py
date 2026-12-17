"""Tiny hand-drawn ink engine on PIL: supersampled pressure-varying strokes."""
import math, random
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

INK = (20, 20, 22, 255)
ORANGE = (238, 110, 76, 255)
SS = 4  # supersample


class Paper:
    def __init__(self, w, h, seed=1):
        self.w, self.h = w, h
        self.img = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.img)
        random.seed(seed)
        np.random.seed(seed)

    # ---------- geometry helpers
    @staticmethod
    def spline(pts, n=14):
        """Catmull-Rom through pts."""
        pts = [np.array(p, float) for p in pts]
        if len(pts) < 3:
            a, b = pts[0], pts[-1]
            L = max(2, int(np.linalg.norm(b - a) / 1.5))
            return [a + (b - a) * t for t in np.linspace(0, 1, L)]
        P = [pts[0]] + pts + [pts[-1]]
        out = []
        for i in range(1, len(P) - 2):
            p0, p1, p2, p3 = P[i - 1], P[i], P[i + 1], P[i + 2]
            seg = max(n, int(np.linalg.norm(p2 - p1) / 1.2))
            for t in np.linspace(0, 1, seg, endpoint=False):
                t2, t3 = t * t, t * t * t
                out.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3))
        out.append(pts[-1])
        return out

    def stroke(self, pts, w=2.4, wobble=0.7, taper=0.55, color=INK, closed=False, press=None):
        if closed:
            pts = list(pts) + [pts[0]]
        path = self.spline(pts)
        # low-frequency wobble along normals
        n = len(path)
        ph1, ph2 = random.random() * 6.28, random.random() * 6.28
        f1, f2 = random.uniform(0.02, 0.05), random.uniform(0.08, 0.15)
        res = []
        for i, p in enumerate(path):
            if 0 < i < n - 1:
                t = path[i + 1] - path[i - 1]
            elif i == 0:
                t = path[1] - path[0]
            else:
                t = path[-1] - path[-2]
            L = np.linalg.norm(t) or 1
            nrm = np.array([-t[1], t[0]]) / L
            off = wobble * (math.sin(i * f1 + ph1) + 0.4 * math.sin(i * f2 + ph2))
            res.append(p + nrm * off)
        # stamp with varying radius
        total = n
        r0 = w * SS / 2
        acc = []
        for i in range(total - 1):
            a, b = res[i], res[i + 1]
            seg = max(1, int(np.linalg.norm(b - a) * SS / 0.6))
            for k in range(seg):
                acc.append(a + (b - a) * (k / seg))
        acc.append(res[-1])
        m = len(acc)
        pr = random.uniform(0.85, 1.1)
        for j, p in enumerate(acc):
            t = j / max(1, m - 1)
            if closed:
                k = 1.0
            else:
                k = 1 - taper * (1 - math.sin(math.pi * t) ** 0.45)
            if press:
                k *= press(t)
            k *= pr * (1 + 0.12 * math.sin(j * 0.013 + ph2))
            r = max(0.6, r0 * k)
            x, y = p[0] * SS, p[1] * SS
            self.d.ellipse([x - r, y - r, x + r, y + r], fill=color)

    def line(self, a, b, **kw):
        # gently bowed straight line
        a, b = np.array(a, float), np.array(b, float)
        mid = (a + b) / 2
        d = b - a
        nrm = np.array([-d[1], d[0]]) / (np.linalg.norm(d) or 1)
        mid = mid + nrm * random.uniform(-1.2, 1.2)
        self.stroke([a, mid, b], **kw)

    def ellipse_pts(self, cx, cy, rx, ry, a0=0, a1=360, n=28, rot=0, jitter=0.0):
        pts = []
        for i in range(n + 1):
            t = math.radians(a0 + (a1 - a0) * i / n)
            x, y = rx * math.cos(t), ry * math.sin(t)
            c, s = math.cos(math.radians(rot)), math.sin(math.radians(rot))
            j = random.uniform(-jitter, jitter)
            pts.append((cx + x * c - y * s + j, cy + x * s + y * c + j))
        return pts

    def circle(self, cx, cy, r, w=2.4, overshoot=20, **kw):
        a0 = random.uniform(0, 360)
        self.stroke(self.ellipse_pts(cx, cy, r, r, a0, a0 + 360 + overshoot), w=w, **kw)

    def blob(self, cx, cy, r, color=ORANGE, irregular=0.012):
        pts = []
        ph = random.random() * 6.28
        for i in range(240):
            t = 2 * math.pi * i / 240
            rr = r * (1 + irregular * math.sin(3 * t + ph) + irregular * 0.6 * math.sin(5 * t + 2 * ph))
            pts.append(((cx + rr * math.cos(t)) * SS, (cy + rr * math.sin(t)) * SS))
        self.d.polygon(pts, fill=color)

    def fill_poly(self, pts, color=INK):
        path = self.spline(pts + [pts[0]])
        self.d.polygon([(p[0] * SS, p[1] * SS) for p in path], fill=color)

    def hatch(self, poly_lines, w=1.6):
        for a, b in poly_lines:
            self.line(a, b, w=w, wobble=0.3)

    def save(self, path, scale=2):
        out = self.img.resize((self.w * scale, self.h * scale), Image.LANCZOS)
        out.save(path, optimize=True)
        return out
