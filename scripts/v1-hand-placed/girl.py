# v1: strokes placed by hand from coordinates read off the reference.
# Usage: python3 scripts/v1-hand-placed/girl.py engine out.png
import sys; sys.path.insert(0, sys.argv[1])
from ink import *

p = Paper(640, 640, seed=23)
W = 3.2

# hand on top of head (fingers as long loops pointing left)
for (y0, L) in ((70, 70), (92, 86), (114, 80), (134, 64)):
    p.stroke([(370, y0 + 8), (370 - L * 0.5, y0 - 2), (370 - L, y0 + 2), (370 - L - 8, y0 + 12),
              (370 - L + 4, y0 + 20), (370 - L * 0.4, y0 + 18), (372, y0 + 24)], w=2.6, taper=0.3)
p.stroke([(318, 66), (336, 46), (356, 52), (378, 86), (392, 120)], w=W)   # thumb/back of hand
p.stroke([(372, 150), (384, 140), (396, 132)], w=W)

# headphone band slider (dark block) + band over head
p.stroke([(392, 118), (424, 108), (436, 150), (404, 162)], w=2.8, closed=True)
for k in range(6):
    t=k/5
    p.line((394+30*t*0.95, 120-10*t+2), (404+30*t*0.95, 160-10*t), w=3.6, wobble=0.2)
p.stroke([(398, 162), (390, 176)], w=W)
p.stroke([(424, 110), (444, 128), (456, 150)], w=2.4)

# face tilted back
p.stroke([(352, 132), (336, 140), (322, 152), (318, 166), (326, 172), (318, 184), (324, 200), (338, 214),
          (342, 232), (352, 252)], w=W)
p.stroke([(330, 162), (342, 172), (356, 170)], w=2.6)          # closed eye
p.stroke([(326, 186), (340, 196), (354, 194)], w=2.6)          # smile

# ear cup
p.blob(382, 214, 42)
p.stroke(p.ellipse_pts(382, 214, 16, 17, 0, 370), w=2.8, taper=0.1)

# big wavy hair
p.stroke([(436, 150), (446, 134), (466, 128), (484, 140), (500, 134), (518, 148), (520, 170), (540, 178),
          (556, 200), (552, 226), (570, 244), (576, 276), (564, 300), (572, 330), (560, 368), (546, 400)], w=W)
p.stroke([(424, 256), (444, 262), (458, 290), (452, 330), (440, 370)], w=W)
import math
def curls(x0, y0, dx, dy, n, r, w=3.2):
    pts=[]
    for i in range(n*10+1):
        t=i/10*2*math.pi
        u=i/10
        pts.append((x0+dx*u - r*math.sin(t)*0.9, y0+dy*u + r*math.cos(t)))
    p.stroke(pts, w=w, taper=0.3)
curls(462, 172, 10, 34, 2, 14, w=3.4)
curls(496, 246, 6, 38, 2, 15, w=3.4)
curls(452, 352, 36, -8, 2, 13, w=3.0)
p.stroke([(424, 236), (436, 222), (452, 228)], w=2.4)

# neck + collar
p.stroke([(352, 252), (348, 272), (336, 290)], w=W)
p.stroke([(410, 254), (418, 272), (420, 288)], w=W)
p.stroke([(318, 292), (336, 290), (350, 314), (372, 300), (392, 296), (420, 288)], w=2.8)

# shoulder / back
p.stroke([(420, 288), (440, 316), (440, 370), (420, 430), (380, 480), (320, 510), (262, 520)], w=W)

# arm + sleeve resting forward
p.stroke([(318, 292), (280, 322), (236, 352), (208, 370)], w=W)
p.stroke([(372, 330), (340, 370), (300, 396), (262, 410), (236, 420)], w=W)
p.stroke([(226, 372), (220, 400), (228, 440)], w=2.8)            # cuff
p.stroke([(300, 410), (292, 432), (300, 456), (312, 440), (322, 452), (326, 430), (312, 414)], w=2.4)

# hand on knee
for (y0, L) in ((356, 100), (372, 110), (388, 104), (404, 92)):
    p.stroke([(228, y0 + 6), (228 - L * 0.5, y0 - 4), (228 - L, y0), (228 - L - 6, y0 + 10),
              (228 - L + 6, y0 + 16), (228 - L * 0.4, y0 + 14), (224, y0 + 20)], w=2.4, taper=0.3)
p.stroke([(150, 350), (176, 340), (214, 346)], w=2.6)

# knee / leg + body base
p.stroke([(118, 416), (90, 428), (64, 462), (56, 500)], w=W)
p.stroke([(110, 548), (170, 534), (240, 524), (262, 520)], w=W)
p.stroke([(230, 440), (300, 470), (340, 492)], w=2.6)

p.save(sys.argv[2], scale=1)
