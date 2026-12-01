#pragma once

// JTrace's Christmas scene: a wireframe world a camera drifts through. Included by shapes.h, in the
// middle of it (after the drawing helpers and makePart, inside namespace jtrace), so it has no
// includes of its own.

// ---- the Christmas world ----
//
// In metres, y up. A cottage 7 wide, 2.7 to the eaves and 9 deep (x -3.5..3.5, z -4.5..4.5) under a
// pitched roof, its chimney smoking. Inside: the fireplace on the back wall, the tree in the back
// left corner, presents before it with a wreath over the mantel, and the front door (z 4.5) standing open.
// Outside: a path winding from the door into the snow past a snowman and four pines, falling snow,
// the stars, the moon, and a sleigh that circles the sky once a journey, crossing the moon.
//
// Drawn for an analog oscilloscope with no blanking: every jump between strokes shows as a faint
// line, and a layer gets only a hundred or two samples a refresh. So every layer is a few long,
// bold strokes (most are one), each a route that retraces a line rather than jump.

namespace world {

// The house.
inline constexpr float kW = 3.5f, kD = 4.5f, kH = 2.7f, kRidge = 4.4f; // half width, half depth, eaves, ridge
inline constexpr float kDoor = 0.6f, kDoorH = 2.1f;                  // the doorway's half width and height
inline constexpr float kDoorOpen = 1.75f;                            // how far the door stands open, inward (radians)
inline constexpr P3 kTree{-2.1f, 0.0f, -2.8f};                       // the tree's foot
inline constexpr float kChimneyTop = 5.0f;

inline float roofAt(float x) { return kH + (kRidge - kH) * (1.0f - std::fabs(x) / kW); }

// Turned about the vertical: a turn of a takes x to (cos a, 0, -sin a) and z to (sin a, 0, cos a).
inline P3 rotY(P3 p, float a) {
   const float c = std::cos(a), s = std::sin(a);
   return {p.x * c + p.z * s, p.y, -p.x * s + p.z * c};
}

inline constexpr P3 kUp{0.0f, 1.0f, 0.0f};

// shapes.h defines its own of these further down, after this file.
inline P3 spline(P3 a, P3 b, P3 c, P3 d, float t) {
   const float t2 = t * t, t3 = t2 * t;
   return (b * 2.0f + (c - a) * t + (a * 2.0f - b * 5.0f + c * 4.0f - d) * t2 + (b * 3.0f - a - c * 3.0f + d) * t3) * 0.5f;
}
inline float noise(uint32_t k) {
   k ^= k >> 16;
   k *= 0x7feb352du;
   k ^= k >> 15;
   k *= 0x846ca68bu;
   k ^= k >> 16;
   return float(k & 0xffffff) / float(0x1000000);
}

// A graph of lines drawn as few strokes as it can be: lines join wherever they share a corner, and
// the corners where an odd number of lines meet are paired up by retracing the shortest way between
// them, all but the farthest pair, so each connected piece is a single stroke.
struct Net {
   std::vector<P3> v;
   std::vector<std::pair<int, int>> e;

   int at(P3 p) {
      for (size_t i = 0; i < v.size(); ++i)
         if (length(v[i] - p) < 1e-3f)
            return int(i);
      v.push_back(p);
      return int(v.size()) - 1;
   }
   void path(const Stroke &s) {
      for (size_t k = 0; k + 1 < s.size(); ++k) {
         const int a = at(s[k]), b = at(s[k + 1]);
         if (a != b)
            e.push_back({a, b});
      }
   }
   void loop(Stroke s) {
      s.push_back(s.front());
      path(s);
   }

   Drawing strokes() const {
      const int n = int(v.size());
      std::vector<std::vector<std::pair<int, float>>> adj(n);
      for (const auto &[a, b] : e) {
         const float l = length(v[a] - v[b]);
         adj[a].push_back({b, l});
         adj[b].push_back({a, l});
      }
      std::vector<int> odd, piece(n, -1);
      for (int i = 0; i < n; ++i)
         if (adj[i].size() % 2)
            odd.push_back(i);
      // Which piece each corner is in.
      int pieces = 0;
      for (int i = 0; i < n; ++i) {
         if (piece[i] >= 0)
            continue;
         std::vector<int> stack{i};
         piece[i] = pieces;
         while (!stack.empty()) {
            const int u = stack.back();
            stack.pop_back();
            for (const auto &[w, l] : adj[u])
               if (piece[w] < 0) {
                  piece[w] = pieces;
                  stack.push_back(w);
               }
         }
         ++pieces;
      }
      struct Pair {
         float d;
         int a, b;
         std::vector<int> route;
      };
      std::vector<Pair> pairs;
      for (size_t i = 0; i < odd.size(); ++i) {
         // Shortest ways from this odd corner (Dijkstra; the graphs are small).
         std::vector<float> dist(n, 1e30f);
         std::vector<int> prev(n, -1);
         std::vector<bool> done(n, false);
         dist[odd[i]] = 0.0f;
         for (;;) {
            int u = -1;
            for (int k = 0; k < n; ++k)
               if (!done[k] && dist[k] < 1e29f && (u < 0 || dist[k] < dist[u]))
                  u = k;
            if (u < 0)
               break;
            done[u] = true;
            for (const auto &[w, l] : adj[u])
               if (dist[u] + l < dist[w]) {
                  dist[w] = dist[u] + l;
                  prev[w] = u;
               }
         }
         for (size_t j = i + 1; j < odd.size(); ++j) {
            if (dist[odd[j]] > 1e29f)
               continue;
            Pair p{dist[odd[j]], odd[i], odd[j], {}};
            for (int k = odd[j]; k >= 0; k = prev[k])
               p.route.push_back(k);
            pairs.push_back(std::move(p));
         }
      }
      std::sort(pairs.begin(), pairs.end(), [](const Pair &x, const Pair &y) { return x.d < y.d; });
      std::vector<bool> paired(n, false);
      std::vector<const Pair *> chosen;
      for (const Pair &p : pairs)
         if (!paired[p.a] && !paired[p.b]) {
            paired[p.a] = paired[p.b] = true;
            chosen.push_back(&p);
         }
      // The farthest pair of each piece stays open: they are its stroke's two ends.
      std::vector<const Pair *> farthest(pieces, nullptr);
      for (const Pair *p : chosen)
         farthest[piece[p->a]] = p; // chosen in order of distance, so the last is the farthest
      std::vector<std::pair<int, int>> edges = e;
      for (const Pair *p : chosen)
         if (farthest[piece[p->a]] != p)
            for (size_t k = 0; k + 1 < p->route.size(); ++k)
               edges.push_back({p->route[k], p->route[k + 1]});
      return draw::wireframe(v, edges);
   }
};

// Points along a smooth curve through `pts` (Catmull-Rom), `per` to each span, ends included.
inline Stroke smooth(const std::vector<P3> &pts, int per) {
   Stroke s;
   const int n = int(pts.size());
   for (int i = 0; i + 1 < n; ++i) {
      const P3 a = pts[std::max(0, i - 1)], b = pts[i], c = pts[i + 1], d = pts[std::min(n - 1, i + 2)];
      for (int k = 0; k < per; ++k)
         s.push_back(spline(a, b, c, d, float(k) / per));
   }
   s.push_back(pts.back());
   return s;
}

inline void append(Stroke &s, const Stroke &more) {
   for (const P3 &p : more)
      if (s.empty() || length(s.back() - p) > 1e-5f)
         s.push_back(p);
}

// A fir's outline across one upright plane through its middle, out along `across`: up the right side
// from the foot, tier by tier, to the tip and down the left, back to the foot. Two of these crossed
// read as a tree from anywhere. `half` lists the right side (out, up) from the bottom.
inline Stroke firPlane(P3 foot, P3 across, const std::vector<std::pair<float, float>> &half, float tip) {
   Stroke s{foot};
   for (const auto &[r, y] : half)
      s.push_back(foot + across * r + kUp * y);
   s.push_back(foot + kUp * tip);
   for (int i = int(half.size()) - 1; i >= 0; --i)
      s.push_back(foot - across * half[i].first + kUp * half[i].second);
   s.push_back(foot);
   return s;
}

// A pine's right side: a trunk, then `tiers` drooping tiers.
inline std::vector<std::pair<float, float>> pineSide(float h, float r, int tiers) {
   std::vector<std::pair<float, float>> half{{0.07f * r + 0.04f, 0.0f}, {0.07f * r + 0.04f, 0.12f * h}};
   for (int k = 0; k < tiers; ++k) {
      const float y = h * (0.12f + 0.27f * k), rk = r * (1.0f - 0.28f * k);
      half.push_back({rk, y});
      if (k + 1 < tiers)
         half.push_back({0.4f * rk, h * (0.12f + 0.27f * (k + 1)) + 0.07f * h});
   }
   return half;
}

// A whole pine as one stroke from its foot and back: two crossed outlines.
inline Stroke pine(P3 foot, float h, float r, int tiers, float turn) {
   const auto half = pineSide(h, r, tiers);
   Stroke s = firPlane(foot, rotY({1, 0, 0}, turn), half, h);
   append(s, firPlane(foot, rotY({0, 0, 1}, turn), half, h));
   return s;
}

// ---- layer 0: the house, its open door and the chimney's smoke, as one stroke ----

inline Drawing house() {
   Net n;
   const float W = kW, D = kD, H = kH;
   // Floor (its front edge broken by the doorway) and the tops of the walls, and the corners.
   n.path({{-W, 0, -D}, {W, 0, -D}, {W, 0, D}, {kDoor, 0, D}, {-kDoor, 0, D}, {-W, 0, D}, {-W, 0, -D}});
   n.loop({{-W, H, -D}, {W, H, -D}, {W, H, D}, {-W, H, D}});
   // Corners, met at sill height by the band under the windows, which runs round the front and
   // down both sides; a window sits on it in each side wall.
   for (float x : {-W, W}) {
      const float s = x < 0 ? -1.0f : 1.0f, z0 = s < 0 ? -0.1f : -1.2f, z1 = z0 + 1.4f, zm = 0.5f * (z0 + z1);
      n.path({{x, 0, -D}, {x, 1.0f, -D}, {x, H, -D}});
      n.path({{x, 0, D}, {x, 1.0f, D}, {x, H, D}});
      n.path({{x, 1.0f, D}, {x, 1.0f, z1}, {x, 1.0f, zm}, {x, 1.0f, z0}, {x, 1.0f, -D}});
      n.path({{x, 1.0f, z0}, {x, 1.45f, z0}, {x, 1.9f, z0}, {x, 1.9f, zm}, {x, 1.9f, z1}, {x, 1.45f, z1}, {x, 1.0f, z1}});
      n.path({{x, 1.0f, zm}, {x, 1.45f, zm}, {x, 1.9f, zm}});
      n.path({{x, 1.45f, z0}, {x, 1.45f, zm}, {x, 1.45f, z1}});
   }
   // The gables and the ridge; the back gable meets the chimney.
   const float cx = 0.45f, cy = roofAt(cx);
   n.path({{-W, H, D}, {0, kRidge, D}, {W, H, D}});
   n.path({{-W, H, -D}, {-cx, cy, -D}, {0, kRidge, -D}, {cx, cy, -D}, {W, H, -D}});
   n.path({{0, kRidge, -D}, {0, kRidge, D}});
   // The chimney, standing on the roof over the fireplace.
   const float cz0 = -D, cz1 = -D + 0.6f, top = kChimneyTop;
   for (float x : {-cx, cx}) {
      n.path({{x, cy, cz0}, {x, top, cz0}});
      n.path({{x, cy, cz1}, {x, top, cz1}});
      n.path({{x, cy, cz0}, {x, cy, cz1}});
   }
   n.loop({{-cx, top, cz0}, {0, top, cz0}, {cx, top, cz0}, {cx, top, cz1}, {-cx, top, cz1}});
   // Smoke: a plume curling up from the chimney, widening as it goes (the wind sways it).
   {
      Stroke left, right;
      constexpr int kSteps = 9;
      const float rise = 4.6f;
      for (int k = 1; k <= kSteps; ++k) {
         const float u = float(k) / kSteps, y = top + rise * u;
         const float c = 0.45f * u * float(std::sin(3.2f * u)), w = 0.1f + 0.5f * u;
         left.push_back({c - w, y, cz0});
         right.push_back({c + w, y, cz0});
      }
      Stroke s{{0, top, cz0}};
      s.insert(s.end(), left.begin(), left.end());
      s.push_back({0.45f * float(std::sin(3.2f)) + 0.1f, top + rise + 0.45f, cz0});
      s.insert(s.end(), right.rbegin(), right.rend());
      s.push_back({0, top, cz0});
      n.path(s);
   }
   // The doorway, and the door standing open into the room on its hinges.
   n.path({{-kDoor, 0, D}, {-kDoor, kDoorH, D}, {kDoor, kDoorH, D}, {kDoor, 0, D}});
   {
      const P3 along = rotY({1, 0, 0}, kDoorOpen) * (2.0f * kDoor - 0.04f);
      const P3 h0{-kDoor, 0, D}, h1{-kDoor, kDoorH, D};
      n.path({h0, h0 + along, h1 + along, h1});
      // A ledge across it, at the band's height, so it reads as a door.
      const P3 ledge{0, 1.0f, 0};
      n.path({h0 + ledge, h0 + along + ledge});
      n.path({h0 + along, h0 + along + ledge, h1 + along});
   }
   // The front windows, each with its cross, sitting on the band.
   n.path({{-W, 1.0f, D}, {-2.6f, 1.0f, D}, {-2.05f, 1.0f, D}, {-1.5f, 1.0f, D}, {-kDoor, 1.0f, D}});
   n.path({{kDoor, 1.0f, D}, {1.5f, 1.0f, D}, {2.05f, 1.0f, D}, {2.6f, 1.0f, D}, {W, 1.0f, D}});
   n.path({{-kDoor, 0, D}, {-kDoor, 1.0f, D}, {-kDoor, kDoorH, D}});
   n.path({{kDoor, 0, D}, {kDoor, 1.0f, D}, {kDoor, kDoorH, D}});
   for (float s : {-1.0f, 1.0f}) {
      const float x0 = 1.5f * s, x1 = 2.6f * s, xm = 2.05f * s;
      n.path({{x0, 1.0f, D}, {x0, 1.45f, D}, {x0, 1.9f, D}, {xm, 1.9f, D}, {x1, 1.9f, D}, {x1, 1.45f, D}, {x1, 1.0f, D}});
      n.path({{xm, 1.0f, D}, {xm, 1.45f, D}, {xm, 1.9f, D}});
      n.path({{x0, 1.45f, D}, {xm, 1.45f, D}, {x1, 1.45f, D}});
   }
   // The front garden's fence, its rail running out from the front corners at the band's height,
   // and the gate where the path leaves it.
   {
      const float fx = 5.5f, fz = 13.0f, gate = 1.1f, rail = 1.0f;
      const auto run = [&](std::vector<P3> corners) {
         Stroke s;
         for (size_t i = 0; i + 1 < corners.size(); ++i) {
            const int posts = std::max(1, int(std::lround(length(corners[i + 1] - corners[i]) / 1.4f)));
            for (int k = 0; k < posts; ++k)
               s.push_back(lerp(corners[i], corners[i + 1], float(k) / posts));
         }
         s.push_back(corners.back());
         n.path(s);
         for (size_t k = 1; k < s.size(); ++k)
            n.path({s[k], {s[k].x, 0, s[k].z}});
      };
      run({{-W, rail, D}, {-fx, rail, D}, {-fx, rail, fz}, {-gate, rail, fz}});
      run({{W, rail, D}, {fx, rail, D}, {fx, rail, fz}, {gate, rail, fz}});
      // The gate: an arch over the path, on its two posts.
      std::vector<P3> arch{{-gate, rail, fz}, {-gate, 2.0f, fz}};
      for (int i = 1; i < 6; ++i) {
         const double a = kPi - kPi * i / 6;
         arch.push_back({gate * float(std::cos(a)), 2.0f + 0.55f * float(std::sin(a)), fz});
      }
      arch.push_back({gate, 2.0f, fz});
      arch.push_back({gate, rail, fz});
      n.path(arch);
   }
   return n.strokes();
}

// ---- layer 1: the tree and its star, one stroke, turning slowly on its stand ----

inline Drawing tree() {
   // The right side: the pot, then four drooping tiers.
   const std::vector<std::pair<float, float>> half{{0.2f, 0.0f},   {0.27f, 0.3f},  {1.0f, 0.32f}, {0.45f, 0.95f},
                                                   {0.8f, 0.82f},  {0.36f, 1.42f}, {0.6f, 1.3f},  {0.25f, 1.82f},
                                                   {0.38f, 1.72f}};
   const float tip = 2.35f, outer = 0.22f, inner = 0.09f;
   const P3 foot = kTree, apex = foot + kUp * tip, starMiddle = apex + kUp * inner;
   // A five-pointed star in the plane across `a`, from its lowest notch (on the tree's tip) round.
   const auto star = [&](P3 a) {
      Stroke s;
      for (int i = 5; i <= 15; ++i) {
         const double ang = kPi / 2 + kPi * i / 5;
         const float r = (i % 2) ? inner : outer;
         s.push_back(starMiddle + a * (r * float(std::cos(ang))) + kUp * (r * float(std::sin(ang))));
      }
      return s;
   };
   const P3 a = rotY({1, 0, 0}, 0.5f), b = rotY({0, 0, 1}, 0.5f);
   Stroke s = firPlane(foot, a, half, tip);
   // Up the first outline to the tip, round both stars, and on down.
   const size_t tipAt = half.size() + 1;
   Stroke withStar(s.begin(), s.begin() + long(tipAt) + 1);
   append(withStar, star(a));
   append(withStar, star(b));
   withStar.insert(withStar.end(), s.begin() + long(tipAt), s.end());
   append(withStar, firPlane(foot, b, half, tip));
   return {withStar};
}

// ---- layer 2: the fireplace, and its fire ----

// The fire: three tongues of flame over the logs, as one stroke, in one of four flickers.
inline Stroke fire(int frame) {
   static const float kTall[4][3] = {{0.36f, 0.62f, 0.4f}, {0.44f, 0.54f, 0.32f}, {0.32f, 0.68f, 0.44f}, {0.42f, 0.58f, 0.35f}};
   static const float kLean[4][3] = {{0.0f, 0.04f, -0.03f}, {0.05f, -0.03f, 0.02f}, {-0.04f, 0.03f, 0.06f}, {0.03f, -0.05f, -0.02f}};
   const float *h = kTall[frame % 4], *l = kLean[frame % 4];
   const float z = -4.2f, base = 0.06f;
   const std::vector<P3> outline{{-0.48f, base, z},
                                 {-0.4f, 0.22f, z},
                                 {-0.3f + l[0] * 0.5f, base + h[0] * 0.6f, z},
                                 {-0.24f + l[0], base + h[0], z},
                                 {-0.17f, 0.3f, z},
                                 {-0.1f, 0.26f, z},
                                 {-0.05f + l[1] * 0.5f, base + h[1] * 0.6f, z},
                                 {0.02f + l[1], base + h[1], z},
                                 {0.11f, 0.4f, z},
                                 {0.17f, 0.27f, z},
                                 {0.24f + l[2] * 0.5f, base + h[2] * 0.6f, z},
                                 {0.3f + l[2], base + h[2], z},
                                 {0.4f, 0.24f, z},
                                 {0.48f, base, z}};
   Stroke s = smooth(outline, 3);
   // Back along the first log, and up the second, crossed over it.
   s.push_back({-0.5f, 0.03f, -4.15f});
   s.push_back({0.5f, 0.18f, -4.35f});
   return s;
}

inline Drawing fireplace(int frame) {
   Net n;
   const float zf = -3.95f, zw = -kD;
   // The surround's face, its opening (an arch) and the hearth line across it.
   n.path({{-1.2f, 0, zf}, {-0.6f, 0, zf}, {0.6f, 0, zf}, {1.2f, 0, zf}});
   n.path({{-1.2f, 0, zf}, {-1.2f, 1.25f, zf}});
   n.path({{1.2f, 0, zf}, {1.2f, 1.25f, zf}});
   {
      std::vector<P3> arch{{-0.6f, 0, zf}, {-0.6f, 0.6f, zf}};
      for (int i = 1; i < 8; ++i) {
         const double a = kPi - kPi * i / 8;
         arch.push_back({0.6f * float(std::cos(a)), 0.6f + 0.32f * float(std::sin(a)), zf});
      }
      arch.push_back({0.6f, 0.6f, zf});
      arch.push_back({0.6f, 0, zf});
      n.path(arch);
   }
   for (float x : {-1.2f, 1.2f})
      n.path({{x, 0, zf}, {x, 0, zw}});
   // The mantel: its front edge (the top of the surround, where the stockings hang) and its shelf.
   n.path({{-1.45f, 1.25f, zf}, {-1.2f, 1.25f, zf}, {-0.85f, 1.25f, zf}, {0.85f, 1.25f, zf}, {1.2f, 1.25f, zf}, {1.45f, 1.25f, zf}});
   n.path({{-1.45f, 1.25f, zf}, {-1.45f, 1.37f, zf}, {1.45f, 1.37f, zf}, {1.45f, 1.25f, zf}});
   n.path({{-1.45f, 1.37f, zf}, {-1.45f, 1.37f, zw}, {-0.85f, 1.37f, zw}, {0.85f, 1.37f, zw}, {1.45f, 1.37f, zw}, {1.45f, 1.37f, zf}});
   // The chimney breast above it, up to the ceiling.
   n.path({{-0.85f, 1.37f, zw}, {-0.85f, kH, zw}, {0.85f, kH, zw}, {0.85f, 1.37f, zw}});
   // Two stockings, toes turned out.
   for (float sgn : {-1.0f, 1.0f}) {
      const float x = 0.85f * sgn, y = 1.25f, z = zf + 0.02f;
      const auto at = [&](float u, float v) { return P3{x + sgn * u, y + v, z}; };
      n.path({{x, y, zf}, at(0, 0)});
      n.loop({at(0, 0), at(-0.1f, 0), at(-0.1f, -0.13f), at(-0.08f, -0.42f), at(-0.03f, -0.52f), at(0.15f, -0.54f),
              at(0.22f, -0.47f), at(0.15f, -0.4f), at(0.08f, -0.37f), at(0.09f, -0.13f), at(0.1f, 0)});
      n.path({at(-0.1f, -0.13f), at(0.09f, -0.13f)});
   }
   Drawing d = n.strokes();
   d.push_back(fire(frame));
   return d;
}

// ---- layer 3: the presents, and the wreath over the fire ----

inline constexpr P3 kWreath{0.0f, 2.0f, -kD + 0.04f}; // the wreath's middle; it hangs from a nail above

// A box standing on `foot`, turned, with a ribbon round it both ways: the crossing on its lid and
// under its base are where a box above or below joins it.
inline void present(Net &n, P3 foot, float hw, float hd, float h, float turn) {
   const auto at = [&](float x, float y, float z) { return foot + rotY({x, y, z}, turn); };
   const P3 top = at(0, h, 0), bottom = foot;
   const P3 c[4] = {at(-hw, 0, -hd), at(hw, 0, -hd), at(hw, 0, hd), at(-hw, 0, hd)};
   const P3 mid[4] = {at(0, 0, -hd), at(hw, 0, 0), at(0, 0, hd), at(-hw, 0, 0)};
   for (int i = 0; i < 4; ++i) {
      const int j = (i + 1) % 4;
      const P3 up{0, h, 0};
      n.path({c[i], mid[i], c[j]});
      n.path({c[i] + up, mid[i] + up, c[j] + up});
      n.path({c[i], c[i] + up});
      n.path({mid[i], mid[i] + up});      // the ribbon down each side
      n.path({mid[i] + up, top});         // across the lid
      n.path({mid[i], bottom});           // and under the base
   }
}

inline Drawing presents() {
   Net n;
   // A stack of three, each turned on the one below, and a bow on top.
   const P3 foot{-1.25f, 0, -1.95f};
   present(n, foot, 0.4f, 0.32f, 0.45f, 0.3f);
   present(n, foot + P3{0, 0.45f, 0}, 0.26f, 0.22f, 0.34f, 0.85f);
   present(n, foot + P3{0, 0.79f, 0}, 0.15f, 0.15f, 0.24f, 0.4f);
   {
      const P3 t = foot + P3{0, 1.03f, 0}, a = rotY({1, 0, 0}, 0.4f);
      n.loop({t, t + a * 0.16f + kUp * 0.13f, t + a * 0.2f + kUp * 0.02f});
      n.loop({t, t - a * 0.16f + kUp * 0.13f, t - a * 0.2f + kUp * 0.02f});
   }
   Drawing d = n.strokes();
   // The wreath, hung over the mantel on the chimney breast: a ring of leaves and a bow, one stroke
   // from the bottom round.
   const P3 along{1, 0, 0}, middle = kWreath;
   Stroke w;
   for (int i = 0; i <= 20; ++i) {
      const double a = -kPi / 2 + kTwoPi * i / 20;
      const float r = (i % 2) ? 0.3f : 0.22f;
      w.push_back(middle + along * (r * float(std::cos(a))) + kUp * (r * float(std::sin(a))));
   }
   const P3 knot = w.front();
   for (float s : {-1.0f, 1.0f}) {
      w.push_back(knot + along * (0.16f * s) + kUp * 0.07f);
      w.push_back(knot + along * (0.17f * s) - kUp * 0.07f);
      w.push_back(knot);
   }
   w.push_back(knot + along * -0.07f - kUp * 0.2f);
   w.push_back(knot);
   w.push_back(knot + along * 0.08f - kUp * 0.19f);
   d.push_back(w);
   return d;
}

// ---- layer 4: the lights, as two strings that twinkle frame by frame ----

// A string of lights hung in swags along `path`: the wire dips between hooks, and a bulb hangs from
// the bottom of each dip as a small loop of the same stroke, so a whole string is one stroke. Each
// frame lights the bulbs differently.
inline Stroke string(const std::vector<P3> &path, float swag, float sag, float bulb, int frame, uint32_t seed) {
   std::vector<float> at{0.0f};
   for (size_t i = 1; i < path.size(); ++i)
      at.push_back(at.back() + length(path[i] - path[i - 1]));
   const float total = at.back();
   const auto point = [&](float s, P3 &dir) {
      size_t i = 1;
      while (i + 1 < path.size() && at[i] < s)
         ++i;
      const float l = std::max(1e-6f, at[i] - at[i - 1]);
      dir = (path[i] - path[i - 1]) * (1.0f / l);
      return lerp(path[i - 1], path[i], std::clamp((s - at[i - 1]) / l, 0.0f, 1.0f));
   };
   const int swags = std::max(1, int(std::lround(total / swag)));
   Stroke s;
   for (int j = 0; j < swags; ++j) {
      for (int k = 0; k < 4; ++k) {
         P3 dir;
         const float u = float(k) / 4;
         s.push_back(point(total * (j + u) / swags, dir) - kUp * (sag * float(std::sin(kPi * u))));
         if (k == 2) {
            // The bulb: a drop hanging from the wire, lit brighter or dimmer.
            const float lit = 0.45f + 0.55f * noise(seed + uint32_t(j * 4 + frame) * 2654435761u);
            const P3 top = s.back(), side = normalize(P3{dir.x, 0, dir.z}) * (bulb * 0.5f * lit);
            const P3 down = kUp * (bulb * lit);
            s.push_back(top + side - down * 0.5f);
            s.push_back(top - down * 1.3f);
            s.push_back(top - side - down * 0.5f);
            s.push_back(top);
         }
      }
   }
   P3 dir;
   s.push_back(point(total, dir));
   return s;
}

inline Drawing lights(int frame) {
   Drawing d;
   // Along the eaves and up and over the front gable, from the back right round to the back left.
   const float W = kW + 0.04f, D = kD + 0.04f;
   d.push_back(string({{W, kH, -kD}, {W, kH, D}, {0, kRidge + 0.04f, D}, {-W, kH, D}, {-W, kH, -kD}}, 1.3f, 0.22f, 0.22f, frame, 11));
   // Spiralling down the tree, from just under the star.
   std::vector<P3> spiral;
   for (int i = 0; i <= 48; ++i) {
      const float u = float(i) / 48, y = 2.1f - 1.7f * u, r = 0.05f + 1.0f * (2.35f - y) / 2.1f;
      const double a = 1.0 + kTwoPi * 2.5 * u;
      spiral.push_back(kTree + P3{r * float(std::cos(a)), y, r * float(std::sin(a))});
   }
   d.push_back(string(spiral, 0.8f, 0.06f, 0.13f, frame, 23));
   return d;
}

// ---- layer 5: outdoors, the snowy ground, the path, a snowman and the pines, as one stroke ----

// A snowman standing on `foot`, facing along `turn`, as a loop from his foot and back: each ball two
// crossed rings, an arm out to each side, a carrot nose and a hat.
inline Stroke snowman(P3 foot, float turn) {
   const P3 ex = rotY({1, 0, 0}, turn), ez = rotY({0, 0, 1}, turn);
   const float r[3] = {0.5f, 0.36f, 0.25f};
   float y[3];
   y[0] = r[0];
   y[1] = y[0] + r[0] + r[1];
   y[2] = y[1] + r[1] + r[2];
   constexpr int kSides = 10;
   // A point on ball b's ring across `e`, at angle `a` round from its bottom.
   const auto ring = [&](int b, P3 e, double a) {
      return foot + kUp * (y[b] - r[b] * float(std::cos(a))) + e * (r[b] * float(std::sin(a)));
   };
   const auto arc = [&](Stroke &s, int b, P3 e, int from, int to) {
      for (int i = from; i <= to; ++i)
         s.push_back(ring(b, e, kTwoPi * i / kSides));
   };
   Stroke s{foot};
   // Up through the balls: round each one's side ring, then up the front of its other ring.
   for (int b = 0; b < 3; ++b) {
      if (b == 1) {
         // The middle ball's side ring carries an arm out from each side.
         arc(s, 1, ex, 1, kSides / 4);
         for (float side : {1.0f, -1.0f}) {
            const P3 shoulder = s.back(), elbow = shoulder + ex * (0.35f * side) + kUp * 0.18f;
            s.push_back(elbow);
            s.push_back(elbow + ex * (0.25f * side) + kUp * 0.25f);
            s.push_back(elbow);
            s.push_back(elbow + ex * (0.22f * side) - kUp * 0.02f);
            s.push_back(elbow);
            s.push_back(shoulder);
            if (side > 0)
               arc(s, 1, ex, kSides / 4 + 1, 3 * kSides / 4);
         }
         arc(s, 1, ex, 3 * kSides / 4 + 1, kSides);
      } else {
         arc(s, b, ex, 1, kSides);
      }
      if (b < 2)
         arc(s, b, ez, 1, kSides / 2);
   }
   // The head's front ring: up to the nose, out and back, on to the hat, and down the back.
   arc(s, 2, ez, 1, kSides / 4);
   s.push_back(s.back() + ez * 0.32f - kUp * 0.03f);
   s.push_back(ring(2, ez, kTwoPi / 4));
   arc(s, 2, ez, kSides / 4 + 1, kSides / 2);
   const P3 top = s.back();
   for (const P3 &p : {top + ex * 0.27f, top + ex * 0.16f, top + ex * 0.16f + kUp * 0.34f, top - ex * 0.16f + kUp * 0.34f,
                       top - ex * 0.16f, top - ex * 0.27f, top})
      s.push_back(p);
   arc(s, 2, ez, kSides / 2 + 1, kSides);
   // Back down the backs of the middle and bottom balls.
   arc(s, 1, ez, kSides / 2 + 1, kSides);
   arc(s, 0, ez, kSides / 2 + 1, kSides);
   return s;
}

inline Drawing outdoors() {
   // The path's middle wanders a little either side of the door's line.
   const auto pathX = [](float z) { return 0.4f * float(std::sin(0.42f * (z - kD))); };
   const auto pathHalf = [](float z) { return kDoor + 0.02f * (z - kD); };
   const float far = 16.0f;
   // The left: a snowbank's edge from behind the house round to the far end of the path, by two
   // pines; then down the path's left side to the door, across, and out along its right side; then a
   // snowbank on round the right, by the snowman and two more pines, to behind the house.
   const P3 pinesL[3] = {{-8.0f, 0, -7.0f}, {-7.6f, 0, 8.0f}, {-4.4f, 0, 26.0f}};
   const P3 pinesR[3] = {{5.2f, 0, 26.5f}, {7.0f, 0, 10.0f}, {8.6f, 0, -6.5f}};
   const P3 snowmanAt{-2.5f, 0, 8.2f};
   Stroke s;
   const auto bank = [&](const std::vector<P3> &pts) { append(s, smooth(pts, 3)); };
   s.push_back(pinesL[0]);
   append(s, pine(pinesL[0], 5.4f, 1.8f, 3, 0.3f));
   bank({pinesL[0], {-10.0f, 0, 0.5f}, pinesL[1]});
   append(s, pine(pinesL[1], 4.4f, 1.5f, 3, 1.1f));
   bank({pinesL[1], {-4.6f, 0, 8.6f}, snowmanAt});
   // He faces the door.
   append(s, snowman(snowmanAt, std::atan2(-snowmanAt.x, kD + 1.5f - snowmanAt.z)));
   bank({snowmanAt, {-4.6f, 0, 16.0f}, pinesL[2]});
   append(s, pine(pinesL[2], 4.0f, 1.3f, 3, 0.5f));
   bank({pinesL[2], {-2.2f, 0, 20.0f}, {pathX(far) - pathHalf(far), 0, far}});
   for (int i = 0; i <= 8; ++i) {
      const float z = far - (far - kD) * i / 8;
      s.push_back({pathX(z) - pathHalf(z), 0.01f, z});
   }
   for (int i = 0; i <= 8; ++i) {
      const float z = kD + (far - kD) * i / 8;
      s.push_back({pathX(z) + pathHalf(z), 0.01f, z});
   }
   bank({{pathX(far) + pathHalf(far), 0, far}, {2.8f, 0, 21.0f}, pinesR[0]});
   append(s, pine(pinesR[0], 4.2f, 1.4f, 3, 0.9f));
   bank({pinesR[0], {8.5f, 0, 18.0f}, pinesR[1]});
   append(s, pine(pinesR[1], 4.6f, 1.5f, 3, 0.7f));
   bank({pinesR[1], {10.4f, 0, 2.0f}, pinesR[2]});
   append(s, pine(pinesR[2], 5.0f, 1.7f, 3, 0.2f));
   return {s};
}

// ---- layer 6: snow, a dozen big flakes falling round the yard ----

inline Drawing snow() {
   // Where each flake falls (x, z), clear of the house and of the camera's way, and how high it starts.
   static const float kFlakes[12][3] = {{-1.7f, 6.2f, 1.2f}, {2.9f, 6.6f, 4.6f},  {-2.6f, 9.8f, 3.0f}, {2.0f, 14.6f, 6.1f},
                                        {-1.4f, 13.2f, 5.2f}, {-4.6f, 6.6f, 0.6f}, {4.6f, 6.0f, 2.4f}, {-4.8f, 15.0f, 4.0f},
                                        {-2.4f, 23.0f, 1.8f}, {-2.6f, 18.4f, 6.6f}, {4.3f, 11.0f, 0.2f}, {3.2f, 22.0f, 3.6f}};
   Drawing d;
   for (int i = 0; i < 12; ++i) {
      // Three crossed arms through the middle, as one stroke.
      const P3 c{kFlakes[i][0], kFlakes[i][2], kFlakes[i][1]};
      const float r = 0.2f, spin = 0.6f * i;
      Stroke s;
      for (int arm = 0; arm < 3; ++arm) {
         const double a = spin + kPi * arm / 3;
         const P3 u{r * float(std::cos(a)), r * float(std::sin(a)), 0.0f};
         if (arm > 0)
            s.push_back(c);
         s.push_back(c + u);
         s.push_back(c - u);
      }
      d.push_back(s);
   }
   return d;
}

// ---- layer 7: the sky: stars, the moon, and the sleigh ----

inline constexpr P3 kMoon{-12.0f, 34.0f, -36.0f};
inline constexpr float kMoonSize = 8.5f;

// A flat thing at `at`, facing back toward the middle of the world.
inline void facing(P3 at, P3 &right, P3 &up) {
   const P3 toward = normalize(P3{0, 2, 4} - at);
   right = normalize(cross(toward, kUp));
   up = cross(right, toward);
}

// Santa's sleigh and two reindeer side on, in metres: u forward, v up, the sleigh's runners at v 0.
inline Net sleighNet() {
   Net n;
   const auto p = [](float u, float v) { return P3{u, v, 0}; };
   // The runner, curling up at the front, and the struts.
   n.path({p(-1.2f, 0), p(-0.8f, 0), p(0.5f, 0), p(1.0f, 0), p(1.3f, 0.15f), p(1.32f, 0.36f), p(1.15f, 0.4f)});
   n.path({p(-0.8f, 0), p(-0.8f, 0.3f)});
   n.path({p(0.5f, 0), p(0.5f, 0.3f)});
   // The body: a high back, a low seat and a curled front.
   n.loop({p(-1.1f, 0.3f), p(-0.8f, 0.3f), p(0.5f, 0.3f), p(0.85f, 0.3f), p(1.05f, 0.85f), p(0.9f, 1.0f), p(0.55f, 0.72f),
           p(-0.35f, 0.86f), p(-0.75f, 0.95f), p(-0.95f, 1.18f), p(-1.25f, 1.1f)});
   // Santa: a round head on the seat back, and his hat.
   n.path({p(-0.35f, 0.86f), p(-0.35f, 1.12f)});
   {
      std::vector<P3> head;
      for (int i = 0; i <= 8; ++i) {
         const double a = -kPi / 2 + kTwoPi * i / 8;
         head.push_back(p(-0.35f + 0.2f * float(std::cos(a)), 1.32f + 0.2f * float(std::sin(a))));
      }
      n.path(head);
      n.path({p(-0.55f, 1.32f), p(-0.6f, 1.7f), p(-0.9f, 1.62f)});
      n.path({p(-0.6f, 1.7f), p(-0.15f, 1.32f)});
   }
   // Two reindeer, galloping: body, legs, neck and head, antlers.
   for (float at : {2.4f, 4.2f}) {
      const auto q = [&](float u, float v) { return p(at + u, v); };
      n.loop({q(-0.55f, 1.0f), q(0.38f, 1.05f), q(0.6f, 1.45f), q(0.85f, 1.42f), q(0.88f, 1.33f), q(0.58f, 1.28f),
              q(0.45f, 0.9f), q(-0.45f, 0.86f)});
      n.path({q(0.45f, 0.9f), q(0.7f, 0.62f), q(0.92f, 0.7f)});
      n.path({q(0.45f, 0.9f), q(0.35f, 0.52f)});
      n.path({q(-0.45f, 0.86f), q(-0.8f, 0.62f), q(-1.0f, 0.68f)});
      n.path({q(-0.45f, 0.86f), q(-0.35f, 0.5f)});
      n.path({q(0.6f, 1.45f), q(0.5f, 1.8f), q(0.32f, 1.9f)});
      n.path({q(0.5f, 1.8f), q(0.7f, 1.95f)});
   }
   // The reins.
   n.path({p(1.05f, 0.85f), p(2.4f - 0.55f, 1.0f)});
   n.path({p(2.4f + 0.45f, 0.9f), p(4.2f - 0.55f, 1.0f)});
   return n;
}

// The sky. The sleigh circles round the world's middle at `orbit` (its height and radius), once
// every `period` seconds, and at `when` it is at `crossing` (in front of the moon, from the camera).
inline Drawing sky(int frame, P3 crossing, float period, float when) {
   Drawing d;
   // Stars, from the left of the sky round to the right, with the moon among them.
   static const float kStars[10][2] = {{-75, 20}, {-55, 40}, {-42, 16}, {-30, 55}, {-6, 44},
                                       {8, 26},   {22, 50},  {36, 22},  {58, 36},  {84, 18}};
   for (int i = 0; i < 10; ++i) {
      if (i == 4) {
         // The moon: a crescent.
         P3 right, up;
         facing(kMoon, right, up);
         Stroke m;
         for (int k = 0; k <= 12; ++k) {
            const double a = kPi / 2 + kPi * k / 12;
            m.push_back(kMoon + right * (kMoonSize * float(std::cos(a))) + up * (kMoonSize * float(std::sin(a))));
         }
         for (int k = 11; k >= 1; --k) {
            const double a = kPi / 2 + kPi * k / 12;
            m.push_back(kMoon + right * (0.4f * kMoonSize * float(std::cos(a))) + up * (kMoonSize * float(std::sin(a))));
         }
         m.push_back(m.front());
         d.push_back(m);
      }
      const double az = kStars[i][0] * kPi / 180, el = kStars[i][1] * kPi / 180;
      const float r = 45.0f;
      const P3 at = P3{0, 0, 2} + P3{r * float(std::cos(el) * std::sin(az)), r * float(std::sin(el)), -r * float(std::cos(el) * std::cos(az))};
      P3 right, up;
      facing(at, right, up);
      // A four-pointed glint, bigger or smaller frame by frame.
      const float size = (0.9f + 0.6f * noise(uint32_t(i) * 7u + 3u)) * (0.45f + 0.55f * noise(uint32_t(i * 4 + frame) * 2246822519u + 5u));
      Stroke s;
      for (int k = 0; k <= 8; ++k) {
         const double a = kPi / 2 + kPi * k / 4;
         const float rr = (k % 2) ? size * 0.22f : size;
         s.push_back(at + right * (rr * float(std::cos(a))) + up * (rr * float(std::sin(a))));
      }
      d.push_back(s);
   }
   // The sleigh, side on to the middle, heading the way it turns, placed so that at `when` it is
   // at `crossing`.
   {
      const P3 out = normalize(P3{crossing.x, 0, crossing.z}), ahead{out.z, 0, -out.x};
      const float scale = 2.3f, back = -float(kTwoPi) * when / period;
      Net n = sleighNet();
      for (P3 &v : n.v)
         v = rotY(crossing + ahead * ((v.x - 1.95f) * scale) + kUp * ((v.y - 1.0f) * scale), back);
      Drawing sl = n.strokes();
      d.insert(d.end(), sl.begin(), sl.end());
   }
   return d;
}

// The house's solid faces: walls with the doorway and windows left open, the gables and the roof.
// From outside you see in only through those; from inside, out the same way.
inline Solid houseSolid() {
   const float W = kW, D = kD, H = kH;
   std::vector<Occluder> o;
   // A wall facing along z (front or back), between x0..x1 and y0..y1.
   const auto across = [&](float z, float x0, float x1, float y0, float y1) {
      o.push_back({{x0, y0, z}, {x1 - x0, 0, 0}, {0, y1 - y0, 0}});
   };
   // A wall facing along x (a side), between z0..z1 and y0..y1.
   const auto along = [&](float x, float z0, float z1, float y0, float y1) {
      o.push_back({{x, y0, z0}, {0, 0, z1 - z0}, {0, y1 - y0, 0}});
   };
   // The front, round the doorway and the two windows.
   across(D, -W, -kDoor, 0, 1.0f);
   across(D, kDoor, W, 0, 1.0f);
   for (float sg : {-1.0f, 1.0f}) {
      const float a = sg < 0 ? -W : 2.6f, b = sg < 0 ? -2.6f : W, c = sg < 0 ? -1.5f : kDoor, d = sg < 0 ? -kDoor : 1.5f;
      across(D, a, b, 1.0f, 1.9f);
      across(D, c, d, 1.0f, 1.9f);
   }
   across(D, -W, -kDoor, 1.9f, kDoorH);
   across(D, kDoor, W, 1.9f, kDoorH);
   across(D, -W, W, kDoorH, H);
   // The back, whole.
   across(-D, -W, W, 0, H);
   // The sides, each round its window (as house() draws them).
   for (float x : {-W, W}) {
      const float z0 = x < 0 ? -0.1f : -1.2f, z1 = z0 + 1.4f;
      along(x, -D, D, 0, 1.0f);
      along(x, -D, z0, 1.0f, 1.9f);
      along(x, z1, D, 1.0f, 1.9f);
      along(x, -D, D, 1.9f, H);
   }
   // The gables, and the two slopes of the roof.
   for (float z : {-D, D})
      o.push_back({{-W, H, z}, {2.0f * W, 0, 0}, {W, kRidge - H, 0}, true});
   o.push_back({{-W, H, -D}, {0, 0, 2.0f * D}, {W, kRidge - H, 0}});
   o.push_back({{W, H, -D}, {0, 0, 2.0f * D}, {-W, kRidge - H, 0}});
   // The house is convex, so a line from inside it to inside it is never hidden by it.
   Solid solid{{-W - 0.01f, -0.01f, -D - 0.01f}, {W + 0.01f, kRidge + 0.01f, D + 0.01f}, true, o, {}};
   solid.planes = {{{-W, H, 0}, {-(kRidge - H), W, 0}}, {{W, H, 0}, {kRidge - H, W, 0}}};
   return solid;
}

inline Figure christmas() {
   Figure f;
   f.name = "Christmas";
   f.scene = true;
   f.solids = {houseSolid()};
   // The journey, a loop: by the fire, down to the tree and presents, up to the star, round to the
   // open door and out through it, down the path past the snowman, wide on the house glowing in the
   // snow, craning up to the moon as the sleigh crosses it, round the far side, and back in.
   f.journey = {
      {{1.5f, 1.3f, -1.0f}, {-0.7f, 0.8f, -4.5f}},   // by the fire
      {{0.3f, 1.4f, 0.0f}, {-1.9f, 0.8f, -2.6f}},    // the presents under the tree
      {{-0.2f, 1.9f, -0.6f}, {-2.1f, 2.2f, -2.8f}},  // up to the star
      {{0.45f, 1.55f, 0.6f}, {-0.1f, 1.3f, 8.0f}},   // round to the open door
      {{-0.25f, 1.5f, 3.5f}, {0.0f, 1.2f, 14.0f}},   // through it
      {{2.0f, 1.7f, 10.0f}, {-2.2f, 1.3f, 4.5f}},    // out in the yard, by the snowman
      {{6.5f, 3.2f, 18.5f}, {0.0f, 2.2f, 0.0f}},     // the house in the snow
      {{1.5f, 2.6f, 20.0f}, kMoon},                  // up to the moon, as the sleigh crosses it
      {{-7.0f, 2.0f, 18.0f}, {0.0f, 2.0f, 0.0f}},    // round the far side
      {{-0.1f, 1.7f, 15.5f}, {0.0f, 1.4f, 4.0f}},    // to the gate
      {{0.15f, 1.55f, 8.5f}, {0.0f, 1.3f, 0.0f}},    // up the path to the door
      {{0.2f, 1.5f, 2.0f}, {0.0f, 0.9f, -4.5f}},     // and in
   };
   f.secondsPerKey = 5.0;
   const float period = float(f.journey.size() * f.secondsPerKey), when = float(7 * f.secondsPerKey);
   // Where the sleigh crosses the moon, seen from the craning key: along the line from there to the
   // moon, where it is 20 m out from the middle.
   P3 crossing;
   {
      const P3 eye = f.journey[7].position;
      float lo = 0.0f, hi = 1.0f;
      for (int i = 0; i < 40; ++i) {
         const float m = 0.5f * (lo + hi);
         const P3 p = lerp(eye, kMoon, m);
         (std::hypot(p.x, p.z) < 20.0f ? lo : hi) = m;
      }
      crossing = lerp(eye, kMoon, 0.5f * (lo + hi));
   }

   f.parts.push_back(makePart("House", house(), {}, [] {
      StrokeMotion m; // the smoke sways and curls; nothing below the chimney's top moves
      m.bend = 0.09f;
      m.bendRate = 0.22f;
      m.bendWave = 1.1f;
      m.pivot = {0, kChimneyTop, 0};
      return m;
   }()));
   f.parts.push_back(makePart("Tree", tree(), {}, [] {
      StrokeMotion m; // turning on its stand
      m.turn = 0.03f;
      m.pivot = kTree;
      return m;
   }()));
   f.parts.push_back(makePart("Fireplace", {fireplace(0), fireplace(1), fireplace(2), fireplace(3)}, {}, [] {
      StrokeMotion m; // the fire flickers through its frames, and leaps on its own too
      m.twinkle = 0.08f;
      m.twinkleRate = 1.7f;
      m.from = 1;
      return m;
   }()));
   {
      Drawing d = presents();
      StrokeMotion m; // the wreath swings on its nail
      m.from = int(d.size()) - 1;
      m.pivot = kWreath + kUp * 0.34f;
      m.axis = {0, 0, 1};
      m.rock = 0.12f;
      m.rockRate = 0.3f;
      f.parts.push_back(makePart("Presents", d, {}, m));
   }
   f.parts.push_back(makePart("Lights", {lights(0), lights(1), lights(2), lights(3)}));
   f.parts.push_back(makePart("Outdoors", outdoors(), {}, [] {
      StrokeMotion m; // the pines sway in the wind
      m.bend = 0.035f;
      m.bendRate = 0.15f;
      m.bendWave = 0.25f;
      return m;
   }()));
   f.parts.push_back(makePart("Snow", snow(), {}, [] {
      StrokeMotion m;
      m.fall = 0.35f;
      m.fallBottom = 0.0f;
      m.fallTop = 7.0f;
      m.sway = 0.3f;
      m.fade = 0.12f;
      return m;
   }()));
   {
      std::vector<Drawing> frames;
      for (int i = 0; i < 4; ++i)
         frames.push_back(sky(i, crossing, period, when));
      StrokeMotion m; // the sleigh flies round
      m.from = 11;
      m.turn = 1.0f / period;
      f.parts.push_back(makePart("Sky", frames, {}, m));
   }
   return f;
}

} // namespace world
