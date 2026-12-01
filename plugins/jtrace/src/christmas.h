#pragma once

// JTrace's Christmas scene: a wireframe world a camera drifts through. Included by shapes.h, in the
// middle of it (after the drawing helpers and makePart, inside namespace jtrace), so it has no
// includes of its own.

// ---- the Christmas world ----
//
// Oscilloscope art rather than a model: one beam traces the whole visible scene a few hundred
// samples a note, and every jump between strokes shows as a faint line. So each part is a single
// bold line, mostly straight, and each part starts near where the one before it ends. At any moment
// the picture is a handful of long lines: a house with its door open, a tree with a star, a fire, a
// crescent moon, a few stars, a line of snowy hills and a few flakes. The camera always looks into the
// house, so the flat things (the tree, the present, the pine, the moon) face it.
//
// In metres, y up. A cottage 7 wide, 2.7 to the eaves and 9 deep (x -3.5..3.5, z -4.5..4.5), the
// door in the middle of the front (z 4.5) open. Inside: the fireplace on the back wall, the tree in
// the back left corner with a present before it. Outside: hills all round, a pine on the skyline,
// and the moon and stars over the back of the house.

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

// A fir's outline, flat, facing the camera's usual place: three drooping tiers up to the tip and back
// down, from the bottom right round to the bottom right. `tip` gets whatever goes on top.
inline Stroke fir(P3 foot, P3 across, float h, float r, const Stroke &tip = {}) {
   // The right side, (out, up) as shares of r and h, from the lowest branch to just under the tip.
   static const float kSide[5][2] = {{1.0f, 0.12f}, {0.42f, 0.42f}, {0.75f, 0.38f}, {0.3f, 0.68f}, {0.5f, 0.64f}};
   const auto at = [&](float u, float v) { return foot + across * (u * r) + kUp * (v * h); };
   Stroke s;
   for (const auto &p : kSide)
      s.push_back(at(p[0], p[1]));
   s.push_back(at(0, 1));
   s.insert(s.end(), tip.begin(), tip.end());
   if (!tip.empty())
      s.push_back(at(0, 1));
   for (int i = 4; i >= 0; --i)
      s.push_back(at(-kSide[i][0], kSide[i][1]));
   s.push_back(at(1.0f, 0.12f)); // the bottom of the boughs, straight across
   return s;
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

// ---- layer 1: the tree, its star drawn in the same line ----

inline Drawing tree(int frame) {
   const P3 across = facingAcross(kTree, kHearthView);
   const float h = 2.3f, r = 1.0f;
   // A five-pointed star drawn as a pentagram, one line from its lowest point back to it, standing on
   // the tip; it glints bigger and smaller frame by frame.
   const float size = frame % 2 ? 0.2f : 0.26f;
   const P3 middle = kTree + kUp * (h + size * 0.81f);
   Stroke star;
   for (int i = 0; i <= 5; ++i) {
      const double a = -kPi / 2 + 0.2 * kPi + kTwoPi * 2.0 * i / 5 + 0.6 * kPi;
      star.push_back(middle + across * (size * float(std::cos(a))) + kUp * (size * float(std::sin(a))));
   }
   // Start and end the star at the point nearest the tip.
   std::rotate(star.begin(), std::min_element(star.begin(), star.end() - 1, [](P3 a, P3 b) { return a.y < b.y; }), star.end() - 1);
   star.back() = star.front();
   return {fir(kTree, across, h, r, star)};
}

// ---- layer 2: the fireplace and its fire ----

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
   // The surround, then in under the arch; the fire starts where it ends.
   const float z = -kD + 0.02f;
   Stroke s{{-1.1f, 0, z}, {-1.1f, 1.2f, z}, {1.1f, 1.2f, z}, {1.1f, 0, z}, {0.55f, 0, z}, {0.55f, 0.5f, z}};
   for (int i = 1; i < 6; ++i) {
      const double a = kPi * i / 6;
      s.push_back({0.55f * float(std::cos(a)), 0.5f + 0.3f * float(std::sin(a)), z});
   }
   s.push_back({-0.55f, 0.5f, z});
   s.push_back({-0.55f, 0, z});
   s.push_back({-0.42f, 0.02f, -kD + 0.1f});
   return {s, fire(frame)};
}

// ---- layer 3: a present before the tree ----

inline Drawing presents() {
   const P3 foot{-1.4f, 0, -2.0f}, across = facingAcross(foot, kHearthView);
   const auto at = [&](float u, float v) { return foot + across * u + kUp * v; };
   // A box, and a bow on its lid: one loop.
   return {{at(-0.3f, 0), at(0.3f, 0), at(0.3f, 0.45f), at(0, 0.45f), at(-0.17f, 0.64f), at(0.17f, 0.64f), at(0, 0.45f),
            at(-0.3f, 0.45f), at(-0.3f, 0)}};
}

// ---- layer 4: lights along the front gable ----

// Hung in swags under the front gable's two edges, from the left corner up over the ridge to the right
// corner (where the house's line ends and the hills begin).
inline Drawing lights() {
   const P3 l{-kW, kH, kD + 0.05f}, a{0, kRidge, kD + 0.05f}, r{kW, kH, kD + 0.05f};
   Stroke s;
   for (const auto &[from, to] : {std::pair<P3, P3>{l, a}, std::pair<P3, P3>{a, r}}) {
      constexpr int kSwags = 3;
      for (int j = 0; j < kSwags; ++j)
         for (int k = (j == 0 && from.x < 0) ? 0 : 1; k <= 4; ++k) {
            const float u = (j + k / 4.0f) / kSwags;
            s.push_back(lerp(from, to, u) - kUp * (0.28f * float(std::sin(kPi * k / 4))));
         }
   }
   return {s};
}

// ---- layer 5: snowy hills all round, and a pine on the skyline ----

inline Drawing outdoors() {
   // A ring of hills about the house, far enough off to be the skyline from anywhere outside, and a
   // pine standing on it behind the house to the right. Inside, the walls hide it.
   constexpr int kSteps = 36;
   const P3 middle{0, 0, 2.0f};
   const float radius = 28.0f;
   // From the right of the house (where the lights end, seen from the garden) round behind it and on
   // round; the pine stands behind the house to the right.
   const int pineAt = 4;
   const auto hill = [&](int i) {
      const double a = kPi / 3 - kTwoPi * i / kSteps;
      const float y = 1.2f + 1.0f * float(std::sin(2.0 * a + 1.0)) + 0.6f * float(std::sin(5.0 * a + 0.3));
      return middle + P3{radius * float(std::sin(a)), y, -radius * float(std::cos(a))};
   };
   std::vector<P3> before, after;
   for (int i = 0; i <= pineAt; ++i)
      before.push_back(hill(i));
   for (int i = pineAt; i <= kSteps; ++i)
      after.push_back(hill(i));
   Stroke s = smooth(before, 2);
   const P3 foot = s.back();
   const Stroke pine = fir(foot - kUp * 1.0f, facingAcross(foot, {0, 0, 10}), 9.0f, 3.2f);
   // The pine: from the hill up its right side, round, and back to the hill.
   s.push_back(pine.front());
   s.insert(s.end(), pine.begin() + 1, pine.end() - 1);
   s.push_back(pine.front());
   const Stroke rest = smooth(after, 2);
   s.insert(s.end(), rest.begin(), rest.end());
   return {s};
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

// ---- layer 7: the moon, and three stars ----

inline constexpr P3 kMoon{-9.0f, 19.0f, -40.0f};

// Right and up for something flat at `at`, facing the house.
inline void faceHouse(P3 at, P3 &right, P3 &up) {
   const P3 toward = normalize(P3{0, 2, 2} - at);
   right = normalize(cross(toward, kUp));
   up = cross(right, toward);
}

inline Drawing sky() {
   Drawing d;
   // The crescent moon over the front garden: two arcs, one line.
   {
      P3 right, up;
      faceHouse(kMoon, right, up);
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
   // Stars: a small cross each, near the moon, so the beam's hops between them are short.
   for (const P3 &at : {P3{-1.0f, 24.0f, -40.0f}, P3{6.0f, 18.0f, -40.0f}, P3{-17.0f, 25.0f, -36.0f}}) {
      P3 right, up;
      faceHouse(at, right, up);
      const float r = 0.9f;
      d.push_back({at - right * r, at + right * r, at, at + up * r, at - up * r});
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
      {{0.7f, 1.35f, -0.3f}, {-0.9f, 0.9f, -4.5f}},  // by the fire, the tree beside it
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
   f.parts.push_back(makePart("Presents", presents()));
   f.parts.push_back(makePart("Lights", lights()));
   f.parts.push_back(makePart("Outdoors", outdoors(), {}, [] {
      StrokeMotion m; // the pine sways in the wind
      m.bend = 0.012f;
      m.bendRate = 0.12f;
      m.pivot = {0, 1.0f, 0};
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
   f.parts.push_back(makePart("Sky", sky(), {}, [] {
      StrokeMotion m; // the stars twinkle; the moon doesn't
      m.twinkle = 0.35f;
      m.twinkleRate = 0.6f;
      m.from = 1;
      return m;
   }()));
   return f;
}

} // namespace world
