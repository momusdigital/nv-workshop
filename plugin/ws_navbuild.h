// ws_navbuild.h: the settlement's navmesh (24 Dec). What Fallout 4's DynamicNavmesh does with a workshop's pieces, made for
// New Vegas's navmeshes: the floors, stairs and foundations bring their own walkable triangles (gen_navmesh.py: Fallout 4's),
// everything solid cuts them and the ground, and what meets is joined, over several navmeshes at once.
//
// From the navmeshes as the game's files have them and the pieces as they stand, everything made anew each time (a wall
// gone is a way through, with nothing to undo):
//  1. Pieces near each other and turned alike are a cluster (with whatever touches a floor); over each lies a grid of 8-unit squares turned as most of it is, and in each
//     square the surfaces one could stand on: the ground, a floor, a stair.
//  2. A surface with something solid between knee and head is no place to stand (Blocked), nor one with another surface
//     close above it. What a closed door's leaf covers is a strip of its own.
//  3. Squares that go together are a region: floors at one height, one stair, one door's strip. Regions and the ground
//     meet where the step between them is one a person takes (kStep).
//  4. Their outlines, straightened, both sides of a shared edge alike, cut the ground's triangles and fill the regions
//     (ws_navcdt.h), and edges that lie on each other are joined, or made a portal between two navmeshes.
// The ground's triangles nothing touches stay as they are, by number too; one that is a portal to a neighbour keeps its
// number for the part that has the portal's edge, since the neighbour names it.
#pragma once
#include <set>
#include <unordered_set>

#include "ws_navcdt.h"
#include "ws_navworld.h"

namespace nvws
{
namespace navb
{
const float kCell = 8.f;     // the grid
const float kPad = 10.f;     // kept from anything solid
const float kStep = 32.f;    // the step a person takes, up or down (Fallout 4's navmesh welds 32)
const float kHead = 96.f;    // the height a person needs
const float kTall = 48.f;    // how far a piece may stand over its own floor there (the engine's rule for its obstacles, 0x006c3440)
const float kSame = 24.f;    // surfaces this near each other in height are one
const float kSunk = 48.f;    // the ground's navmesh may lie this far over the ground itself, and so over a stair's foot or a floor
const double kLoose = 16.0;  // an outline's end this near the navmesh's own edge goes on to it
const float kNear = 40.f;    // pieces this near are one cluster
const int kUnit = 8;         // whole numbers per unit in the triangulations
const float kCellWide = 4096.f;

struct Stats
{
    int clusters = 0, squares = 0, regions = 0, cut = 0, made = 0, onPieces = 0, doors = 0, joined = 0, portals = 0;
    int dropped = 0, trouble = 0, lostPortals = 0, closed = 0;
    std::string why;
};

class Builder
{
  public:
    // the navmeshes as the files have them: a closed door's marks (the engine's, on any triangle its leaf touches) are taken
    // off for the pieces' own doors, which get a strip of their own here
    Builder(const World& w, const Shapes& s) : W(w), S(s)
    {
        std::set<uint32_t> ours;
        for (const Piece& p : W.pieces)
            if (p.door)
                ours.insert(p.ref);
        for (Mesh& m : W.meshes)
        {
            std::vector<DoorTri> left;
            std::set<uint16_t> still;
            for (const DoorTri& d : m.closed)
                if (!ours.count(d.door))
                    left.push_back(d), still.insert(d.tri);
            for (const DoorTri& d : m.closed)
                if (ours.count(d.door) && d.tri < m.t.size() && !still.count(d.tri))
                    m.t[d.tri].flags &= ~kFlagClosedDoor;
            m.closed.swap(left);
        }
    }
    Stats st;

    // out: the navmeshes that change, whole; false: st.why
    bool Run(std::vector<Mesh>& out)
    {
        if (W.meshes.empty())
            return st.why = "no navmesh", false;
        base.x = (int)std::floor(W.meshes[0].v.empty() ? 0.f : W.meshes[0].v[0].x / kCellWide) * 4096;
        base.y = (int)std::floor(W.meshes[0].v.empty() ? 0.f : W.meshes[0].v[0].y / kCellWide) * 4096;
        for (const Mesh& m : W.meshes)
            for (const P3& p : m.v)
                if (std::fabs(p.x - base.x) > 60000.f || std::fabs(p.y - base.y) > 60000.f)
                    return st.why = "navmeshes too far apart", false;
        G.resize(W.meshes.size());
        for (size_t i = 0; i < W.meshes.size(); ++i)
            Pin((int)i);
        Shape();
        Cluster();
        for (auto& c : clusters)
            if (!DoCluster(c))
                return false;
        for (size_t i = 0; i < W.meshes.size(); ++i)
            CutGround((int)i);
        for (size_t r = 0; r < regions.size(); ++r)
            Fill((int)r);
        Join();
        Prune();
        return Emit(out);
    }

    // ---- for the picture and the tests
    struct Gen  // a triangle made here
    {
        int mesh;
        int v[3];        // into verts
        int nb[3];       // another Gen, or -1
        int old[3];      // a kept triangle of the same navmesh across the edge (its number), or -1
        int portal[3];   // the old edge-extra across it, or -1
        int rank;        // which height wins where two meet: a floor, a door, a stair, the ground
        int keep;        // the old number this one must have, or -1
        uint32_t flags;
        int door;        // the piece, or -1
        bool ground;
        bool gone = false;
        int num = -1;
    };
    struct GV
    {
        IPt q;
        float z;
        int old;  // the navmesh's own vertex, or -1
    };
    std::vector<Gen> gens;
    std::vector<GV> verts;

  private:
    struct Box
    {
        float cx, cy, hx, hy, c, s, z0, z1;  // turned as its piece: world x = cx + lx c + ly s, y = cy - lx s + ly c
    };
    struct Solid
    {
        int piece;
        bool walks = false, flat = false;
        std::vector<Box> box;
        std::vector<Box> cut;  // Fallout 4's own NAVCUT boxes (Havok layer 49): the ground's hole under a prefab, a fence's line
        int turn = 0;          // its yaw, half degrees, a quarter turn apart alike
        float wide = 0;
        std::vector<P3> walk;  // three a triangle, world
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
        void Add(float x, float y, float z)
        {
            x0 = std::min(x0, x), y0 = std::min(y0, y), z0 = std::min(z0, z);
            x1 = std::max(x1, x), y1 = std::max(y1, y), z1 = std::max(z1, z);
        }
    };
    enum Kind : uint8_t
    {
        kGround,
        kFlat,
        kSlope,
        kDoorway,
    };
    struct Spot  // a surface in a square
    {
        float z;
        int next;
        int src;     // the ground: its triangle; else the solid
        int mesh;    // the navmesh it is (or will be) part of
        int region;  // its region; the ground: -1
        int door;    // the solid whose leaf covers it, or -1
        Kind kind;
        bool bad;
    };
    struct Grid
    {
        std::vector<int> solids;
        float ox, oy, c, s;  // the grid's corner and turn
        int nx, ny;
        std::vector<int> head;
        std::vector<Spot> spot;
        void World(float lx, float ly, float& x, float& y) const { x = ox + lx * c + ly * s, y = oy - lx * s + ly * c; }
        void Local(float x, float y, float& lx, float& ly) const
        {
            const float dx = x - ox, dy = y - oy;
            lx = dx * c - dy * s, ly = dx * s + dy * c;
        }
    };
    struct Seg
    {
        IPt a, b;
        float za, zb;
        int other;  // the region across it, kGroundOf less the navmesh for the ground, or -1
    };
    struct Region
    {
        int grid, mesh, door, rank, solid;
        std::vector<int> spots;
        std::vector<Seg> segs;
    };
    struct GroundCut
    {
        std::vector<Seg> segs;
        std::vector<char> pinned;
        std::vector<char> hit;  // triangles the grids say are (partly) no ground any more, or that are cut
    };
    static const int kGroundOf = -10;

    World W;
    const Shapes& S;
    IPt base{0, 0};
    std::vector<Solid> solids;
    std::vector<std::vector<int>> clusters;
    std::vector<Grid> grids;
    std::vector<Region> regions;
    std::vector<GroundCut> G;
    std::map<std::pair<IPt, IPt>, std::vector<IPt>> between;  // points the ground's cut put on a shared edge

    IPt Q(float x, float y) const { return {(int)std::lround((x - base.x) * kUnit), (int)std::lround((y - base.y) * kUnit)}; }
    static float Cross(const P3& a, const P3& b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); }

    void Pin(int mi)
    {
        const Mesh& m = W.meshes[mi];
        G[mi].pinned.assign(m.t.size(), 0), G[mi].hit.assign(m.t.size(), 0);
        for (const auto* l : {&m.closed, &m.teleport})
            for (const DoorTri& d : *l)
                if (d.tri < m.t.size())
                    G[mi].pinned[d.tri] = 1;
        for (size_t t = 0; t < m.t.size(); ++t)
            if (m.t[t].flags & (kFlagRemoved | kFlagClosedDoor))
                G[mi].pinned[t] = 1;
    }

    // the pieces' shapes in the world
    void Shape()
    {
        for (size_t i = 0; i < W.pieces.size(); ++i)
        {
            const Piece& p = W.pieces[i];
            if (S.soft.count(p.base))
                continue;
            Solid o;
            o.piece = (int)i;
            const float c = std::cos(p.yaw), s = std::sin(p.yaw);
            auto at = [&](float lx, float ly, float lz) { return P3{p.x + lx * c + ly * s, p.y - lx * s + ly * c, p.z + lz}; };
            o.turn = ((int)std::lround(p.yaw * 114.59156f) % 180 + 180) % 180;
            float ext[4] = {1e9f, 1e9f, -1e9f, -1e9f};
            auto boxes = [&](const std::map<uint32_t, std::vector<float>>& from, std::vector<Box>& to) {
                auto b = from.find(p.base);
                if (b == from.end())
                    return;
                for (size_t k = 0; k + 6 <= b->second.size(); k += 6)
                {
                    const float* f = &b->second[k];
                    const P3 q = at((f[0] + f[3]) / 2, (f[1] + f[4]) / 2, 0);
                    to.push_back({q.x, q.y, (f[3] - f[0]) / 2, (f[4] - f[1]) / 2, c, s, p.z + f[2], p.z + f[5]});
                    ext[0] = std::min(ext[0], f[0]), ext[1] = std::min(ext[1], f[1]), ext[2] = std::max(ext[2], f[3]),
                    ext[3] = std::max(ext[3], f[4]);
                    for (int n = 0; n < 8; ++n)
                    {
                        const P3 e = at(f[n & 1 ? 3 : 0], f[n & 2 ? 4 : 1], f[n & 4 ? 5 : 2]);
                        o.Add(e.x, e.y, e.z);
                    }
                }
            };
            boxes(S.boxes, o.box);
            if (!p.door)
                boxes(S.cut, o.cut);
            o.wide = ext[2] - ext[0] + ext[3] - ext[1];
            auto w = p.door ? S.walk.end() : S.walk.find(p.base);
            if (w != S.walk.end())
            {
                float lo = 1e9f, hi = -1e9f;
                for (size_t k = 0; k + 3 <= w->second.size(); k += 3)
                {
                    const P3 q = at(w->second[k], w->second[k + 1], w->second[k + 2]);
                    o.walk.push_back(q), o.Add(q.x, q.y, q.z);
                    lo = std::min(lo, q.z), hi = std::max(hi, q.z);
                }
                o.walks = true, o.flat = hi - lo < 20.f;
            }
            if (!o.walks && !p.door && o.z1 - o.z0 < kStep)
                continue;
            if (!o.box.empty() || !o.cut.empty() || o.walks)
                solids.push_back(o);
        }
    }

    void Cluster()
    {
        std::vector<int> up(solids.size());
        for (size_t i = 0; i < up.size(); ++i)
            up[i] = (int)i;
        auto find = [&](int a) {
            while (up[a] != a)
                a = up[a] = up[up[a]];
            return a;
        };
        for (size_t i = 0; i < solids.size(); ++i)
            for (size_t j = i + 1; j < solids.size(); ++j)
            {
                const Solid &a = solids[i], &b = solids[j];
                const int d = std::abs(a.turn - b.turn), kNear = std::min(d, 180 - d) <= 2 ? navb::kNear : a.walks || b.walks ? 8 : -1;
                if (kNear < 0)
                    continue;  // turned another way, and neither is walked on: each cuts the ground by itself
                if (a.x0 - kNear < b.x1 && b.x0 - kNear < a.x1 && a.y0 - kNear < b.y1 && b.y0 - kNear < a.y1)
                    up[find((int)i)] = find((int)j);
            }
        std::map<int, std::vector<int>> by;
        for (size_t i = 0; i < solids.size(); ++i)
            by[find((int)i)].push_back((int)i);
        for (auto& k : by)
            clusters.push_back(k.second);
        st.clusters = (int)clusters.size();
    }

    template <class Fn>
    static void Cells(const Grid& g, float x0, float y0, float x1, float y1, Fn&& fn)
    {
        const int i0 = std::max(0, (int)std::floor(x0 / kCell)), i1 = std::min(g.nx - 1, (int)std::floor(x1 / kCell));
        const int j0 = std::max(0, (int)std::floor(y0 / kCell)), j1 = std::min(g.ny - 1, (int)std::floor(y1 / kCell));
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i)
                fn(j * g.nx + i, (i + 0.5f) * kCell, (j + 0.5f) * kCell);
    }
    // the squares whose middle is in a triangle (or within `out` of it), with its height there
    template <class Fn>
    static void InTriangle(const Grid& g, const P3 w[3], float out, Fn&& fn)
    {
        P3 l[3];
        for (int k = 0; k < 3; ++k)
            g.Local(w[k].x, w[k].y, l[k].x, l[k].y), l[k].z = w[k].z;
        float a = Cross(l[0], l[1], l[2].x, l[2].y);
        if (std::fabs(a) < 1e-3f)
            return;
        if (a < 0)
            std::swap(l[1], l[2]), a = -a;
        float len[3];
        for (int k = 0; k < 3; ++k)
            len[k] = std::hypot(l[(k + 1) % 3].x - l[k].x, l[(k + 1) % 3].y - l[k].y);
        const float lo = std::min({l[0].z, l[1].z, l[2].z}), hi = std::max({l[0].z, l[1].z, l[2].z});
        Cells(g, std::min({l[0].x, l[1].x, l[2].x}) - out, std::min({l[0].y, l[1].y, l[2].y}) - out,
              std::max({l[0].x, l[1].x, l[2].x}) + out, std::max({l[0].y, l[1].y, l[2].y}) + out, [&](int cell, float x, float y) {
                  float e[3];
                  for (int k = 0; k < 3; ++k)
                      if ((e[k] = Cross(l[k], l[(k + 1) % 3], x, y)) < -out * len[k])
                          return;
                  const float z = (e[1] * l[0].z + e[2] * l[1].z + e[0] * l[2].z) / a;
                  fn(cell, std::min(hi, std::max(lo, z)));
              });
    }
    template <class Fn>
    static void InBox(const Grid& g, const Box& b, float px, float py, Fn&& fn)
    {
        float cx, cy;
        g.Local(b.cx, b.cy, cx, cy);
        // the box's axes in the grid
        const float c = b.c * g.c + b.s * g.s, s = b.s * g.c - b.c * g.s;
        const float hx = b.hx + px, hy = b.hy + py;
        const float ex = std::fabs(hx * c) + std::fabs(hy * s), ey = std::fabs(hx * s) + std::fabs(hy * c);
        Cells(g, cx - ex, cy - ey, cx + ex, cy + ey, [&](int cell, float x, float y) {
            const float dx = x - cx, dy = y - cy;
            if (std::fabs(dx * c - dy * s) <= hx && std::fabs(dx * s + dy * c) <= hy)
                fn(cell);
        });
    }

    bool DoCluster(const std::vector<int>& members)
    {
        grids.emplace_back();
        const int gi = (int)grids.size() - 1;
        Grid& g = grids[gi];
        g.solids = members;
        // turned as most of it, floors counting for more; its lines on a piece's edges (they are 256 wide)
        int best = members[0];
        {
            std::map<int, float> weight;
            float top = -1;
            for (int i : members)
            {
                const Solid& o = solids[i];
                float& w = weight[o.turn];
                w += o.wide * (o.walks ? 2.f : 1.f);
                if (w > top)
                    top = w, best = i;
            }
        }
        const Piece& bp = W.pieces[solids[best].piece];
        g.c = std::cos(bp.yaw), g.s = std::sin(bp.yaw), g.ox = bp.x, g.oy = bp.y;
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (int i : members)
            for (int k = 0; k < 4; ++k)
            {
                float lx, ly;
                g.Local(k & 1 ? solids[i].x1 : solids[i].x0, k & 2 ? solids[i].y1 : solids[i].y0, lx, ly);
                x0 = std::min(x0, lx), y0 = std::min(y0, ly), x1 = std::max(x1, lx), y1 = std::max(y1, ly);
            }
        const int i0 = (int)std::floor(x0 / kCell) - 5, j0 = (int)std::floor(y0 / kCell) - 5;
        g.nx = (int)std::ceil(x1 / kCell) + 5 - i0, g.ny = (int)std::ceil(y1 / kCell) + 5 - j0;
        g.World(i0 * kCell, j0 * kCell, x0, y0);
        g.ox = x0, g.oy = y0;
        if ((int64_t)g.nx * g.ny > 4000000)
            return st.why = "a cluster too wide", false;
        g.head.assign((size_t)g.nx * g.ny, -1);
        st.squares += g.nx * g.ny;
        Surfaces(g);
        Blocked(g);
        Regions(gi);
        Outlines(gi);
        return true;
    }

    void Surfaces(Grid& g)
    {
        // the ground
        for (size_t mi = 0; mi < W.meshes.size(); ++mi)
        {
            const Mesh& m = W.meshes[mi];
            for (size_t t = 0; t < m.t.size(); ++t)
            {
                if (m.t[t].flags & kFlagRemoved)
                    continue;
                const P3 w[3] = {m.v[m.t[t].v[0]], m.v[m.t[t].v[1]], m.v[m.t[t].v[2]]};
                InTriangle(g, w, 0.f, [&](int cell, float z) {
                    for (int k = g.head[cell]; k >= 0; k = g.spot[k].next)
                        if (g.spot[k].mesh == (int)mi && std::fabs(g.spot[k].z - z) < 1.f)
                            return;
                    g.spot.push_back({z, g.head[cell], (int)t, (int)mi, -1, -1, kGround, false});
                    g.head[cell] = (int)g.spot.size() - 1;
                });
            }
        }
        // whose navmesh a floor joins: its world cell's, the one with the most ground here
        std::map<std::pair<int, int>, int> owner;
        {
            std::vector<int> n(W.meshes.size(), 0);
            for (const Spot& s : g.spot)
                ++n[s.mesh];
            for (int pass = 0; pass < 2; ++pass)
                for (size_t i = 0; i < W.meshes.size(); ++i)
                {
                    const std::pair<int, int> at(W.meshes[i].gx, W.meshes[i].gy);
                    auto f = owner.find(at);
                    if (f == owner.end())
                        owner[at] = (int)i;
                    else if (n[i] > n[f->second] || (n[i] == n[f->second] && W.meshes[i].t.size() > W.meshes[f->second].t.size()))
                        f->second = (int)i;
                }
        }
        const bool inside = W.meshes[0].interior;
        for (int si : g.solids)
        {
            const Solid& o = solids[si];
            for (size_t k = 0; k + 3 <= o.walk.size(); k += 3)
                InTriangle(g, &o.walk[k], 6.f, [&](int cell, float z) {
                    const Kind kind = o.flat ? kFlat : kSlope;
                    for (int q = g.head[cell]; q >= 0; q = g.spot[q].next)
                    {
                        Spot& s = g.spot[q];
                        if (s.kind == kGround || std::fabs(s.z - z) > (s.src == si ? 8.f : kSame))
                            continue;
                        if (s.kind == kFlat && kind == kSlope)
                            return;
                        if (s.kind != kind || z > s.z)
                            s.z = z, s.kind = kind, s.src = si;
                        return;
                    }
                    float x, y;
                    g.World((cell % g.nx + 0.5f) * kCell, (cell / g.nx + 0.5f) * kCell, x, y);
                    auto f = inside ? owner.begin() : owner.find({(int)std::floor(x / kCellWide), (int)std::floor(y / kCellWide)});
                    if (f == owner.end())
                        return;
                    g.spot.push_back({z, g.head[cell], si, f->second, -1, -1, kind, false});
                    g.head[cell] = (int)g.spot.size() - 1;
                });
        }
    }

    void Blocked(Grid& g)
    {
        std::vector<char> mine(solids.size(), 0);
        for (int si : g.solids)
            mine[si] = 1;
        // the ground's navmesh hangs over the ground, 12 units and more (kSunk): a bed 37 high measured 26 from it, was one to
        // step over, and people stood against it all morning. A piece's height over the ground is taken from its own foot
        auto block = [&](int si, const Box& b, float pad, bool own, bool ground, bool floors, float foot) {
            InBox(g, b, pad, pad, [&](int cell) {
                for (int k = g.head[cell]; k >= 0; k = g.spot[k].next)
                {
                    Spot& s = g.spot[k];
                    const bool self = s.kind != kGround && s.src == si;
                    if (self ? !own : s.kind == kGround ? !ground : !floors)
                        continue;
                    const float z = s.kind == kGround && foot < s.z && s.z - foot <= kSunk ? foot : s.z;
                    if (b.z1 > z + (self ? kTall : kStep) && b.z0 < s.z + kHead)
                        s.bad = true;
                }
            });
        };
        for (int si = 0; si < (int)solids.size(); ++si)
        {
            const Solid& o = solids[si];
            if (W.pieces[o.piece].door || Outside(g, o))
                continue;
            // (another cluster's piece cuts the ground in its own grid; here only the floors it reaches into)
            // Fallout 4's cut boxes stand in for the collision, but not on floors where the piece is itself walked on: a
            // prefab's covers its whole ground, neighbours' floors begin at its edge
            const bool cut = !o.cut.empty();
            float foot = 1e9f;
            for (const Box& b : o.box)
                foot = o.walks ? foot : std::min(foot, b.z0);
            for (const Box& b : o.box)
                block(si, b, kPad, true, mine[si] && (!cut || o.walks), !cut || o.walks, foot);
            for (const Box& b : o.cut)
                block(si, b, o.walks ? 0.f : kPad, false, mine[si], !o.walks, foot);
        }
        // a door's leaf: a strip across the doorway (what the frame covers stays covered)
        for (int si : g.solids)
        {
            const Solid& o = solids[si];
            if (!W.pieces[o.piece].door)
                continue;
            for (const Box& b : o.box)
            {
                const bool wide = b.hx >= b.hy;
                InBox(g, b, wide ? 2.f : 12.f - std::min(10.f, b.hx), wide ? 12.f - std::min(10.f, b.hy) : 2.f, [&](int cell) {
                    for (int k = g.head[cell]; k >= 0; k = g.spot[k].next)
                    {
                        Spot& s = g.spot[k];
                        if (!s.bad && s.door < 0 && b.z1 > s.z + kStep && b.z0 < s.z + kHead)
                            s.door = si;
                    }
                });
            }
        }
        // one surface close over another
        for (int cell = 0; cell < g.nx * g.ny; ++cell)
            for (int a = g.head[cell]; a >= 0; a = g.spot[a].next)
                for (int b = g.head[cell]; b >= 0; b = g.spot[b].next)
                {
                    Spot &lo = g.spot[a], &hi = g.spot[b];
                    if (a == b || (lo.kind == kGround && hi.kind == kGround))
                        continue;
                    if (hi.kind == kGround && hi.z > lo.z && hi.z - lo.z <= kSunk)
                        hi.bad = true;  // (what is really there is the floor)
                    else if (std::fabs(hi.z - lo.z) <= kSame)
                    {
                        if (lo.kind == kGround)
                            lo.bad = true;  // the floor lies on it
                        else if (hi.kind == kGround)
                            hi.bad = true;
                    }
                    else if (hi.z > lo.z && hi.z - lo.z < kHead)
                        lo.bad = true;
                }
        for (Spot& s : g.spot)
            if (s.door >= 0 && !s.bad)
                s.kind = kDoorway;
            else
                s.door = -1;
    }

    static bool Outside(const Grid& g, const Solid& o)
    {
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (int k = 0; k < 4; ++k)
        {
            float x, y;
            g.Local(k & 1 ? o.x1 : o.x0, k & 2 ? o.y1 : o.y0, x, y);
            x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
        }
        return x1 < 0 || y1 < 0 || x0 > g.nx * kCell || y0 > g.ny * kCell;
    }

    // the surface one steps onto in the next square, or -1; both would choose each other
    // (a step down from the ground's navmesh, which may hang over the ground, counts for less)
    static float Rise(bool aGround, float a, bool bGround, float b)
    {
        const float d = std::fabs(a - b);
        return aGround != bGround && (aGround ? a > b : b > a) ? d * (kStep / kSunk) : d;
    }
    int Best(const Grid& g, int k, int cell) const
    {
        int best = -1;
        float d = kStep;
        for (int q = g.head[cell]; q >= 0; q = g.spot[q].next)
        {
            const Spot &a = g.spot[k], &b = g.spot[q];
            const float r = Rise(a.kind == kGround, a.z, b.kind == kGround, b.z);
            if (!b.bad && r <= d)
                d = r, best = q;
        }
        return best;
    }
    int StepTo(const Grid& g, int k, int cell, int to) const
    {
        const int q = to < 0 ? -1 : Best(g, k, to);
        return q >= 0 && Best(g, q, cell) == k ? q : -1;
    }
    static int Next(const Grid& g, int cell, int dir)  // right, up, left, down
    {
        const int i = cell % g.nx, j = cell / g.nx;
        switch (dir)
        {
        case 0: return i + 1 < g.nx ? cell + 1 : -1;
        case 1: return j + 1 < g.ny ? cell + g.nx : -1;
        case 2: return i > 0 ? cell - 1 : -1;
        default: return j > 0 ? cell - g.nx : -1;
        }
    }

    void Regions(int gi)
    {
        Grid& g = grids[gi];
        std::vector<int> cellOf(g.spot.size(), -1), seen(g.head.size(), -1), mine(g.head.size(), -1);
        for (int c = 0; c < (int)g.head.size(); ++c)
            for (int k = g.head[c]; k >= 0; k = g.spot[k].next)
                cellOf[k] = c;
        for (int k0 = 0; k0 < (int)g.spot.size(); ++k0)
        {
            const Spot s0 = g.spot[k0];
            if (s0.bad || s0.kind == kGround || s0.region >= 0)
                continue;
            const int id = (int)regions.size();
            Region r;
            r.grid = gi, r.mesh = s0.mesh, r.door = s0.door, r.solid = s0.src;
            r.rank = s0.kind == kFlat ? 0 : s0.kind == kDoorway ? 1 : 2;
            std::vector<int>& q = r.spots;
            q.push_back(k0), g.spot[k0].region = id, seen[cellOf[k0]] = id, mine[cellOf[k0]] = k0;
            // a region never lies beside itself at another height, corners included: a stairwell's lower floor and the deck
            // over it are one piece with the stair between (24 Dec: their shared corners came out half way up)
            auto beside = [&](int cell, float z) {
                const int i = cell % g.nx, j = cell / g.nx;
                for (int y = std::max(0, j - 1); y <= std::min(g.ny - 1, j + 1); ++y)
                    for (int x = std::max(0, i - 1); x <= std::min(g.nx - 1, i + 1); ++x)
                        if (seen[y * g.nx + x] == id && std::fabs(g.spot[mine[y * g.nx + x]].z - z) > kStep)
                            return true;
                return false;
            };
            for (size_t n = 0; n < q.size(); ++n)
            {
                const int k = q[n], c = cellOf[k];
                for (int d = 0; d < 4; ++d)
                {
                    const int to = Next(g, c, d);
                    const int o = to >= 0 && seen[to] != id ? StepTo(g, k, c, to) : -1;
                    if (o < 0)
                        continue;
                    const Spot &a = g.spot[k], &b = g.spot[o];
                    if (b.region >= 0 || b.kind != a.kind || b.mesh != a.mesh || b.door != a.door ||
                        (a.kind == kFlat && std::fabs(a.z - b.z) > 6.f) || (a.kind == kSlope && a.src != b.src) ||
                        beside(to, b.z))
                        continue;
                    g.spot[o].region = id, seen[to] = id, mine[to] = o, q.push_back(o);
                }
            }
            if (q.size() < 6 && s0.kind != kDoorway)
            {
                for (int k : q)
                    g.spot[k].bad = true;  // too small to stand on
                r.spots.clear();
            }
            regions.push_back(r);
        }
        st.regions = (int)regions.size();
    }

    // The outline of a region, or of what is no ground any more in a navmesh: chains of square edges with one thing across
    // them, straightened. Both sides of a shared chain give the same line.
    struct Edge
    {
        int a, b;    // grid corners, what it belongs to on the left
        int other;   // as Seg::other
        float za, zb;
    };
    int Corner(const Grid& g, int cell, int k) const  // 0 low left, 1 low right, 2 up right, 3 up left
    {
        const int i = cell % g.nx + (k == 1 || k == 2), j = cell / g.nx + (k >= 2);
        return j * (g.nx + 1) + i;
    }

    void Outlines(int gi)
    {
        const Grid& g = grids[gi];
        std::vector<int> cellOf(g.spot.size(), -1);
        for (int c = 0; c < (int)g.head.size(); ++c)
            for (int k = g.head[c]; k >= 0; k = g.spot[k].next)
                cellOf[k] = c;
        auto who = [&](int k) { return g.spot[k].kind == kGround ? kGroundOf - g.spot[k].mesh : g.spot[k].region; };
        std::map<int, std::vector<Edge>> edges;
        // each surface's height at a corner: the mean of its own squares there
        std::unordered_map<int64_t, std::pair<float, int>> height;
        auto key = [&](int id, int corner) { return ((int64_t)(id + 100000) << 32) | (uint32_t)corner; };
        for (int k = 0; k < (int)g.spot.size(); ++k)
        {
            if (g.spot[k].bad)
            {
                if (g.spot[k].kind == kGround)
                    G[g.spot[k].mesh].hit[g.spot[k].src] = 1;
                continue;
            }
            const int c = cellOf[k], me = who(k);
            bool edge = false;
            for (int d = 0; d < 4; ++d)
            {
                const int to = Next(g, c, d);
                const int o = to >= 0 ? StepTo(g, k, c, to) : -1;
                int other = -1;
                if (o >= 0)
                {
                    other = who(o);
                    if (other == me)
                        continue;
                    if (g.spot[k].kind == kGround && g.spot[o].kind == kGround)
                        continue;  // two navmeshes' ground: their own business
                }
                else if (g.spot[k].kind == kGround)
                {
                    bool here = false;  // ground there too, but no place to stand
                    for (int q = to >= 0 ? g.head[to] : -1; q >= 0; q = g.spot[q].next)
                        here |= GroundSpot(g.spot[q]) && (g.spot[q].mesh == g.spot[k].mesh || g.spot[q].bad);
                    // (the neighbour's too, so that the line reaches the navmesh's edge)
                    if (!here)
                        continue;  // the navmesh ends there by itself
                }
                static const int from[4] = {1, 2, 3, 0}, till[4] = {2, 3, 0, 1};
                edges[me].push_back({Corner(g, c, from[d]), Corner(g, c, till[d]), other, 0, 0});
                edge = true;
            }
            (void)edge;
            for (int n = 0; n < 4; ++n)
            {
                auto& h = height[key(me, Corner(g, c, n))];
                h.first += g.spot[k].z, ++h.second;
            }
        }
        auto z = [&](int id, int corner) {
            auto f = height.find(key(id, corner));
            return f == height.end() ? 0.f : f->second.first / f->second.second;
        };
        // where a chain must stop: something else begins there on some side, or more than one line meets
        std::unordered_set<int> stop;
        std::map<int, std::vector<std::vector<Edge>>> loops;
        for (auto& e : edges)
            loops[e.first] = Loops(e.second);
        for (auto& l : loops)
            for (auto& loop : l.second)
                for (size_t i = 0; i < loop.size(); ++i)
                    if (loop[i].other != loop[(i + 1) % loop.size()].other || loop[i].b != loop[(i + 1) % loop.size()].a)
                        stop.insert(loop[i].b), stop.insert(loop[(i + 1) % loop.size()].a);
        for (auto& l : loops)
            for (auto& loop : l.second)
            {
                const int me = l.first;
                std::vector<Seg> segs;
                size_t first = 0;
                while (first < loop.size() && !stop.count(loop[first].a))
                    ++first;
                const bool closed = first == loop.size();
                if (closed)  // nothing stops it: from its lowest corner to the farthest and back
                {
                    first = 0;
                    for (size_t i = 1; i < loop.size(); ++i)
                        if (loop[i].a < loop[first].a)
                            first = i;
                }
                std::vector<int> run;
                int other = -1;
                auto flush = [&] {
                    if (run.size() >= 2)
                        Straight(g, me, other, run, z, segs);
                    run.clear();
                };
                size_t farthest = 0;
                if (closed)
                {
                    int bestD = -1;
                    for (size_t i = 0; i < loop.size(); ++i)
                    {
                        const int a = loop[(first + i) % loop.size()].a, b = loop[first].a, w = g.nx + 1;
                        const int d = std::abs(a % w - b % w) * 4096 / 4096 + std::abs(a / w - b / w);
                        if (d > bestD || (d == bestD && a < loop[(first + farthest) % loop.size()].a))
                            bestD = d, farthest = i;
                    }
                }
                for (size_t i = 0; i < loop.size(); ++i)
                {
                    const Edge& e = loop[(first + i) % loop.size()];
                    if (run.empty() || run.back() != e.a || stop.count(e.a) || (closed && i == farthest))
                        flush(), run.push_back(e.a), other = e.other;
                    run.push_back(e.b);
                }
                flush();
                std::vector<Seg>& to = me <= kGroundOf ? G[kGroundOf - me].segs : regions[me].segs;
                to.insert(to.end(), segs.begin(), segs.end());
            }
    }
    // a surface that is, or was, the ground (a door's strip on it is a region of its own, and ground in no other way)
    static bool GroundSpot(const Spot& s) { return s.kind == kGround || s.kind == kDoorway; }

    // edges to loops; where two lines touch at a corner, each turns left (a pinch is two loops)
    static std::vector<std::vector<Edge>> Loops(std::vector<Edge>& e)
    {
        std::unordered_map<int, std::vector<int>> from;
        for (size_t i = 0; i < e.size(); ++i)
            from[e[i].a].push_back((int)i);
        std::vector<char> used(e.size(), 0);
        std::vector<std::vector<Edge>> out;
        // open chains first (the ground's lines end where its navmesh does): from corners no edge comes to
        std::unordered_map<int, int> in;
        for (auto& x : e)
            ++in[x.b];
        std::vector<int> order;
        for (size_t i = 0; i < e.size(); ++i)
            if (!in.count(e[i].a))
                order.push_back((int)i);
        for (size_t i = 0; i < e.size(); ++i)
            order.push_back((int)i);
        for (int s : order)
        {
            if (used[s])
                continue;
            out.emplace_back();
            for (int i = s; i >= 0 && !used[i];)
            {
                used[i] = 1, out.back().push_back(e[i]);
                const int way = e[i].b - e[i].a;
                int next = -1, score = -1;
                for (int k : from[e[i].b])
                {
                    if (used[k])
                        continue;
                    const int turn = e[k].b - e[k].a;
                    // directions: +1 east, -1 west, else north or south; left of east is north
                    auto code = [](int d) { return d == 1 ? 0 : d > 1 ? 1 : d == -1 ? 2 : 3; };
                    const int rel = (code(turn) - code(way) + 4) % 4;  // 1 left, 0 on, 3 right
                    const int sc = rel == 1 ? 3 : rel == 0 ? 2 : 1;
                    if (sc > score)
                        score = sc, next = k;
                }
                i = next;
            }
        }
        return out;
    }

    template <class Z>
    void Straight(const Grid& g, int me, int other, std::vector<int> run, Z&& z, std::vector<Seg>& out)
    {
        const bool turn = run.front() > run.back() || (run.front() == run.back() && run[1] > run[run.size() - 2]);
        if (turn)
            std::reverse(run.begin(), run.end());
        // the shared line's heights: the lower-numbered side's (ground numbers are the lowest)
        const int ref = other == -1 ? me : std::min(me, other);
        const float tol = other == -1 ? 9.f : 3.f;
        const int w = g.nx + 1;
        auto at = [&](int i) { return P3{(run[i] % w) * kCell, (run[i] / w) * kCell, z(ref, run[i])}; };
        std::vector<int> keep{0};
        std::vector<std::pair<int, int>> todo{{0, (int)run.size() - 1}};
        while (!todo.empty())
        {
            const auto r = todo.back();
            todo.pop_back();
            const P3 a = at(r.first), b = at(r.second);
            const float dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
            float worst = 0;
            int m = -1;
            for (int i = r.first + 1; i < r.second; ++i)
            {
                const P3 p = at(i);
                const float t = len2 > 0 ? std::max(0.f, std::min(1.f, ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2)) : 0.f;
                const float d = std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy) / tol;
                const float h = std::fabs(p.z - a.z - t * (b.z - a.z)) / 14.f;
                if (std::max(d, h) > worst)
                    worst = std::max(d, h), m = i;
            }
            if (m >= 0 && worst > 1.f)
                todo.push_back({m, r.second}), todo.push_back({r.first, m});
            else
                keep.push_back(r.second);
        }
        for (size_t i = 0; i + 1 < keep.size(); ++i)
        {
            const int a = run[keep[i]], b = run[keep[i + 1]];
            float x, y;
            Seg s;
            g.World((a % w) * kCell, (a / w) * kCell, x, y), s.a = Q(x, y), s.za = z(me, a);
            g.World((b % w) * kCell, (b / w) * kCell, x, y), s.b = Q(x, y), s.zb = z(me, b);
            s.other = other;
            if (!(s.a == s.b))
                out.push_back(s);
        }
    }

    // is this point ground still? 1 yes, 0 no, -1 no grid knows
    int StillGround(int mi, float x, float y, float z) const
    {
        for (const Grid& g : grids)
        {
            float lx, ly;
            g.Local(x, y, lx, ly);
            const int i = (int)std::floor(lx / kCell), j = (int)std::floor(ly / kCell);
            if (i < 0 || j < 0 || i >= g.nx || j >= g.ny)
                continue;
            for (int k = g.head[(size_t)j * g.nx + i]; k >= 0; k = g.spot[k].next)
            {
                const Spot& s = g.spot[k];
                if (s.mesh != mi || std::fabs(s.z - z) > 40.f)
                    continue;
                if (s.kind == kGround)
                {
                    if (s.bad)
                        return 0;
                    // (another grid may lie over this one too: ground only if it is in all)
                    goto next;
                }
                if (s.kind == kDoorway && !s.bad)
                    return 0;
            }
        next:;
        }
        return 1;
    }

    void CutGround(int mi)
    {
        const Mesh& m = W.meshes[mi];
        GroundCut& c = G[mi];
        if (c.segs.empty() && std::find(c.hit.begin(), c.hit.end(), 1) == c.hit.end())
            return;
        std::vector<IPt> q(m.v.size());
        for (size_t i = 0; i < q.size(); ++i)
            q[i] = Q(m.v[i].x, m.v[i].y);
        for (size_t t = 0; t < m.t.size(); ++t)
        {
            if (c.pinned[t])
            {
                c.hit[t] = 0;
                continue;
            }
            const uint16_t* v = m.t[t].v;
            if (Orient(q[v[0]], q[v[1]], q[v[2]]) == 0)
            {
                c.hit[t] = 0;
                continue;
            }
            const P3 mid{(m.v[v[0]].x + m.v[v[1]].x + m.v[v[2]].x) / 3, (m.v[v[0]].y + m.v[v[1]].y + m.v[v[2]].y) / 3,
                         (m.v[v[0]].z + m.v[v[1]].z + m.v[v[2]].z) / 3};
            if (!c.hit[t] && !StillGround(mi, mid.x, mid.y, mid.z))
                c.hit[t] = 1;
            for (size_t s = 0; s < c.segs.size() && !c.hit[t]; ++s)
                if (Meets(c.segs[s].a, c.segs[s].b, q[v[0]], q[v[1]], q[v[2]]))
                    c.hit[t] = 1;
        }
        std::vector<int> hit;
        for (size_t t = 0; t < m.t.size(); ++t)
            if (c.hit[t])
                hit.push_back((int)t);
        if (hit.empty())
            return;
        st.cut += (int)hit.size();
        IPt lo = q[m.t[hit[0]].v[0]], hi = lo;
        for (int t : hit)
            for (int k = 0; k < 3; ++k)
                lo.x = std::min(lo.x, q[m.t[t].v[k]].x), lo.y = std::min(lo.y, q[m.t[t].v[k]].y),
                hi.x = std::max(hi.x, q[m.t[t].v[k]].x), hi.y = std::max(hi.y, q[m.t[t].v[k]].y);
        for (const Seg& s : c.segs)
            for (IPt p : {s.a, s.b})
                lo.x = std::min(lo.x, p.x), lo.y = std::min(lo.y, p.y), hi.x = std::max(hi.x, p.x), hi.y = std::max(hi.y, p.y);
        Cdt d(lo, hi);
        std::vector<int> old(3, -1);  // the navmesh's vertex at each point
        auto add = [&](IPt p) {
            const int i = d.Add(p);
            return old.resize(d.p.size(), -1), i;
        };
        for (int t : hit)
            for (int k = 0; k < 3; ++k)
            {
                const int i = add(q[m.t[t].v[k]]);
                if (old[i] < 0)
                    old[i] = m.t[t].v[k];
            }
        // the edges to what stays, to other navmeshes, and the navmesh's own end
        struct Rim
        {
            int t, e;
        };
        std::vector<Rim> rim;
        for (int t : hit)
            for (int e = 0; e < 3; ++e)
            {
                const NTri& tr = m.t[t];
                if (!(tr.flags >> e & 1) && tr.n[e] != kNo && tr.n[e] < m.t.size() && c.hit[tr.n[e]])
                    continue;
                rim.push_back({t, e});
                d.Constrain(add(q[tr.v[e]]), add(q[tr.v[(e + 1) % 3]]), (int)rim.size());
            }
        const int nRim = (int)rim.size();
        for (size_t s = 0; s < c.segs.size(); ++s)
        {
            const int a = add(c.segs[s].a), b = add(c.segs[s].b);
            d.Constrain(a, b, nRim + 1 + (int)s);
        }
        // An outline that runs off the navmesh's own edge stops up to a square short of it. Left so, a crack a few units wide
        // led through every wall that stands across such an edge, in a triangle hundreds of units long: the engine measures only
        // the edges it crosses, and people stood against the wall (Spring Mountain, 24 Dec). Loose ends go on to that edge, and
        // a little over it, so that the two get a point where they cross.
        std::map<IPt, int> ends;
        for (const Seg& s : c.segs)
            ++ends[s.a], ++ends[s.b];
        int tagNo = nRim + (int)c.segs.size();
        for (const auto& en : ends)
        {
            if (en.second != 1)
                continue;
            double best = kLoose * kUnit;
            IPt to{};
            for (const Rim& r : rim)
            {
                const NTri& tr = m.t[r.t];
                if (!(tr.flags >> r.e & 1) && tr.n[r.e] != kNo)
                    continue;  // (its neighbour is whole: nothing stands across this one)
                const IPt &a = q[tr.v[r.e]], &b = q[tr.v[(r.e + 1) % 3]], &p = en.first;
                const double dx = (double)b.x - a.x, dy = (double)b.y - a.y, l = std::hypot(dx, dy);
                const double on = l > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / l : -1, off = l > 0 ? std::fabs((double)Orient(a, b, p)) / l : 1e18;
                if (on < 0 || on > l || off < 0.5 || off >= best)
                    continue;
                best = off;
                const double fx = a.x + dx * on / l, fy = a.y + dy * on / l, k = (off + 2.0 * kUnit) / off;
                to = {(int)std::lround(p.x + (fx - p.x) * k), (int)std::lround(p.y + (fy - p.y) * k)};
            }
            if (best < kLoose * kUnit)
                d.Constrain(add(en.first), add(to), ++tagNo), ++st.closed;
        }
        old.resize(d.p.size(), -1);
        st.trouble += d.trouble;
        // which old triangle each new one lies in: a coarse grid of them
        std::unordered_map<int64_t, std::vector<int>> bins;
        const int bin = 128 * kUnit;
        auto binOf = [&](int v) { return (int)std::floor((double)v / bin); };
        for (int t : hit)
        {
            const IPt &a = q[m.t[t].v[0]], &b = q[m.t[t].v[1]], &e = q[m.t[t].v[2]];
            for (int i = binOf(std::min({a.x, b.x, e.x})); i <= binOf(std::max({a.x, b.x, e.x})); ++i)
                for (int j = binOf(std::min({a.y, b.y, e.y})); j <= binOf(std::max({a.y, b.y, e.y})); ++j)
                    bins[((int64_t)i << 32) ^ (uint32_t)j].push_back(t);
        }
        auto holds = [&](IPt p, double loose, float* z) {  // loose: so many units outside it still count
            auto f = bins.find(((int64_t)binOf(p.x) << 32) ^ (uint32_t)binOf(p.y));
            int best = -1;
            double worst = -loose * kUnit;
            if (f != bins.end())
                for (int t : f->second)
                {
                    const uint16_t* v = m.t[t].v;
                    const double a = (double)Orient(q[v[0]], q[v[1]], q[v[2]]), sg = a > 0 ? 1 : -1;
                    double o[3], in = 1e18;
                    for (int k = 0; k < 3; ++k)
                    {
                        const IPt &u = q[v[k]], &w = q[v[(k + 1) % 3]];
                        o[k] = (double)Orient(u, w, p);
                        in = std::min(in, sg * o[k] / std::max(1.0, std::hypot((double)w.x - u.x, (double)w.y - u.y)));
                    }
                    if (in >= worst && (best < 0 || in > worst))
                    {
                        best = t, worst = in;
                        if (z)
                            *z = (float)((o[1] * m.v[v[0]].z + o[2] * m.v[v[1]].z + o[0] * m.v[v[2]].z) / a);
                    }
                }
            return best;
        };
        // parts between the kept edges: ground or not, by what the grids say over their triangles
        const int nt = (int)d.t.size();
        std::vector<int> src(nt, -1), part(nt, -1);
        std::vector<double> yes, no;
        // An outline that runs off the navmesh's own edge stops up to a square short of it. A gap that narrow parts too: a
        // short side between two corners, or a triangle whose corner nearly touches the kept edge across from it, however
        // long its other sides (24 Dec: a stall at a slanting edge of the ground, open by 6 units, was outvoted as ground).
        // What still leaks (outlines end farther apart where the ground's own edge cuts between them) goes triangle by triangle:
        // one that lies on blocked squares alone is no ground, whatever its part is, if it is wider than an outline is exact.
        const double kGap = 13.0 * kUnit, kTight = 26.0 * kUnit, kSliver = 6.0 * kUnit;
        std::vector<char> solid(nt, 0);
        auto tight = [&](const Cdt::T& tr) {
            for (int e = 0; e < 3; ++e)
            {
                if (!tr.tag[e] || tr.v[0] <= 2 || tr.v[1] <= 2 || tr.v[2] <= 2)
                    continue;
                const IPt &a = d.p[tr.v[e]], &b = d.p[tr.v[(e + 1) % 3]], &p = d.p[tr.v[(e + 2) % 3]];
                const double dx = (double)b.x - a.x, dy = (double)b.y - a.y, l2 = dx * dx + dy * dy;
                const double on = ((double)p.x - a.x) * dx + ((double)p.y - a.y) * dy;
                if (on > 0 && on < l2 && std::fabs((double)Orient(a, b, p)) < kTight * std::sqrt(l2))
                    return true;
            }
            return false;
        };
        for (int f = 0; f < nt; ++f)
        {
            if (part[f] >= 0)
                continue;
            const int id = (int)yes.size();
            yes.push_back(0), no.push_back(0);
            std::vector<int> todo{f};
            part[f] = id;
            while (!todo.empty())
            {
                const int k = todo.back();
                todo.pop_back();
                const Cdt::T& tr = d.t[k];
                if (tr.v[0] > 2 && tr.v[1] > 2 && tr.v[2] > 2)
                {
                    const IPt &a = d.p[tr.v[0]], &b = d.p[tr.v[1]], &e = d.p[tr.v[2]];
                    const IPt mid{(int)(((int64_t)a.x + b.x + e.x) / 3), (int)(((int64_t)a.y + b.y + e.y) / 3)};
                    float z = 0;
                    // (inside or outside for good: the navmesh's edge is a kept edge; half a unit is the rounding. Taken 4 units
                    // wide, a floor over the border of two cells grew a strip past it, and the two sides never met: 24 Dec)
                    src[k] = holds(mid, 0.5, &z);
                    if (src[k] >= 0)
                    {
                        const double area = (double)Orient(a, b, e);
                        int bad = 0;
                        for (int n = 0; n < 4; ++n)
                        {
                            const IPt& o = n ? d.p[tr.v[n - 1]] : mid;
                            const float x = base.x + (mid.x * 0.6f + o.x * 0.4f) / kUnit, y = base.y + (mid.y * 0.6f + o.y * 0.4f) / kUnit;
                            const bool ground = StillGround(mi, x, y, z) != 0;
                            (ground ? yes : no)[id] += area / 4, bad += !ground;
                        }
                        const double longest = std::max({std::hypot((double)a.x - b.x, (double)a.y - b.y),
                                                         std::hypot((double)b.x - e.x, (double)b.y - e.y),
                                                         std::hypot((double)e.x - a.x, (double)e.y - a.y)});
                        solid[k] = bad == 4 && std::fabs(area) > kSliver * longest;
                    }
                }
                if (tight(tr))
                    continue;
                for (int e = 0; e < 3; ++e)
                    if (!tr.tag[e] && tr.n[e] >= 0 && part[tr.n[e]] < 0 && !tight(d.t[tr.n[e]]) &&
                        std::hypot((double)d.p[tr.v[e]].x - d.p[tr.v[(e + 1) % 3]].x, (double)d.p[tr.v[e]].y - d.p[tr.v[(e + 1) % 3]].y) > kGap)
                        part[tr.n[e]] = id, todo.push_back(tr.n[e]);
            }
        }
        // the triangles that stay, and their corners
        std::vector<int> gen(nt, -1), vert(d.p.size(), -1);
        const int g0 = (int)gens.size();
        for (int f = 0; f < nt; ++f)
        {
            if (src[f] < 0 || yes[part[f]] <= no[part[f]] || solid[f])
                continue;
            Gen n;
            n.mesh = mi, n.rank = 3, n.keep = -1, n.door = -1, n.ground = true;
            n.flags = m.t[src[f]].flags & 0xF50u;  // what the ground there is (preferred, water, found), not its edges
            for (int k = 0; k < 3; ++k)
            {
                const int v = d.t[f].v[k];
                if (vert[v] < 0)
                {
                    float z = 0;
                    if (old[v] >= 0)
                        z = m.v[old[v]].z;
                    else if (holds(d.p[v], 4.0, &z) < 0)
                        z = m.v[m.t[src[f]].v[0]].z;
                    vert[v] = (int)verts.size();
                    verts.push_back({d.p[v], z, old[v]});
                }
                n.v[k] = vert[v], n.nb[k] = n.old[k] = n.portal[k] = -1;
            }
            gen[f] = (int)gens.size();
            gens.push_back(n);
        }
        std::vector<std::pair<double, std::pair<int, int>>> longest(nRim, {0, {-1, -1}});
        for (int f = 0; f < nt; ++f)
        {
            if (gen[f] < 0)
                continue;
            for (int e = 0; e < 3; ++e)
            {
                const int o = d.t[f].n[e], tag = d.t[f].tag[e];
                if (o >= 0 && gen[o] >= 0 && (tag == 0 || tag > nRim))
                    gens[gen[f]].nb[e] = gen[o];
                if (tag > 0 && tag <= nRim)
                {
                    const IPt &a = d.p[d.t[f].v[e]], &b = d.p[d.t[f].v[(e + 1) % 3]];
                    const double len = std::hypot((double)a.x - b.x, (double)a.y - b.y);
                    if (len > longest[tag - 1].first)
                        longest[tag - 1] = {len, {gen[f], e}};
                }
            }
        }
        for (int r = 0; r < nRim; ++r)
        {
            const NTri& tr = m.t[rim[r].t];
            const int e = rim[r].e, to = tr.n[e], f = longest[r].second.first, fe = longest[r].second.second;
            const bool portal = tr.flags >> e & 1;
            if (to == kNo)
                continue;
            if (f < 0)
            {
                st.lostPortals += portal;
                continue;
            }
            if (!portal)
                gens[f].old[fe] = to;
            else if (gens[f].keep < 0 || gens[f].keep == rim[r].t)
                gens[f].keep = rim[r].t, gens[f].portal[fe] = to;
            else
                ++st.lostPortals;  // it is another portal's triangle already
        }
        for (int k = g0, seen = 0; k < (int)gens.size(); ++k, ++seen)  // one number, one triangle
            for (int o = g0; gens[k].keep >= 0 && o < k; ++o)
                if (gens[o].keep == gens[k].keep)
                {
                    for (int e = 0; e < 3; ++e)
                        st.lostPortals += gens[k].portal[e] >= 0, gens[k].portal[e] = -1;
                    gens[k].keep = -1;
                }
        // the points this put on the regions' edges
        for (size_t s = 0; s < c.segs.size(); ++s)
        {
            if (c.segs[s].other < 0)
                continue;
            std::vector<IPt>& l = between[Pair(c.segs[s].a, c.segs[s].b)];
            for (int f = 0; f < nt; ++f)
                for (int e = 0; e < 3; ++e)
                    if (d.t[f].tag[e] == nRim + 1 + (int)s)
                        for (int v : {d.t[f].v[e], d.t[f].v[(e + 1) % 3]})
                            if (!(d.p[v] == c.segs[s].a) && !(d.p[v] == c.segs[s].b))
                                l.push_back(d.p[v]);
        }
    }
    static std::pair<IPt, IPt> Pair(IPt a, IPt b) { return a < b ? std::make_pair(a, b) : std::make_pair(b, a); }

    // does the line a-b touch the triangle?
    static bool Meets(IPt a, IPt b, IPt u, IPt v, IPt w)
    {
        if (std::max(a.x, b.x) < std::min({u.x, v.x, w.x}) || std::min(a.x, b.x) > std::max({u.x, v.x, w.x}) ||
            std::max(a.y, b.y) < std::min({u.y, v.y, w.y}) || std::min(a.y, b.y) > std::max({u.y, v.y, w.y}))
            return false;
        if (Orient(u, v, w) < 0)
            std::swap(v, w);
        const IPt t[3] = {u, v, w};
        for (int k = 0; k < 3; ++k)
            if (Orient(t[k], t[(k + 1) % 3], a) < 0 && Orient(t[k], t[(k + 1) % 3], b) < 0)
                return false;
        int pos = 0, neg = 0;
        for (const IPt& p : t)
        {
            const int64_t o = Orient(a, b, p);
            pos += o > 0, neg += o < 0;
        }
        return pos < 3 && neg < 3;
    }

    void Fill(int ri)
    {
        Region& r = regions[ri];
        if (r.spots.empty() || r.segs.empty())
            return;
        const Grid& g = grids[r.grid];
        IPt lo = r.segs[0].a, hi = lo;
        for (const Seg& s : r.segs)
            for (IPt p : {s.a, s.b})
                lo.x = std::min(lo.x, p.x), lo.y = std::min(lo.y, p.y), hi.x = std::max(hi.x, p.x), hi.y = std::max(hi.y, p.y);
        Cdt d(lo, hi);
        std::vector<float> z(3, 0.f);
        auto add = [&](IPt p, float h) {
            const int i = d.Add(p);
            if (i >= (int)z.size())
                z.resize(d.p.size(), 0.f), z[i] = h;
            return i;
        };
        std::map<int, float> at;  // this region's height by square
        std::vector<int> cellOf;
        {
            std::unordered_set<int> mine(r.spots.begin(), r.spots.end());
            (void)mine;
        }
        std::unordered_map<int, float> square;
        for (int c = 0; c < (int)g.head.size(); ++c)
            for (int k = g.head[c]; k >= 0; k = g.spot[k].next)
                if (g.spot[k].region == ri)
                    square[c] = g.spot[k].z;
        auto cell = [&](float x, float y) {
            float lx, ly;
            g.Local(x, y, lx, ly);
            const int i = (int)std::floor(lx / kCell), j = (int)std::floor(ly / kCell);
            return i < 0 || j < 0 || i >= g.nx || j >= g.ny ? -1 : j * g.nx + i;
        };
        int tag = 0;
        for (const Seg& s : r.segs)
        {
            ++tag;
            std::vector<IPt> l;
            auto f = between.find(Pair(s.a, s.b));
            if (f != between.end())
                l = f->second;
            std::sort(l.begin(), l.end(), [&](IPt p, IPt q) { return Along(s, p) < Along(s, q); });
            l.erase(std::unique(l.begin(), l.end()), l.end());
            int a = add(s.a, s.za);
            for (IPt p : l)
            {
                const float t = (float)Along(s, p);
                const int b = add(p, s.za + t * (s.zb - s.za));
                d.Constrain(a, b, tag), a = b;
            }
            d.Constrain(a, add(s.b, s.zb), tag);
        }
        z.resize(d.p.size(), 0.f);
        // a stair bends where Fallout 4's own triangles do
        if (r.rank == 2)
            for (const P3& p : solids[r.solid].walk)
            {
                bool in = true;
                for (int k = 0; k < 9 && in; ++k)
                {
                    auto f = square.find(cell(p.x + (k % 3 - 1) * 10.f, p.y + (k / 3 - 1) * 10.f));
                    in = f != square.end() && std::fabs(f->second - p.z) < 24.f;
                }
                if (in)
                    add(Q(p.x, p.y), p.z);
            }
        st.trouble += d.trouble;
        const int nt = (int)d.t.size();
        std::vector<int> part(nt, -1), gen(nt, -1);
        std::vector<double> yes, no;
        for (int f = 0; f < nt; ++f)
        {
            if (part[f] >= 0)
                continue;
            const int id = (int)yes.size();
            yes.push_back(0), no.push_back(0);
            std::vector<int> todo{f};
            part[f] = id;
            while (!todo.empty())
            {
                const int k = todo.back();
                todo.pop_back();
                const Cdt::T& tr = d.t[k];
                const IPt &a = d.p[tr.v[0]], &b = d.p[tr.v[1]], &e = d.p[tr.v[2]];
                const double area = (double)Orient(a, b, e);
                if (tr.v[0] <= 2 || tr.v[1] <= 2 || tr.v[2] <= 2)
                    no[id] += area;
                else
                {
                    const double mx = ((double)a.x + b.x + e.x) / 3, my = ((double)a.y + b.y + e.y) / 3;
                    for (int n = 0; n < 4; ++n)
                    {
                        const IPt o = n ? d.p[tr.v[n - 1]] : IPt{(int)mx, (int)my};
                        const float x = (float)(base.x + (mx * 0.6 + o.x * 0.4) / kUnit), y = (float)(base.y + (my * 0.6 + o.y * 0.4) / kUnit);
                        (square.count(cell(x, y)) ? yes : no)[id] += area / 4;
                    }
                }
                for (int e2 = 0; e2 < 3; ++e2)
                    if (!tr.tag[e2] && tr.n[e2] >= 0 && part[tr.n[e2]] < 0)
                        part[tr.n[e2]] = id, todo.push_back(tr.n[e2]);
            }
        }
        std::vector<int> vert(d.p.size(), -1);
        const int door = r.door >= 0 ? solids[r.door].piece : -1;
        for (int f = 0; f < nt; ++f)
        {
            if (yes[part[f]] <= no[part[f]])
                continue;
            Gen n;
            n.mesh = r.mesh, n.rank = r.rank, n.keep = -1, n.door = door, n.ground = false, n.flags = 0;
            for (int k = 0; k < 3; ++k)
            {
                const int v = d.t[f].v[k];
                if (vert[v] < 0)
                    vert[v] = (int)verts.size(), verts.push_back({d.p[v], z[v], -1});
                n.v[k] = vert[v], n.nb[k] = n.old[k] = n.portal[k] = -1;
            }
            gen[f] = (int)gens.size(), gens.push_back(n);
            ++st.onPieces;
        }
        for (int f = 0; f < nt; ++f)
            for (int e = 0; e < 3 && gen[f] >= 0; ++e)
                if (d.t[f].n[e] >= 0 && gen[d.t[f].n[e]] >= 0)
                    gens[gen[f]].nb[e] = gen[d.t[f].n[e]];
    }
    static double Along(const Seg& s, IPt p)
    {
        const double dx = s.b.x - s.a.x, dy = s.b.y - s.a.y;
        return ((p.x - s.a.x) * dx + (p.y - s.a.y) * dy) / (dx * dx + dy * dy);
    }

    // edges that lie on each other, a step apart at most, are joined
    void Join()
    {
        std::map<std::pair<IPt, IPt>, std::vector<std::pair<int, int>>> open;
        for (int g = 0; g < (int)gens.size(); ++g)
            for (int e = 0; e < 3; ++e)
                if (gens[g].nb[e] < 0 && gens[g].old[e] < 0 && gens[g].portal[e] < 0)
                    open[Pair(verts[gens[g].v[e]].q, verts[gens[g].v[(e + 1) % 3]].q)].push_back({g, e});
        std::vector<int> up(verts.size());
        for (size_t i = 0; i < up.size(); ++i)
            up[i] = (int)i;
        for (auto& k : open)
        {
            auto& l = k.second;
            for (size_t i = 0; i < l.size(); ++i)
            {
                Gen& a = gens[l[i].first];
                const int ea = l[i].second;
                if (a.nb[ea] >= 0)
                    continue;
                int best = -1;
                float bd = kStep + 12.f;
                for (size_t j = i + 1; j < l.size(); ++j)
                {
                    const Gen& b = gens[l[j].first];
                    const int eb = l[j].second;
                    if (b.nb[eb] >= 0 || !(verts[a.v[ea]].q == verts[b.v[(eb + 1) % 3]].q))
                        continue;
                    const float dz = std::max(Rise(a.ground, verts[a.v[ea]].z, b.ground, verts[b.v[(eb + 1) % 3]].z),
                                              Rise(a.ground, verts[a.v[(ea + 1) % 3]].z, b.ground, verts[b.v[eb]].z));
                    if (dz < bd)
                        bd = dz, best = (int)j;
                }
                if (best < 0)
                    continue;
                Gen& b = gens[l[best].first];
                const int eb = l[best].second;
                a.nb[ea] = l[best].first, b.nb[eb] = l[i].first;
                ++st.joined;
                if (a.mesh != b.mesh)
                {
                    ++st.portals;
                    continue;
                }
                Weld(a, a.v[ea], b, b.v[(eb + 1) % 3]), Weld(a, a.v[(ea + 1) % 3], b, b.v[eb]);
            }
        }
        for (Gen& g : gens)
            for (int k = 0; k < 3; ++k)
                g.v[k] = Same(g.v[k]);
    }
    std::vector<int> weld;  // a corner given up for another, by verts
    std::vector<int> rankOf;
    int Same(int v)
    {
        if (weld.size() < verts.size())
            for (size_t i = weld.size(); i < verts.size(); ++i)
                weld.push_back((int)i);
        while (weld[v] != v)
            v = weld[v] = weld[weld[v]];
        return v;
    }
    // one corner for both, at the floor's height rather than the stair's or the ground's; the navmesh's own stay
    void Weld(const Gen& a, int va, const Gen& b, int vb)
    {
        va = Same(va), vb = Same(vb);
        if (va == vb)
            return;
        rankOf.resize(verts.size(), 9);
        rankOf[va] = std::min(rankOf[va], a.rank), rankOf[vb] = std::min(rankOf[vb], b.rank);
        if (verts[va].old >= 0 && verts[vb].old >= 0)
            return;
        if (verts[vb].old >= 0 || (verts[va].old < 0 && rankOf[vb] < rankOf[va]))
            std::swap(va, vb);
        weld[vb] = va, rankOf[va] = std::min(rankOf[va], rankOf[vb]);
    }

    // what can't be reached goes: floors no stair leads to, shut-in scraps of ground
    void Prune()
    {
        std::vector<int> part(gens.size(), -1);
        for (int g0 = 0; g0 < (int)gens.size(); ++g0)
        {
            if (part[g0] >= 0)
                continue;
            std::vector<int> l{g0};
            part[g0] = g0;
            bool tied = false;
            double area = 0;
            for (size_t i = 0; i < l.size(); ++i)
            {
                const Gen& g = gens[l[i]];
                area += std::fabs((double)Orient(verts[g.v[0]].q, verts[g.v[1]].q, verts[g.v[2]].q)) / 2 / kUnit / kUnit;
                for (int e = 0; e < 3; ++e)
                {
                    tied |= g.old[e] >= 0 || g.portal[e] >= 0;
                    if (g.nb[e] >= 0 && part[g.nb[e]] < 0)
                        part[g.nb[e]] = g0, l.push_back(g.nb[e]);
                }
            }
            bool ground = false;
            for (int g : l)
                ground |= gens[g].ground;
            if (tied || (ground && area > 200.0 * 200.0))
                continue;
            for (int g : l)
                gens[g].gone = true, ++st.dropped;
        }
    }

    bool Emit(std::vector<Mesh>& out)
    {
        std::vector<int> at(W.meshes.size(), -1);
        auto mesh = [&](int mi) -> Mesh& {
            if (at[mi] < 0)
                at[mi] = (int)out.size(), out.push_back(W.meshes[mi]);
            return out[at[mi]];
        };
        out.clear();
        out.reserve(W.meshes.size());
        for (size_t mi = 0; mi < W.meshes.size(); ++mi)
        {
            const std::vector<char>& hit = G[mi].hit;
            bool any = std::find(hit.begin(), hit.end(), 1) != hit.end();
            for (const Gen& g : gens)
                any |= !g.gone && g.mesh == (int)mi;
            if (!any)
                continue;
            Mesh& m = mesh((int)mi);
            // the engine's triangles all turn one way
            int pos = 0, neg = 0;
            for (size_t t = 0; t < m.t.size(); ++t)
                if (!(m.t[t].flags & kFlagRemoved))
                    (Cross(m.v[m.t[t].v[0]], m.v[m.t[t].v[1]], m.v[m.t[t].v[2]].x, m.v[m.t[t].v[2]].y) > 0 ? pos : neg)++;
            flip.resize(W.meshes.size(), 0);
            flip[mi] = neg > pos;
            std::vector<int> free;
            std::vector<char> taken(m.t.size(), 0);
            for (const Gen& g : gens)
                if (!g.gone && g.mesh == (int)mi && g.keep >= 0)
                    taken[g.keep] = 1;
            for (size_t t = m.t.size(); t-- > 0;)
                if (hit[t])
                {
                    m.t[t].flags = kFlagRemoved;  // (taken again below, or left out as the engine's own cuts leave them)
                    m.t[t].n[0] = m.t[t].n[1] = m.t[t].n[2] = kNo;
                    if (!taken[t])
                        free.push_back((int)t);
                }
            for (Gen& g : gens)
                if (!g.gone && g.mesh == (int)mi)
                {
                    if (g.keep >= 0)
                        g.num = g.keep;
                    else if (!free.empty())
                        g.num = free.back(), free.pop_back();
                    else
                        g.num = (int)m.t.size(), m.t.push_back({});
                    ++st.made;
                }
            if (m.t.size() >= 0xFFF0)
                return st.why = "too many triangles", false;
            // what stays no longer borders what went
            for (size_t t = 0; t < hit.size(); ++t)
                if (!hit[t])
                    for (int e = 0; e < 3; ++e)
                        if (!(m.t[t].flags >> e & 1) && m.t[t].n[e] != kNo && m.t[t].n[e] < hit.size() && hit[m.t[t].n[e]])
                            m.t[t].n[e] = kNo;
        }
        std::map<std::pair<int, int>, int> num;  // (navmesh, corner) -> its number
        for (Gen& g : gens)
        {
            if (g.gone)
                continue;
            Mesh& m = mesh(g.mesh);
            NTri t{};
            t.flags = g.flags;
            for (int k = 0; k < 3; ++k)
            {
                const GV& v = verts[g.v[k]];
                if (v.old >= 0)
                {
                    t.v[k] = (uint16_t)v.old;
                    continue;
                }
                auto f = num.emplace(std::make_pair(g.mesh, g.v[k]), (int)m.v.size());
                if (f.second)
                    m.v.push_back({base.x + v.q.x / (float)kUnit, base.y + v.q.y / (float)kUnit, v.z});
                t.v[k] = (uint16_t)f.first->second;
            }
            for (int e = 0; e < 3; ++e)
            {
                t.n[e] = kNo;
                if (g.portal[e] >= 0)
                    t.n[e] = (uint16_t)g.portal[e], t.flags |= 1u << e;
                else if (g.old[e] >= 0)
                {
                    NTri& o = m.t[g.old[e]];
                    for (int k = 0; k < 3; ++k)
                    {
                        const uint16_t a = o.v[k], b = o.v[(k + 1) % 3];
                        const int ga = verts[g.v[e]].old, gb = verts[g.v[(e + 1) % 3]].old;
                        if ((a == ga && b == gb) || (a == gb && b == ga))
                            t.n[e] = (uint16_t)g.old[e], o.n[k] = (uint16_t)g.num;
                    }
                }
                else if (g.nb[e] >= 0 && !gens[g.nb[e]].gone)
                {
                    const Gen& o = gens[g.nb[e]];
                    if (o.mesh == g.mesh)
                        t.n[e] = (uint16_t)o.num;
                    else
                    {
                        t.n[e] = (uint16_t)m.x.size(), t.flags |= 1u << e;
                        m.x.push_back({0, W.meshes[o.mesh].id, (uint16_t)o.num});
                    }
                }
            }
            if (g.door >= 0 && W.pieces[g.door].door == kDoorClosed)
            {
                t.flags |= kFlagClosedDoor;
                m.closed.push_back({W.pieces[g.door].ref, (uint16_t)g.num});
                ++st.doors;
            }
            if (flip[g.mesh])  // the other way round: corners 0 2 1, edges 2 1 0
            {
                std::swap(t.v[1], t.v[2]), std::swap(t.n[0], t.n[2]);
                const uint32_t b = t.flags & 7;
                t.flags = (t.flags & ~7u) | (b & 2) | (b >> 2 & 1) | (b & 1) << 2;
            }
            m.t[g.num] = t;
        }
        for (const Mesh& m : out)
            if (m.v.size() >= 0xFFF0)
                return st.why = "too many corners", false;
        return Check(out);
    }
    std::vector<char> flip;

    // nothing the engine would trip over: numbers in range, corners that are three, links that point back
    bool Check(const std::vector<Mesh>& out)
    {
        for (const Mesh& m : out)
            for (size_t t = 0; t < m.t.size(); ++t)
            {
                const NTri& a = m.t[t];
                for (int e = 0; e < 3; ++e)
                {
                    if (a.v[e] >= m.v.size() || !std::isfinite(m.v[a.v[e]].z))
                        return st.why = "a corner out of range", false;
                    if (a.flags & kFlagRemoved || a.n[e] == kNo)
                        continue;
                    if (a.flags >> e & 1)
                    {
                        if (a.n[e] >= m.x.size())
                            return st.why = "a portal out of range", false;
                        continue;
                    }
                    if (a.n[e] >= m.t.size() || m.t[a.n[e]].flags & kFlagRemoved)
                        return st.why = "a link to nothing", false;
                    bool back = false;
                    for (int k = 0; k < 3; ++k)
                        back |= m.t[a.n[e]].n[k] == t && !(m.t[a.n[e]].flags >> k & 1);
                    if (!back && t >= 0 && !(OldOneWay(m, t, e)))
                        return st.why = "a link that doesn't point back", false;
                }
            }
        return true;
    }
    // (the game's own files have a few)
    bool OldOneWay(const Mesh& m, size_t t, int e) const
    {
        for (const Mesh& w : W.meshes)
            if (w.id == m.id)
                return t < w.t.size() && w.t[t].n[e] == m.t[t].n[e];
        return false;
    }
};
}  // namespace navb
}  // namespace nvws
