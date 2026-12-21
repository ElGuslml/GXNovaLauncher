// hair_cloth.h. Follows GHWoRRecomp's local_docs/evidence/93_ghm_hair/hair_clt.py (the design and its reasons are
// there and in local_docs/93) and 90_cloth/clt_write.py (the file's layout); character_import_test compares the two.

#include "hair_cloth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <numeric>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "gh_formats.h"

// The same arithmetic as the prototype's (numpy, no fused multiply-add).
#pragma clang fp contract(off)

namespace gh {
namespace {

using Bytes = std::vector<uint8_t>;
using Span = std::span<const uint8_t>;

[[noreturn]] void Fail(const std::string& what) { throw std::runtime_error(what); }

uint32_t W(Span b, size_t at) {
  if (at + 4 > b.size()) Fail("a read past the skin's end");
  return BE32(b, at);
}
uint16_t H(Span b, size_t at) {
  if (at + 2 > b.size()) Fail("a read past the skin's end");
  return uint16_t(b[at] << 8 | b[at + 1]);
}
size_t Align(size_t x, size_t n) { return (x + n - 1) & ~(n - 1); }

struct V3 {
  double x = 0, y = 0, z = 0;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
V3 operator/(V3 a, double s) { return {a.x / s, a.y / s, a.z / s}; }
double Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double Sq(V3 a) { return a.x * a.x + a.y * a.y + a.z * a.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
// A point (w = 1) times a matrix in the games' row-vector convention.
V3 Transform(V3 p, const Mat4& m) {
  return {p.x * m.m[0][0] + p.y * m.m[1][0] + p.z * m.m[2][0] + m.m[3][0],
          p.x * m.m[0][1] + p.y * m.m[1][1] + p.z * m.m[2][1] + m.m[3][1],
          p.x * m.m[0][2] + p.y * m.m[1][2] + p.z * m.m[2][2] + m.m[3][2]};
}

constexpr uint32_t kControlHair = 0x91E6C053;   // Control_Hair
constexpr uint32_t kControlTorso = 0x6359EA27;  // Control_Torso
constexpr uint32_t kControlLeg = 0x067184E3;    // Control_Leg
constexpr double kSpacing = 0.025, kPinWithin = 0.03, kBlendReach = 0.10, kBlendFloor = 0.1, kRadius = 0.012;
// hair_follows_head (hair_cloth.h): the radius of a particle left without its torso wall, the most a wall of the head's
// may push its particle as the piece starts.
constexpr double kLooseRadius = 0.03, kWallPush = 0.02;
constexpr double kFaceReach = 0.02;  // pin_at_face: a particle this near the face holds its group there
constexpr double kGravity = -6.0, kClothPin = 0.4;
constexpr double kDepth = 1.2, kSide = 0.10, kOver = 0.01, kUnder = 0.03, kReach = 0.05;
// Clothes: a particle gets a wall only within this of a body vertex of the bones its chain hangs from.
constexpr double kWallReach = 0.08;
const char* const kTorso[] = {"Bone_Chest",         "Bone_Collar_L", "Bone_Collar_R", "Bone_Neck",
                              "Bone_Stomach_Upper", "Bone_Bicep_L",  "Bone_Bicep_R"};
const char* const kCollisionBones[] = {"Bone_Head",     "Bone_Neck",    "Bone_Chest",  "Bone_Collar_R",
                                       "Bone_Collar_L", "Bone_Bicep_R", "Bone_Bicep_L"};
// Where a chain hangs from says what it is: the head's are hair; the torso's and the legs' are clothes (a coat, its
// tails, a pendant); the jaw's (a beard) and the hands' stay rigid. The clothes' walls are on the torso's and the
// legs' bones; their collision lists (cloth_coll_bones, 12 at most).
const char* const kTorsoRoots[] = {"Bone_Chest", "Bone_Collar_L", "Bone_Collar_R", "Bone_Neck", "Bone_Stomach_Upper",
                                   "Bone_Stomach_Lower", "Bone_Pelvis"};
const char* const kLegRoots[] = {"Bone_Thigh_R", "Bone_Thigh_L", "Bone_Knee_R", "Bone_Knee_L"};
const char* const kClothBody[] = {"Bone_Chest",         "Bone_Collar_L", "Bone_Collar_R", "Bone_Neck",
                                  "Bone_Stomach_Upper", "Bone_Bicep_L",  "Bone_Bicep_R",  "Bone_Stomach_Lower",
                                  "Bone_Pelvis",        "Bone_Thigh_R",  "Bone_Thigh_L",  "Bone_Knee_R",
                                  "Bone_Knee_L"};
const char* const kCollisionTorso[] = {"Bone_Chest",  "Bone_Stomach_Upper", "Bone_Stomach_Lower", "Bone_Pelvis",
                                       "Bone_Thigh_R", "Bone_Thigh_L",      "Bone_Bicep_R",       "Bone_Bicep_L"};
const char* const kCollisionLeg[] = {"Bone_Pelvis", "Bone_Thigh_R", "Bone_Thigh_L", "Bone_Knee_R", "Bone_Knee_L"};

// A WoR skin's meshes as its CPU skinning stream holds them (wskin.meshes): per record (0x90) its material key
// (+0x50), vertex count (+0x7C >> 16) and stream C (+0x68): groups of a 16-byte header (n, 4 bone-index bytes, n,
// 0xFACEF000) and n vertices of 32 bytes (float3 position, two u16 weights: the first bone's at +14, the second's at
// +12), the groups' classes (1, 2, 3 bones) from the counts before stream C.
struct SkinMesh {
  uint32_t index = 0, material = 0, vcount = 0;
  std::vector<V3> pos;
  std::vector<std::array<int, 3>> bones;
  std::vector<std::array<double, 3>> weights;
};

std::vector<SkinMesh> ReadMeshes(Span b) {
  const uint32_t mb = W(b, 0x84);
  const size_t s0 = Align(0x80 + size_t(mb), 0x80), base = s0 + 0x20;
  const uint32_t n = W(b, s0 + 0x4C);
  const size_t r0 = s0 + W(b, s0 + 0x80);
  std::vector<SkinMesh> out;
  for (uint32_t i = 0; i < n; ++i) {
    const size_t r = r0 + 0x90 * size_t(i);
    SkinMesh m;
    m.index = i;
    m.vcount = W(b, r + 0x7C) >> 16;
    m.material = W(b, r + 0x50);
    const size_t c = base + W(b, r + 0x68);
    if (c < 0x10) Fail("a mesh's stream C not understood");
    uint32_t counts[4];
    for (int k = 0; k < 4; ++k) counts[k] = W(b, c - 0x10 + 4 * k);
    std::vector<int> classes;
    for (int k = 1; k <= 3; ++k) classes.insert(classes.end(), counts[k], k);
    size_t p = c;
    uint32_t v = 0;
    for (size_t gi = 0; v < m.vcount; ++gi) {
      const uint32_t cnt = W(b, p);
      if (cnt == 0 || p + 16 + 32 * size_t(cnt) > b.size()) Fail("a mesh's skinning group not understood");
      const int bb[3] = {b[p + 4], b[p + 5], b[p + 6]};
      const int k = gi < classes.size() ? classes[gi] : 3;
      for (uint32_t j = 0; j < cnt; ++j) {
        const size_t a = p + 16 + 32 * size_t(j);
        m.pos.push_back({BEF(b, a), BEF(b, a + 4), BEF(b, a + 8)});
        const double w1 = H(b, a + 12) / 65535.0, w0 = H(b, a + 14) / 65535.0;
        if (k == 1) {
          m.bones.push_back({bb[0], bb[0], bb[0]});
          m.weights.push_back({1.0, 0.0, 0.0});
        } else if (k == 2) {
          m.bones.push_back({bb[0], bb[1], bb[1]});
          m.weights.push_back({w0, 1.0 - w0, 0.0});
        } else {
          m.bones.push_back({bb[0], bb[1], bb[2]});
          m.weights.push_back({w0, w1, 1.0 - (H(b, a + 14) + H(b, a + 12)) / 65535.0});
        }
        ++v;
      }
      p += 16 + 32 * size_t(cnt);
    }
    m.pos.resize(m.vcount);
    m.bones.resize(m.vcount);
    m.weights.resize(m.vcount);
    out.push_back(std::move(m));
  }
  return out;
}

// numpy's percentile (its "linear" method).
double Percentile(std::vector<double> v, double q) {
  std::sort(v.begin(), v.end());
  const double index = q / 100.0 * double(v.size() - 1);
  const size_t lo = size_t(std::floor(index));
  const size_t hi = std::min(lo + 1, v.size() - 1);
  const double t = index - double(lo), a = v[lo], b = v[hi], d = b - a;
  return t >= 0.5 ? b - d * (1.0 - t) : a + d * t;
}

// Indices of `d` by value, ties in order (numpy's stable argsort).
std::vector<size_t> ArgSort(const std::vector<double>& d) {
  std::vector<size_t> o(d.size());
  std::iota(o.begin(), o.end(), size_t(0));
  std::stable_sort(o.begin(), o.end(), [&](size_t a, size_t b) { return d[a] < d[b]; });
  return o;
}

struct HairVertex {
  uint32_t mesh, vertex;
  V3 pos;
  double hair;
  std::vector<std::pair<int, double>> body;  // its bones (an accessory one as the body bone its chain hangs from)
};

struct Box {
  Mat4 m0;
  double half[3];
  int bone;
};

void PutF(Bytes& out, double v) {
  const size_t at = out.size();
  out.resize(at + 4);
  PutBEF(out, at, float(v));
}
void PutU(Bytes& out, uint32_t v) { AppendBE32(out, v); }
void PutH(Bytes& out, uint16_t v) {
  out.push_back(uint8_t(v >> 8));
  out.push_back(uint8_t(v));
}
void PutM(Bytes& out, const Mat4& m) {
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c) PutF(out, m.m[r][c]);
}

}  // namespace

const char* const kHairCollisionSkeleton = "cloth_coll_data_male";

std::vector<uint8_t> ClothControlNode(uint32_t control) {
  Bytes n(0x60, 0);
  PutBE32(n, 4, control);
  PutBE32(n, 8, 0x20);
  PutBE32(n, 0x10, 0xFFFFFFFF);
  PutBE32(n, 0x14, 0xFFFFFFFF);
  return n;
}

std::vector<uint8_t> HairControlNode() { return ClothControlNode(kControlHair); }

namespace {

// The pieces, in the file's order: what their chains hang from, their control (the skin's node and the
// cloth_coll_bones' first list), the bones they collide with.
enum class Kind { kHair, kTorso, kLeg };
struct PieceKind {
  Kind kind;
  const char* name;
  uint32_t control;
  const char* control_name;
  std::vector<const char*> collision;
};
const std::vector<PieceKind>& Pieces() {
  static const std::vector<PieceKind> p = {
      {Kind::kHair, "hair", kControlHair, "Control_Hair", {std::begin(kCollisionBones), std::end(kCollisionBones)}},
      {Kind::kTorso, "torso", kControlTorso, "Control_Torso", {std::begin(kCollisionTorso), std::end(kCollisionTorso)}},
      {Kind::kLeg, "leg", kControlLeg, "Control_Leg", {std::begin(kCollisionLeg), std::end(kCollisionLeg)}},
  };
  return p;
}

// One vertex of the skin: its weights on each chain (by the chain's root body bone) and its body bones (an
// accessory bone counted as its chain's root), in the order its weights first name them.
struct VertexInfo {
  uint32_t mesh, vertex;
  V3 pos;
  std::vector<std::pair<int, double>> per_root, body;
};

double WeightOn(const std::vector<std::pair<int, double>>& list, int bone) {
  for (const auto& [b, w] : list) {
    if (b == bone) return w;
  }
  return 0.0;
}

void AddTo(std::vector<std::pair<int, double>>& list, int bone, double w) {
  for (auto& [b, x] : list) {
    if (b == bone) {
      x += w;
      return;
    }
  }
  list.emplace_back(bone, w);
}

// One piece's particles, pins, edges, walls and wrap, written as the file's simulation and wrap blocks (hair_clt.py's
// _piece). `key` orders the scalp's (or the body's) particles first and picks a group's pin; `blend` is a vertex's
// rigid share; `surface` puts a wall's inner face on the body's surface (hair) rather than at the particle's own
// level (clothes); `head_bones`: walls on these bones only, the other particles thicker (hair_follows_head), null for
// every bone's. `face`: the face's vertices for pin_at_face, null without it. False when every particle is pinned
// (nothing would move).
bool WritePiece(Bytes& out, std::string& report, const PieceKind& kind, const std::vector<HairVertex>& verts,
                const std::vector<double>& key, const std::vector<double>& blend, std::vector<size_t> chosen,
                std::vector<bool> pinned, const std::vector<Mat4>& worlds,
                const std::vector<std::pair<int, std::vector<V3>>>& sets, const std::vector<SkinMesh>& meshes,
                bool surface, const std::set<int>* wall_bones, const std::unordered_map<int, int>& leg_side,
                const std::set<int>* head_bones, const std::vector<V3>* face) {
  const size_t k = chosen.size();
  std::vector<V3> Q(k);
  for (size_t i = 0; i < k; ++i) Q[i] = verts[chosen[i]].pos;
  // Edges: neighbours within 1.9 spacings, at most 8 a particle (the nearest).
  std::vector<std::vector<double>> D(k, std::vector<double>(k));
  for (size_t i = 0; i < k; ++i)
    for (size_t j = 0; j < k; ++j) D[i][j] = std::sqrt(Sq(Q[i] - Q[j]));
  std::set<std::pair<size_t, size_t>> edges;
  for (size_t i = 0; i < k; ++i) {
    int taken = 0;
    for (size_t j : ArgSort(D[i])) {
      if (j == i || !(D[i][j] < 1.9 * kSpacing)) continue;
      if (taken++ == 8) break;
      if (!(pinned[i] && pinned[j])) edges.insert({std::min(i, j), std::max(i, j)});
    }
  }
  // Every group joined by edges reaches a pin: a group without one is joined by an edge to the nearest particle
  // outside it (the closest pair, then the lower indices) until every group holds a pin. A pin made where such a
  // group lay held a sash at knee height on the pelvis and hair ends on the back. Only when no particle is pinned at
  // all is one pinned, the lowest key. A join never crosses the legs (its two particles' nearest body vertices on
  // opposite thighs or knees: a coat tore at a kick); a group with no other join is pinned where it lies, its lowest
  // key, as before.
  if (k > 0 && std::none_of(pinned.begin(), pinned.end(), [](bool b) { return b; })) {
    size_t best = 0;
    for (size_t x = 1; x < k; ++x) {
      if (key[chosen[x]] < key[chosen[best]]) best = x;
    }
    pinned[best] = true;
  }
  std::vector<int> side(k, 0);
  for (size_t i = 0; i < k; ++i) {
    int owner = -1;
    double nearest = std::numeric_limits<double>::infinity();
    for (const auto& [bone, list] : sets) {
      for (const V3& b : list) {
        const double d = Sq(b - Q[i]);
        if (d < nearest) {
          nearest = d;
          owner = bone;
        }
      }
    }
    const auto it = leg_side.find(owner);
    if (it != leg_side.end()) side[i] = it->second;
  }
  std::vector<size_t> group(k);
  std::iota(group.begin(), group.end(), size_t(0));
  auto find = [&](size_t x) {
    while (group[x] != x) {
      group[x] = group[group[x]];
      x = group[x];
    }
    return x;
  };
  for (const auto& [a, b] : edges) group[find(a)] = find(b);
  if (face) {
    std::set<size_t> held;
    for (size_t i = 0; i < k; ++i) {
      if (pinned[i]) held.insert(find(i));
    }
    for (size_t i = 0; i < k; ++i) {
      if (held.count(find(i))) continue;
      if (std::any_of(face->begin(), face->end(), [&](const V3& p) { return Sq(p - Q[i]) < kFaceReach * kFaceReach; })) {
        pinned[i] = true;
      }
    }
    std::erase_if(edges, [&](const auto& e) { return pinned[e.first] && pinned[e.second]; });
  }
  for (;;) {
    std::set<size_t> held;
    for (size_t i = 0; i < k; ++i) {
      if (pinned[i]) held.insert(find(i));
    }
    size_t first = k;
    for (size_t i = 0; i < k && first == k; ++i) {
      if (!held.count(find(i))) first = i;
    }
    if (first == k) break;
    const size_t g = find(first);
    double best = std::numeric_limits<double>::infinity();
    size_t ba = 0, bb = 0;
    bool found = false;
    for (size_t a = 0; a < k; ++a) {
      if (find(a) != g) continue;
      for (size_t b = 0; b < k; ++b) {
        if (find(b) == g) continue;
        if (side[a] && side[b] && side[a] != side[b]) continue;
        if (!found || D[a][b] < best) {
          best = D[a][b];
          ba = a;
          bb = b;
          found = true;
        }
      }
    }
    if (!found) {
      size_t low = first;
      for (size_t x = first + 1; x < k; ++x) {
        if (find(x) == g && key[chosen[x]] < key[chosen[low]]) low = x;
      }
      pinned[low] = true;
      continue;
    }
    edges.insert({std::min(ba, bb), std::max(ba, bb)});
    group[find(ba)] = find(bb);
  }
  std::vector<std::vector<size_t>> adj(k);
  for (const auto& [a, b] : edges) {
    adj[a].push_back(b);
    adj[b].push_back(a);
  }
  if (std::all_of(pinned.begin(), pinned.end(), [](bool b) { return b; })) return false;
  // Inverse masses: a ladder from the pins.
  std::vector<int> hops(k, -1);
  std::deque<size_t> dq;
  for (size_t i = 0; i < k; ++i) {
    if (pinned[i]) {
      hops[i] = 0;
      dq.push_back(i);
    }
  }
  while (!dq.empty()) {
    const size_t x = dq.front();
    dq.pop_front();
    for (size_t y : adj[x]) {
      if (hops[y] < 0) {
        hops[y] = hops[x] + 1;
        dq.push_back(y);
      }
    }
  }
  // The walls: a box a free particle on the body bone of its nearest body vertex. Clothes only on the bones their
  // chains hang from (`wall_bones`) and within kWallReach of them: a box on a thigh took a sash along with a kick;
  // farther particles hang free, the collision bones keep them out of the legs.
  std::vector<Box> boxes;
  std::vector<uint32_t> inbox(k, 0xFFFFFFFF);
  std::vector<double> radius(k, kRadius);
  std::vector<std::pair<Mat4, std::vector<V3>>> local(sets.size());  // per set: the bone's inverse, its vertices in it
  std::vector<bool> made(sets.size(), false);
  for (size_t i = 0; i < k; ++i) {
    if (pinned[i]) continue;
    size_t owner = sets.size();
    double best = std::numeric_limits<double>::infinity();
    for (size_t si = 0; si < sets.size(); ++si) {
      if (wall_bones && !wall_bones->count(sets[si].first)) continue;
      for (const V3& b : sets[si].second) {
        const double d = Sq(b - Q[i]);
        if (d < best) {
          best = d;
          owner = si;
        }
      }
    }
    if (owner == sets.size() || (wall_bones && !(std::sqrt(best) <= kWallReach))) continue;
    const int bone = sets[owner].first;
    if (head_bones && !head_bones->count(bone)) {
      radius[i] = kLooseRadius;
      continue;
    }
    if (!made[owner]) {
      local[owner].first = worlds[bone].Inverse();
      for (const V3& b : sets[owner].second) local[owner].second.push_back(Transform(b, local[owner].first));
      made[owner] = true;
    }
    const std::vector<V3>& B = local[owner].second;
    const V3 p = Transform(Q[i], local[owner].first);
    std::vector<double> d(B.size());
    for (size_t j = 0; j < B.size(); ++j) d[j] = Sq(B[j] - p);
    const std::vector<size_t> near10 = ArgSort(d);
    V3 c;
    const size_t m10 = std::min<size_t>(10, B.size());
    for (size_t j = 0; j < m10; ++j) c = c + B[near10[j]];
    c = c / double(m10);
    V3 n = p - c;
    n = n / std::max(std::sqrt(Sq(n)), 1e-9);
    double o = Dot(p, n) - 0.002;
    if (surface) {
      bool any = false;
      double top = -std::numeric_limits<double>::infinity();
      for (const V3& b : B) {
        const V3 r = b - p;
        const double along = Dot(r, n);
        const V3 lat = r - n * along;
        if (Sq(lat) < kUnder * kUnder && along <= kReach) {
          any = true;
          top = std::max(top, Dot(b, n));
        }
      }
      if (any) o = std::max(o, top + kOver);
    }
    if (head_bones && o - Dot(p, n) > kWallPush) continue;
    V3 u = Cross(n, std::fabs(n.z) < 0.9 ? V3{0, 0, 1} : V3{1, 0, 0});
    u = u / std::sqrt(Sq(u));
    const V3 w = Cross(u, n);
    const V3 lat_p = p - n * Dot(p, n);
    const V3 centre_box = lat_p + n * (o + kDepth / 2);
    Box box;
    box.m0 = Mat4::Identity();
    const V3 rows[4] = {u, n, w, centre_box};
    for (int r = 0; r < 4; ++r) {
      box.m0.m[r][0] = rows[r].x;
      box.m0.m[r][1] = rows[r].y;
      box.m0.m[r][2] = rows[r].z;
    }
    box.half[0] = kSide;
    box.half[1] = kDepth / 2;
    box.half[2] = kSide;
    box.bone = bone;
    inbox[i] = uint32_t(boxes.size());
    boxes.push_back(box);
  }

  // The simulation block (clt_write.build), its offsets from the piece's start.
  const size_t at = out.size();
  std::vector<size_t> pin_list;
  for (size_t i = 0; i < k; ++i) {
    if (pinned[i]) pin_list.push_back(i);
  }
  const size_t ne = edges.size(), ni = boxes.size();
  const uint32_t o_part = 0x60, o_pin = o_part + 0x60 * uint32_t(k), o_edge = o_pin + 0x30 * uint32_t(pin_list.size());
  const uint32_t o_in = o_edge + 0x10 * uint32_t(ne), o_out = o_in + 0xE0 * uint32_t(ni), size = o_out;
  PutU(out, 8);       // iterations
  PutF(out, 9754.0);  // as WoR's Axel_1 hair (not read by the solver)
  PutF(out, 0.25);
  PutU(out, 0);
  PutU(out, 0);
  for (uint32_t v : {uint32_t(k), o_part, uint32_t(pin_list.size()), o_pin, uint32_t(ne), o_edge, uint32_t(ni), o_in,
                     0u, o_out, size, kind.control}) {
    PutU(out, v);
  }
  out.resize(out.size() + 12, 0);
  PutF(out, 0.0);
  PutF(out, kGravity);
  PutF(out, 0.0);
  PutF(out, 1.0);
  for (size_t i = 0; i < k; ++i) {
    for (int r = 0; r < 2; ++r) {
      PutF(out, Q[i].x);
      PutF(out, Q[i].y);
      PutF(out, Q[i].z);
      PutF(out, 1.0);
    }
    for (int r = 0; r < 3; ++r) {
      PutF(out, 0.0);
      PutF(out, 0.0);
      PutF(out, 0.0);
      PutF(out, 1.0);
    }
    PutF(out, pinned[i] ? 0.0 : hops[i] == 1 ? 0.1 : hops[i] == 2 ? 0.3 : 1.0);
    PutF(out, pinned[i] ? 0.0 : radius[i]);
    PutU(out, inbox[i]);
    PutU(out, 0xFFFFFFFF);
  }
  for (size_t i : pin_list) {
    std::vector<std::pair<int, double>> body = verts[chosen[i]].body;
    std::stable_sort(body.begin(), body.end(), [](const auto& a, const auto& b) { return -a.second < -b.second; });
    if (body.size() > 3) body.resize(3);
    double tot = 0;
    for (const auto& x : body) tot += x.second;
    PutF(out, Q[i].x);
    PutF(out, Q[i].y);
    PutF(out, Q[i].z);
    PutF(out, 1.0);
    PutU(out, uint32_t(i));
    for (size_t j = 0; j < 3; ++j) PutF(out, j < body.size() ? body[j].second / tot : 0.0);
    for (size_t j = 0; j < 3; ++j) PutH(out, uint16_t(j < body.size() ? body[j].first : 0));
    out.resize(out.size() + 10, 0);
  }
  for (const auto& [a, b] : edges) {
    PutU(out, uint32_t(a));
    PutU(out, uint32_t(b));
    PutF(out, D[a][b]);
    PutU(out, 0xFEFEFEFE);
  }
  for (const Box& b : boxes) {
    const Mat4 inv = b.m0.Inverse();
    PutM(out, b.m0);
    PutM(out, b.m0);
    PutM(out, inv);
    PutF(out, b.half[0]);
    PutF(out, b.half[1]);
    PutF(out, b.half[2]);
    PutF(out, 1.0);
    PutU(out, uint32_t(b.bone));
    out.resize(out.size() + 12, 0);
  }
  if (out.size() - at != size) Fail("a cloth piece's simulation block came out the wrong size");
  // The wrap: each vertex on its 3 nearest particles.
  std::vector<std::vector<size_t>> by_mesh(meshes.size());
  for (size_t vi = 0; vi < verts.size(); ++vi) by_mesh[verts[vi].mesh].push_back(vi);
  const uint32_t recs_at = 0x20 + 0x10 * uint32_t(meshes.size());
  Bytes table, body;
  size_t wrapped_meshes = 0;
  for (const SkinMesh& m : meshes) {
    const std::vector<size_t>& list = by_mesh[m.index];
    if (!list.empty()) ++wrapped_meshes;
    PutU(table, recs_at + uint32_t(body.size()));
    PutU(table, uint32_t(list.size()));
    PutU(table, m.material);
    PutU(table, 0xFFFFFFFF);
    for (size_t vi : list) {
      const HairVertex& hv = verts[vi];
      std::vector<double> d(k);
      for (size_t j = 0; j < k; ++j) d[j] = std::sqrt(Sq(Q[j] - hv.pos));
      std::vector<size_t> near = ArgSort(d);
      near.resize(std::min<size_t>(3, k));
      std::vector<double> w;
      for (size_t j : near) w.push_back(1.0 / ((d[j] + 1e-3) * (d[j] + 1e-3)));
      double sum = 0;
      for (double x : w) sum += x;
      for (double& x : w) x /= sum;
      while (near.size() < 3) {
        near.push_back(near[0]);
        w.push_back(0.0);
      }
      V3 mix;
      for (size_t j = 0; j < 3; ++j) mix = mix + Q[near[j]] * w[j];
      const V3 off = hv.pos - mix;
      const double b = blend[vi];
      PutF(body, off.x);
      PutF(body, off.y);
      PutF(body, off.z);
      PutF(body, 1.0);
      PutF(body, b);
      PutF(body, b);
      PutF(body, b);
      PutF(body, 1.0);
      PutH(body, uint16_t(hv.vertex));
      for (size_t j = 0; j < 3; ++j) PutH(body, uint16_t(near[j]));
      for (size_t j = 0; j < 3; ++j) PutF(body, w[j]);
      PutF(body, off.x);
      PutF(body, off.y);
      PutF(body, off.z);
    }
  }
  const uint32_t wsize = recs_at + uint32_t(body.size());
  for (uint32_t v : {0x20u, uint32_t(meshes.size()), 0xFFFFFFFFu, 0u, 0u, wsize, 0u, 0xDEADDEADu}) PutU(out, v);
  out.insert(out.end(), table.begin(), table.end());
  out.insert(out.end(), body.begin(), body.end());
  report = std::string(kind.name) + ": " + std::to_string(verts.size()) + " vertices in " +
           std::to_string(wrapped_meshes) + " meshes, " + std::to_string(k) + " particles (" +
           std::to_string(pin_list.size()) + " pinned), " + std::to_string(ne) + " edges, " + std::to_string(ni) +
           " walls";
  return true;
}

}  // namespace

void HoldAccessoryBones(std::vector<uint8_t>& b, const Skeleton& s) {
  std::unordered_map<uint32_t, int> idx;
  for (int i = 0; i < s.count; ++i) idx.emplace(s.names[i], i);
  const std::set<uint32_t>& acc = AccessoryBones();
  std::vector<int> to(s.count);
  for (int i = 0; i < s.count; ++i) {
    int bone = i;
    for (int guard = 0; bone >= 0 && acc.count(s.names[bone]) && guard < 200; ++guard) {
      const auto it = idx.find(s.parents[bone]);
      bone = it == idx.end() ? -1 : it->second;
    }
    to[i] = bone >= 0 ? bone : i;
  }
  // Each mesh's skinning groups (ReadMeshes): the three bone bytes after the count.
  const size_t s0 = gh::Align(0x80 + size_t(W(b, 0x84)), 0x80), base = s0 + 0x20;
  const uint32_t n = W(b, s0 + 0x4C);
  const size_t r0 = s0 + W(b, s0 + 0x80);
  for (uint32_t i = 0; i < n; ++i) {
    const size_t r = r0 + 0x90 * size_t(i);
    const uint32_t vcount = W(b, r + 0x7C) >> 16;
    size_t p = base + W(b, r + 0x68);
    for (uint32_t v = 0; v < vcount;) {
      const uint32_t cnt = W(b, p);
      if (cnt == 0 || p + 16 + 32 * size_t(cnt) > b.size()) Fail("a mesh's skinning group not understood");
      for (size_t k = p + 4; k < p + 7; ++k) {
        if (b[k] < s.count) b[k] = uint8_t(to[b[k]]);
      }
      v += cnt;
      p += 16 + 32 * size_t(cnt);
    }
  }
}

HairCloth MakeHairCloth(std::span<const uint8_t> skin, const Skeleton& s, bool clothes, bool hair_follows_head,
                        bool pin_at_face) {
  HairCloth result;
  const std::vector<Mat4> worlds = Worlds(s);
  std::unordered_map<uint32_t, int> idx;
  for (int i = 0; i < s.count; ++i) idx.emplace(s.names[i], i);
  auto bones_of = [&](const auto& names) {
    std::set<int> out;
    for (const char* n : names) {
      auto it = idx.find(Key(n));
      if (it != idx.end()) out.insert(it->second);
    }
    return out;
  };
  const std::set<uint32_t>& acc_names = AccessoryBones();
  std::vector<bool> acc(s.count, false);
  for (int i = 0; i < s.count; ++i) acc[i] = acc_names.count(s.names[i]) != 0;
  auto root = [&](int i) {
    for (int guard = 0; i >= 0 && i < s.count && acc[i] && guard < 200; ++guard) {
      auto it = idx.find(s.parents[i]);
      i = it == idx.end() ? -1 : it->second;
    }
    return i;
  };
  const auto head_it = idx.find(Key("Bone_Head"));
  if (head_it == idx.end()) Fail("the skeleton has no Bone_Head");
  const int head = head_it->second;
  const std::set<int> torso_roots = bones_of(kTorsoRoots), leg_roots = bones_of(kLegRoots);
  const std::set<int> torso = bones_of(kTorso), cloth_body_bones = bones_of(kClothBody);
  std::set<int> head_bones = {head};  // hair_follows_head: the only bones the hair is walled on
  if (const auto neck = idx.find(Key("Bone_Neck")); neck != idx.end()) head_bones.insert(neck->second);
  std::vector<int> chain(s.count, -1);
  for (int i = 0; i < s.count; ++i) {
    if (acc[i]) chain[i] = root(i);
  }
  // The legs' sides (a join between particles never crosses them, WritePiece).
  std::unordered_map<int, int> leg_side;
  for (const auto& [name, sd] : {std::pair{"Bone_Thigh_L", 1}, std::pair{"Bone_Knee_L", 1},
                                 std::pair{"Bone_Thigh_R", 2}, std::pair{"Bone_Knee_R", 2}}) {
    auto it = idx.find(Key(name));
    if (it != idx.end()) leg_side.emplace(it->second, sd);
  }

  const std::vector<SkinMesh> meshes = ReadMeshes(skin);
  std::vector<VertexInfo> vinfo;
  for (const SkinMesh& m : meshes) {
    for (uint32_t v = 0; v < m.vcount; ++v) {
      VertexInfo vi{m.index, v, m.pos[v], {}, {}};
      for (int k = 0; k < 3; ++k) {
        const int b = m.bones[v][k];
        const double w = m.weights[v][k];
        if (w <= 0) continue;
        const bool is_acc = b < s.count && acc[b];
        if (is_acc) AddTo(vi.per_root, chain[b], w);
        AddTo(vi.body, is_acc ? chain[b] : b, w);
      }
      vinfo.push_back(std::move(vi));
    }
  }
  // The chains kept: the head's always; a torso's or a leg's with at least 30 vertices, a quarter of them at 0.5 or
  // more on it (weaker ones are the body's own sway and stay rigid).
  std::set<int> kept[3];
  kept[0].insert(head);
  if (clothes) {
    for (int kind = 1; kind <= 2; ++kind) {
      for (int r : kind == 1 ? torso_roots : leg_roots) {
        size_t n = 0, strong = 0;
        for (const VertexInfo& vi : vinfo) {
          const double w = WeightOn(vi.per_root, r);
          if (w > 0.05) {
            ++n;
            if (w >= 0.5) ++strong;
          }
        }
        if (n >= 30 && double(strong) >= 0.25 * double(n)) kept[kind].insert(r);
      }
    }
  }
  std::set<int> kept_roots;
  for (const auto& k : kept) kept_roots.insert(k.begin(), k.end());
  // Each vertex's piece (the kind it has most weight on, over 0.05) and each mesh's (most of its vertices).
  std::vector<std::pair<int, double>> vkind(vinfo.size(), {-1, 0.0});
  for (size_t i = 0; i < vinfo.size(); ++i) {
    double a = 0.05;
    for (int kind = 0; kind < 3; ++kind) {
      double w = 0;
      for (int r : kept[kind]) w += WeightOn(vinfo[i].per_root, r);
      if (w > a) {
        vkind[i] = {kind, w};
        a = w;
      }
    }
  }
  std::vector<int> mesh_kind(meshes.size(), -1);
  for (const SkinMesh& m : meshes) {
    size_t counts[3] = {0, 0, 0};
    for (size_t i = 0; i < vinfo.size(); ++i) {
      if (vinfo[i].mesh == m.index && vkind[i].first >= 0) ++counts[vkind[i].first];
    }
    if (counts[0] + counts[1] + counts[2] == 0) continue;
    int best = 0;
    for (int kind = 1; kind < 3; ++kind) {
      if (counts[kind] > counts[best]) best = kind;
    }
    mesh_kind[m.index] = best;
  }
  // The body: vertices with no weight on a kept chain (the head's own; the torso's and the legs' by main bone).
  std::vector<V3> skull, face;  // face: the head's and its bones' (the jaw, the lips, ...), for pin_at_face
  auto on_head = [&](int bone) {
    for (int guard = 0; bone >= 0 && guard < 200; ++guard) {
      if (bone == head) return true;
      const auto it = idx.find(s.parents[bone]);
      bone = it == idx.end() || it->second == bone ? -1 : it->second;
    }
    return false;
  };
  std::vector<std::pair<int, std::vector<V3>>> hair_body, cloth_body;
  auto add_set = [](std::vector<std::pair<int, std::vector<V3>>>& sets, int bone, V3 p) {
    auto it = std::find_if(sets.begin(), sets.end(), [&](const auto& x) { return x.first == bone; });
    if (it == sets.end()) {
      sets.emplace_back(bone, std::vector<V3>{});
      it = sets.end() - 1;
    }
    it->second.push_back(p);
  };
  for (const VertexInfo& vi : vinfo) {
    if (vi.body.empty() ||
        std::any_of(kept_roots.begin(), kept_roots.end(), [&](int r) { return WeightOn(vi.per_root, r) > 0; })) {
      continue;
    }
    auto main = vi.body.begin();
    for (auto it = vi.body.begin(); it != vi.body.end(); ++it) {
      if (it->second > main->second) main = it;
    }
    if (on_head(main->first)) face.push_back(vi.pos);
    if (WeightOn(vi.body, head) > 0.95) {
      skull.push_back(vi.pos);
      continue;
    }
    if (torso.count(main->first)) add_set(hair_body, main->first, vi.pos);
    if (cloth_body_bones.count(main->first)) add_set(cloth_body, main->first, vi.pos);
  }

  Bytes out;
  PutU(out, 0);  // the piece count, set at the end
  PutU(out, 0);
  PutU(out, 0);
  PutU(out, 0);
  std::vector<std::string> reports;
  for (const PieceKind& kind : Pieces()) {
    const int ki = int(kind.kind);
    std::vector<HairVertex> verts;
    for (size_t i = 0; i < vinfo.size(); ++i) {
      if (vkind[i].first == ki && mesh_kind[vinfo[i].mesh] == ki) {
        verts.push_back({vinfo[i].mesh, vinfo[i].vertex, vinfo[i].pos, vkind[i].second, vinfo[i].body});
      }
    }
    if (verts.empty()) continue;
    std::vector<double> key(verts.size()), blend(verts.size());
    std::vector<std::pair<int, std::vector<V3>>> sets;
    double centre_y = 0;
    if (kind.kind == Kind::kHair) {
      if (skull.size() < 20) {
        reports.push_back("hair: the head's own vertices not found");
        continue;
      }
      V3 centre;
      for (const V3& p : skull) centre = centre + p;
      centre = centre / double(skull.size());
      centre_y = centre.y;
      std::vector<double> sd;
      for (const V3& p : skull) sd.push_back(std::sqrt(Sq(p - centre)));
      const double head_r = Percentile(sd, 80);
      for (size_t i = 0; i < verts.size(); ++i) {
        key[i] = std::max(0.0, std::sqrt(Sq(verts[i].pos - centre)) - head_r);
        blend[i] = std::clamp(1.0 - key[i] / kBlendReach, kBlendFloor, 1.0);
      }
      for (auto& set : hair_body) {
        if (set.second.size() >= 20) sets.push_back(set);
      }
      sets.emplace_back(head, skull);
    } else {
      // Clothes: the vertices mostly on the body first; under 0.4 on the chain pinned; the blend the vertex's share
      // on the body, 0.1 at least.
      for (size_t i = 0; i < verts.size(); ++i) {
        key[i] = verts[i].hair;
        blend[i] = std::clamp(1.0 - key[i], kBlendFloor, 1.0);
      }
      for (auto& set : cloth_body) {
        if (set.second.size() >= 20) sets.push_back(set);
      }
      if (sets.empty()) {
        reports.push_back(std::string(kind.name) + ": no body vertices for its walls");
        continue;
      }
    }
    // Particles: the vertices thinned to one every kSpacing, by whole hundredths of the key, then in order.
    std::vector<size_t> order(verts.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t a, size_t b) { return int(key[a] * 100) < int(key[b] * 100); });
    std::vector<size_t> chosen;
    for (size_t i : order) {
      bool keep = true;
      for (size_t j : chosen) {
        if (Sq(verts[i].pos - verts[j].pos) < kSpacing * kSpacing) {
          keep = false;
          break;
        }
      }
      if (keep) chosen.push_back(i);
    }
    if (chosen.size() > 0xFFFF) {
      reports.push_back(std::string(kind.name) + ": too many particles");
      continue;
    }
    std::vector<bool> pinned(chosen.size());
    for (size_t i = 0; i < chosen.size(); ++i) {
      pinned[i] = kind.kind == Kind::kHair
                      ? key[chosen[i]] < kPinWithin && verts[chosen[i]].pos.y > centre_y - 0.05
                      : key[chosen[i]] < kClothPin;
    }
    std::string report;
    const std::set<int>* wall_bones =
        kind.kind == Kind::kTorso ? &torso_roots : nullptr;
    if (!WritePiece(out, report, kind, verts, key, blend, chosen, pinned, worlds, sets, meshes,
                    kind.kind == Kind::kHair, wall_bones, leg_side,
                    kind.kind == Kind::kHair && hair_follows_head ? &head_bones : nullptr,
                    kind.kind == Kind::kHair && pin_at_face ? &face : nullptr)) {
      reports.push_back(std::string(kind.name) + ": every particle pinned, nothing would move");
      continue;
    }
    reports.push_back(report);
    result.controls.push_back(kind.control);
    if (!result.collision_bones.empty()) result.collision_bones += ";";
    result.collision_bones += std::string(kind.control_name) + ":";
    for (size_t i = 0; i < kind.collision.size(); ++i) {
      if (i) result.collision_bones += ",";
      result.collision_bones += kind.collision[i];
    }
  }
  for (size_t i = 0; i < reports.size(); ++i) result.report += (i ? "; " : "") + reports[i];
  if (result.controls.empty()) {
    if (result.report.empty()) result.report = "no vertex on an accessory chain that moves";
    return result;
  }
  PutBE32(out, 0, uint32_t(result.controls.size()));
  result.clt = std::move(out);
  return result;
}

}  // namespace gh
