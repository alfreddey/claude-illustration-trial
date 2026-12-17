// trace.cpp: C++ port of scripts/trace.py.
//
// Traces the line work of each illustration in the reference screenshot and
// redraws it with the ink engine:
//   crop -> 4x bicubic upscale -> ink / orange masks -> skeleton + distance map
//   -> pixel paths -> merge at junctions -> bridge small gaps -> smooth
//   -> ink strokes whose width follows the measured line thickness.
//
// usage: ink_trace <reference.png> <boy|skate|girl|all> [out_dir]
#include "ink.hpp"
#include "png_io.hpp"
#include "svg_out.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using namespace ink;

static constexpr int UP = 4;  // upscale factor for tracing

struct Box { int x0, y0, x1, y1; };

struct Grid {  // float image, row-major
    int w = 0, h = 0;
    std::vector<float> v;
    Grid() = default;
    Grid(int w_, int h_, float fill = 0) : w(w_), h(h_), v(size_t(w_) * h_, fill) {}
    float& operator()(int x, int y) { return v[size_t(y) * w + x]; }
    float operator()(int x, int y) const { return v[size_t(y) * w + x]; }
};
using Mask = std::vector<uint8_t>;

// ---------------------------------------------------------------- image prep
static double cubic(double x) {  // Keys kernel, a = -0.5 (what PIL's BICUBIC uses)
    const double a = -0.5;
    x = std::fabs(x);
    if (x < 1) return ((a + 2) * x - (a + 3)) * x * x + 1;
    if (x < 2) return ((a * x - 5 * a) * x + 8 * a) * x - 4 * a;
    return 0;
}

// crop box from img and upscale by UP, separable bicubic; returns 3 channel planes
static std::array<Grid, 3> crop_upscale(const ImageRGBA& img, Box b) {
    int w = b.x1 - b.x0, h = b.y1 - b.y0, W = w * UP, H = h * UP;
    auto src = [&](int x, int y, int c) {
        x = std::clamp(x, 0, w - 1); y = std::clamp(y, 0, h - 1);
        return double(img.at(b.x0 + x, b.y0 + y)[c]);
    };
    std::array<Grid, 3> out;
    for (int c = 0; c < 3; ++c) {
        Grid tmp(W, h);
        for (int y = 0; y < h; ++y)
            for (int X = 0; X < W; ++X) {
                double sx = (X + 0.5) / UP - 0.5; int ix = int(std::floor(sx));
                double s = 0, ws = 0;
                for (int k = -1; k <= 2; ++k) { double wt = cubic(sx - (ix + k)); s += wt * src(ix + k, y, c); ws += wt; }
                tmp(X, y) = float(s / ws);
            }
        out[c] = Grid(W, H);
        for (int Y = 0; Y < H; ++Y) {
            double sy = (Y + 0.5) / UP - 0.5; int iy = int(std::floor(sy));
            for (int X = 0; X < W; ++X) {
                double s = 0, ws = 0;
                for (int k = -1; k <= 2; ++k) {
                    double wt = cubic(sy - (iy + k));
                    s += wt * tmp(X, std::clamp(iy + k, 0, h - 1)); ws += wt;
                }
                out[c](X, Y) = float(std::clamp(s / ws, 0.0, 255.0));
            }
        }
    }
    return out;
}

static Mask dilate(const Mask& m, int W, int H, int r) {  // disk footprint, x^2+y^2 <= r^2
    Mask o(m.size(), 0);
    std::vector<std::pair<int, int>> fp;
    for (int dy = -r; dy <= r; ++dy) for (int dx = -r; dx <= r; ++dx) if (dx * dx + dy * dy <= r * r) fp.push_back({dx, dy});
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if (m[size_t(y) * W + x])
                for (auto [dx, dy] : fp) {
                    int X = x + dx, Y = y + dy;
                    if (X >= 0 && Y >= 0 && X < W && Y < H) o[size_t(Y) * W + X] = 1;
                }
    return o;
}

// connected components; returns label per pixel (0 = background) and component sizes
static std::vector<int> label(const Mask& m, int W, int H, bool eight, std::vector<int>& sizes) {
    std::vector<int> lab(m.size(), 0);
    sizes.assign(1, 0);
    std::vector<int> stack;
    for (int i = 0; i < W * H; ++i) {
        if (!m[i] || lab[i]) continue;
        int id = int(sizes.size()), n = 0;
        sizes.push_back(0);
        stack.push_back(i); lab[i] = id;
        while (!stack.empty()) {
            int p = stack.back(); stack.pop_back(); ++n;
            int x = p % W, y = p / W;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    if (!dx && !dy) continue;
                    if (!eight && dx && dy) continue;
                    int X = x + dx, Y = y + dy;
                    if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
                    int q = Y * W + X;
                    if (m[q] && !lab[q]) { lab[q] = id; stack.push_back(q); }
                }
        }
        sizes[id] = n;
    }
    return lab;
}

// exact Euclidean distance transform (Felzenszwalb & Huttenlocher): distance to nearest 0 pixel
static void edt1d(const std::vector<double>& f, std::vector<double>& d, int n) {
    std::vector<int> v(n); std::vector<double> z(n + 1);
    int k = 0; v[0] = 0; z[0] = -1e30; z[1] = 1e30;
    for (int q = 1; q < n; ++q) {
        double s;
        while (true) {
            s = ((f[q] + double(q) * q) - (f[v[k]] + double(v[k]) * v[k])) / (2.0 * q - 2.0 * v[k]);
            if (s <= z[k] && k > 0) --k; else break;
        }
        if (s <= z[k]) { v[k] = q; z[k] = -1e30; z[k + 1] = 1e30; continue; }
        ++k; v[k] = q; z[k] = s; z[k + 1] = 1e30;
    }
    k = 0;
    for (int q = 0; q < n; ++q) { while (z[k + 1] < q) ++k; d[q] = double(q - v[k]) * (q - v[k]) + f[v[k]]; }
}
static Grid edt(const Mask& m, int W, int H) {
    const double INF = 1e20;
    Grid g(W, H);
    std::vector<double> f(std::max(W, H)), d(std::max(W, H));
    std::vector<double> tmp(size_t(W) * H);
    for (int x = 0; x < W; ++x) {
        for (int y = 0; y < H; ++y) f[y] = m[size_t(y) * W + x] ? INF : 0;
        edt1d(f, d, H);
        for (int y = 0; y < H; ++y) tmp[size_t(y) * W + x] = d[y];
    }
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) f[x] = tmp[size_t(y) * W + x];
        edt1d(f, d, W);
        for (int x = 0; x < W; ++x) g(x, y) = float(std::sqrt(d[x]));
    }
    return g;
}

// Zhang-Suen thinning to a one-pixel skeleton
static Mask thin(Mask m, int W, int H) {
    auto P = [&](int x, int y) -> int { return (x >= 0 && y >= 0 && x < W && y < H) ? m[size_t(y) * W + x] : 0; };
    bool changed = true;
    std::vector<int> del;
    while (changed) {
        changed = false;
        for (int pass = 0; pass < 2; ++pass) {
            del.clear();
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    if (!m[size_t(y) * W + x]) continue;
                    int p2 = P(x, y - 1), p3 = P(x + 1, y - 1), p4 = P(x + 1, y), p5 = P(x + 1, y + 1);
                    int p6 = P(x, y + 1), p7 = P(x - 1, y + 1), p8 = P(x - 1, y), p9 = P(x - 1, y - 1);
                    int B = p2 + p3 + p4 + p5 + p6 + p7 + p8 + p9;
                    if (B < 2 || B > 6) continue;
                    int seq[9] = {p2, p3, p4, p5, p6, p7, p8, p9, p2}, A = 0;
                    for (int i = 0; i < 8; ++i) A += (!seq[i] && seq[i + 1]);
                    if (A != 1) continue;
                    if (pass == 0 ? ((p2 && p4 && p6) || (p4 && p6 && p8)) : ((p2 && p4 && p8) || (p2 && p6 && p8))) continue;
                    del.push_back(y * W + x);
                }
            for (int i : del) m[i] = 0;
            if (!del.empty()) changed = true;
        }
    }
    return m;
}

// Zhang-Suen leaves "staircase" corner pixels that give a line extra 3-way
// junctions. Remove every simple point (its 8 neighbours stay one 8-connected
// group without it) that is not an end point, until nothing changes.
static void prune_corners(Mask& m, int W, int H) {
    static const int RX[8] = {0, 1, 1, 1, 0, -1, -1, -1}, RY[8] = {-1, -1, 0, 1, 1, 1, 0, -1};  // ring N,NE,E,...,NW
    bool changed = true;
    while (changed) {
        changed = false;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                if (!m[size_t(y) * W + x]) continue;
                int on[8], B = 0;
                for (int i = 0; i < 8; ++i) {
                    int X = x + RX[i], Y = y + RY[i];
                    on[i] = (X >= 0 && Y >= 0 && X < W && Y < H) ? m[size_t(Y) * W + X] : 0;
                    B += on[i];
                }
                if (B < 2) continue;
                int par[8];
                for (int i = 0; i < 8; ++i) par[i] = i;
                auto find = [&](int a) { while (par[a] != a) a = par[a] = par[par[a]]; return a; };
                auto uni = [&](int a, int b) { if (on[a] && on[b]) par[find(a)] = find(b); };
                for (int i = 0; i < 8; ++i) uni(i, (i + 1) % 8);                 // ring neighbours touch
                for (int i = 0; i < 8; i += 2) uni(i, (i + 2) % 8);              // N-E, E-S, ... touch diagonally
                int comps = 0;
                for (int i = 0; i < 8; ++i) if (on[i] && find(i) == i) ++comps;
                if (comps == 1) { m[size_t(y) * W + x] = 0; changed = true; }
            }
    }
}

// ---------------------------------------------------------------- paths
using Path = std::vector<int>;  // pixel indices y*W+x

static uint64_t ekey(int a, int b) { if (a > b) std::swap(a, b); return (uint64_t(uint32_t(a)) << 32) | uint32_t(b); }

static std::vector<Path> skeleton_paths(const Mask& sk, int W, int H) {
    std::vector<int> pts;
    for (int i = 0; i < W * H; ++i) if (sk[i]) pts.push_back(i);
    auto nb = [&](int p) {
        std::vector<int> o; int x = p % W, y = p / W;
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            if (!dx && !dy) continue;
            int X = x + dx, Y = y + dy;
            if (X >= 0 && Y >= 0 && X < W && Y < H && sk[size_t(Y) * W + X]) o.push_back(Y * W + X);
        }
        return o;
    };
    std::unordered_map<int, int> deg;
    for (int p : pts) deg[p] = int(nb(p).size());
    std::unordered_set<uint64_t> used;
    std::vector<Path> paths;
    auto walk = [&](int s, int nx) {
        Path path{s, nx}; used.insert(ekey(s, nx));
        int cur = nx, prev = s;
        while (deg[cur] == 2) {
            int q = -1;
            for (int c : nb(cur)) if (c != prev && !used.count(ekey(cur, c))) { q = c; break; }
            if (q < 0) break;
            used.insert(ekey(cur, q)); path.push_back(q); prev = cur; cur = q;
        }
        return path;
    };
    for (int s : pts) if (deg[s] != 2) for (int q : nb(s)) if (!used.count(ekey(s, q))) paths.push_back(walk(s, q));
    for (int s : pts) for (int q : nb(s)) if (!used.count(ekey(s, q))) paths.push_back(walk(s, q));  // closed loops
    return paths;
}

static std::vector<Path> merge_paths(std::vector<Path> paths) {  // join paths sharing an end pixel (exactly two)
    paths.erase(std::remove_if(paths.begin(), paths.end(), [](const Path& p) { return p.size() < 2; }), paths.end());
    bool changed = true;
    while (changed) {
        changed = false;
        std::unordered_map<int, std::vector<std::pair<int, int>>> ends;
        for (int i = 0; i < int(paths.size()); ++i) { ends[paths[i].front()].push_back({i, 0}); ends[paths[i].back()].push_back({i, 1}); }
        for (auto& [key, lst] : ends) {
            if (lst.size() == 2 && lst[0].first != lst[1].first) {
                auto [i, ei] = lst[0]; auto [j, ej] = lst[1];
                Path a = paths[i]; if (ei == 0) std::reverse(a.begin(), a.end());
                Path b = paths[j]; if (ej == 1) std::reverse(b.begin(), b.end());
                a.insert(a.end(), b.begin() + 1, b.end());
                paths[i] = a; paths.erase(paths.begin() + j);
                changed = true; break;
            }
        }
    }
    return paths;
}

static std::vector<Path> bridge_paths(std::vector<Path> paths, int W, double D = 11.0, double ang = 55) {
    const double ca = std::cos(ang * PI / 180);
    auto pos = [&](int p) { return Vec{double(p / W), double(p % W)}; };  // (row, col) like the Python
    auto end_info = [&](const Path& p, int which, Vec& a, Vec& dir) {
        size_t n = p.size();
        a = pos(which ? p[n - 1] : p[0]);
        Vec b = pos(which ? (n > 9 ? p[n - 9] : p[0]) : (n > 9 ? p[8] : p[n - 1]));
        Vec d = a - b; double L = norm(d); if (L == 0) L = 1;
        dir = d * (1 / L);
    };
    while (true) {
        double best = 1e9; int bi = -1, bwi = 0, bj = -1, bwj = 0;
        for (int i = 0; i < int(paths.size()); ++i)
            for (int wi = 0; wi < 2; ++wi) {
                Vec a, da; end_info(paths[i], wi, a, da);
                for (int j = 0; j < int(paths.size()); ++j) {
                    if (j == i) continue;
                    for (int wj = 0; wj < 2; ++wj) {
                        Vec b, db; end_info(paths[j], wj, b, db);
                        Vec v = b - a; double dist = norm(v);
                        if (dist > D || dist < 0.5) continue;
                        v = v * (1 / dist);
                        if (da.x * v.x + da.y * v.y < ca || -(db.x * v.x + db.y * v.y) < ca) continue;
                        if (dist < best) { best = dist; bi = i; bwi = wi; bj = j; bwj = wj; }
                    }
                }
            }
        if (bi < 0) return paths;
        Path a = paths[bi]; if (bwi == 0) std::reverse(a.begin(), a.end());
        Path b = paths[bj]; if (bwj == 1) std::reverse(b.begin(), b.end());
        a.insert(a.end(), b.begin(), b.end());
        paths[bi] = a; paths.erase(paths.begin() + bj);
    }
}

static double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    size_t n = v.size();
    return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

// ---------------------------------------------------------------- build
struct Job {
    std::string name, label;
    Box box;
    int out_scale = 3;
    std::vector<Box> exclude, faded;
    double thr = 150, wscale = 0.64;
    int min_len = 6, pad = 4;
    bool no_orange = false;
    std::function<void(Paper&, const std::vector<std::array<double, 3>>&)> extra;
    std::function<void(Paper&)> paint;  // colour fills, painted under the ink
};

static void build(const ImageRGBA& ref, const Job& job, const std::string& out_dir) {
    auto t0 = std::chrono::steady_clock::now();
    const Box b = job.box;
    auto ch = crop_upscale(ref, b);
    const int W = ch[0].w, H = ch[0].h, N = W * H;
    Mask orange(N), ink(N);
    std::vector<float> L(N);
    for (int i = 0; i < N; ++i) {
        float r = ch[0].v[i], g = ch[1].v[i], bl = ch[2].v[i];
        L[i] = 0.299f * r + 0.587f * g + 0.114f * bl;
        orange[i] = (r > 190 && g < 150 && bl < 130);
        ink[i] = L[i] < job.thr;
    }
    Mask od = dilate(orange, W, H, UP + 1);
    for (int i = 0; i < N; ++i) if (od[i]) ink[i] = 0;
    auto in_box = [&](int i, const Box& r) {
        int x = i % W, y = i / W;
        return x >= (r.x0 - b.x0) * UP && x < (r.x1 - b.x0) * UP && y >= (r.y0 - b.y0) * UP && y < (r.y1 - b.y0) * UP;
    };
    for (const Box& r : job.faded) {  // under a translucent overlay the lines are grey; drop the black icon
        Mask black(N, 0);
        for (int i = 0; i < N; ++i) if (in_box(i, r)) { ink[i] = (L[i] > 70 && L[i] < 165); black[i] = L[i] < 70; }
        Mask bd = dilate(black, W, H, 3 * UP / 2 + 2);
        for (int i = 0; i < N; ++i) if (bd[i]) ink[i] = 0;
    }
    for (const Box& r : job.exclude) for (int i = 0; i < N; ++i) if (in_box(i, r)) ink[i] = 0;
    {   // remove specks (4-connected, <= 6*UP px)
        std::vector<int> sizes; auto lab = label(ink, W, H, false, sizes);
        for (int i = 0; i < N; ++i) if (ink[i] && sizes[lab[i]] <= 6 * UP) ink[i] = 0;
    }

    auto lap = [&](const char* what) {
        if (std::getenv("INK_DEBUG")) std::fprintf(stderr, "  %-10s %.0f ms\n", what, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    };
    lap("masks");
    Grid dist = edt(ink, W, H);
    lap("edt");
    Mask sk = thin(ink, W, H);
    prune_corners(sk, W, H);
    lap("thin");
    auto raw = skeleton_paths(sk, W, H);
    auto merged = merge_paths(raw);
    if (std::getenv("INK_DEBUG")) std::fprintf(stderr, "%s: %zu raw paths, %zu after merge\n", job.name.c_str(), raw.size(), merged.size());
    auto paths = bridge_paths(merged, W);

    const double k = double(job.out_scale) / UP;
    Paper p(int(W * k), int(H * k), 5);
    if (job.paint && !std::getenv("INK_NO_COLOR")) job.paint(p);
    std::vector<std::array<double, 3>> blobs;
    if (!job.no_orange) {  // fit a circle to each large orange region
        std::vector<int> sizes; auto lab = label(orange, W, H, true, sizes);
        std::vector<double> sx(sizes.size(), 0), sy(sizes.size(), 0);
        for (int i = 0; i < N; ++i) if (lab[i]) { sx[lab[i]] += i % W; sy[lab[i]] += i / W; }
        for (size_t id = 1; id < sizes.size(); ++id) {
            if (sizes[id] < 40 * UP * UP) continue;
            double cx = sx[id] / sizes[id], cy = sy[id] / sizes[id], r = std::sqrt(sizes[id] / PI);
            p.blob(cx * k, cy * k, r * k + 0.6 * job.out_scale, ORANGE, 0.002);
            blobs.push_back({cx * k, cy * k, r * k});
        }
    }

    std::stable_sort(paths.begin(), paths.end(), [](const Path& a, const Path& c) { return a.size() > c.size(); });
    int nstrokes = 0;
    for (const Path& path : paths) {
        if (double(path.size()) < job.min_len * UP / 2.0) continue;
        const int n = int(path.size());
        std::vector<Vec> arr(n);  // (row, col)
        std::vector<double> d(n);
        for (int i = 0; i < n; ++i) { arr[i] = {double(path[i] / W), double(path[i] % W)}; d[i] = dist.v[path[i]]; }
        if (n > 7) {  // 5-tap moving average, edge padded
            std::vector<Vec> sm(n);
            for (int i = 0; i < n; ++i) {
                Vec s{};
                for (int o = -2; o <= 2; ++o) s = s + arr[std::clamp(i + o, 0, n - 1)];
                sm[i] = s * 0.2;
            }
            arr = sm;
        }
        std::vector<int> idx;
        for (int i = 0; i < n; i += UP) idx.push_back(i);
        if (idx.back() != n - 1) idx.push_back(n - 1);
        std::vector<Vec> pts;
        std::vector<double> dd;
        for (int i : idx) {
            pts.push_back({arr[i].y * k, arr[i].x * k});
            std::vector<double> win(d.begin() + std::max(0, i - 8), d.begin() + std::min(n, i + 9));
            dd.push_back(std::max(median(win) * 2 * k, 0.9 * job.out_scale * 0.6));
        }
        double wmean = median(dd);
        std::vector<double> prof(dd.size());
        for (size_t i = 0; i < dd.size(); ++i) prof[i] = dd[i] / std::max(wmean, 1e-3);
        StrokeOpts o;
        o.w = wmean * job.wscale; o.wobble = 0.08; o.taper = 0.3;
        o.press = [prof](double t) {
            double x = t * (prof.size() - 1); size_t i = size_t(x); double f = x - i;
            size_t j = std::min(i + 1, prof.size() - 1);
            return std::clamp(prof[i] * (1 - f) + prof[j] * f, 0.45, 2.2);
        };
        p.stroke(pts, o);
        ++nstrokes;
    }
    if (job.extra) job.extra(p, blobs);

    ImageRGBA full = p.render();
    write_png(out_dir + "/" + job.name + ".png", full);
    int bx0 = full.w, by0 = full.h, bx1 = -1, by1 = -1;  // crop to ink + pad
    for (int y = 0; y < full.h; ++y) for (int x = 0; x < full.w; ++x)
        if (full.at(x, y)[3]) { bx0 = std::min(bx0, x); by0 = std::min(by0, y); bx1 = std::max(bx1, x); by1 = std::max(by1, y); }
    bx0 = std::max(0, bx0 - job.pad); by0 = std::max(0, by0 - job.pad);
    bx1 = std::min(full.w - 1, bx1 + job.pad); by1 = std::min(full.h - 1, by1 + job.pad);
    ImageRGBA crop; crop.w = bx1 - bx0 + 1; crop.h = by1 - by0 + 1; crop.px.resize(size_t(crop.w) * crop.h * 4);
    for (int y = 0; y < crop.h; ++y) std::copy_n(full.at(bx0, by0 + y), crop.w * 4, crop.at(0, y));
    write_png(out_dir + "/" + job.name + "_c.png", crop);
    {   // animatable SVG with the same crop
        SvgOptions so; so.id = job.name; so.label = job.label;
        so.vx = bx0; so.vy = by0; so.vw = crop.w; so.vh = crop.h;
        std::string svg = to_svg(p, so);
        FILE* f = std::fopen((out_dir + "/" + job.name + ".svg").c_str(), "wb");
        if (f) { std::fwrite(svg.data(), 1, svg.size(), f); std::fclose(f); }
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%-6s strokes %3d  size %dx%d  %.0f ms\n", job.name.c_str(), nstrokes, crop.w, crop.h, ms);
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: %s <reference.png> <boy|skate|girl|all> [out_dir]\n", argv[0]); return 1; }
    const std::string which = argv[2], out = argc > 3 ? argv[3] : ".";
    ImageRGBA ref = read_png(argv[1]);
    if (ref.w != 474 || ref.h != 1112)
        std::fprintf(stderr, "note: crop boxes are set for a 474x1112 reference; this one is %dx%d\n", ref.w, ref.h);

    std::vector<Job> jobs;
    {   // string + boy + shadow; the balloon itself is the page's dot
        Job j; j.name = "boy"; j.label = "A boy in overalls floating away, holding the balloon's string"; j.box = {288, 121, 402, 396}; j.no_orange = true;
        j.paint = [](Paper& p) {  // coordinates are output px (3x the reference crop)
            p.fill_shape({{100, 470}, {130, 428}, {200, 428}, {252, 410}, {286, 380}, {292, 440}, {288, 520}, {250, 470}, {150, 476}, {118, 520}, {102, 512}}, SUN);  // shirt
            p.fill_shape({{256, 250}, {268, 236}, {292, 244}, {292, 300}, {288, 372}, {262, 376}, {258, 310}}, PEACH);           // raised arm
            p.fill_shape({{80, 372}, {96, 334}, {134, 306}, {188, 292}, {240, 300}, {272, 330}, {280, 366}, {258, 400},
                          {214, 420}, {160, 428}, {112, 418}, {86, 398}}, PEACH);                                                 // head
            p.fill_shape({{42, 372}, {50, 362}, {62, 366}, {62, 382}, {48, 384}}, PEACH);                                         // ear
            p.fill_shape({{132, 472}, {164, 462}, {238, 456}, {264, 452}, {274, 520}, {282, 566}, {280, 640}, {264, 670},
                          {236, 668}, {222, 612}, {204, 594}, {192, 640}, {176, 682}, {142, 684}, {130, 604}, {124, 522}}, PERI); // overalls
            p.fill_shape({{98, 590}, {118, 586}, {124, 608}, {108, 614}}, PEACH);                                                 // hand
            p.fill_shape({{136, 698}, {188, 690}, {196, 716}, {172, 738}, {142, 730}}, ORANGE);                                   // shoes
            p.fill_shape({{244, 692}, {280, 686}, {284, 712}, {264, 724}, {246, 714}}, ORANGE);
        };
        jobs.push_back(j);
    }
    {
        Job j; j.name = "skate"; j.label = "A woman in a sun hat reading on a deck chair that rides a skateboard, under an orange sun"; j.box = {95, 645, 345, 845};
        j.paint = [](Paper& p) {
            p.fill_shape({{94, 529}, {104, 526}, {400, 528}, {698, 530}, {706, 533}, {706, 544}, {698, 547}, {400, 546}, {104, 545}, {94, 542}}, PERI);                                                  // board
            p.fill_shape({{100, 346}, {134, 336}, {214, 430}, {272, 520}, {242, 526}, {170, 452}}, MINT);                       // chair back
            p.fill_shape({{22, 332}, {70, 300}, {130, 268}, {186, 228}, {234, 194}, {262, 178}, {256, 202}, {216, 242},
                          {170, 278}, {112, 312}, {52, 336}}, SUN);                                                             // hat brim
            p.fill_shape({{98, 256}, {102, 230}, {122, 214}, {150, 214}, {166, 236}, {170, 262}, {130, 270}}, SUN);             // hat crown
            p.fill_shape({{150, 322}, {186, 312}, {206, 346}, {192, 372}, {160, 366}}, PEACH);                                   // face
            p.fill_shape({{160, 356}, {192, 350}, {226, 380}, {236, 420}, {216, 442}, {182, 402}}, ORANGE);                      // swimsuit
            p.fill_shape({{300, 332}, {332, 320}, {372, 316}, {346, 392}, {320, 396}, {302, 362}}, SUN);                         // book
            p.fill_shape({{384, 318}, {440, 306}, {560, 306}, {680, 310}, {696, 318}, {680, 334}, {600, 340}, {480, 350},
                          {440, 380}, {400, 388}}, PEACH);                                                                       // extended leg
            p.fill_shape({{330, 450}, {392, 380}, {440, 366}, {476, 408}, {512, 458}, {536, 504}, {600, 512}, {606, 522},
                          {530, 524}, {498, 488}, {462, 430}, {432, 410}, {372, 458}, {342, 488}}, PEACH);                       // bent leg
            p.fill_shape({{286, 482}, {350, 470}, {356, 524}, {290, 530}}, PERI);                                                // shorts
        };
        jobs.push_back(j);
    }
    {
        Job j; j.name = "girl"; j.label = "A girl leaning back with orange headphones, hand on her head"; j.box = {238, 895, 474, 1112};
        j.faded = {{372, 1000, 474, 1112}};   // the app's translucent search button in the screenshot
        j.exclude = {{358, 923, 377, 946}};   // headband block: redrawn by hand below
        j.paint = [](Paper& p) {
            p.fill_shape({{388, 122}, {432, 110}, {472, 130}, {492, 170}, {522, 200}, {542, 242}, {546, 300}, {532, 360},
                          {506, 402}, {470, 412}, {432, 382}, {416, 322}, {400, 280}, {390, 230}, {394, 180}}, PERI);         // hair
            p.fill_shape({{60, 440}, {84, 392}, {132, 370}, {200, 360}, {262, 330}, {302, 282}, {352, 300}, {402, 262},
                          {432, 300}, {422, 400}, {382, 470}, {322, 512}, {240, 522}, {152, 502}, {92, 472}}, SUN);           // sweater
            p.fill_shape({{272, 140}, {300, 120}, {332, 130}, {346, 170}, {332, 214}, {326, 252}, {306, 286}, {284, 262},
                          {270, 202}, {264, 166}}, PEACH);                                                                     // face
            p.fill_shape({{250, 96}, {290, 60}, {330, 44}, {370, 80}, {394, 120}, {360, 140}, {300, 132}, {256, 116}}, PEACH); // hand on head
            p.fill_shape({{60, 352}, {120, 336}, {186, 346}, {200, 400}, {160, 422}, {80, 412}}, PEACH);                       // hand on knee
        };
        j.extra = [](Paper& p, const std::vector<std::array<double, 3>>& blobs) {
            if (!blobs.empty()) {  // ring inside the ear cup
                auto [cx, cy, r] = blobs[0];
                StrokeOpts o; o.w = 2.6; o.taper = 0.1;
                p.stroke(p.ellipse_pts(cx - 1, cy, r * 0.40, r * 0.43, 0, 372), o);
            }
            auto off = [](double x, double y) { return Vec{(x - 238) * 3, (y - 895) * 3}; };
            std::vector<Vec> q = {off(360.6, 929.4), off(371.4, 926.6), off(374.2, 940.2), off(364.0, 943.4)};
            StrokeOpts edge; edge.w = 2.4; edge.closed = true; edge.taper = 0;
            p.stroke(q, edge);
            StrokeOpts hatch; hatch.w = 4.6; hatch.wobble = 0.1; hatch.taper = 0.15;
            for (int i = 0; i < 6; ++i) {
                double t = (i + 0.5) / 6;
                p.stroke({q[0] + (q[1] - q[0]) * t, q[3] + (q[2] - q[3]) * t}, hatch);
            }
            StrokeOpts stem; stem.w = 2.6;
            p.stroke({off(366, 943.5), off(364, 948)}, stem);
        };
        jobs.push_back(j);
    }
    for (const Job& j : jobs)
        if (which == "all" || which == j.name) build(ref, j, out);
    return 0;
}
