// ws_navcdt.h: a constrained Delaunay triangulation on whole numbers (ws_navbuild.h cuts the ground with it and fills the
// floors). Points are added one by one (Lawson's flips), then edges that must stay are put in by flipping what crosses them
// (Sloan); two such edges that cross get a point where they do.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <unordered_map>
#include <vector>

namespace nvws
{
namespace navb
{
struct IPt
{
    int x, y;
    bool operator==(const IPt& o) const { return x == o.x && y == o.y; }
    bool operator<(const IPt& o) const { return x != o.x ? x < o.x : y < o.y; }
};
inline int64_t Orient(const IPt& a, const IPt& b, const IPt& c)
{
    return (int64_t)(b.x - a.x) * (c.y - a.y) - (int64_t)(b.y - a.y) * (c.x - a.x);
}

class Cdt
{
  public:
    struct T
    {
        int v[3];
        int n[3];    // across edge e (v[e] to v[e + 1]); -1 none
        int tag[3];  // 0: free to flip; else the constraint's number
    };
    std::vector<IPt> p;
    std::vector<T> t;
    int trouble = 0;  // constraints that couldn't be put in

    explicit Cdt(IPt lo, IPt hi)
    {
        const int d = std::max(hi.x - lo.x, hi.y - lo.y) + 64;
        p = {{lo.x - d, lo.y - d}, {hi.x + 3 * d, lo.y - d}, {lo.x - d, hi.y + 3 * d}};
        t.push_back({{0, 1, 2}, {-1, -1, -1}, {0, 0, 0}});
        at = {0, 0, 0};
    }

    int Add(IPt q)
    {
        int e = -1;
        int f = Locate(q, &e);
        for (int k = 0; k < 3; ++k)
            if (p[t[f].v[k]] == q)
                return t[f].v[k];
        const int id = (int)p.size();
        p.push_back(q), at.push_back(f);
        if (e >= 0)
            SplitEdge(f, e, id);
        else
            SplitTri(f, id);
        return id;
    }

    // the edge a-b stays, under this number (an edge that has one keeps its own, unless the new one is lower)
    void Constrain(int a, int b, int tag, int depth = 0)
    {
        while (a != b)
        {
            if (depth > 60)
            {
                ++trouble;
                return;
            }
            int next = b;
            std::deque<std::pair<int, int>> cross;
            if (!Walk(a, b, next, cross, tag, depth))
                return;  // it was split at a crossing: done from there
            if (!cross.empty() && !FlipIn(a, next, cross))
            {
                ++trouble;
                return;
            }
            Mark(a, next, tag);
            a = next;
        }
    }

    // the triangle holding a point; *edge: the edge it lies on, else -1
    int Locate(IPt q, int* edge = nullptr)
    {
        int f = last < (int)t.size() ? last : 0;
        for (size_t steps = 0; steps < 4 * t.size() + 16; ++steps)
        {
            int go = -1, on = -1;
            for (int k = 0; k < 3; ++k)
            {
                const int e = (int)((k + steps) % 3);
                const int64_t o = Orient(p[t[f].v[e]], p[t[f].v[(e + 1) % 3]], q);
                if (o < 0 && t[f].n[e] >= 0)
                {
                    go = t[f].n[e];
                    break;
                }
                if (o == 0)
                    on = e;
            }
            if (go < 0)
            {
                if (edge)
                    *edge = on;
                return last = f;
            }
            f = go;
        }
        for (f = 0; f < (int)t.size(); ++f)
        {
            int on = -1, in = 0;
            for (int e = 0; e < 3; ++e)
            {
                const int64_t o = Orient(p[t[f].v[e]], p[t[f].v[(e + 1) % 3]], q);
                in += o >= 0;
                if (o == 0)
                    on = e;
            }
            if (in == 3)
            {
                if (edge)
                    *edge = on;
                return last = f;
            }
        }
        ++trouble;
        return 0;
    }

    int FindEdge(int a, int b, int* edge) const
    {
        int found = -1;
        Around(a, [&](int f, int k) {
            if (t[f].v[(k + 1) % 3] == b)
                return found = f, *edge = k, true;
            if (t[f].v[(k + 2) % 3] == b)
                return found = f, *edge = (k + 2) % 3, true;
            return false;
        });
        return found;
    }

  private:
    std::vector<int> at;  // a triangle at each point
    int last = 0;

    template <class Fn>
    void Around(int v, Fn&& fn) const
    {
        const int f0 = at[v];
        int f = f0;
        for (int guard = 0; guard < 100000; ++guard)  // one way round
        {
            const int k = Corner(f, v);
            if (fn(f, k))
                return;
            f = t[f].n[k];
            if (f < 0)
                break;
            if (f == f0)
                return;
        }
        f = t[f0].n[(Corner(f0, v) + 2) % 3];
        for (int guard = 0; f >= 0 && f != f0 && guard < 100000; ++guard)  // the hull: the other way
        {
            const int k = Corner(f, v);
            if (fn(f, k))
                return;
            f = t[f].n[(k + 2) % 3];
        }
    }
    int Corner(int f, int v) const { return t[f].v[0] == v ? 0 : t[f].v[1] == v ? 1 : 2; }
    void Point(int f, int was, int now)
    {
        if (f >= 0)
            for (int e = 0; e < 3; ++e)
                if (t[f].n[e] == was)
                {
                    t[f].n[e] = now;
                    return;
                }
    }
    void Seat(int f)
    {
        for (int k = 0; k < 3; ++k)
            at[t[f].v[k]] = f;
    }

    void SplitTri(int f, int q)
    {
        const T o = t[f];
        const int b = (int)t.size(), c = b + 1;
        t[f] = {{o.v[0], o.v[1], q}, {o.n[0], b, c}, {o.tag[0], 0, 0}};
        t.push_back({{o.v[1], o.v[2], q}, {o.n[1], c, f}, {o.tag[1], 0, 0}});
        t.push_back({{o.v[2], o.v[0], q}, {o.n[2], f, b}, {o.tag[2], 0, 0}});
        Point2(o.n[1], f, b, o.v[1], o.v[2]), Point2(o.n[2], f, c, o.v[2], o.v[0]);
        Seat(f), Seat(b), Seat(c);
        Legal(f, 0, q), Legal(b, 0, q), Legal(c, 0, q);
    }
    // neighbour f's link across the edge u-v to `now`
    void Point2(int f, int was, int now, int u, int v)
    {
        (void)was;
        if (f >= 0)
            for (int e = 0; e < 3; ++e)
                if (t[f].v[e] == v && t[f].v[(e + 1) % 3] == u)
                    t[f].n[e] = now;
    }
    void SplitEdge(int f, int e, int q)
    {
        const T o = t[f];
        const int g = o.n[e], a = o.v[e], b = o.v[(e + 1) % 3], c = o.v[(e + 2) % 3], tag = o.tag[e];
        const int f2 = (int)t.size();
        t.push_back({});
        int g2 = -1;
        T og{};
        int eg = 0;
        if (g >= 0)
        {
            og = t[g];
            eg = og.v[0] == b ? 0 : og.v[1] == b ? 1 : 2;  // g: b, a, d
            g2 = (int)t.size();
            t.push_back({});
        }
        const int n1 = o.n[(e + 1) % 3], n2 = o.n[(e + 2) % 3], g1 = o.tag[(e + 1) % 3], g3 = o.tag[(e + 2) % 3];
        t[f] = {{a, q, c}, {g2, f2, n2}, {tag, 0, g3}};
        t[f2] = {{q, b, c}, {g, n1, f}, {tag, g1, 0}};
        Point2(n1, f, f2, b, c);
        if (g >= 0)
        {
            const int d = og.v[(eg + 2) % 3];
            const int m1 = og.n[(eg + 1) % 3], m2 = og.n[(eg + 2) % 3], h1 = og.tag[(eg + 1) % 3], h2 = og.tag[(eg + 2) % 3];
            t[g] = {{b, q, d}, {f2, g2, m2}, {tag, 0, h2}};
            t[g2] = {{q, a, d}, {f, m1, g}, {tag, h1, 0}};
            Point2(m1, g, g2, a, d);
            Seat(g), Seat(g2);
        }
        Seat(f), Seat(f2);
        LegalAt(q);
    }
    void LegalAt(int q)
    {
        std::vector<std::pair<int, int>> todo;
        Around(q, [&](int f, int k) { return todo.push_back({t[f].v[(k + 1) % 3], t[f].v[(k + 2) % 3]}), false; });
        for (auto& e : todo)
        {
            int k;
            const int f = FindEdge(q, e.first, &k);
            if (f < 0)
                continue;
            // the triangle q, first, second
            const int c = Corner(f, q);
            if (t[f].v[(c + 1) % 3] == e.first && t[f].v[(c + 2) % 3] == e.second)
                Legal(f, (c + 1) % 3, q);
            else
            {
                const int g = t[f].n[k];
                if (g >= 0)
                {
                    const int c2 = Corner(g, q);
                    if (t[g].v[(c2 + 1) % 3] == e.first && t[g].v[(c2 + 2) % 3] == e.second)
                        Legal(g, (c2 + 1) % 3, q);
                }
            }
        }
    }
    bool InCircle(int a, int b, int c, int d) const
    {
        const double ax = p[a].x - p[d].x, ay = p[a].y - p[d].y, bx = p[b].x - p[d].x, by = p[b].y - p[d].y,
                     cx = p[c].x - p[d].x, cy = p[c].y - p[d].y;
        const double al = ax * ax + ay * ay, bl = bx * bx + by * by, cl = cx * cx + cy * cy;
        const double det = al * (bx * cy - by * cx) - bl * (ax * cy - ay * cx) + cl * (ax * by - ay * bx);
        const double size = (al + bl + cl) * (std::fabs(bx * cy) + std::fabs(ax * by) + std::fabs(ax * cy) + 1.0);
        return det > size * 1e-9;
    }
    // the edge of f across from its new corner q: flipped while the point beyond it is inside f's circle
    void Legal(int f, int e, int q)
    {
        std::vector<std::pair<int, int>> todo{{f, e}};
        for (int guard = 0; !todo.empty() && guard < 200000; ++guard)
        {
            f = todo.back().first, e = todo.back().second;
            todo.pop_back();
            if (t[f].v[(e + 2) % 3] != q || t[f].tag[e] || t[f].n[e] < 0)
                continue;
            const int g = t[f].n[e];
            const int d = Beyond(f, e);
            if (!InCircle(t[f].v[0], t[f].v[1], t[f].v[2], p.size() > (size_t)d ? d : 0) || !Convex(f, e))
                continue;
            Flip(f, e);
            for (int h : {f, g})
                for (int k = 0; k < 3; ++k)
                    if (t[h].v[(k + 2) % 3] == q)
                        todo.push_back({h, k});
        }
    }
    int Beyond(int f, int e) const
    {
        const int g = t[f].n[e], a = t[f].v[e], b = t[f].v[(e + 1) % 3];
        for (int k = 0; k < 3; ++k)
            if (t[g].v[k] != a && t[g].v[k] != b)
                return t[g].v[k];
        return a;
    }
    bool Convex(int f, int e) const
    {
        const int a = t[f].v[e], b = t[f].v[(e + 1) % 3], c = t[f].v[(e + 2) % 3], d = Beyond(f, e);
        return Orient(p[c], p[a], p[d]) > 0 && Orient(p[d], p[b], p[c]) > 0;
    }
    // f: a, b, c and g: b, a, d become c, a, d and d, b, c
    void Flip(int f, int e)
    {
        const int g = t[f].n[e];
        const T F = t[f], G = t[g];
        const int a = F.v[e], b = F.v[(e + 1) % 3], c = F.v[(e + 2) % 3];
        const int eg = G.v[0] == b ? 0 : G.v[1] == b ? 1 : 2;
        const int d = G.v[(eg + 2) % 3];
        const int nbc = F.n[(e + 1) % 3], nca = F.n[(e + 2) % 3], nad = G.n[(eg + 1) % 3], ndb = G.n[(eg + 2) % 3];
        const int tbc = F.tag[(e + 1) % 3], tca = F.tag[(e + 2) % 3], tad = G.tag[(eg + 1) % 3], tdb = G.tag[(eg + 2) % 3];
        t[f] = {{c, a, d}, {nca, nad, g}, {tca, tad, 0}};
        t[g] = {{d, b, c}, {ndb, nbc, f}, {tdb, tbc, 0}};
        Point2(nad, g, f, a, d), Point2(nbc, f, g, b, c);
        Seat(f), Seat(g);
    }

    // From a toward b: the edges crossed, up to b or the first point on the line (`next`). A crossing with an edge that must
    // stay: the point is put in and both edges go through it; false then, all done.
    bool Walk(int a, int b, int& next, std::deque<std::pair<int, int>>& cross, int tag, int depth)
    {
        int f = -1, e = -1, on = -1;
        Around(a, [&](int g, int k) {
            const int u = t[g].v[(k + 1) % 3], w = t[g].v[(k + 2) % 3];
            for (int s : {u, w})
                if (s == b || (Orient(p[a], p[b], p[s]) == 0 && Ahead(a, b, s)))
                    return on = s, true;
            if (Orient(p[a], p[b], p[u]) < 0 && Orient(p[a], p[b], p[w]) > 0)
                return f = g, e = (k + 1) % 3, true;
            return false;
        });
        if (on >= 0)
            return next = on, true;
        if (f < 0)
            return ++trouble, false;
        for (size_t guard = 0; guard < t.size() + 8; ++guard)
        {
            const int u = t[f].v[e], w = t[f].v[(e + 1) % 3];
            if (t[f].tag[e])
            {
                const IPt x = Meet(a, b, u, w);
                const int old = t[f].tag[e];
                int close = -1;
                for (int s : {u, w, a, b})
                    if (std::abs(p[s].x - x.x) <= 2 && std::abs(p[s].y - x.y) <= 2)
                        close = s;
                if (close == a || close == b)  // an end that lies on the other edge: that edge goes through it
                {
                    Unmark(u, w);
                    Constrain(u, close, old, depth + 1), Constrain(close, w, old, depth + 1);
                    Constrain(a, b, tag, depth + 1);
                    return false;
                }
                if (close < 0)
                {
                    Unmark(u, w);
                    close = Add(x);
                    if (close != u && close != w)
                        Constrain(u, close, old, depth + 1), Constrain(close, w, old, depth + 1);
                    else
                        Constrain(u, w, old, depth + 1);
                }
                if (close == a || close == b)
                    return ++trouble, false;
                Constrain(a, close, tag, depth + 1), Constrain(close, b, tag, depth + 1);
                return false;
            }
            cross.push_back({u, w});
            const int g = t[f].n[e];
            if (g < 0)
                return ++trouble, false;
            const int d = Beyond(f, e);
            const int64_t o = Orient(p[a], p[b], p[d]);
            if (d == b || o == 0)
                return next = d, true;
            const int k = Corner(g, d);  // g: d, then the two of the edge
            f = g;
            // the edge from d to the point on the other side of the line
            e = o > 0 ? (Orient(p[a], p[b], p[t[g].v[(k + 1) % 3]]) < 0 ? k : (k + 2) % 3)
                      : (Orient(p[a], p[b], p[t[g].v[(k + 1) % 3]]) > 0 ? k : (k + 2) % 3);
        }
        return ++trouble, false;
    }
    bool Ahead(int a, int b, int s) const
    {
        return (int64_t)(p[b].x - p[a].x) * (p[s].x - p[a].x) + (int64_t)(p[b].y - p[a].y) * (p[s].y - p[a].y) > 0;
    }
    IPt Meet(int a, int b, int c, int d) const
    {
        const double o1 = (double)Orient(p[c], p[d], p[a]), o2 = (double)Orient(p[c], p[d], p[b]);
        const double s = o1 / (o1 - o2);
        return {(int)std::lround(p[a].x + s * (p[b].x - p[a].x)), (int)std::lround(p[a].y + s * (p[b].y - p[a].y))};
    }
    bool FlipIn(int a, int b, std::deque<std::pair<int, int>>& cross)
    {
        size_t guard = 0, most = 40 * cross.size() * cross.size() + 400;
        std::vector<std::pair<int, int>> made;
        while (!cross.empty())
        {
            if (++guard > most)
                return false;
            const auto uw = cross.front();
            cross.pop_front();
            int e;
            const int f = FindEdge(uw.first, uw.second, &e);
            if (f < 0)
                return false;
            if (!Convex(f, e))
            {
                cross.push_back(uw);
                continue;
            }
            const int c = t[f].v[(e + 2) % 3], d = Beyond(f, e);
            Flip(f, e);
            const int64_t oc = Orient(p[a], p[b], p[c]), od = Orient(p[a], p[b], p[d]);
            if (c != a && c != b && d != a && d != b && ((oc > 0 && od < 0) || (oc < 0 && od > 0)))
                cross.push_back({c, d});
            else
                made.push_back({c, d});
        }
        for (int pass = 0; pass < 3; ++pass)
            for (auto& m : made)
            {
                if ((m.first == a && m.second == b) || (m.first == b && m.second == a))
                    continue;
                int e;
                const int f = FindEdge(m.first, m.second, &e);
                if (f < 0 || t[f].tag[e] || t[f].n[e] < 0)
                    continue;
                const int d = Beyond(f, e), c = t[f].v[(e + 2) % 3];
                if (InCircle(t[f].v[0], t[f].v[1], t[f].v[2], d) && Convex(f, e))
                    Flip(f, e), m = {c, d};
            }
        return true;
    }
    void Tag(int a, int b, int tag, bool force)
    {
        int e;
        const int f = FindEdge(a, b, &e);
        if (f < 0)
        {
            ++trouble;
            return;
        }
        auto set = [&](int g, int k) {
            if (force || !t[g].tag[k] || tag < t[g].tag[k])
                t[g].tag[k] = tag;
        };
        set(f, e);
        const int g = t[f].n[e];
        if (g >= 0)
            for (int k = 0; k < 3; ++k)
                if (t[g].v[k] == t[f].v[(e + 1) % 3] && t[g].v[(k + 1) % 3] == t[f].v[e])
                    set(g, k);
    }
    void Mark(int a, int b, int tag) { Tag(a, b, tag, false); }
    void Unmark(int a, int b) { Tag(a, b, 0, true); }
};
}  // namespace navb
}  // namespace nvws
