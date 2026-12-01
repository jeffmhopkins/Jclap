#pragma once

// JTrace's pictures: line drawings the beam traces, and how each one moves.
//
// A drawing is a list of strokes (polylines in 3D). Each frame of a figure is resampled to kPoints
// points along its strokes, every frame with the same layout, so frames morph point by point. The
// voice puts a part's points on the screen a few hundred times a second (projectPart) and then
// traces them at one speed across the screen, so an oscilloscope shows every line evenly bright; the
// beam jumps between strokes, and over anything out of sight, in a single sample.
//
// A figure is either geometric (one shape every note draws its own copy of, drifting, breathing and
// turning) or a scene: a world in metres that a camera drifts through, each note drawing one layer
// of it. Shared by the plugin (audio), the panel and the MCP server, so it has no audio or GUI code.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace jtrace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

struct P3 {
   float x = 0.0f, y = 0.0f, z = 0.0f;
};
inline P3 operator+(P3 a, P3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline P3 operator-(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline P3 operator*(P3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float length(P3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
inline P3 lerp(P3 a, P3 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }

inline P3 cross(P3 a, P3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float dot(P3 a, P3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline P3 normalize(P3 a) {
   const float l = length(a);
   return l > 1e-9f ? a * (1.0f / l) : P3{0, 0, 1};
}

using Stroke = std::vector<P3>;
using Drawing = std::vector<Stroke>;

// Points per frame. A trace at 48 kHz and C3 (131 Hz) takes about 370 samples, so a low note steps
// through a good share of them; a scene's many small strokes need this many to keep their corners.
constexpr int kPoints = 1024;

// How a geometric figure (or a part of one) moves on its own. Times are in seconds at MOTION 100%.
struct Motion {
   float scale = 1.0f;
   float tiltX = 0.0f, tiltY = 0.0f;               // fixed turns (radians) before it spins, to show depth
   float spinX = 0.0f, spinY = 0.0f, spinZ = 0.0f; // turns per second
};

// How a scene's strokes move inside the world, each on its own.
struct StrokeMotion {
   float fall = 0.0f;                    // metres a second downward (upward if negative), wrapping round
   float fallBottom = 0.0f, fallTop = 1.0f;
   float sway = 0.0f;                    // sideways drift as it falls (metres)
   float fade = 0.0f;                    // a falling stroke grows from nothing, and shrinks away, within this share of the way at each end
   float twinkle = 0.0f, twinkleRate = 0.0f; // each stroke growing and shrinking about its middle
   // Leaning in the wind: metres sideways for each metre above the pivot (nothing below it moves),
   // swaying bendRate times a second; bendWave (radians a metre) sends the sway up the stroke.
   float bend = 0.0f, bendRate = 0.0f, bendWave = 0.0f;
   // Turning about the axis through the pivot, all together: turns a second, plus rocking to and fro
   // (radians, cycles a second).
   float turn = 0.0f, rock = 0.0f, rockRate = 0.0f;
   P3 pivot{}, axis{0.0f, 1.0f, 0.0f};
   int from = 0;                         // the first stroke these apply to
};

// One drawing's frames, resampled.
struct Part {
   std::string name;
   // frames[f][i]: point i of frame f.
   std::vector<std::vector<P3>> frames;
   // jump[i]: the segment from point i to i + 1 (wrapping) is a jump between strokes, not drawn.
   std::vector<uint8_t> jump;
   // Which stroke each point is in, and each stroke's middle (in the first frame).
   std::vector<uint16_t> strokeOf;
   std::vector<P3> strokeCentre;
   Motion motion;
   StrokeMotion strokes;
};

// A camera's place and what it looks at, for a scene's journey.
struct CameraKey {
   P3 position, target;
};

// A solid face in a scene: a parallelogram (origin + a u + b v, a and b 0..1) or, with `triangle`, a
// triangle (a + b <= 1). It hides whatever is behind it, so the walls of a wireframe house are opaque.
struct Occluder {
   P3 origin, u, v;
   bool triangle = false;

   // True when the line from `eye` to `p` passes through the face before it gets (nearly) to `p`. A
   // point on the face itself, or within a few centimetres in front of it, still shows.
   bool blocks(P3 eye, P3 p) const {
      const P3 d = p - eye, n = cross(u, v);
      const float denom = dot(n, d);
      if (std::fabs(denom) < 1e-9f)
         return false;
      const float t = dot(n, origin - eye) / denom;
      const float len = std::sqrt(dot(d, d));
      if (t <= 1e-4f || t >= 1.0f - 0.03f / std::max(len, 1e-3f))
         return false;
      const P3 h = eye + d * t - origin;
      const float uu = dot(u, u), uv = dot(u, v), vv = dot(v, v), hu = dot(h, u), hv = dot(h, v);
      const float det = uu * vv - uv * uv;
      if (det <= 0.0f)
         return false;
      const float a = (hu * vv - hv * uv) / det, b = (hv * uu - hu * uv) / det;
      if (a < 0.0f || b < 0.0f)
         return false;
      return triangle ? a + b <= 1.0f : a <= 1.0f && b <= 1.0f;
   }
};

// A solid made of faces (a house), boxed for speed: a line that misses the box can't be hidden by
// it, and when the solid is convex, nor can a line from inside it to inside it.
struct Solid {
   P3 low, high;
   bool convex = false;
   std::vector<Occluder> faces;
   // For a convex solid, the planes that bound it beyond its box (a roof's slopes), each a point on
   // it and its outward normal.
   std::vector<std::pair<P3, P3>> planes;

   bool inside(P3 p) const {
      if (!(p.x > low.x && p.x < high.x && p.y > low.y && p.y < high.y && p.z > low.z && p.z < high.z))
         return false;
      for (const auto &[at, normal] : planes)
         if (dot(p - at, normal) > 0.0f)
            return false;
      return true;
   }
   // Whether the line from a to b passes through the box at all (slabs).
   bool crosses(P3 a, P3 b) const {
      float t0 = 0.0f, t1 = 1.0f;
      const float pa[3] = {a.x, a.y, a.z}, pb[3] = {b.x, b.y, b.z}, lo[3] = {low.x, low.y, low.z},
                  hi[3] = {high.x, high.y, high.z};
      for (int k = 0; k < 3; ++k) {
         const float d = pb[k] - pa[k];
         if (std::fabs(d) < 1e-9f) {
            if (pa[k] < lo[k] || pa[k] > hi[k])
               return false;
            continue;
         }
         float u = (lo[k] - pa[k]) / d, w = (hi[k] - pa[k]) / d;
         if (u > w)
            std::swap(u, w);
         t0 = std::max(t0, u);
         t1 = std::min(t1, w);
         if (t0 > t1)
            return false;
      }
      return true;
   }
   bool blocks(P3 eye, bool eyeInside, P3 p) const {
      if (convex && eyeInside && inside(p))
         return false;
      if (!crosses(eye, p))
         return false;
      for (const Occluder &o : faces)
         if (o.blocks(eye, p))
            return true;
      return false;
   }
};

struct Figure {
   std::string name;
   // A scene is a world in metres that a camera drifts through, each note drawing one layer of it.
   bool scene = false;
   std::vector<Part> parts; // one for a geometric figure
   std::vector<CameraKey> journey; // a scene's camera path, a loop, one key every kSecondsPerKey
   double secondsPerKey = 6.0;
   // A scene's solid faces (walls, a roof): lines behind them, from the camera, are hidden.
   std::vector<Solid> solids;
   // Held exactly in place: no drift, breathing or rocking (the calibration picture).
   bool still = false;
};

// ---- building drawings ----

namespace draw {

inline Stroke circle(float r, int n = 96, float cx = 0.0f, float cy = 0.0f, float a0 = 0.0f, float a1 = float(kTwoPi)) {
   Stroke s;
   for (int i = 0; i <= n; ++i) {
      const double a = a0 + (a1 - a0) * i / n;
      s.push_back({cx + r * float(std::cos(a)), cy + r * float(std::sin(a)), 0.0f});
   }
   return s;
}

// A regular polygon (closed), first corner at the top.
inline Stroke polygon(int sides, float r, float rotate = 0.0f) {
   Stroke s;
   for (int i = 0; i <= sides; ++i) {
      const double a = kPi / 2 + rotate + kTwoPi * i / sides;
      s.push_back({r * float(std::cos(a)), r * float(std::sin(a)), 0.0f});
   }
   return s;
}

// A star with `points` tips, alternating between radius r and r * inner (closed).
inline Stroke star(int points, float r, float inner) {
   Stroke s;
   for (int i = 0; i <= points * 2; ++i) {
      const double a = kPi / 2 + kPi * i / points;
      const float rr = (i % 2) ? r * inner : r;
      s.push_back({rr * float(std::cos(a)), rr * float(std::sin(a)), 0.0f});
   }
   return s;
}

// A closed curve from a function of t in 0..1.
template <typename F>
Stroke curve(F f, int n = 400) {
   Stroke s;
   for (int i = 0; i <= n; ++i)
      s.push_back(f(double(i) / n));
   return s;
}

// The edges of a wireframe as few strokes as the graph allows. Every odd vertex is joined to an
// extra, imaginary vertex, which makes every degree even; an Euler circuit of that graph (Hierholzer's
// walk) then cut wherever it passes through the imaginary vertex leaves the fewest strokes that draw
// every edge once.
inline Drawing wireframe(const std::vector<P3> &v, std::vector<std::pair<int, int>> edges) {
   const int n = int(v.size()), hub = n;
   std::vector<int> degree(n + 1, 0);
   for (const auto &[a, b] : edges) {
      ++degree[a];
      ++degree[b];
   }
   for (int i = 0; i < n; ++i)
      if (degree[i] % 2)
         edges.push_back({i, hub});
   std::vector<std::vector<int>> at(n + 1);
   for (size_t e = 0; e < edges.size(); ++e) {
      at[edges[e].first].push_back(int(e));
      at[edges[e].second].push_back(int(e));
   }
   std::vector<bool> used(edges.size(), false);
   std::vector<size_t> next(n + 1, 0); // the next edge to try at each vertex
   const auto hasEdge = [&](int u) {
      while (next[u] < at[u].size() && used[at[u][next[u]]])
         ++next[u];
      return next[u] < at[u].size();
   };
   Drawing d;
   for (;;) {
      // Each connected piece in turn, from the hub when it has edges left.
      int start = hasEdge(hub) ? hub : -1;
      for (int i = 0; i < n && start < 0; ++i)
         if (hasEdge(i))
            start = i;
      if (start < 0)
         break;
      std::vector<int> stack{start}, circuit;
      while (!stack.empty()) {
         const int u = stack.back();
         if (hasEdge(u)) {
            const int e = at[u][next[u]];
            used[e] = true;
            stack.push_back(edges[e].first == u ? edges[e].second : edges[e].first);
         } else {
            circuit.push_back(u);
            stack.pop_back();
         }
      }
      Stroke s;
      for (int u : circuit) {
         if (u == hub) {
            if (s.size() > 1)
               d.push_back(s);
            s.clear();
         } else {
            s.push_back(v[u]);
         }
      }
      if (s.size() > 1)
         d.push_back(s);
   }
   return d;
}

} // namespace draw


// ---- resampling ----

namespace detail {

inline float strokeLength(const Stroke &s) {
   float l = 0.0f;
   for (size_t i = 1; i < s.size(); ++i)
      l += length(s[i] - s[i - 1]);
   return l;
}

// `count` points along a stroke, ends included. With enough points every corner of the stroke gets
// one, and the rest are shared out by length; with fewer, they are spread evenly.
inline void sampleStroke(const Stroke &s, int count, P3 *out) {
   const int n = int(s.size());
   if (n == 1 || count == 1) {
      for (int i = 0; i < count; ++i)
         out[i] = s[0];
      return;
   }
   if (count >= n) {
      // Corners kept: each segment gets its share of the points between its ends.
      const float total = std::max(1e-6f, strokeLength(s));
      const int spare = count - n;
      int at = 0, given = 0;
      float before = 0.0f;
      for (int k = 0; k + 1 < n; ++k) {
         const float l = length(s[k + 1] - s[k]);
         // Rounded on the running total, so the shares add up to exactly `spare`.
         const int upTo = int(std::lround(spare * (before + l) / total));
         const int inner = std::max(0, upTo - given);
         given += inner;
         before += l;
         out[at++] = s[k];
         for (int j = 1; j <= inner; ++j)
            out[at++] = lerp(s[k], s[k + 1], float(j) / float(inner + 1));
      }
      while (at < count)
         out[at++] = s[n - 1];
      return;
   }
   const float total = strokeLength(s);
   int seg = 1;
   float before = 0.0f;
   for (int i = 0; i < count; ++i) {
      const float at = total * i / (count - 1);
      while (seg + 1 < n && before + length(s[seg] - s[seg - 1]) < at) {
         before += length(s[seg] - s[seg - 1]);
         ++seg;
      }
      const float l = length(s[seg] - s[seg - 1]);
      out[i] = lerp(s[seg - 1], s[seg], l > 0.0f ? std::clamp((at - before) / l, 0.0f, 1.0f) : 0.0f);
   }
}

} // namespace detail

// Makes a part from frames that all have the same strokes. The first frame decides how many points
// each stroke gets (its corners, plus a share of the rest by length), and the rest follow it, so
// every frame lines up point for point.
// The order to draw a drawing's strokes in, and which to draw backwards, so each jump between
// strokes is as short as it can be found greedily: from where one stroke ends, the nearest start (or
// end, drawn backwards) of those left. Strokes before `from` keep their place (a StrokeMotion counts
// on it), and so does the first of the rest.
inline std::vector<std::pair<int, bool>> strokeOrder(const Drawing &d, int from) {
   const int n = int(d.size());
   std::vector<std::pair<int, bool>> order;
   std::vector<bool> used(n, false);
   for (int i = 0; i < std::min(n, std::max(from, 1)); ++i) {
      order.push_back({i, false});
      used[i] = true;
   }
   while (int(order.size()) < n) {
      const auto [last, reversed] = order.back();
      const P3 at = reversed ? d[last].front() : d[last].back();
      int best = -1;
      bool flip = false;
      float bestDistance = 1e30f;
      for (int i = 0; i < n; ++i) {
         if (used[i] || d[i].empty())
            continue;
         const float a = length(d[i].front() - at), b = length(d[i].back() - at);
         if (a < bestDistance) {
            bestDistance = a;
            best = i;
            flip = false;
         }
         if (b < bestDistance) {
            bestDistance = b;
            best = i;
            flip = true;
         }
      }
      if (best < 0)
         for (int i = 0; i < n && best < 0; ++i)
            if (!used[i])
               best = i;
      used[best] = true;
      order.push_back({best, flip});
   }
   return order;
}

// The same drawing with its strokes in `order`.
inline Drawing reorder(const Drawing &d, const std::vector<std::pair<int, bool>> &order) {
   Drawing out;
   for (const auto &[i, flip] : order) {
      out.push_back(d[i]);
      if (flip)
         std::reverse(out.back().begin(), out.back().end());
   }
   return out;
}

inline Part makePart(std::string name, const std::vector<Drawing> &unordered, Motion motion = {},
                     StrokeMotion strokes = {}) {
   // Strokes reordered for short jumps, the same way in every frame so they still line up.
   const auto order = strokeOrder(unordered.front(), strokes.from);
   std::vector<Drawing> frames;
   for (const Drawing &d : unordered)
      frames.push_back(d.size() == unordered.front().size() ? reorder(d, order) : d);
   Part p;
   p.name = std::move(name);
   p.motion = motion;
   p.strokes = strokes;
   const Drawing &first = frames.front();
   const int count = int(first.size());
   std::vector<float> lengths;
   float total = 0.0f;
   int corners = 0;
   for (const Stroke &s : first) {
      lengths.push_back(std::max(1e-4f, detail::strokeLength(s)));
      total += lengths.back();
      corners += int(s.size());
   }
   // Corners first when they fit, else two points a stroke; the rest by length, any remainder to the
   // longest stroke.
   const bool keepCorners = corners <= kPoints;
   std::vector<int> counts(count);
   int used = 0;
   for (int i = 0; i < count; ++i) {
      counts[i] = keepCorners ? int(first[i].size()) : 2;
      used += counts[i];
   }
   const int left = std::max(0, kPoints - used);
   int given = 0;
   for (int i = 0; i < count; ++i) {
      const int extra = int(std::floor(left * lengths[i] / total));
      counts[i] += extra;
      given += extra;
   }
   counts[std::max_element(lengths.begin(), lengths.end()) - lengths.begin()] += left - given;
   for (const Drawing &d : frames) {
      std::vector<P3> pts(kPoints);
      int at = 0;
      for (int i = 0; i < count && at < kPoints; ++i) {
         const Stroke &s = i < int(d.size()) ? d[i] : d.back();
         const int n = std::min(counts[i], kPoints - at);
         detail::sampleStroke(s, n, pts.data() + at);
         at += n;
      }
      p.frames.push_back(std::move(pts));
   }
   // Segment i runs from point i to i + 1. The last point of each stroke jumps to the next stroke's
   // first (and the last stroke's back to the first's).
   p.jump.assign(kPoints, 0);
   p.strokeOf.assign(kPoints, 0);
   std::vector<P3> sum(count);
   std::vector<int> pointsIn(count, 0);
   int at = 0;
   for (int i = 0; i < count && at < kPoints; ++i) {
      const int n = std::min(counts[i], kPoints - at);
      for (int j = 0; j < n; ++j) {
         p.strokeOf[at + j] = uint16_t(i);
         sum[i] = sum[i] + p.frames[0][at + j];
      }
      pointsIn[i] = n;
      at += n;
      p.jump[at - 1] = 1;
   }
   for (int i = 0; i < count; ++i)
      p.strokeCentre.push_back(pointsIn[i] ? sum[i] * (1.0f / pointsIn[i]) : P3{});
   return p;
}

inline Part makePart(std::string name, const Drawing &d, Motion motion = {}, StrokeMotion strokes = {}) {
   return makePart(std::move(name), std::vector<Drawing>{d}, motion, strokes);
}

// ---- the figures ----

namespace detail {

// A 3D rotation as a matrix, X then Y then Z.
struct Rot {
   float m[3][3];
   static Rot make(float ax, float ay, float az) {
      const float cx = std::cos(ax), sx = std::sin(ax), cy = std::cos(ay), sy = std::sin(ay), cz = std::cos(az),
                  sz = std::sin(az);
      // Rz * Ry * Rx
      Rot r;
      r.m[0][0] = cz * cy;
      r.m[0][1] = cz * sy * sx - sz * cx;
      r.m[0][2] = cz * sy * cx + sz * sx;
      r.m[1][0] = sz * cy;
      r.m[1][1] = sz * sy * sx + cz * cx;
      r.m[1][2] = sz * sy * cx - cz * sx;
      r.m[2][0] = -sy;
      r.m[2][1] = cy * sx;
      r.m[2][2] = cy * cx;
      return r;
   }
   P3 apply(P3 p) const {
      return {m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z, m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z,
              m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z};
   }
};

inline Drawing one(Stroke s) { return Drawing{std::move(s)}; }

inline std::vector<Drawing> polygons() {
   // Triangle to circle and back through the squares and stars, all as one closed stroke of the same
   // number of corners (a polygon's corners doubled up), so they morph smoothly.
   std::vector<Drawing> f;
   for (int sides : {3, 4, 5, 6, 0}) {
      f.push_back(one(draw::curve([sides](double t) {
         const double a = kPi / 2 + kTwoPi * t;
         if (sides == 0)
            return P3{0.8f * float(std::cos(a)), 0.8f * float(std::sin(a)), 0.0f};
         // A point on the polygon at angle a: the corner radius over the cosine of the angle off the
         // nearest side's middle.
         const double seg = kTwoPi / sides, off = std::fmod(kTwoPi * t + seg * 10, seg) - seg / 2;
         const double r = 0.8 * std::cos(kPi / sides) / std::cos(off);
         return P3{float(r * std::cos(a)), float(r * std::sin(a)), 0.0f};
      })));
   }
   return f;
}

inline std::vector<Drawing> stars() {
   std::vector<Drawing> f;
   for (auto [n, inner] : std::vector<std::pair<int, float>>{{5, 0.38f}, {6, 0.5f}, {7, 0.3f}, {8, 0.55f}, {5, 0.7f}})
      f.push_back(one(draw::curve([n = n, inner = inner](double t) {
         // A star by its angle: radius sweeping between tip and notch, straight edges between.
         const double a = kTwoPi * t, seg = kTwoPi / n, u = std::fmod(a, seg) / seg; // 0..1 across one point
         const double tipA = std::floor(a / seg) * seg, notchA = tipA + seg / 2, nextA = tipA + seg;
         const P3 tip{0.85f * float(std::cos(kPi / 2 + tipA)), 0.85f * float(std::sin(kPi / 2 + tipA)), 0};
         const P3 notch{0.85f * inner * float(std::cos(kPi / 2 + notchA)), 0.85f * inner * float(std::sin(kPi / 2 + notchA)), 0};
         const P3 next{0.85f * float(std::cos(kPi / 2 + nextA)), 0.85f * float(std::sin(kPi / 2 + nextA)), 0};
         return u < 0.5 ? lerp(tip, notch, float(u * 2)) : lerp(notch, next, float(u * 2 - 1));
      }, 600)));
   return f;
}

inline std::vector<Drawing> roses() {
   std::vector<Drawing> f;
   // r = cos(k * theta). Odd k closes over pi, even over 2 pi; both are drawn over 2 pi.
   for (double k : {2.0, 3.0, 4.0, 5.0, 6.0})
      f.push_back(one(draw::curve([k](double t) {
         const double a = kTwoPi * t, r = 0.85 * std::cos(k * a);
         return P3{float(r * std::cos(a)), float(r * std::sin(a)), 0.0f};
      }, 800)));
   return f;
}

inline std::vector<Drawing> lissajous() {
   std::vector<Drawing> f;
   for (auto [a, b] : std::vector<std::pair<int, int>>{{1, 2}, {2, 3}, {3, 4}, {3, 5}, {1, 3}})
      f.push_back(one(draw::curve([a = a, b = b](double t) {
         return P3{0.85f * float(std::sin(kTwoPi * a * t + kPi / 4)), 0.85f * float(std::sin(kTwoPi * b * t)), 0.0f};
      }, 800)));
   return f;
}

inline std::vector<Drawing> spirographs() {
   std::vector<Drawing> f;
   // Hypotrochoids: a circle of radius r rolling inside one of radius R, the pen d from its centre.
   for (auto [R, r, d] : std::vector<std::array<double, 3>>{{5, 3, 5}, {7, 4, 3}, {8, 3, 6}, {5, 2, 4}, {9, 5, 7}})
      f.push_back(one(draw::curve([R = R, r = r, d = d](double t) {
         // r / gcd(R, r) turns close the curve; these all close within 5.
         const double turns = r == 3 ? 3 : r == 4 ? 4 : r == 2 ? 2 : 5, a = kTwoPi * turns * t;
         const double x = (R - r) * std::cos(a) + d * std::cos((R - r) / r * a);
         const double y = (R - r) * std::sin(a) - d * std::sin((R - r) / r * a);
         const double s = 0.85 / (R - r + d);
         return P3{float(x * s), float(y * s), 0.0f};
      }, 1000)));
   return f;
}

inline std::vector<Drawing> spirals() {
   std::vector<Drawing> f;
   // Out along one arm and back in along the other, so the stroke closes.
   for (double turns : {2.0, 3.0, 4.0, 5.0})
      f.push_back(one(draw::curve([turns](double t) {
         const double u = t < 0.5 ? t * 2 : 2 - t * 2, a = kTwoPi * turns * u + (t < 0.5 ? 0 : kPi);
         const double r = 0.85 * u;
         return P3{float(r * std::cos(a)), float(r * std::sin(a)), 0.0f};
      }, 800)));
   return f;
}

inline Drawing cube(float s = 0.55f) {
   std::vector<P3> v;
   for (int i = 0; i < 8; ++i)
      v.push_back({(i & 1) ? s : -s, (i & 2) ? s : -s, (i & 4) ? s : -s});
   std::vector<std::pair<int, int>> e;
   for (int i = 0; i < 8; ++i)
      for (int b : {1, 2, 4})
         if (!(i & b))
            e.push_back({i, i | b});
   return draw::wireframe(v, e);
}

inline Drawing tetrahedron() {
   const float s = 0.62f;
   std::vector<P3> v{{s, s, s}, {s, -s, -s}, {-s, s, -s}, {-s, -s, s}};
   return draw::wireframe(v, {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}});
}

inline Drawing octahedron() {
   const float s = 0.85f;
   std::vector<P3> v{{s, 0, 0}, {-s, 0, 0}, {0, s, 0}, {0, -s, 0}, {0, 0, s}, {0, 0, -s}};
   std::vector<std::pair<int, int>> e;
   for (int i = 0; i < 6; ++i)
      for (int j = i + 1; j < 6; ++j)
         if (j != (i ^ 1))
            e.push_back({i, j});
   return draw::wireframe(v, e);
}

inline Drawing icosahedron() {
   const float g = 1.6180339887f, s = 0.85f / std::sqrt(1 + g * g);
   std::vector<P3> v;
   for (int i = 0; i < 4; ++i) {
      const float a = (i & 1) ? -1.0f : 1.0f, b = (i & 2) ? -g : g;
      v.push_back({0, a * s, b * s});
      v.push_back({a * s, b * s, 0});
      v.push_back({b * s, 0, a * s});
   }
   std::vector<std::pair<int, int>> e;
   const float edge = 2 * s;
   for (size_t i = 0; i < v.size(); ++i)
      for (size_t j = i + 1; j < v.size(); ++j)
         if (std::fabs(length(v[i] - v[j]) - edge) < 1e-3f)
            e.push_back({int(i), int(j)});
   return draw::wireframe(v, e);
}

inline std::vector<Drawing> torusKnots() {
   std::vector<Drawing> f;
   for (auto [p, q] : std::vector<std::pair<int, int>>{{2, 3}, {3, 5}, {2, 5}, {3, 7}, {3, 4}})
      f.push_back(one(draw::curve([p = p, q = q](double t) {
         const double a = kTwoPi * t, r = 0.55 + 0.25 * std::cos(q * a);
         return P3{float(r * std::cos(p * a)), float(r * std::sin(p * a)), float(0.25 * std::sin(q * a))};
      }, 1000)));
   return f;
}

inline Drawing globe() {
   // Three meridians and three parallels.
   Drawing d;
   const float r = 0.8f;
   for (int m = 0; m < 3; ++m) {
      const double lon = kPi * m / 3;
      d.push_back(draw::curve([&](double t) {
         const double a = kTwoPi * t;
         return P3{float(r * std::cos(a) * std::cos(lon)), float(r * std::sin(a)), float(r * std::cos(a) * std::sin(lon))};
      }, 96));
   }
   for (double lat : {-0.6, 0.0, 0.6}) {
      d.push_back(draw::curve([&](double t) {
         const double a = kTwoPi * t;
         return P3{float(r * std::cos(lat) * std::cos(a)), float(r * std::sin(lat)), float(r * std::cos(lat) * std::sin(a))};
      }, 96));
   }
   return d;
}

// A tesseract turning in the XW and YZ planes, projected to 3D, one frame per step of the turn.
inline std::vector<Drawing> hypercube() {
   std::vector<std::array<float, 4>> v4;
   for (int i = 0; i < 16; ++i)
      v4.push_back({(i & 1) ? 1.f : -1.f, (i & 2) ? 1.f : -1.f, (i & 4) ? 1.f : -1.f, (i & 8) ? 1.f : -1.f});
   std::vector<std::pair<int, int>> e;
   for (int i = 0; i < 16; ++i)
      for (int b : {1, 2, 4, 8})
         if (!(i & b))
            e.push_back({i, i | b});
   std::vector<Drawing> frames;
   constexpr int kSteps = 24;
   for (int f = 0; f < kSteps; ++f) {
      // A quarter turn brings the tesseract back to itself, so the frames loop seamlessly.
      const double a = kPi / 2 * f / kSteps;
      const float c = float(std::cos(a)), s = float(std::sin(a));
      std::vector<P3> v;
      for (auto p : v4) {
         const float x = p[0] * c - p[3] * s, w = p[0] * s + p[3] * c;
         const float k = 0.36f / (2.6f - w); // perspective from 4D
         v.push_back({x * k * 2.2f, p[1] * k * 2.2f, p[2] * k * 2.2f});
      }
      frames.push_back(draw::wireframe(v, e));
   }
   return frames;
}


} // namespace detail

#include "christmas.h"


namespace detail {

inline std::vector<Figure> buildFigures() {
   std::vector<Figure> figs;
   const auto geometric = [&](const char *name, const std::vector<Drawing> &frames, Motion m) {
      Figure f;
      f.name = name;
      f.parts.push_back(makePart(name, frames, m));
      figs.push_back(std::move(f));
   };
   const auto motion = [](float tiltX, float tiltY, float spinX, float spinY, float spinZ) {
      Motion m;
      m.tiltX = tiltX;
      m.tiltY = tiltY;
      m.spinX = spinX;
      m.spinY = spinY;
      m.spinZ = spinZ;
      return m;
   };
   // Flat figures turn slowly about the view, and a little in depth (see place()).
   geometric("Polygons", polygons(), motion(0, 0, 0, 0, 0.05f));
   geometric("Stars", stars(), motion(0, 0, 0, 0, -0.06f));
   geometric("Roses", roses(), motion(0, 0, 0, 0, 0.04f));
   geometric("Lissajous", lissajous(), motion(0, 0, 0, 0.03f, 0));
   geometric("Spirograph", spirographs(), motion(0, 0, 0, 0, 0.05f));
   geometric("Spiral", spirals(), motion(0, 0, 0, 0, -0.15f));
   // Solids tumble.
   geometric("Cube", {cube()}, motion(0.5f, 0, 0.05f, 0.12f, 0));
   geometric("Tetrahedron", {tetrahedron()}, motion(0.5f, 0, 0.07f, 0.12f, 0));
   geometric("Octahedron", {octahedron()}, motion(0.4f, 0, 0.04f, 0.1f, 0.02f));
   geometric("Icosahedron", {icosahedron()}, motion(0.3f, 0, 0.05f, 0.09f, 0));
   geometric("Torus Knot", torusKnots(), motion(0.45f, 0, 0, 0.1f, 0.03f));
   geometric("Globe", {globe()}, motion(0.35f, 0, 0, 0.15f, 0));
   geometric("Hypercube", hypercube(), motion(0.3f, 0.4f, 0, 0.06f, 0));
   figs.push_back(world::christmas());
   {
      // For lining a scope up: a square to the edges at full SIZE, a circle inside it (round only if
      // X and Y are the same gain), a crosshair through the middle, and a corner tick top right (so a
      // flipped or swapped channel shows).
      Drawing d;
      d.push_back({{-1, -1, 0}, {-1, 1, 0}, {1, 1, 0}, {1, -1, 0}, {-1, -1, 0}});
      d.push_back(draw::circle(0.8f, 96));
      d.push_back({{-1, 0, 0}, {1, 0, 0}});
      d.push_back({{0, -1, 0}, {0, 1, 0}});
      d.push_back({{0.7f, 1, 0}, {1, 1, 0}, {1, 0.7f, 0}, {0.85f, 0.85f, 0}});
      Figure f;
      f.name = "Calibrate";
      f.still = true;
      f.parts.push_back(makePart("Calibrate", d));
      figs.push_back(std::move(f));
   }
   return figs;
}

} // namespace detail

// Every figure, built once. The order is the Shape param's.
inline const std::vector<Figure> &figures() {
   static const std::vector<Figure> f = detail::buildFigures();
   return f;
}

// ---- seeing it ----

// The settings that place every note's picture.
struct PlaceSettings {
   float motion = 1.0f;      // MOTION: how fast things move on their own (and a scene's camera travels)
   float spinY = 0.0f;       // SPIN: extra turns a second about the vertical (a scene's camera looks round)
   float spinZ = 0.0f;       // ROLL: extra turns a second about the view
   float size = 0.8f;        // SIZE
   float spread = 0.5f;      // SPREAD: how far apart geometric notes sit
   float perspective = 0.5f; // depth for geometric figures
};

// How a part's points land on the screen (-1..1 each way): a geometric figure turned, scaled and
// placed, or a scene's world through its camera.
struct View {
   bool camera = false;
   // A geometric figure.
   detail::Rot rot;
   float scale = 1.0f, x = 0.0f, y = 0.0f, perspective = 0.0f;
   // A scene's camera.
   P3 eye, right, up, forward;
   float zoom = 1.0f, rollCos = 1.0f, rollSin = 0.0f;

   // False when the point can't be seen (behind the camera, or off the screen).
   bool project(P3 p, float &sx, float &sy) const {
      if (!camera) {
         const P3 r = rot.apply(p);
         // Nearer is bigger. A figure is about -1..1, so this stays well clear of dividing by zero.
         const float k = 1.0f / (1.0f + perspective * 0.45f * r.z);
         sx = x + r.x * k * scale;
         sy = y + r.y * k * scale;
         return std::fabs(sx) <= 1.0f && std::fabs(sy) <= 1.0f;
      }
      const P3 d = p - eye;
      const float z = dot(d, forward);
      if (z < 0.25f)
         return false;
      // About a 90 degree view across.
      const float u = dot(d, right) / z, v = dot(d, up) / z;
      sx = (u * rollCos - v * rollSin) * zoom;
      sy = (u * rollSin + v * rollCos) * zoom;
      return std::fabs(sx) <= 1.0f && std::fabs(sy) <= 1.0f;
   }
};

namespace detail {

inline P3 catmullRom(P3 a, P3 b, P3 c, P3 d, float t) {
   const float t2 = t * t, t3 = t2 * t;
   return (b * 2.0f + (c - a) * t + (a * 2.0f - b * 5.0f + c * 4.0f - d) * t2 + (b * 3.0f - a - c * 3.0f + d) * t3) * 0.5f;
}

// A smooth wander, -1..1, from a few slow sines.
inline float wander(double t, float seed, float rate) {
   return 0.6f * float(std::sin(kTwoPi * rate * t + seed * 6.1)) + 0.4f * float(std::sin(kTwoPi * rate * 1.73 * t + seed * 11.3));
}

inline float hash01(uint32_t k) {
   k ^= k >> 16;
   k *= 0x7feb352du;
   k ^= k >> 15;
   k *= 0x846ca68bu;
   k ^= k >> 16;
   return float(k & 0xffffff) / float(0x1000000);
}

} // namespace detail

// The view of one note's part at time `t` (seconds of its own animation) and `travel` (seconds of
// the scene's journey, which every note shares). `slot` is the note's place among the sounding
// notes (0 first), `seed` its own 0..1 random number.
inline View view(const Figure &fig, const Part &part, double t, double travel, int slot, float seed,
                 const PlaceSettings &s) {
   View v;
   if (fig.scene && !fig.journey.empty()) {
      v.camera = true;
      const int n = int(fig.journey.size());
      const double u = travel * s.motion / fig.secondsPerKey;
      const double whole = std::floor(u);
      const int i = int(((long long)whole % n + n) % n);
      const float f = float(u - whole);
      const auto key = [&](int k) { return fig.journey[(i + k + n) % n]; };
      v.eye = detail::catmullRom(key(-1).position, key(0).position, key(1).position, key(2).position, f);
      P3 target = detail::catmullRom(key(-1).target, key(0).target, key(1).target, key(2).target, f);
      // SPIN looks round, about the vertical.
      const float yaw = float(kTwoPi * s.spinY * t);
      if (yaw != 0.0f) {
         const P3 d = target - v.eye;
         const float c = std::cos(yaw), sn = std::sin(yaw);
         target = v.eye + P3{d.x * c - d.z * sn, d.y, d.x * sn + d.z * c};
      }
      // A slight bob, as if carried.
      v.eye.y += 0.05f * detail::wander(travel, 0.3f, 0.21f);
      v.forward = normalize(target - v.eye);
      v.right = normalize(cross(v.forward, {0, 1, 0}));
      v.up = cross(v.right, v.forward);
      const float roll = float(kTwoPi * s.spinZ * t);
      v.rollCos = std::cos(roll);
      v.rollSin = std::sin(roll);
      v.zoom = 1.25f * s.size;
      return v;
   }
   const Motion &m = part.motion;
   if (fig.still) {
      // Exactly in place, at full size: for lining a scope up.
      v.rot = detail::Rot::make(0, 0, 0);
      v.scale = s.size;
      v.perspective = 0.0f;
      return v;
   }
   const double mt = t * s.motion;
   // Nothing sits still: every figure drifts about its place, breathes, and rocks a little in
   // depth, each note in its own way.
   const float driftX = 0.07f * detail::wander(mt, seed, 0.05f), driftY = 0.07f * detail::wander(mt, seed + 0.37f, 0.043f);
   const float breathe = 1.0f + 0.06f * detail::wander(mt, seed + 0.71f, 0.08f);
   const float rock = 0.25f * detail::wander(mt, seed + 0.19f, 0.035f);
   float ax = m.tiltX + float(kTwoPi * m.spinX * mt) + rock;
   float ay = m.tiltY + float(kTwoPi * (m.spinY * mt + s.spinY * t)) + 0.6f * rock;
   float az = float(kTwoPi * (m.spinZ * mt + s.spinZ * t));
   // Each note's copy turns from its own starting angle, so a chord isn't one shape on top of itself,
   // and with SPREAD sits on its own spot: the first in the middle, the rest around it.
   const float offset = float(slot) * 2.39996f; // the golden angle
   ay += offset;
   az += offset * 0.25f;
   float x = driftX, y = driftY, scale = m.scale * breathe;
   if (slot > 0 && s.spread > 0.0f) {
      const double a = kPi / 2 + kTwoPi * (slot - 1) / 7.0;
      x += 0.75f * s.spread * float(std::cos(a));
      y += 0.75f * s.spread * float(std::sin(a));
   }
   scale *= 1.0f - 0.6f * s.spread;
   v.rot = detail::Rot::make(ax, ay, az);
   v.scale = scale * s.size;
   v.x = x * s.size;
   v.y = y * s.size;
   v.perspective = s.perspective;
   return v;
}

// Puts a part on the screen: `frame` is how far through its frames (wrapping; the fraction blends
// two), `t` seconds of its strokes' own motion. Fills `xy` (x, y for each point) and `seen`.
// `hidden`, when given, is each point's hidden-line result from the figure's occluders: worked out
// afresh when `occlude` is set, and used as it stands otherwise (it is costly, so done every few
// control steps).
inline void projectPart(const Part &part, double frame, double t, const View &v, float *xy, uint8_t *seen,
                        const std::vector<Solid> *solids = nullptr, uint8_t *hidden = nullptr,
                        bool occlude = false) {
   const bool solid = solids && !solids->empty() && hidden && v.camera;
   bool eyeInside[4] = {};
   if (solid)
      for (size_t k = 0; k < solids->size() && k < 4; ++k)
         eyeInside[k] = (*solids)[k].inside(v.eye);
   const int frames = int(part.frames.size());
   double f = std::fmod(frame, double(frames));
   if (f < 0)
      f += frames;
   const int a = std::clamp(int(f), 0, frames - 1), b = (a + 1) % frames;
   const float w = frames > 1 ? float(f - a) : 0.0f;
   const StrokeMotion &sm = part.strokes;
   const bool moves = sm.fall != 0.0f || sm.twinkle != 0.0f || sm.bend != 0.0f || sm.turn != 0.0f || sm.rock != 0.0f;
   // A turn is the same for every stroke: about the axis through the pivot (Rodrigues).
   const float turnAngle = float(kTwoPi * sm.turn * t) + sm.rock * float(std::sin(kTwoPi * sm.rockRate * t));
   const float turnCos = std::cos(turnAngle), turnSin = std::sin(turnAngle);
   const std::vector<P3> &fa = part.frames[a], &fb = part.frames[b];
   for (int i = 0; i < kPoints; ++i) {
      P3 p = w > 0.0f ? lerp(fa[i], fb[i], w) : fa[i];
      if (moves && part.strokeOf[i] >= sm.from) {
         const int k = part.strokeOf[i];
         const float h = detail::hash01(uint32_t(k) + 1u);
         if (sm.twinkle != 0.0f) {
            const P3 c = part.strokeCentre[k];
            p = c + (p - c) * (1.0f + sm.twinkle * float(std::sin(kTwoPi * sm.twinkleRate * (0.7 + 0.6 * h) * t + h * 6.3)));
         }
         if (sm.bend != 0.0f) {
            // Where a point stands sets when the gust reaches it, so the wind runs through the scene.
            const float above = std::max(0.0f, p.y - sm.pivot.y), lean = sm.bend * above;
            const double phase = 0.3 * (p.x + p.z) - sm.bendWave * above;
            p.x += lean * float(std::sin(kTwoPi * sm.bendRate * t + phase));
            p.z += 0.6f * lean * float(std::sin(kTwoPi * sm.bendRate * 0.77 * t + 1.7 * phase));
         }
         if (turnAngle != 0.0f) {
            const P3 d = p - sm.pivot;
            p = sm.pivot + d * turnCos + cross(sm.axis, d) * turnSin + sm.axis * (dot(sm.axis, d) * (1.0f - turnCos));
         }
         if (sm.fall != 0.0f) {
            const float span = sm.fallTop - sm.fallBottom;
            const float drop = float(std::fmod(sm.fall * (0.6 + 0.8 * h) * t, double(span)));
            // The whole flake wraps together, by its middle, so it never splits across the top.
            const float cy = part.strokeCentre[k].y;
            float ny = cy - drop;
            if (ny < sm.fallBottom)
               ny += span;
            if (ny > sm.fallTop)
               ny -= span;
            if (sm.fade > 0.0f) {
               // Grown in and shrunk away near the ends, so the wrap doesn't pop.
               const float u = (ny - sm.fallBottom) / span;
               const float size = std::clamp(std::min(u, 1.0f - u) / sm.fade, 0.0f, 1.0f);
               const P3 c = part.strokeCentre[k];
               p = c + (p - c) * size;
            }
            p.y += ny - cy;
            p.x += sm.sway * float(std::sin(0.7 * t + h * 6.3));
         }
      }
      seen[i] = v.project(p, xy[2 * i], xy[2 * i + 1]) ? 1 : 0;
      if (solid) {
         if (occlude) {
            hidden[i] = 0;
            if (seen[i])
               for (size_t k = 0; k < solids->size() && k < 4; ++k)
                  if ((*solids)[k].blocks(v.eye, eyeInside[k], p)) {
                     hidden[i] = 1;
                     break;
                  }
         }
         if (hidden[i])
            seen[i] = 0;
      }
   }
}

} // namespace jtrace
