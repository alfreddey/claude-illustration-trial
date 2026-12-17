"""Extract centre-line strokes + widths from the reference and redraw them with the ink engine.

Usage:  REF_IMAGE=path/to/reference.png python3 scripts/trace.py engine boy|skate|girl
Writes assets/<name>.png (full frame) and assets/<name>_c.png (cropped) in the current folder.
"""
import sys, json, math
sys.path.insert(0, sys.argv[1])
import numpy as np
from PIL import Image, ImageFilter
from skimage.morphology import medial_axis, remove_small_objects, binary_dilation, disk
from ink import Paper, INK, ORANGE

import os
REF = os.environ.get('REF_IMAGE', 'reference.png')  # the reference screenshot (474x1112)
UP = 4  # upscale for tracing

def lum(a):
    return 0.299 * a[..., 0] + 0.587 * a[..., 1] + 0.114 * a[..., 2]

def extract(box, exclude=(), faded=(), thr=95, faded_thr=(70, 165)):
    im = Image.open(REF).convert('RGB').crop(box)
    w, h = im.size
    big = im.resize((w * UP, h * UP), Image.BICUBIC)
    a = np.asarray(big).astype(float)
    L = lum(a)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    orange = (r > 190) & (g < 150) & (b < 130)
    ink = L < thr
    ink &= ~binary_dilation(orange, disk(UP + 1))
    yy, xx = np.mgrid[0:h * UP, 0:w * UP]
    for (x0, y0, x1, y1) in faded:   # region under a translucent overlay: lines are grey
        reg = (xx >= (x0 - box[0]) * UP) & (xx < (x1 - box[0]) * UP) & (yy >= (y0 - box[1]) * UP) & (yy < (y1 - box[1]) * UP)
        ink[reg] = (L[reg] > faded_thr[0]) & (L[reg] < faded_thr[1])
        black = reg & (L < faded_thr[0])
        ink[binary_dilation(black, disk(3 * UP // 2 + 2))] = False
    for (x0, y0, x1, y1) in exclude:
        reg = (xx >= (x0 - box[0]) * UP) & (xx < (x1 - box[0]) * UP) & (yy >= (y0 - box[1]) * UP) & (yy < (y1 - box[1]) * UP)
        ink[reg] = False
    ink = remove_small_objects(ink, max_size=6 * UP)
    return ink, orange, (w * UP, h * UP)

N8 = [(-1, -1), (-1, 0), (-1, 1), (0, -1), (0, 1), (1, -1), (1, 0), (1, 1)]

def skeleton_paths(skel):
    pts = set(zip(*np.nonzero(skel)))
    def nb(p):
        return [(p[0] + dy, p[1] + dx) for dy, dx in N8 if (p[0] + dy, p[1] + dx) in pts]
    deg = {p: len(nb(p)) for p in pts}
    used = set()
    paths = []
    def walk(start, nxt):
        path = [start, nxt]
        used.add(frozenset((start, nxt)))
        cur, prev = nxt, start
        while deg[cur] == 2:
            cand = [q for q in nb(cur) if q != prev and frozenset((cur, q)) not in used]
            if not cand:
                break
            q = cand[0]
            used.add(frozenset((cur, q)))
            path.append(q)
            prev, cur = cur, q
        return path
    nodes = [p for p in pts if deg[p] != 2]
    for s in nodes:
        for q in nb(s):
            if frozenset((s, q)) not in used:
                paths.append(walk(s, q))
    for s in pts:  # closed loops
        for q in nb(s):
            if frozenset((s, q)) not in used:
                paths.append(walk(s, q))
    return paths

def merge_paths(paths, gap=3.0):
    """join paths whose ends touch (through junction pixels) and continue smoothly"""
    paths = [list(p) for p in paths if len(p) >= 2]
    changed = True
    while changed:
        changed = False
        ends = {}
        for i, p in enumerate(paths):
            ends.setdefault(p[0], []).append((i, 0))
            ends.setdefault(p[-1], []).append((i, 1))
        for key, lst in ends.items():
            if len(lst) == 2 and lst[0][0] != lst[1][0]:
                (i, ei), (j, ej) = lst
                a = paths[i] if ei == 1 else paths[i][::-1]
                b = paths[j] if ej == 0 else paths[j][::-1]
                paths[i] = a + b[1:]
                paths.pop(j)
                changed = True
                break
    return paths

def bridge_paths(paths, D=11.0, ang=55):
    paths = [list(map(tuple, p)) for p in paths]
    def end_info(p, which):
        a = np.array(p[-1] if which else p[0], float)
        b = np.array(p[-9] if which and len(p) > 9 else (p[8] if (not which and len(p) > 9) else (p[0] if which else p[-1])), float)
        d = a - b; n = np.linalg.norm(d) or 1
        return a, d / n
    while True:
        best = None
        for i in range(len(paths)):
            for wi in (0, 1):
                a, da = end_info(paths[i], wi)
                for j in range(len(paths)):
                    if j == i: continue
                    for wj in (0, 1):
                        b, db = end_info(paths[j], wj)
                        v = b - a; dist = np.linalg.norm(v)
                        if dist > D or dist < 0.5: continue
                        v /= dist
                        if np.dot(da, v) < math.cos(math.radians(ang)) or np.dot(db, -v) < math.cos(math.radians(ang)): continue
                        if best is None or dist < best[0]: best = (dist, i, wi, j, wj)
        if best is None: return paths
        _, i, wi, j, wj = best
        a = paths[i] if wi == 1 else paths[i][::-1]
        b = paths[j] if wj == 0 else paths[j][::-1]
        paths[i] = a + b
        paths.pop(j)

def build(name, box, out_scale=3, exclude=(), faded=(), thr=150, wscale=0.64, min_len=6, extra=None, pad=4, no_orange=False):
    ink, orange, (W, H) = extract(box, exclude, faded, thr)
    skel, dist = medial_axis(ink, return_distance=True)
    paths = bridge_paths(merge_paths(skeleton_paths(skel)))
    k = out_scale / UP   # tracing px -> output px
    ow, oh = int(W * k), int(H * k)
    p = Paper(ow, oh, seed=5)
    p.blobs = []
    # orange shapes: fit circles to connected blobs
    from skimage.measure import label, regionprops
    for rp in regionprops(label(orange)):
        if no_orange or rp.area < 40 * UP * UP:
            continue
        cy, cx = rp.centroid
        r = math.sqrt(rp.area / math.pi)
        p.blob(cx * k, cy * k, r * k + 0.6 * out_scale, irregular=0.002)
        p.blobs.append((cx * k, cy * k, r * k))
    n = 0
    for path in sorted(paths, key=len, reverse=True):
        if len(path) < min_len * UP / 2:
            continue
        arr = np.array(path, float)
        d = np.array([dist[int(min(y, dist.shape[0]-1)), int(min(x, dist.shape[1]-1))] for y, x in path])
        if len(arr) > 7:
            ker = np.ones(5) / 5
            sm = np.stack([np.convolve(np.pad(arr[:, c], 2, mode='edge'), ker, 'valid') for c in (0, 1)], 1)
            arr = sm
        # resample every ~UP px
        step = max(1, UP)
        idx = list(range(0, len(arr), step))
        if idx[-1] != len(arr) - 1:
            idx.append(len(arr) - 1)
        pts = [(arr[i][1] * k, arr[i][0] * k) for i in idx]
        dd = np.array([np.median(d[max(0, i - 8):i + 9]) for i in idx]) * 2 * k
        dd = np.clip(dd, 0.9 * out_scale * 0.6, None)
        wmean = float(np.median(dd))
        prof = dd / max(wmean, 1e-3)
        def press(t, prof=prof):
            x = t * (len(prof) - 1)
            i = int(x); f = x - i
            j = min(i + 1, len(prof) - 1)
            return float(np.clip(prof[i] * (1 - f) + prof[j] * f, 0.45, 2.2))
        p.stroke(pts, w=wmean * wscale, wobble=0.08, taper=0.3, press=press)
        n += 1
    if extra:
        extra(p, k)
    img = p.save(f'assets/{name}.png', scale=1)
    bb = img.getbbox()
    img = img.crop((max(0, bb[0] - pad), max(0, bb[1] - pad), min(img.width, bb[2] + pad), min(img.height, bb[3] + pad)))
    img.save(f'assets/{name}_c.png', optimize=True)
    print(name, 'strokes', n, 'size', img.size, 'bbox', bb)
    return bb

if __name__ == '__main__':
    which = sys.argv[2]
    if which == 'boy':
        # string + boy + shadow; balloon itself is the page's dot, so cut just under it
        build('boy', (288, 121, 402, 396), no_orange=True)
    elif which == 'skate':
        build('skate', (95, 645, 345, 845))
    elif which == 'girl':
        def girl_extra(p, k):
            cx, cy, r = p.blobs[0]
            p.stroke(p.ellipse_pts(cx - 1, cy, r * 0.40, r * 0.43, 0, 372), w=2.6, taper=0.1)
            off = lambda x, y: ((x - 238) * 3, (y - 895) * 3)
            quad = [off(360.6, 929.4), off(371.4, 926.6), off(374.2, 940.2), off(364.0, 943.4)]
            p.stroke(quad, w=2.4, closed=True, taper=0)
            for i in range(6):
                t = (i + 0.5) / 6
                a = (quad[0][0] + (quad[1][0] - quad[0][0]) * t, quad[0][1] + (quad[1][1] - quad[0][1]) * t)
                b = (quad[3][0] + (quad[2][0] - quad[3][0]) * t, quad[3][1] + (quad[2][1] - quad[3][1]) * t)
                p.stroke([a, b], w=4.6, wobble=0.1, taper=0.15)
            p.stroke([off(366, 943.5), off(364, 948)], w=2.6)
        build('girl', (238, 895, 474, 1112), faded=[(372, 1000, 474, 1112)], exclude=[(358, 923, 377, 946)], extra=girl_extra)
