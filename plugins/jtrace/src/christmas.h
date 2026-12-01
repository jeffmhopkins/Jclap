#pragma once

// JTrace's Christmas scene: a wireframe world a camera drifts through. Included by shapes.h, in the
// middle of it (after the drawing helpers and makePart, inside namespace jtrace), so it has no
// includes of its own.

// ---- the Christmas world ----
//
// Oscilloscope art rather than a model: one beam traces the whole visible scene a few hundred
// samples a note, and every jump between strokes shows as a faint line. So each part is one or two
// bold lines, and each part starts near where the one before it ends. The budget goes on Christmas
// icons: a tall tree with a big star and a garland hung with baubles, stockings on the mantel and a
// fire, a wrapped present, a wreath on the gable, lights with bulbs along it, a snowman, falling
// snow, and Santa's sleigh and reindeer across a crescent moon.
//
// In metres, y up. A cottage 7 wide, 2.7 to the eaves and 9 deep (x -3.5..3.5, z -4.5..4.5), the
// door in the middle of the front (z 4.5) open. Inside: the fireplace on the back wall, the tree in
// the back left corner with the present under it. Outside: the snowman by the front right corner,
// hills all round, and the moon and stars over the back of the house. The camera always looks into
// the house, so the flat things (the tree, the present, the snowman, the sleigh) face it.

namespace world {

// The house.
inline constexpr float kW = 3.5f, kD = 4.5f, kH = 2.7f, kRidge = 4.4f; // half width, half depth, eaves, ridge
inline constexpr float kDoor = 0.6f, kDoorH = 2.1f;                  // the doorway's half width and height
inline constexpr P3 kTree{-2.1f, 0.0f, -2.8f};                       // the tree's foot
inline constexpr P3 kUp{0.0f, 1.0f, 0.0f};
// Where the camera stands to see the room: the tree and the present face it.
inline constexpr P3 kHearthView{0.6f, 1.4f, 1.0f};

// shapes.h defines its own of these further down, after this file.
inline P3 spline(P3 a, P3 b, P3 c, P3 d, float t) {
   const float t2 = t * t, t3 = t2 * t;
   return (b * 2.0f + (c - a) * t + (a * 2.0f - b * 5.0f + c * 4.0f - d) * t2 + (b * 3.0f - a - c * 3.0f + d) * t3) * 0.5f;
}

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

// The across direction of an upright plane at `at` that faces `toward`.
inline P3 facingAcross(P3 at, P3 toward) {
   return normalize(cross(normalize(P3{toward.x - at.x, 0, toward.z - at.z}), kUp)) * -1.0f;
}

// ---- layer 0: the house, one line ----
//
// The back wall and its gable, along the ridge, round the front wall and its gable with the doorway
// in it, then down the right eave, back over the back gable and up the left eave: it ends at the
// front left corner of the roof, where the lights begin. Seen from outside, the solid house (see
// houseSolid) hides the back, so the far lines cost nothing.

inline Drawing house() {
   const float W = kW, D = kD, H = kH;
   const P3 bA{0, kRidge, -D}, bL{-W, H, -D}, bLB{-W, 0, -D}, bRB{W, 0, -D}, bR{W, H, -D};
   const P3 fA{0, kRidge, D}, fL{-W, H, D}, fLB{-W, 0, D}, fRB{W, 0, D}, fR{W, H, D};
   return {{bA, bL, bLB, bRB, bR, bA,                                                       // the back
            fA, fL, fLB, {-kDoor, 0, D}, {-kDoor, kDoorH, D}, {kDoor, kDoorH, D}, {kDoor, 0, D}, // the front,
            fRB, fR, fA, fR,                                                                // the doorway
            bR, bA, bL, fL}};                                                               // the eaves
}

// The house's solid faces: walls with the doorway left open, the gables and the roof. From outside
// you see in only through the doorway; from inside, out the same way.
inline Solid houseSolid() {
   const float W = kW, D = kD, H = kH;
   std::vector<Occluder> o;
   // A wall facing along z (front or back), between x0..x1 and y0..y1.
   const auto across = [&](float z, float x0, float x1, float y0, float y1) {
      o.push_back({{x0, y0, z}, {x1 - x0, 0, 0}, {0, y1 - y0, 0}});
   };
   across(D, -W, -kDoor, 0, kDoorH);
   across(D, kDoor, W, 0, kDoorH);
   across(D, -W, W, kDoorH, H);
   across(-D, -W, W, 0, H);
   for (float x : {-W, W})
      o.push_back({{x, 0, -D}, {0, 0, 2.0f * D}, {0, H, 0}});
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

// ---- layer 1: the tree, its star and garland in the same line ----

// A curve hung between two points, dipping `sag` in the middle.
inline Stroke swag(P3 from, P3 to, float sag, int steps = 6) {
   Stroke s;
   for (int k = 0; k <= steps; ++k) {
      const float u = float(k) / steps;
      s.push_back(lerp(from, to, u) - kUp * (sag * float(std::sin(kPi * u))));
   }
   return s;
}

// A small loop hanging from `top` (a bauble or a bulb): down one side, round the bottom and back up.
inline Stroke drop(P3 top, P3 across, float size) {
   return {top, top - across * (0.5f * size) - kUp * (0.6f * size), top - kUp * (1.2f * size), top + across * (0.5f * size) - kUp * (0.6f * size), top};
}

inline void add(Stroke &s, const Stroke &more) {
   for (const P3 &p : more)
      if (s.empty() || length(s.back() - p) > 1e-5f)
         s.push_back(p);
}

inline Drawing tree(int frame) {
   const P3 across = facingAcross(kTree, kHearthView);
   const float h = 2.6f, r = 1.3f;
   const auto at = [&](float u, float v) { return kTree + across * (u * r) + kUp * (v * h); };
   // The right side, (out, up) as shares of r and h: three drooping tiers.
   static const float kSide[5][2] = {{1.0f, 0.1f}, {0.42f, 0.42f}, {0.76f, 0.37f}, {0.3f, 0.68f}, {0.52f, 0.64f}};
   // A big five-pointed star, drawn as a pentagram standing on the tip; it glints frame by frame.
   const float size = frame % 2 ? 0.27f : 0.33f;
   const P3 apex = at(0, 1), middle = apex + kUp * (size * 0.81f);
   Stroke star;
   for (int i = 0; i <= 5; ++i) {
      const double a = -kPi / 2 + 0.2 * kPi + kTwoPi * 2.0 * i / 5 + 0.6 * kPi;
      star.push_back(middle + across * (size * float(std::cos(a))) + kUp * (size * float(std::sin(a))));
   }
   std::rotate(star.begin(), std::min_element(star.begin(), star.end() - 1, [](P3 a, P3 b) { return a.y < b.y; }), star.end() - 1);
   star.back() = star.front();
   // Up the right side, round the star, down the left and across the bottom; then the garland in two
   // swags across the tree, a bauble at the bottom of each, ending high on the right.
   Stroke s;
   for (const auto &p : kSide)
      s.push_back(at(p[0], p[1]));
   s.push_back(apex);
   add(s, star);
   s.push_back(apex);
   for (int i = 4; i >= 0; --i)
      s.push_back(at(-kSide[i][0], kSide[i][1]));
   s.push_back(at(kSide[0][0], kSide[0][1]));
   const P3 hooks[3] = {at(0.95f, 0.13f), at(-0.72f, 0.4f), at(0.5f, 0.66f)};
   for (int k = 0; k < 2; ++k) {
      Stroke g = swag(hooks[k], hooks[k + 1], 0.22f);
      Stroke first(g.begin(), g.begin() + 4), second(g.begin() + 3, g.end());
      add(s, first);
      add(s, drop(g[3], across, 0.16f));
      add(s, second);
   }
   return {s};
}

// ---- layer 2: the fireplace, two stockings on the mantel, and the fire ----

// Three tongues of flame as one line, from the left of the hearth to the right, in one of four
// flickers.
inline Stroke fire(int frame) {
   static const float kTall[4][3] = {{0.32f, 0.58f, 0.38f}, {0.4f, 0.5f, 0.3f}, {0.28f, 0.62f, 0.42f}, {0.38f, 0.55f, 0.33f}};
   static const float kLean[4][3] = {{0.0f, 0.04f, -0.03f}, {0.05f, -0.03f, 0.02f}, {-0.04f, 0.03f, 0.05f}, {0.03f, -0.05f, -0.02f}};
   const float *t = kTall[frame % 4], *l = kLean[frame % 4];
   const float z = -kD + 0.1f;
   return smooth({{-0.42f, 0.02f, z},
                  {-0.24f + l[0], t[0], z},
                  {-0.12f, 0.16f, z},
                  {0.02f + l[1], t[1], z},
                  {0.14f, 0.16f, z},
                  {0.26f + l[2], t[2], z},
                  {0.42f, 0.02f, z}},
                 3);
}

inline Drawing fireplace(int frame) {
   // Up the left of the surround, along the mantel with a stocking hung from it at each end (toes
   // out), down the right, then in under the arch; the fire starts where it ends.
   const float z = -kD + 0.02f, top = 1.2f;
   Stroke s{{-1.3f, 0, z}, {-1.3f, top, z}};
   for (float hx : {-0.95f, 0.95f}) {
      const float o = hx < 0 ? -1.0f : 1.0f; // the toe points out
      const auto at = [&](float u, float v) { return P3{hx + o * u, top + v, z + 0.04f}; };
      s.push_back({hx, top, z});
      for (const P3 &p : {at(-0.12f, 0), at(-0.12f, -0.14f), at(0.1f, -0.14f), at(-0.12f, -0.14f), at(-0.12f, -0.44f),
                          at(-0.04f, -0.56f), at(0.2f, -0.58f), at(0.28f, -0.48f), at(0.2f, -0.41f), at(0.1f, -0.38f),
                          at(0.1f, 0)})
         s.push_back(p);
      s.push_back({hx, top, z});
   }
   for (const P3 &p : {P3{1.3f, top, z}, P3{1.3f, 0, z}, P3{0.55f, 0, z}, P3{0.55f, 0.5f, z}})
      s.push_back(p);
   for (int i = 1; i < 6; ++i) {
      const double a = kPi * i / 6;
      s.push_back({0.55f * float(std::cos(a)), 0.5f + 0.3f * float(std::sin(a)), z});
   }
   s.push_back({-0.55f, 0.5f, z});
   s.push_back({-0.55f, 0, z});
   s.push_back({-0.42f, 0.02f, -kD + 0.1f});
   return {s, fire(frame)};
}

// ---- layer 3: a wrapped present by the tree, and the wreath on the front gable ----

inline constexpr P3 kWreath{0.0f, 3.3f, kD + 0.06f}; // the wreath's middle; it hangs from a nail above

inline Drawing presents() {
   const P3 foot{-1.25f, 0, -2.05f}, across = facingAcross(foot, kHearthView);
   const auto at = [&](float u, float v) { return foot + across * u + kUp * v; };
   // A box with a ribbon round it both ways and a bow on top, as one line (retracing a corner).
   const float w = 0.3f, h = 0.45f;
   const P3 bl = at(-w, 0), bm = at(0, 0), br = at(w, 0), lm = at(-w, h * 0.5f), c = at(0, h * 0.5f), rm = at(w, h * 0.5f);
   const P3 tl = at(-w, h), tm = at(0, h), tr = at(w, h);
   Stroke box{bm, br, rm, c, lm, bl, bm, c, tm, at(-0.18f, h + 0.16f), at(-0.21f, h + 0.04f), tm, at(0.18f, h + 0.16f),
              at(0.21f, h + 0.04f), tm, tr, rm, tr, tm, tl, lm};
   // The wreath: a ring of leaves, then a bow and its two tails at the bottom, one loop.
   const P3 side{1, 0, 0};
   Stroke wreath;
   for (int i = 0; i <= 20; ++i) {
      const double a = -kPi / 2 + kTwoPi * i / 20;
      const float r = (i % 2) ? 0.48f : 0.38f;
      wreath.push_back(kWreath + side * (r * float(std::cos(a))) + kUp * (r * float(std::sin(a))));
   }
   const P3 knot = wreath.front();
   for (float sg : {-1.0f, 1.0f}) {
      wreath.push_back(knot + side * (0.22f * sg) + kUp * 0.11f);
      wreath.push_back(knot + side * (0.24f * sg) - kUp * 0.09f);
      wreath.push_back(knot);
   }
   wreath.push_back(knot - side * 0.1f - kUp * 0.3f);
   wreath.push_back(knot);
   wreath.push_back(knot + side * 0.12f - kUp * 0.28f);
   return {box, wreath};
}

// ---- layer 4: lights along the front gable ----

// Hung in swags under the front gable's two edges, a bulb at the bottom of each swag, from the left
// corner up over the ridge to the right corner (where the house's line ends and the snowman begins).
inline Drawing lights() {
   const P3 l{-kW, kH, kD + 0.05f}, a{0, kRidge, kD + 0.05f}, r{kW, kH, kD + 0.05f};
   Stroke s{l};
   for (const auto &[from, to] : {std::pair<P3, P3>{l, a}, std::pair<P3, P3>{a, r}}) {
      constexpr int kSwags = 3;
      for (int j = 0; j < kSwags; ++j) {
         const Stroke g = swag(lerp(from, to, float(j) / kSwags), lerp(from, to, float(j + 1) / kSwags), 0.3f, 4);
         add(s, Stroke(g.begin(), g.begin() + 3));
         add(s, drop(g[2], {1, 0, 0}, 0.2f));
         add(s, Stroke(g.begin() + 2, g.end()));
      }
   }
   return {s};
}

// ---- layer 5: a snowman in the garden, and snowy hills all round ----

inline constexpr P3 kSnowman{4.7f, 0.0f, 5.2f};

// A snowman as one line: up the left of his three balls (an arm on the way), his top hat, and down
// the right (the other arm), back to his foot. Flat, facing the garden.
inline Stroke snowman() {
   const P3 across = facingAcross(kSnowman, {3.0f, 0, 13.0f});
   const auto at = [&](float u, float v) { return kSnowman + across * u + kUp * v; };
   const float r[3] = {0.55f, 0.38f, 0.26f};
   const float y[3] = {0.55f, 1.48f, 2.12f};
   // A point round ball b, `a` radians from its bottom, positive to the right.
   const auto round = [&](int b, double a) { return at(r[b] * float(std::sin(a)), y[b] - r[b] * float(std::cos(a))); };
   const auto arm = [&](Stroke &s, float side) {
      const P3 shoulder = s.back();
      const P3 hand = shoulder + across * (0.5f * side) + kUp * 0.32f;
      for (const P3 &p : {hand, hand + across * (0.1f * side) + kUp * 0.14f, hand, hand + across * (0.14f * side) - kUp * 0.02f, hand, shoulder})
         s.push_back(p);
   };
   constexpr int kHalf = 6;
   Stroke s;
   for (int b = 0; b < 3; ++b)
      for (int k = (b == 0 ? 0 : 1); k <= kHalf; ++k) {
         s.push_back(round(b, -kPi * k / kHalf));
         if (b == 1 && k == kHalf / 2)
            arm(s, -1.0f);
      }
   const P3 top = s.back();
   for (const P3 &p : {top - across * 0.32f, top - across * 0.19f, top - across * 0.19f + kUp * 0.4f, top + across * 0.19f + kUp * 0.4f,
                       top + across * 0.19f, top + across * 0.32f, top})
      s.push_back(p);
   for (int b = 2; b >= 0; --b)
      for (int k = kHalf - 1; k >= 0; --k) {
         s.push_back(round(b, kPi * k / kHalf));
         if (b == 1 && k == kHalf / 2)
            arm(s, 1.0f);
      }
   return s;
}

inline Drawing outdoors() {
   // A ring of hills about the house, far enough off to be the skyline from anywhere outside; inside,
   // the walls hide it. It starts to the right of the house, seen from the garden, near the snowman.
   constexpr int kSteps = 36;
   const P3 middle{0, 0, 2.0f};
   const float radius = 28.0f;
   std::vector<P3> hills;
   for (int i = 0; i <= kSteps; ++i) {
      const double a = kPi / 3 - kTwoPi * i / kSteps;
      const float y = 1.2f + 1.0f * float(std::sin(2.0 * a + 1.0)) + 0.6f * float(std::sin(5.0 * a + 0.3));
      hills.push_back(middle + P3{radius * float(std::sin(a)), y, -radius * float(std::cos(a))});
   }
   return {snowman(), smooth(hills, 2)};
}

// ---- layer 6: snow, three flakes falling in the garden ----

inline Drawing snow() {
   // Where each falls (x, z), clear of the camera's way, and how high it starts.
   static const float kFlakes[3][3] = {{-1.9f, 6.4f, 1.5f}, {1.8f, 6.0f, 3.8f}, {3.0f, 7.6f, 5.6f}};
   Drawing d;
   for (const auto &f : kFlakes) {
      // Three arms through the middle, as one line.
      const P3 c{f[0], f[2], f[1]};
      Stroke s;
      for (int arm = 0; arm < 3; ++arm) {
         const double a = kPi / 2 + kPi * arm / 3;
         const P3 u{0.22f * float(std::cos(a)), 0.22f * float(std::sin(a)), 0.0f};
         if (arm > 0)
            s.push_back(c);
         s.push_back(c + u);
         s.push_back(c - u);
      }
      d.push_back(s);
   }
   return d;
}

// ---- layer 7: the moon, Santa's sleigh across it, and two stars ----

inline constexpr P3 kMoon{-9.0f, 19.0f, -40.0f};

// Right and up for something flat at `at`, facing the house.
inline void faceHouse(P3 at, P3 &right, P3 &up) {
   const P3 toward = normalize(P3{0, 2, 2} - at);
   right = normalize(cross(toward, kUp));
   up = cross(right, toward);
}

// Santa's sleigh and a reindeer in silhouette, flying right, as one line: round the sleigh (its runner
// curling up at the front, Santa in his hat on the seat), and out along the reins round the reindeer
// (antlers, a leg forward and a leg back) and back. In metres before scaling: u forward, v up.
inline const std::vector<std::pair<float, float>> &sleighPath() {
   static const std::vector<std::pair<float, float>> path{
      {-1.25f, 1.1f}, {-1.05f, 0.32f}, {-1.15f, 0.0f}, {1.0f, 0.0f}, {1.3f, 0.2f}, {1.18f, 0.38f}, {0.9f, 0.32f},
      {1.05f, 0.85f},
      // The reins, and the reindeer.
      {2.2f, 1.0f}, {2.95f, 1.05f}, {3.2f, 1.5f}, {3.05f, 1.92f}, {3.2f, 1.75f}, {3.35f, 1.98f}, {3.2f, 1.5f},
      {3.52f, 1.44f}, {3.3f, 1.3f}, {3.05f, 0.95f}, {3.4f, 0.5f}, {3.0f, 0.88f}, {2.4f, 0.88f}, {1.95f, 0.5f},
      {2.25f, 0.95f}, {2.2f, 1.0f}, {1.05f, 0.85f},
      // The seat, and Santa.
      {0.55f, 0.62f}, {0.45f, 1.0f}, {0.4f, 1.25f}, {0.05f, 1.6f}, {0.08f, 1.25f}, {0.0f, 1.0f}, {-0.1f, 0.7f},
      {-0.75f, 0.75f}, {-1.25f, 1.1f}};
   return path;
}

inline constexpr float kSleighScale = 2.6f;

// Where the sleigh flies: across the moon, a little nearer.
inline P3 sleighMiddle() {
   P3 right, up;
   faceHouse(kMoon, right, up);
   return kMoon + normalize(P3{0, 2, 2} - kMoon) * 6.0f - up * 1.5f;
}

inline Drawing sky(int frame) {
   P3 right, up;
   faceHouse(kMoon, right, up);
   Drawing d;
   // The crescent moon: two arcs, one line.
   {
      const float r = 5.5f;
      Stroke m;
      for (int k = 0; k <= 8; ++k) {
         const double a = kPi / 2 + kPi * k / 8;
         m.push_back(kMoon + right * (r * float(std::cos(a))) + up * (r * float(std::sin(a))));
      }
      for (int k = 7; k >= 0; --k) {
         const double a = kPi / 2 + kPi * k / 8;
         m.push_back(kMoon + right * (0.35f * r * float(std::cos(a))) + up * (r * float(std::sin(a))));
      }
      d.push_back(m);
   }
   // Two stars, a small cross each, near the moon; they glint frame by frame.
   int i = 0;
   for (const P3 &at : {P3{-1.0f, 25.0f, -40.0f}, P3{-18.0f, 25.0f, -36.0f}}) {
      P3 sr, su;
      faceHouse(at, sr, su);
      const float r = (frame + i++) % 2 ? 0.7f : 1.1f;
      d.push_back({at - sr * r, at + sr * r, at, at + su * r, at - su * r});
   }
   // The sleigh.
   {
      const P3 middle = sleighMiddle();
      Stroke s;
      for (const auto &[u, v] : sleighPath())
         s.push_back(middle - right * ((u - 1.1f) * kSleighScale) + up * ((v - 1.0f) * kSleighScale)); // flying left to right
      d.push_back(s);
   }
   return d;
}

inline Figure christmas() {
   Figure f;
   f.name = "Christmas";
   f.scene = true;
   f.solids = {houseSolid()};
   // The journey, a slow loop that always looks into the house: by the fire, drawing back across the
   // room and out through the open door, back across the garden to see the house under the moon,
   // round, and in through the door again.
   f.journey = {
      {{0.8f, 1.4f, 0.0f}, {-1.0f, 1.05f, -4.5f}},  // by the fire, the tree beside it
      {{0.2f, 1.5f, 2.4f}, {-0.4f, 1.2f, -4.5f}},   // drawing back across the room
      {{0.0f, 1.7f, 9.5f}, {0.0f, 2.0f, 0.0f}},     // out through the door, still looking in
      {{3.5f, 2.3f, 13.0f}, {-0.5f, 3.2f, 0.0f}},   // back to see the house under the moon
      {{-4.5f, 2.0f, 11.0f}, {0.0f, 2.4f, 0.0f}},   // round the garden
      {{-0.5f, 1.6f, 8.5f}, {0.0f, 1.3f, -4.5f}},   // to the door, and in
   };
   f.secondsPerKey = 10.0;

   f.parts.push_back(makePart("House", house()));
   f.parts.push_back(makePart("Tree", {tree(0), tree(1)}));
   f.parts.push_back(makePart("Fireplace", {fireplace(0), fireplace(1), fireplace(2), fireplace(3)}, {}, [] {
      StrokeMotion m; // the fire flickers through its frames, and leaps on its own too
      m.twinkle = 0.1f;
      m.twinkleRate = 1.7f;
      m.from = 1;
      return m;
   }()));
   f.parts.push_back(makePart("Presents", presents(), {}, [] {
      StrokeMotion m; // the wreath swings on its nail
      m.from = 1;
      m.pivot = kWreath + kUp * 0.52f;
      m.axis = {0, 0, 1};
      m.rock = 0.1f;
      m.rockRate = 0.3f;
      return m;
   }()));
   f.parts.push_back(makePart("Lights", lights()));
   f.parts.push_back(makePart("Outdoors", outdoors()));
   f.parts.push_back(makePart("Snow", snow(), {}, [] {
      StrokeMotion m;
      m.fall = 0.35f;
      m.fallBottom = 0.0f;
      m.fallTop = 7.0f;
      m.sway = 0.3f;
      m.fade = 0.12f;
      return m;
   }()));
   f.parts.push_back(makePart("Sky", {sky(0), sky(1)}, {}, [] {
      StrokeMotion m; // the sleigh rocks as it flies
      m.from = 3;
      m.pivot = sleighMiddle();
      m.axis = normalize(P3{0, 2, 2} - kMoon);
      m.rock = 0.06f;
      m.rockRate = 0.25f;
      return m;
   }()));
   return f;
}

} // namespace world
