// ws_navway.h: the shortest way through a row of joined triangles (a string pulled tight through the edges between them).
// ws_navbuild.inc uses it where the engine's own smoothing finds no way. No game headers.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace nvws
{
namespace navway
{
struct P
{
    float x, y, z;
};
struct Edge  // crossed from triangle i to i + 1; left and right as one walks
{
    P l, r;
};
struct Stop
{
    P p;
    int tri;  // the row's triangle it lies in
};

inline float Side(const P& a, const P& b, const P& c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
inline float Flat(const P& a, const P& b) { return std::hypot(a.x - b.x, a.y - b.y); }
inline P Mix(const P& a, const P& b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }

// keep: how far from an edge's ends one walks where there is room; rise: a straight stretch may be this far off the floor
inline std::vector<Stop> Pull(const P& start, const P& goal, const std::vector<Edge>& edges, float keep, float rise)
{
    const int n = (int)edges.size();
    std::vector<P> L(n + 1), R(n + 1);
    for (int i = 0; i < n; ++i)
    {
        const float w = Flat(edges[i].l, edges[i].r), t = w > 0.01f ? std::min(0.45f, keep / w) : 0.f;
        L[i] = Mix(edges[i].l, edges[i].r, t), R[i] = Mix(edges[i].r, edges[i].l, t);
    }
    L[n] = R[n] = goal;
    // the corners
    std::vector<Stop> corner{{start, 0}};
    P apex = start, left = L[0], right = R[0];
    int li = 0, ri = 0;
    size_t guard = 0, most = (size_t)(n + 2) * 8 + 64;
    for (int i = 1; i <= n && ++guard < most; ++i)
    {
        if (Side(apex, right, R[i]) >= 0)  // the right end comes in (counter-clockwise)
        {
            if (Flat(apex, right) < 0.01f || Side(apex, left, R[i]) < 0)
                right = R[i], ri = i;
            else  // past the left one: a corner there
            {
                apex = left;
                const int at = li;
                corner.push_back({apex, at + 1});
                left = right = apex, li = ri = at;
                i = at;
                continue;
            }
        }
        if (Side(apex, left, L[i]) <= 0)
        {
            if (Flat(apex, left) < 0.01f || Side(apex, right, L[i]) > 0)
                left = L[i], li = i;
            else
            {
                apex = right;
                const int at = ri;
                corner.push_back({apex, at + 1});
                left = right = apex, li = ri = at;
                i = at;
                continue;
            }
        }
    }
    while (corner.back().tri > n)
        corner.pop_back();
    corner.push_back({goal, n});
    // the floor between them
    std::vector<Stop> way{corner[0]};
    for (size_t c = 1; c < corner.size(); ++c)
    {
        const Stop a = corner[c - 1], b = corner[c];
        std::vector<Stop> on{a};
        for (int i = a.tri; i < b.tri && i < n; ++i)
        {
            const float sl = Side(a.p, b.p, edges[i].l), sr = Side(a.p, b.p, edges[i].r);
            const float t = std::fabs(sl - sr) > 0.01f ? std::max(0.f, std::min(1.f, sl / (sl - sr))) : 0.f;
            on.push_back({Mix(edges[i].l, edges[i].r, t), i + 1});
        }
        on.push_back(b);
        // what is kept of them: the farthest off the straight line, again and again
        std::vector<char> want(on.size(), 0);
        want.front() = want.back() = 1;
        std::vector<std::pair<int, int>> todo{{0, (int)on.size() - 1}};
        while (!todo.empty())
        {
            const auto [f, l] = todo.back();
            todo.pop_back();
            const float all = Flat(on[f].p, on[l].p);
            int worst = -1;
            float off = rise;
            for (int k = f + 1; k < l; ++k)
            {
                const float t = all > 0.01f ? std::min(1.f, Flat(on[f].p, on[k].p) / all) : 0.f;
                const float d = std::fabs(on[k].p.z - (on[f].p.z + (on[l].p.z - on[f].p.z) * t));
                if (d > off)
                    off = d, worst = k;
            }
            if (worst < 0)
                continue;
            want[worst] = 1;
            todo.push_back({f, worst});
            todo.push_back({worst, l});
        }
        for (size_t k = 1; k < on.size(); ++k)
            if (want[k] && (Flat(on[k].p, way.back().p) > 1.f || k + 1 == on.size()))
                way.push_back(on[k]);
    }
    return way;
}
}  // namespace navway
}  // namespace nvws
