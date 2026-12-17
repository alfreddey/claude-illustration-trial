// svg_out.hpp: export what a Paper drew as an animatable SVG.
//
// Every ink stroke becomes two elements:
//   * its outline, a filled shape that keeps the traced, varying width
//     (<path class="pd-s">), and
//   * a "pen": the stroke's centre line, drawn white and wide inside a <mask>
//     over that outline (<path class="pd-pen" pathLength="1">).
// Fully drawn by default. To draw a stroke in, animate its pen's
// stroke-dashoffset from 1 to 0: the outline appears behind the moving pen.
// Orange blobs become <path class="pd-blob">; colour fills <path class="pd-fill">.
#pragma once
#include "ink.hpp"
#include <cstdio>
#include <string>
#include <vector>

namespace ink {

namespace detail {
inline void rdp(const std::vector<Vec>& p, size_t a, size_t b, double eps, std::vector<char>& keep) {
    if (b <= a + 1) return;
    Vec d = p[b] - p[a]; double L = norm(d);
    double best = -1; size_t bi = a;
    for (size_t i = a + 1; i < b; ++i) {
        Vec v = p[i] - p[a];
        double dist = L > 1e-9 ? std::fabs(v.x * d.y - v.y * d.x) / L : norm(v);
        if (dist > best) { best = dist; bi = i; }
    }
    if (best > eps) { keep[bi] = 1; rdp(p, a, bi, eps, keep); rdp(p, bi, b, eps, keep); }
}
inline std::vector<Vec> simplify(const std::vector<Vec>& p, double eps) {  // Ramer-Douglas-Peucker
    if (p.size() < 3) return p;
    std::vector<char> keep(p.size(), 0); keep.front() = keep.back() = 1;
    rdp(p, 0, p.size() - 1, eps, keep);
    std::vector<Vec> o;
    for (size_t i = 0; i < p.size(); ++i) if (keep[i]) o.push_back(p[i]);
    return o;
}
inline std::string num(double v) {
    char b[32]; std::snprintf(b, sizeof b, "%.1f", v);
    std::string s(b);
    if (s.size() > 2 && s.compare(s.size() - 2, 2, ".0") == 0) s.resize(s.size() - 2);
    if (s == "-0") s = "0";
    return s;
}
inline std::string pathd(const std::vector<Vec>& p, bool close) {
    std::string d;
    for (size_t i = 0; i < p.size(); ++i) { d += (i ? "L" : "M"); d += num(p[i].x) + " " + num(p[i].y); }
    if (close) d += "Z";
    return d;
}
inline std::string hex(Color c) {
    char b[8]; std::snprintf(b, sizeof b, "#%02X%02X%02X", int(c.r), int(c.g), int(c.b));
    return b;
}
}  // namespace detail

struct SvgOptions {
    std::string id;     // unique prefix for mask ids, e.g. "boy"
    std::string label;  // accessible description
    double vx = 0, vy = 0, vw = 0, vh = 0;  // viewBox (output px)
};

inline std::string to_svg(const Paper& p, const SvgOptions& o) {
    using namespace detail;
    // resample each stroke to ~1 px steps, orient it to start at its upper end,
    // then order strokes top to bottom: that is the drawing order
    struct S { std::vector<Vec> c; std::vector<double> r; Color col; double key; };
    std::vector<S> ss;
    for (const StrokeRec& rec : p.strokes()) {
        S s; s.col = rec.color;
        double acc = 1e9;
        for (size_t i = 0; i < rec.c.size(); ++i) {
            if (i > 0) acc += norm(rec.c[i] - rec.c[i - 1]);
            if (acc >= 0.9 || i + 1 == rec.c.size()) { s.c.push_back(rec.c[i]); s.r.push_back(rec.r[i]); acc = 0; }
        }
        if (s.c.size() < 2) continue;
        if (s.c.back().y < s.c.front().y - 2) { std::reverse(s.c.begin(), s.c.end()); std::reverse(s.r.begin(), s.r.end()); }
        s.key = s.c.front().y + 0.15 * s.c.front().x;
        ss.push_back(std::move(s));
    }
    std::stable_sort(ss.begin(), ss.end(), [](const S& a, const S& b) { return a.key < b.key; });

    std::string defs, ink, blobs;
    int i = 0;
    for (const S& s : ss) {
        const size_t n = s.c.size();
        std::vector<Vec> left, right, nrm(n), tan(n);
        double rmax = 0;
        for (size_t k = 0; k < n; ++k) {
            Vec t = s.c[std::min(n - 1, k + 1)] - s.c[k > 0 ? k - 1 : 0];
            double L = norm(t); if (L == 0) L = 1;
            tan[k] = t * (1 / L); nrm[k] = {-tan[k].y, tan[k].x};
            left.push_back(s.c[k] + nrm[k] * s.r[k]);
            right.push_back(s.c[k] - nrm[k] * s.r[k]);
            rmax = std::max(rmax, s.r[k]);
        }
        std::vector<Vec> outline = left;
        for (int a = 1; a < 8; ++a) {  // round end cap
            double th = PI * a / 8;
            outline.push_back(s.c[n - 1] + (nrm[n - 1] * std::cos(th) + tan[n - 1] * std::sin(th)) * s.r[n - 1]);
        }
        outline.insert(outline.end(), right.rbegin(), right.rend());
        for (int a = 1; a < 8; ++a) {  // round start cap
            double th = PI * a / 8;
            outline.push_back(s.c[0] - (nrm[0] * std::cos(th) + tan[0] * std::sin(th)) * s.r[0]);
        }
        std::string mid = o.id + "-m" + std::to_string(i);
        defs += "<mask id=\"" + mid + "\" maskUnits=\"userSpaceOnUse\" x=\"" + num(o.vx) + "\" y=\"" + num(o.vy) +
                "\" width=\"" + num(o.vw) + "\" height=\"" + num(o.vh) + "\"><path class=\"pd-pen\" d=\"" +
                pathd(simplify(s.c, 0.3), false) + "\" fill=\"none\" stroke=\"#fff\" stroke-width=\"" + num(2 * rmax + 2) +
                "\" stroke-linecap=\"round\" stroke-linejoin=\"round\" pathLength=\"1\" stroke-dasharray=\"1 2\"></path></mask>";
        ink += "<path class=\"pd-s\" d=\"" + pathd(simplify(outline, 0.18), true) + "\" mask=\"url(#" + mid + ")\"" +
               (hex(s.col) != "#141416" ? " fill=\"" + hex(s.col) + "\"" : "") + "></path>";
        ++i;
    }
    std::string fills;
    for (const FillRec& f : p.fills())
        fills += "<path class=\"pd-fill\" d=\"" + pathd(simplify(f.poly, 0.25), true) + "\" fill=\"" + hex(f.color) + "\"></path>";
    for (const BlobRec& b : p.blobs())
        blobs += "<path class=\"pd-blob\" d=\"" + pathd(b.poly, true) + "\" fill=\"" + hex(b.color) + "\"></path>";

    std::string svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"" + num(o.vx) + " " + num(o.vy) + " " +
                      num(o.vw) + " " + num(o.vh) + "\" role=\"img\" aria-label=\"" + o.label + "\" data-ill=\"" + o.id + "\">";
    svg += "<defs>" + defs + "</defs>";
    if (!fills.empty()) svg += "<g class=\"pd-fills\">" + fills + "</g>";
    if (!blobs.empty()) svg += "<g class=\"pd-blobs\">" + blobs + "</g>";
    svg += "<g class=\"pd-ink\" fill=\"#141416\">" + ink + "</g></svg>\n";
    return svg;
}

}  // namespace ink
