# play dot — illustration trial

A landing page rebuilt from a reference screenshot. Its hand-drawn illustrations are redrawn with a small painting engine, not copied as pixels. The engine was written in **Python** (PIL + numpy) and then ported to **C++**. The C++ version also adds flat colour and exports **SVG**, which the page animates with **GSAP**. The balloon boy also has a **3D version** built with three.js.

![Desktop hero](screenshots/desktop-hero.png)

## What's here

```
engine/ink.py                 the painting engine: supersampled, pressure-varying ink strokes + flat colour shapes
scripts/trace.py              v2: traces the reference's line work and redraws it with the engine
scripts/v1-hand-placed/*.py   v1: the same illustrations with strokes placed by hand
cpp/                          C++17 port of the engine and tracer, plus colour fills and SVG export
cpp/out/                      the C++ output: <name>.png, <name>_c.png (cropped) and <name>.svg (coloured)
scripts/inline_svgs.py        copies the C++ SVGs into page/index.html
scripts/svg_to_3d.py          turns the boy's SVG into the stroke data for the 3D page
assets/                       the Python v2 illustrations (transparent PNG, ink only)
page/index.html               the landing page: coloured illustrations inlined as SVG, animated with GSAP
3d/index.html                 the balloon boy as a 3D sculpture (three.js); drag to spin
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

### Colour

The reference's line work is black, so the colour is added on top of the trace. `fill_shape()` in `cpp/src/ink.hpp` paints a loose, hand-placed shape in one of four flat colours from the pack: periwinkle, sun yellow, peach and mint. Each fill is shifted a few pixels off the ink and has a slightly wobbly edge, so it sits under the lines like a risograph print rather than filling them exactly. The shapes for each illustration are in `trace.cpp`; set `INK_NO_COLOR=1` to render without them.

![colour fills](screenshots/colour-fills.png)

### SVG export

As it paints, the engine records every stroke, blob and fill, and `cpp/src/svg_out.hpp` writes them out as `<name>.svg` next to the PNG. Each ink stroke becomes two paths:

- `pd-s`: the stroke's filled outline, so the line keeps its exact varying width.
- `pd-pen`: the stroke's centre line, inside a mask on that outline, with `pathLength="1"` and `stroke-dasharray="1 2"`.

Moving the pen's `stroke-dashoffset` from 1 to 0 reveals the outline in the direction it was drawn, so each line draws itself in like a pen stroke. Fills are `pd-fill` paths and the orange shapes are `pd-blob`. Strokes run from top to bottom, and each one starts from its upper end, so the drawing builds the way a person would draw it. The SVG and PNG render the same.

## The page

`page/index.html` is a single file. The three SVGs are inlined, and GSAP 3.15.1 and its ScrollTrigger plugin load from jsdelivr, so it opens straight from disk. GSAP is free under its standard licence.

- **Hero:** the orange dot pops in, the balloon boy draws himself in stroke by stroke, then his colours fade in.
- **Unique style:** when the section scrolls into view, the sun rises, the skateboarder draws in and gets coloured, then the sun keeps bobbing.
- **Fully editable:** the headphone girl draws in and gets coloured, then her orange ear cup pulses like a beat.
- **Text blocks** slide up into place as they reach the screen.
- **Reduced motion:** with the system's reduce-motion setting on, everything appears finished and nothing moves.

![draw-in](screenshots/animation-draw-in.png)

The page is white with near-black type and orange accents. The balloon boy hangs from the orange "dot" that replaces the "o" in the heading. The layout is responsive: text and illustrations sit side by side on desktop and stack on a phone.

| Desktop | Phone |
|---|---|
| ![desktop](screenshots/desktop-full.png) | ![mobile](screenshots/mobile-full.png) |

To rebuild the illustrations and put them back into the page:

```bash
./cpp/build/ink_trace path/to/reference.png all cpp/out
python3 scripts/inline_svgs.py cpp/out page/index.html
```

## 3D balloon boy

`3d/index.html` rebuilds the balloon boy in 3D with three.js 0.170 (MIT licence), which loads from jsdelivr. `scripts/svg_to_3d.py` reads his SVG and keeps each ink stroke's centre line and width, plus each colour fill. The scene turns them into:

- **Wire:** each stroke becomes a tube that follows its centre line. The tube keeps the hand-drawn wobble, and its thickness comes from the stroke's width.
- **Card:** each colour fill becomes a thin slab just behind the wires.
- **Balloon:** a glossy sphere with a knot, tied to the top of the string.

On load the wires draw in stroke by stroke, the colour cards fade in behind them and the balloon pops in with a bounce. Then he sways and bobs over a soft floor shadow. Drag to spin him; he drifts back on his own. "Replay draw-in" runs the animation again. With reduce-motion on, he appears finished and still. From the side he's thin, like a wire-and-paper model, because the strokes and fills have no depth to recover.

![3D balloon boy: drawing in, finished, spun by dragging](screenshots/3d-balloon-boy.png)

```bash
python3 scripts/svg_to_3d.py cpp/out/boy.svg 3d/index.html   # refresh the 3D data after a re-trace
```

## A one-line prompt for the same result

> Recreate each illustration from this image exactly by tracing it, not by eye: crop and upscale it 4×, separate the ink (refit flat colour areas as clean shapes), use scikit-image's medial_axis to get each line's centre path and thickness, join the paths and bridge small gaps, smooth them, then redraw every path in Python with PIL as a supersampled brush stroke whose width follows the measured thickness. Export transparent PNGs, compare them side by side with the original, fix any lost details by hand, and repeat until they match.

## Credit

The illustrations are traced from a reference screenshot of the *play dot* hand-drawn illustration pack. The original artwork belongs to its authors. This repo is a technique trial; it is not a substitute for the pack.
