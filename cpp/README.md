# C++ ink engine + tracer

A C++17 port of `engine/ink.py` and `scripts/trace.py`. It produces the same illustrations as the Python version, about 10× faster: all three render in roughly 1.5 s.

```
src/ink.hpp     header-only ink engine: Paper, stroke(), line(), circle(), blob(), fill_shape(), ellipse_pts(), render()
src/svg_out.hpp writes everything a Paper drew as SVG (stroke outlines + centre-line pens, fills, blobs)
src/trace.cpp   the tracer: crop -> 4x bicubic -> ink/orange masks -> distance map + skeleton
                -> paths -> merge -> bridge gaps -> smooth -> width-following ink strokes
src/png_io.hpp  PNG read/write (libpng)
out/            the three illustrations it produces (PNG + SVG, coloured)
```

## Build and run

Needs a C++17 compiler, CMake 3.16 or newer, and libpng (`apt install libpng-dev`).

```bash
cmake -S cpp -B cpp/build && cmake --build cpp/build -j
./cpp/build/ink_trace path/to/reference.png all cpp/out      # or: boy | skate | girl
INK_DEBUG=1 ./cpp/build/ink_trace path/to/reference.png boy .   # adds per-stage timings
```

For each illustration it writes `<name>.png` (the full frame), `<name>_c.png` (cropped to the ink) and `<name>.svg` (the same drawing as vectors, ready to animate). The crop boxes are set for a 474×1112 reference screenshot. Set `INK_NO_COLOR=1` to leave out the colour fills. Output is deterministic: the same reference gives byte-identical files.

## Differences from the Python version

| Step | Python | C++ |
|---|---|---|
| Skeleton | `skimage.morphology.medial_axis` | Zhang–Suen thinning, then a pass that removes stair-step corner pixels (simple points that are not end points), so each line becomes one clean path |
| Thickness | the distance map `medial_axis` returns | exact Euclidean distance transform (Felzenszwalb–Huttenlocher) |
| Upscale | PIL bicubic | separable Keys bicubic (a = −0.5), the same kernel PIL uses |
| Anti-aliasing | PIL draws solid discs at 4×, then Lanczos downscale | anti-aliased discs at 4×, then a 4×4 box filter |
| Randomness | Python `random` | `std::mt19937` |

Because the random wobble differs, strokes are not pixel-identical to the Python output, but they follow the same paths at the same widths.

## Drawing by hand with the engine

```cpp
#include "ink.hpp"
#include "svg_out.hpp"
#include "png_io.hpp"
#include <fstream>
ink::Paper p(420, 840, /*seed*/ 7);
ink::StrokeOpts o; o.w = 3.0;
p.stroke({{304, 36}, {305, 90}, {303, 160}, {304, 238}}, o);   // balloon string
p.circle(193, 348, 6, o);                                       // nose
p.blob(497, 152, 116);                                          // orange sun
p.fill_shape({{150, 300}, {240, 296}, {236, 380}, {152, 384}}, ink::PEACH);  // loose colour fill
write_png("drawing.png", p.render());
ink::SvgOptions so; so.id = "d"; so.label = "a drawing"; so.vw = 420; so.vh = 840;
std::ofstream("drawing.svg") << ink::to_svg(p, so);             // same drawing as SVG
```
