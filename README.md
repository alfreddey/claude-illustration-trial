# play dot — illustration trial

A landing page rebuilt from a reference screenshot. Its hand-drawn illustrations are redrawn with a small **Python painting engine** (PIL + numpy), not copied as pixels.

![Desktop hero](screenshots/desktop-hero.png)

## What's here

```
engine/ink.py                 the painting engine: supersampled, pressure-varying ink strokes + flat colour shapes
scripts/trace.py              v2: traces the reference's line work and redraws it with the engine
scripts/v1-hand-placed/*.py   v1: the same illustrations with strokes placed by hand
cpp/                          C++17 port of the engine and tracer (same output, about 10x faster)
assets/                       final illustrations (transparent PNG)
page/index.html               the landing page (open it in a browser; fonts load from Google Fonts)
screenshots/                  page renders and comparisons
```

## How the illustrations are made

### The engine (`engine/ink.py`)

- Draws at 4× size and scales down at the end, so edges are smooth.
- A stroke is a Catmull-Rom spline through your points. A slight wobble follows the line's direction, and the line is built from overlapping round dabs whose size changes along the stroke. That gives pressure, tapered ends and a hand-drawn feel.
- Extra helpers: `line`, `circle`, `blob` (a filled, slightly uneven circle for the orange shapes), `fill_poly`, `ellipse_pts`.

### v1: hand-placed strokes

Every stroke's coordinates were read off an enlarged crop of the reference and typed in by hand. The poses come out right, but the lines don't match exactly.

### v2: trace, then redraw

For each illustration, `scripts/trace.py` does the following:

1. **Crop and upscale** the figure 4×.
2. **Separate the ink.** Pixels well below the background brightness count as ink. Orange pixels are split out and refit as clean circles (sun, balloon, ear cup). Under the translucent app overlay in the screenshot, the faded grey lines are kept and the black icon is dropped.
3. **Skeletonize.** `skimage.morphology.medial_axis` thins each line to a 1-pixel centre path and records its thickness at every point.
4. **Build strokes.** The skeleton pixels are walked into paths. Paths that meet at a junction are joined, and gaps up to about 3 px are bridged where two ends point at each other. The paths are then smoothed.
5. **Redraw.** Each path becomes an engine stroke whose width follows the measured thickness. A few details too small to trace from the low-resolution reference were drawn by hand: the ear-cup ring and the hatched headband block.

```bash
pip install pillow numpy scikit-image
REF_IMAGE=path/to/reference.png python3 scripts/trace.py engine boy     # or: skate, girl
python3 scripts/v1-hand-placed/boy.py engine v1-boy.png
```

The crop boxes in `trace.py` are for a 474×1112 reference screenshot. Change them for a different image.

![v1 vs v2](screenshots/v1-vs-v2-boy.png)

### Reference vs. redrawn

| | |
|---|---|
| ![skate](screenshots/compare-skate.png) | ![girl](screenshots/compare-girl.png) |

The bottom of the headphone girl is cut off in the reference screenshot, so those lines stop where the screenshot stops.

## C++ version

`cpp/` holds a C++17 port of the engine and tracer. It needs only libpng and renders all three illustrations in about 1.5 s. Build steps and the differences from the Python version are in [cpp/README.md](cpp/README.md).

```bash
cmake -S cpp -B cpp/build && cmake --build cpp/build -j
./cpp/build/ink_trace path/to/reference.png all cpp/out
```

![reference vs Python vs C++](screenshots/cpp-vs-python-skate.png)

| | |
|---|---|
| ![boy](screenshots/cpp-vs-python-boy.png) | ![girl](screenshots/cpp-vs-python-girl.png) |

## The page

The page is white with near-black type and orange accents. The balloon boy hangs from the orange "dot" that replaces the "o" in the heading, and sways gently (the sway is off when the system's reduce-motion setting is on). The layout is responsive: text and illustrations sit side by side on desktop and stack on a phone.

| Desktop | Phone |
|---|---|
| ![desktop](screenshots/desktop-full.png) | ![mobile](screenshots/mobile-full.png) |

## A one-line prompt for the same result

> Recreate each illustration from this image exactly by tracing it, not by eye: crop and upscale it 4×, separate the ink (refit flat colour areas as clean shapes), use scikit-image's medial_axis to get each line's centre path and thickness, join the paths and bridge small gaps, smooth them, then redraw every path in Python with PIL as a supersampled brush stroke whose width follows the measured thickness. Export transparent PNGs, compare them side by side with the original, fix any lost details by hand, and repeat until they match.

## Credit

The illustrations are traced from a reference screenshot of the *play dot* hand-drawn illustration pack. The original artwork belongs to its authors. This repo is a technique trial; it is not a substitute for the pack.
