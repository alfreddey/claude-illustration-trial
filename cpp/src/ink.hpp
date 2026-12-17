// ink.hpp: a small hand-drawn ink engine (C++17 port of engine/ink.py).
//
// Draws on a supersampled RGBA canvas:
//   stroke()  Catmull-Rom spline + slight wobble, stamped with round dabs whose
//             radius varies along the line (pressure, tapered ends)
//   blob()    a filled, faintly irregular circle (the orange shapes)
//   save()    box-filters the supersampled canvas down to its final size
#pragma once
#include "png_io.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <random>
#include <vector>

namespace ink {

struct Vec { double x = 0, y = 0; };
inline Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y}; }
inline Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y}; }
inline Vec operator*(Vec a, double s) { return {a.x * s, a.y * s}; }
inline double norm(Vec a) { return std::hypot(a.x, a.y); }

struct Color { float r, g, b; };
constexpr Color INK{20, 20, 22};
constexpr Color ORANGE{238, 110, 76};
constexpr double PI = 3.14159265358979323846;

using Pressure = std::function<double(double)>;  // t in [0,1] -> radius multiplier

struct StrokeOpts {
    double w = 2.4;        // width in output px
    double wobble = 0.7;   // sideways drift in output px
    double taper = 0.55;   // 0 = blunt ends, 1 = fully pointed
    Color color = INK;
    bool closed = false;
    Pressure press = nullptr;
};

class Paper {
public:
    static constexpr int SS = 4;  // supersample factor

    Paper(int w, int h, unsigned seed = 1)
        : w_(w), h_(h), W_(w * SS), H_(h * SS), rgba_(size_t(W_) * H_ * 4, 0.f), rng_(seed) {}

    int width() const { return w_; }
    int height() const { return h_; }

    double rnd(double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(rng_); }

    // ---------- geometry
    static std::vector<Vec> spline(const std::vector<Vec>& pts, int n = 14) {
        std::vector<Vec> out;
        if (pts.size() < 3) {
            Vec a = pts.front(), b = pts.back();
            int L = std::max(2, int(norm(b - a) / 1.5));
            for (int i = 0; i < L; ++i) out.push_back(a + (b - a) * (double(i) / (L - 1)));
            return out;
        }
        std::vector<Vec> P;
        P.push_back(pts.front());
        P.insert(P.end(), pts.begin(), pts.end());
        P.push_back(pts.back());
        for (size_t i = 1; i + 2 < P.size(); ++i) {
            Vec p0 = P[i - 1], p1 = P[i], p2 = P[i + 1], p3 = P[i + 2];
            int seg = std::max(n, int(norm(p2 - p1) / 1.2));
            for (int s = 0; s < seg; ++s) {
                double t = double(s) / seg, t2 = t * t, t3 = t2 * t;
                out.push_back((p1 * 2 + (p2 - p0) * t + (p0 * 2 - p1 * 5 + p2 * 4 - p3) * t2 +
                               (p1 * 3 - p0 - p2 * 3 + p3) * t3) * 0.5);
            }
        }
        out.push_back(pts.back());
        return out;
    }

    std::vector<Vec> ellipse_pts(double cx, double cy, double rx, double ry, double a0 = 0, double a1 = 360,
                                 int n = 28, double rot = 0, double jitter = 0) {
        std::vector<Vec> pts;
        double c = std::cos(rot * PI / 180), s = std::sin(rot * PI / 180);
        for (int i = 0; i <= n; ++i) {
            double t = (a0 + (a1 - a0) * i / n) * PI / 180;
            double x = rx * std::cos(t), y = ry * std::sin(t);
            double j = jitter > 0 ? rnd(-jitter, jitter) : 0;
            pts.push_back({cx + x * c - y * s + j, cy + x * s + y * c + j});
        }
        return pts;
    }

    // ---------- marks
    void stroke(std::vector<Vec> pts, const StrokeOpts& o = {}) {
        if (pts.size() < 2) return;
        if (o.closed) pts.push_back(pts.front());
        std::vector<Vec> path = spline(pts);
        const size_t n = path.size();
        double ph1 = rnd(0, 6.28), ph2 = rnd(0, 6.28);
        double f1 = rnd(0.02, 0.05), f2 = rnd(0.08, 0.15);
        std::vector<Vec> res(n);
        for (size_t i = 0; i < n; ++i) {
            Vec t = (i > 0 && i + 1 < n) ? path[i + 1] - path[i - 1] : (i == 0 ? path[1] - path[0] : path[n - 1] - path[n - 2]);
            double L = norm(t); if (L == 0) L = 1;
            Vec nrm{-t.y / L, t.x / L};
            double off = o.wobble * (std::sin(i * f1 + ph1) + 0.4 * std::sin(i * f2 + ph2));
            res[i] = path[i] + nrm * off;
        }
        std::vector<Vec> acc;  // dab centres, ~0.6 supersampled px apart
        for (size_t i = 0; i + 1 < n; ++i) {
            Vec a = res[i], b = res[i + 1];
            int seg = std::max(1, int(norm(b - a) * SS / 0.6));
            for (int k = 0; k < seg; ++k) acc.push_back(a + (b - a) * (double(k) / seg));
        }
        acc.push_back(res.back());
        const size_t m = acc.size();
        double pr = rnd(0.85, 1.1), r0 = o.w * SS / 2;
        for (size_t j = 0; j < m; ++j) {
            double t = double(j) / std::max<size_t>(1, m - 1);
            double k = o.closed ? 1.0 : 1 - o.taper * (1 - std::pow(std::sin(PI * t), 0.45));
            if (o.press) k *= o.press(t);
            k *= pr * (1 + 0.12 * std::sin(j * 0.013 + ph2));
            dab(acc[j].x * SS, acc[j].y * SS, std::max(0.6, r0 * k), o.color);
        }
    }

    void line(Vec a, Vec b, StrokeOpts o = {}) {
        Vec d = b - a; double L = norm(d); if (L == 0) L = 1;
        Vec mid = (a + b) * 0.5 + Vec{-d.y / L, d.x / L} * rnd(-1.2, 1.2);
        stroke({a, mid, b}, o);
    }

    void circle(double cx, double cy, double r, StrokeOpts o = {}, double overshoot = 20) {
        double a0 = rnd(0, 360);
        stroke(ellipse_pts(cx, cy, r, r, a0, a0 + 360 + overshoot), o);
    }

    // filled circle with a faint low-frequency wobble in its outline
    void blob(double cx, double cy, double r, Color c = ORANGE, double irregular = 0.012) {
        double ph = rnd(0, 6.28);
        double X = cx * SS, Y = cy * SS, R = r * SS * (1 + 1.6 * irregular);
        int x0 = std::max(0, int(X - R - 2)), x1 = std::min(W_ - 1, int(X + R + 2));
        int y0 = std::max(0, int(Y - R - 2)), y1 = std::min(H_ - 1, int(Y + R + 2));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                double dx = x + 0.5 - X, dy = y + 0.5 - Y, th = std::atan2(dy, dx);
                double rr = r * SS * (1 + irregular * std::sin(3 * th + ph) + irregular * 0.6 * std::sin(5 * th + 2 * ph));
                double cov = std::clamp(rr - std::hypot(dx, dy) + 0.5, 0.0, 1.0);
                if (cov > 0) over(x, y, c, float(cov));
            }
    }

    // ---------- output
    ImageRGBA render() const {  // box-filter SSxSS -> 1 px, un-premultiply
        ImageRGBA img; img.w = w_; img.h = h_; img.px.assign(size_t(w_) * h_ * 4, 0);
        const float inv = 1.f / (SS * SS);
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) {
                float s[4] = {0, 0, 0, 0};
                for (int j = 0; j < SS; ++j)
                    for (int i = 0; i < SS; ++i) {
                        const float* p = &rgba_[(size_t(y * SS + j) * W_ + (x * SS + i)) * 4];
                        for (int c = 0; c < 4; ++c) s[c] += p[c];
                    }
                uint8_t* o = img.at(x, y);
                float a = s[3] * inv;
                for (int c = 0; c < 3; ++c) o[c] = a > 0 ? uint8_t(std::clamp(s[c] * inv / a, 0.f, 255.f) + 0.5f) : 0;
                o[3] = uint8_t(std::clamp(a * 255.f, 0.f, 255.f) + 0.5f);
            }
        return img;
    }

private:
    void over(int x, int y, Color c, float cov) {  // premultiplied "over"
        float* p = &rgba_[(size_t(y) * W_ + x) * 4];
        p[0] = c.r * cov + p[0] * (1 - cov);
        p[1] = c.g * cov + p[1] * (1 - cov);
        p[2] = c.b * cov + p[2] * (1 - cov);
        p[3] = cov + p[3] * (1 - cov);
    }
    void dab(double X, double Y, double R, Color c) {  // anti-aliased disc
        int x0 = std::max(0, int(X - R - 1)), x1 = std::min(W_ - 1, int(X + R + 1));
        int y0 = std::max(0, int(Y - R - 1)), y1 = std::min(H_ - 1, int(Y + R + 1));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                double cov = std::clamp(R - std::hypot(x + 0.5 - X, y + 0.5 - Y) + 0.5, 0.0, 1.0);
                if (cov > 0) over(x, y, c, float(cov));
            }
    }

    int w_, h_, W_, H_;
    std::vector<float> rgba_;
    std::mt19937 rng_;
};

}  // namespace ink
