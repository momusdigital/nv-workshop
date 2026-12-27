// ws_hold.inc: what a held piece stands on and what it cuts into, asked as Fallout 4 asks it: with the piece's own shapes
// against the Havok world (ws_solid.inc). Workshop::GetGroundInfo 0x1402058d0, CreateDropProxy 0x1401fce50, the overlap
// at the end of Workshop::Update 0x1401ef4e0 (collectors 0x1402519d0, 0x1402512e0, 0x140251c50, SkipHit 0x140214120).
namespace clutter { void* Scrappable(UInt32 id); std::string LabelOf(UInt32 base); }  // ws_clutter.inc
namespace hold4
{
inline UInt32 Layers(std::initializer_list<int> l)
{
    UInt32 m = 0;
    for (int k : l)
        m |= 1u << k;
    return m;
}
// Fallout 4's masks, by New Vegas's layers of the same names: 1 static, 2 animated, 3 transparent, 4 clutter, 8 biped,
// 9 tree, 10 prop, 13 terrain, 17 ground (the land), 26 small and transparent, 29 dead biped. Most of New Vegas's rocks
// are on 13, so a ref's body there is asked wherever a static is.
const UInt32 kStandOn = Layers({1, 2, 3, 4, 13, 17, 29});     // 0x2002201e
const UInt32 kCrosses = Layers({1, 2, 4, 8, 13, 17, 29});     // 0x20022116
const UInt32 kCutsInto = Layers({1, 2, 4, 8, 9, 10, 26, 29});  // 0x24000716
const int kLand = 17;
inline bool In(int layer, UInt32 mask) { return layer >= 0 && layer < 32 && (mask >> layer & 1u); }
inline bool Asked(const solid::Body& b, UInt32 mask)
{
    if (LiesLoose(b.col, b.ref))
        return false;
    // (the radio towers' and pylons' meshes are on the projectiles' layer, 6)
    return In(b.layer, mask) || (b.ref && FormType(BaseForm(b.ref)) == kFormType_Static && (b.layer == 13 || b.layer == 6));
}

const float kDeep = 0.1f * 69.99125f;  // an unsnapped piece may be this far into something (Update's query, -0.1)
const float kUpright = 0.8f;           // the ground's normal is steeper than this (the setting at 0x1436dc230)

// New Vegas's hills are meshes, not land: rocks, cliffs, dirt piles, roads (the landscape folder, its trees and plants out)
bool Earth(void* ref)
{
    const char* m = ref && !IsActorRef(ref) ? menu::ModelPath(BaseForm(ref)) : nullptr;
    if (!m || FormType(BaseForm(ref)) != kFormType_Static || _strnicmp(m, "landscape", 9))
        return false;
    return _strnicmp(m + 9, "\\trees", 6) && _strnicmp(m + 9, "\\plants", 7) && _strnicmp(m + 9, "\\moat", 5);
}
bool Grows(void* ref)  // grass and flora: nothing is stopped by them (SkipHit: base types 0x27 and 0x29 there)
{
    const UInt8 t = ref && BaseForm(ref) ? FormType(BaseForm(ref)) : 0;
    return t == 0x24 || t == 0x26;
}
// What may carry a piece. OURS(rest-on-anything), the lead, 25 Dec: any piece of ours but a turret, any New Vegas static,
// container or tree. Fallout 4's drop (hknpWorkshopCastCollector 0x1402519d0) takes the land, combined statics, and a
// static or container that is WorkshopStackableItem or of a terrain material (80 of our pieces, no table), and goes
// through every other ref; a lamp on a table is allowed here.
bool Carries(void* ref)
{
    if (!ref)
        return true;
    if (IsActorRef(ref))
        return false;
    const UInt8 t = BaseForm(ref) ? FormType(BaseForm(ref)) : 0;
    return build::IsPiece(ref) || t == kFormType_Static || t == 0x21 || t == 0x1B || t == 0x25;
}
// One of the five rays: does anything hold the piece up there, and what? A face steeper than kUpright (a wreck's side) neither
// counts nor ends it, what is level under it counts (the collector 0x1402519d0 takes no steep hit); OURS(no-slope-limit): the
// land and a hill's mesh at any slope
bool HeldThere(const float from[3], const float to[3], void* held, void** on)
{
    float a[3] = {from[0], from[1], from[2]}, h[3] = {};
    for (int i = 0; i < 24 && a[2] > to[2]; ++i, a[2] = h[2] - 2.f)
    {
        if (!RaycastSkip(Player(), a, to, h, nullptr, held, nullptr, on))
            return false;
        if (!*on || g_rayUp > kUpright || Earth(*on))
            return true;
    }
    return false;
}
// the held piece, what it carries, what grows and the player are never asked
bool Skip(void* held, void* ref) { return ref && (ref == held || ref == Player() || HoldCarries(FormID(ref)) || Grows(ref)); }
// ... nor, for the overlap, a placed piece of ours: Evaluate has the boxes for those (a turret counts there too)
bool InWay(void* held, void* ref) { return !Skip(held, ref) && !build::IsPiece(ref); }

// ---------------------------------------------------------------------------------------------------
// A piece's feet. Fallout 4's drop proxy is a grid of balls under the piece (dropproxy.txt has their middles, on its
// underside, those within 70 of the lowest): where one is stopped is the ground, and the box round them all, by 0.9, is
// the footprint. APPROX(drop-proxy): the balls that are level with their neighbours as one flat box, so a floor is one
// cast and not 225; a ball touches a slope beside its middle, the box at its edge: half a ball further in evens that.
struct Feet
{
    std::vector<std::array<float, 5>> flat;  // x0 y0 x1 y1 in the piece's space, z over the lowest
    float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;
};
const Feet* FeetOf(void* ref)
{
    static std::map<UInt32, Feet> all;
    void* base = ref ? BaseForm(ref) : nullptr;
    const std::vector<float>* bb = BoundsOf(ref);
    if (!base || !bb)
        return nullptr;
    const UInt32 id = FormID(base);
    const auto it = all.find(id);
    if (it != all.end())
        return &it->second;
    const std::vector<float>& B = *bb;
    Feet f;
    float low = 0.f;
    if (const std::vector<float>* P = DropProxyOf(ref, &low))
    {
        std::vector<float> at[2];
        for (size_t k = 0; k + 2 < P->size(); k += 3)
            at[0].push_back((*P)[k]), at[1].push_back((*P)[k + 1]);
        float first[2], step[2];
        for (int a = 0; a < 2; ++a)
        {
            std::sort(at[a].begin(), at[a].end());
            first[a] = at[a][0], step[a] = std::min(17.5f, B[3 + a] - B[a]);
            for (size_t k = 1; k < at[a].size(); ++k)
                if (at[a][k] - at[a][k - 1] > 0.5f)
                    step[a] = std::min(step[a], at[a][k] - at[a][k - 1]);
        }
        const float r = 0.5f * std::min(step[0], step[1]);
        std::map<std::pair<int, int>, float> left;
        for (size_t k = 0; k + 2 < P->size(); k += 3)
            left[{(int)lroundf(((*P)[k] - first[0]) / step[0]), (int)lroundf(((*P)[k + 1] - first[1]) / step[1])}] = (*P)[k + 2];
        f.x0 = first[0] - r, f.x1 = at[0].back() + r, f.y0 = first[1] - r, f.y1 = at[1].back() + r;
        while (!left.empty())
        {
            const auto k = left.begin()->first;
            const float z = left.begin()->second;
            auto level = [&](int i, int j) {
                const auto n = left.find({i, j});
                return n != left.end() && fabsf(n->second - z) <= 2.f;
            };
            int w = 1, h = 1;
            while (level(k.first + w, k.second))
                ++w;
            for (bool row = true; row;)
            {
                for (int i = 0; i < w && row; ++i)
                    row = level(k.first + i, k.second + h);
                h += row;
            }
            for (int i = 0; i < w; ++i)
                for (int j = 0; j < h; ++j)
                    left.erase({k.first + i, k.second + j});
            f.flat.push_back({first[0] + k.first * step[0] - 0.5f * r, first[1] + k.second * step[1] - 0.5f * r,
                              first[0] + (k.first + w - 1) * step[0] + 0.5f * r,
                              first[1] + (k.second + h - 1) * step[1] + 0.5f * r, z - low});
        }
    }
    else  // (a turret: no collision of its own in the data)
    {
        f.x0 = B[0], f.y0 = B[1], f.x1 = B[3], f.y1 = B[4];
        f.flat.push_back({B[0], B[1], B[3], B[4], 0.f});
    }
    return &(all[id] = f);
}

// A flat box: a rectangle of the piece's space at a height, at the piece's place and turn
struct Slab
{
    solid::BoxShape shape;
    solid::Xf at;
};
Slab MakeSlab(const float pos[3], float psi, float x0, float y0, float x1, float y1, float z)
{
    Slab s;
    const float thin = 0.5f;  // game units, half
    s.shape.half[0] = 0.5f * (x1 - x0) * solid::kHk, s.shape.half[1] = 0.5f * (y1 - y0) * solid::kHk;
    s.shape.half[2] = s.shape.half[3] = thin * solid::kHk;
    const float c = cosf(psi), sn = sinf(psi), mx = 0.5f * (x0 + x1), my = 0.5f * (y0 + y1);
    const float p[3] = {pos[0] + mx * c + my * sn, pos[1] - mx * sn + my * c, z + thin};
    s.at = solid::Pose(p, psi);
    return s;
}

// ---------------------------------------------------------------------------------------------------
// Workshop::GetGroundInfo 0x1402058d0
struct GroundInfo
{
    bool hit = false;              // something to stand on was met
    float z = 0.f;                 // GroundHeight
    int layer = -1;
    void* ref = nullptr;           // pSettledRef (none: the land)
    bool ceil = false;             // CeilingHeight, pCeilingRef
    float ceilZ = 0.f;
    void* ceilRef = nullptr;
    int rays = 0;                  // of five: how many found something under the feet (3 hold it)
    std::vector<void*> holding;    // SupportingRefsA
    bool crosses = false;          // Intersects: something stands in the footprint, 16 over the ground
    solid::Met by;
};

inline bool Level(const solid::Met& m) { return fabsf(m.normal[2]) > kUpright; }

// from: where the feet are let down from (default: Fallout 4's, the piece's height over its base, 128 at most, or the eye);
// without: a ref the feet go through (what it would snap to)
GroundInfo Ground(void* ref, const float pos[3], float psi, const float* from = nullptr, void* without = nullptr)
{
    GroundInfo g;
    void *p = Player(), *w = solid::World(p);
    const std::vector<float>* bb = BoundsOf(ref);
    const Feet* feet = FeetOf(ref);
    if (!w || !bb || !feet)
        return g;
    const SnapProps* sp = SnapPropsOf(ref);
    const bool clampUp = sp && sp->clamp > 0.f, any = sp && sp->anyGround;
    const float sink = SinkDepthOf(ref), high = (*bb)[5] - (*bb)[2], bottom = pos[2] + BaseZ(ref);
    float eye[3], top = bottom + std::min(high, 128.f);
    EyePos(p, eye);
    // the ceiling: over the eye, when the piece reaches over it
    if (!from && sink <= 0.f && eye[2] < (clampUp ? bottom : top))
    {
        float up0[3] = {pos[0], pos[1], clampUp || high < 16.f ? eye[2] : bottom};
        float up1[3] = {pos[0], pos[1], top + std::max(high, 16.f)}, h[3] = {};
        int layer = -1;
        void* r = nullptr;
        if (RaycastSkip(p, up0, up1, h, &layer, ref, nullptr, &r) && h[2] > eye[2] && layer != kLand)
            g.ceil = true, g.ceilZ = h[2], g.ceilRef = r;
    }
    top = from ? *from : std::max(top, eye[2]);
    if (g.ceil)
        top = std::min(top, g.ceilZ - 1.f);
    // the feet, let down from there to 128 under the piece (32 for one that stands on anything, 0 for one that sinks), and
    // a ball's radius more (its middle is on the piece's underside)
    const float under = 8.75f + (sink > 0.f ? 0.f : any ? 32.f : 128.f);
    const float way[3] = {0.f, 0.f, bottom - under - top};
    if (way[2] > -1.f)
        return g;
    const Slab whole = MakeSlab(pos, psi, feet->x0, feet->y0, feet->x1, feet->y1, top);
    const std::vector<solid::Body> bodies = solid::Near(w, (void*)&whole.shape, whole.at, way, [&](const solid::Body& b) {
        return Asked(b, kStandOn) && !Skip(ref, b.ref) && !(without && b.ref == without) && (any ? !(b.ref && IsActorRef(b.ref)) : Carries(b.ref));
    });
    float at[3] = {};
    auto down = [&](const std::function<bool(const solid::Met&)>& take) {
        float best = 1.f;
        for (const auto& f : feet->flat)
        {
            const Slab s = MakeSlab(pos, psi, f[0], f[1], f[2], f[3], top + f[4]);
            solid::Met m;
            if (solid::Cast(w, (void*)&s.shape, s.at, way, bodies, take, &m) && m.depth < best)
            {
                best = m.depth, g.hit = true, g.layer = m.layer, g.ref = m.ref;
                memcpy(at, m.at, sizeof at);
            }
        }
    };
    down(Level);
    if (!g.hit)  // OURS(no-slope-limit), the creator, 21 Dec: only steep ground there, the land's or a hill's mesh's
        down([](const solid::Met& m) { return fabsf(m.normal[2]) > 0.3f && (m.layer == kLand || Earth(m.ref)); });
    if (!g.hit)
        return g;
    // the land's mesh is met half a Havok unit (3.5) over its surface, its convex radius: its own height there (a ray would
    // step from the held piece's underside past land it stands on)
    g.z = at[2];
    float land = 0.f;
    if (g.layer == kLand && LandNearPlayer(at[0], at[1], &land) && fabsf(land - at[2]) < 8.f)
        g.z = land;
    // five rays down through the footprint, from 16 over the ground (48 for a piece that sinks) to 48 under it
    const float over = 16.f + (sink > 0.f ? 32.f : 0.f), c = cosf(psi), sn = sinf(psi), k = 0.9f;
    const float x0 = feet->x0 * k, y0 = feet->y0 * k, x1 = feet->x1 * k, y1 = feet->y1 * k;
    const float lx[5] = {x0, x0, x1, x1, 0.f}, ly[5] = {y0, y1, y1, y0, 0.f};
    for (int i = 0; i < 5; ++i)
    {
        const float wx = pos[0] + lx[i] * c + ly[i] * sn, wy = pos[1] - lx[i] * sn + ly[i] * c;
        const float from[3] = {wx, wy, g.z + over}, to[3] = {wx, wy, g.z - 48.f};
        void* r = nullptr;
        if (!HeldThere(from, to, ref, &r))
            continue;
        ++g.rays;
        if (r)
            g.holding.push_back(r);
    }
    // the footprint, flat at the rays' start: a wall, a post or a settler standing in it
    if (!(sp && sp->noSimple))
    {
        const Slab s = MakeSlab(pos, psi, x0, y0, x1, y1, g.z + over);
        for (const solid::Body& b : solid::Near(w, (void*)&s.shape, s.at, solid::kStill, [&](const solid::Body& b) {
                 // OURS(no-slope-limit): a hillside it stands on, by its lowest foot or one of the five points, isn't in its
                 // way (New Vegas's hills are several rock meshes run into each other)
                 if (b.layer == kLand || !Asked(b, kCrosses) || !InWay(ref, b.ref))
                     return false;
                 return !((b.ref == g.ref || std::find(g.holding.begin(), g.holding.end(), b.ref) != g.holding.end()) && Earth(b.ref));
             }))
            if (solid::Meets(w, (void*)&s.shape, s.at, 0.f, b, &g.by))
            {
                g.crosses = true;
                break;
            }
    }
    return g;
}

// ---------------------------------------------------------------------------------------------------
// The overlap of a piece that isn't snapped (the end of Workshop::Update): what stands in its footprint, then what its own
// shapes are more than 7 units into. What holds it up is let off there, and what it hangs on (InTheWay).
int g_overlapOn = -1;  // [Build] bWorldOverlap (1); ws_build_worldoverlap in tests
bool OverlapOn()
{
    if (g_overlapOn < 0)
        g_overlapOn = GetPrivateProfileIntA("Build", "bWorldOverlap", 1,
                                            (g_dir + "Data\\NVSE\\Plugins\\NVWorkshop.ini").c_str()) != 0;
    return g_overlapOn > 0;
}

bool CutsInto(void* ref, const float pos[3], float psi, const GroundInfo& g, bool sunk, solid::Met* by)
{
    void* w = solid::World(Player());
    const std::vector<float>* bb = BoundsOf(ref);
    if (!w || !bb)
        return false;
    auto counts = [&](const solid::Body& b) {
        // (bipeds, alive or dead: hknpWorkshopIntersectCollector leaves layer 8 out; ours: the dead too)
        if (!Asked(b, kCutsInto) || b.layer == 8 || b.layer == 29 || !InWay(ref, b.ref))
            return false;
        if (b.ref && (b.ref == g.ref || std::find(g.holding.begin(), g.holding.end(), b.ref) != g.holding.end()))
            return false;
        return !(sunk && Earth(b.ref));  // a piece put into the earth goes into the hill's mesh as into the land
    };
    auto meets = [&](void* shape, const solid::Xf& at) {
        for (const solid::Body& b : solid::Near(w, shape, at, solid::kStill, counts))
            if (solid::Meets(w, shape, at, kDeep, b, by))
                return true;
        return false;
    };
    const solid::Xf here = solid::Pose(pos, psi);
    bool own = false;
    if (!IsActorRef(ref))
        for (const solid::Part& p : solid::PartsOf(ref))
        {
            if (!In(p.layer, kCutsInto | kStandOn))
                continue;
            own = true;
            if (meets(p.shape, solid::Mul(here, p.at)))
                return true;
        }
    if (own)
        return false;
    // a turret (its bodies are bones, late behind the ref), or a piece without collision: its bounds
    const std::vector<float>& B = *bb;
    solid::BoxShape box;
    for (int k = 0; k < 3; ++k)
        box.half[k] = 0.5f * (B[3 + k] - B[k]) * solid::kHk;
    const float c = cosf(psi), sn = sinf(psi), mx = 0.5f * (B[0] + B[3]), my = 0.5f * (B[1] + B[4]);
    const float mid[3] = {pos[0] + mx * c + my * sn, pos[1] - mx * sn + my * c, pos[2] + 0.5f * (B[2] + B[5])};
    return meets(&box, solid::Pose(mid, psi));
}

// what a thing is called to the player
std::string Name(const solid::Met& m)
{
    if (!m.ref)
        return "the ground";
    void* b = BaseForm(m.ref);
    const char* full = ((const char*(__thiscall*)(void*))0x0055d520)(m.ref);  // the ref's name (its base's FULL)
    if (full && *full)
        return full;
    if (b && clutter::Scrappable(FormID(m.ref)))  // (a wheel rim by a lamp's leg was "something solid")
        return clutter::LabelOf(FormID(b)) + ", which can be scrapped";
    const char* path = menu::ModelPath(b);
    const std::string s = path ? path : "";
    auto has = [&](const char* t) { return std::search(s.begin(), s.end(), t, t + strlen(t), [](char x, char y) {
                                        return tolower((unsigned char)x) == y; }) != s.end(); };
    return FormType(b) == 0x25 || has("\\trees\\") ? "a tree" : Earth(m.ref) ? "a rock" : has("fence") ? "a fence"
           : has("vehicle") ? "a wreck" : has("architecture\\") || has("dungeons\\") ? "a building" : "something solid";
}

// "" or why an unsnapped piece can't stand at a pose. stand: the height of the ground the hold found under it; the feet are
// let down from just over that, not from over the piece: what stands higher there is in its way, not under it. hungOn: what
// it hangs on isn't in its way (the end of CastSelection's branches)
std::string InTheWay(void* ref, const float pos[3], float psi, float stand, bool onWall, const std::vector<UInt32>& hungOn,
                     solid::Met* by = nullptr)
{
    solid::Met m;
    const float own = pos[2] + BaseZ(ref), sink = SinkDepthOf(ref), from = std::max(own, stand) + 16.f + (sink > 0.f ? 32.f : 0.f);
    GroundInfo g = Ground(ref, pos, psi, &from);
    if (onWall)  // (what is under a picture doesn't hold it)
        g.ref = nullptr, g.holding.clear();
    for (UInt32 id : hungOn)
        g.holding.push_back(LookupForm(id));
    bool cut = !onWall && g.crosses;
    if (cut)
        m = g.by;
    else
        cut = CutsInto(ref, pos, psi, g, sink > 0.f || own < stand - 2.f, &m);
    if (by)
        *by = m;
    if (!cut)
        return "";
    static UInt32 said = 0;  // each thing once, by its ids: "something solid" alone told a tester nothing
    if (const UInt32 id = m.ref ? FormID(m.ref) : 1; id != said)
    {
        said = id;
        void* b = m.ref ? BaseForm(m.ref) : nullptr;
        const char* path = b ? menu::ModelPath(b) : nullptr;
        Log("hold: %08X at %.0f %.0f %.0f is stopped by %08X (base %08X, %s, layer %d)", FormID(ref), pos[0], pos[1], pos[2],
            m.ref ? id : 0, b ? FormID(b) : 0, path && *path ? path : "no mesh", m.layer);
    }
    return "in the way: " + Name(m);
}

// Does something of New Vegas's stand where a snap would put the piece (Update 0x1401ef4e0, f4g_1401ef4e0.cpp:2684)? A box of
// its bounds, or its overrides, 8 shorter on each side (a thin side: a fifth), and the bodies it meets: not the target, nor
// what carries the piece there and stands at another height, nor people. OURS(snap-into-ours): pieces of ours aren't asked,
// Evaluate has those. 1: something does, the snap isn't made; 2: all of the piece is under the ground, it can't be placed
int SnapPlace(void* ref, void* target, const float pos[3], float psi, solid::Met* by, const float* from = nullptr)
{
    void* w = solid::World(Player());
    const std::vector<float>* bb = BoundsOf(ref);
    const SnapProps* sp = SnapPropsOf(ref);
    if (!w || !bb || !target || (sp && sp->mustSnap) || !OverlapOn())
        return 0;
    float v[6];
    std::copy(bb->begin(), bb->begin() + 6, v);
    v[2] += SinkDepthOf(ref);
    if (sp && sp->bXY != 0.f)
        v[3] = v[4] = 0.5f * sp->bXY, v[0] = v[1] = -v[3];
    else if (sp)
    {
        const float over[6] = {sp->bXmin, sp->bYmin, sp->bZmin, sp->bXmax, sp->bYmax, sp->bZmax};
        for (int k = 0; k < 6; ++k)
            v[k] = over[k] != 0.f ? over[k] : v[k];
    }
    solid::BoxShape box;
    float mid[3];
    for (int k = 0; k < 3; ++k)
    {
        const float side = v[3 + k] - v[k], in = side > 16.f ? 8.f : side * 0.2f;
        box.half[k] = std::max(0.1f, 0.5f * side - in) * solid::kHk, mid[k] = 0.5f * (v[k] + v[3 + k]);
    }
    const float c = cosf(psi), sn = sinf(psi);
    const float at[3] = {pos[0] + mid[0] * c + mid[1] * sn, pos[1] - mid[0] * sn + mid[1] * c, pos[2] + mid[2]};
    const GroundInfo g = Ground(ref, pos, psi, from, target);
    auto carries = [&](void* r) {
        return (r == g.ref || std::find(g.holding.begin(), g.holding.end(), r) != g.holding.end()) &&
               fabsf(RefPos(r)[2] - pos[2]) > 0.01f;
    };
    static const UInt32 kMask = Layers({1, 2, 4, 8, 26, 29});  // 0x24000116
    const solid::Xf pose = solid::Pose(at, psi);
    for (const solid::Body& b : solid::Near(w, &box, pose, solid::kStill, [&](const solid::Body& b) {
             // OURS(no-slope-limit): a hill's meshes are never in a snap's way (a fence line runs through them)
             return b.ref && b.ref != target && Asked(b, kMask) && InWay(ref, b.ref) && !IsActorRef(b.ref) && !Earth(b.ref) &&
                    !carries(b.ref);
         }))
        if (solid::Meets(w, &box, pose, 0.f, b, by))
            return 1;
    if (!g.hit || !(g.layer == kLand || Earth(g.ref)))
        return 0;
    float up[3] = {pos[0], pos[1], g.z + 128.f}, down[3] = {pos[0], pos[1], g.z - 128.f}, h[3] = {0.f, 0.f, g.z};
    RaycastSkip(Player(), up, down, h, nullptr, ref);  // GroundHeightAtCenter
    return (int)std::min(g.z, h[2]) >= (int)(pos[2] + BaseZ(ref) + (*bb)[5] - (*bb)[2]) ? 2 : 0;
}
// ... the hold asks every frame of a place that stays the same: the answer is kept for 8 frames
int SnapPlace(void* ref, UInt32 to, float x, float y, float z, float psi)
{
    static struct { UInt32 ref, to, frame; float at[4]; int is; } was = {};
    const float at[4] = {x, y, z, psi};
    if (was.ref != FormID(ref) || was.to != to || g_frame - was.frame >= 8 || memcmp(was.at, at, sizeof at))
    {
        solid::Met by;
        was = {FormID(ref), to, g_frame, {x, y, z, psi}, SnapPlace(ref, LookupForm(to), at, psi, &by)};
    }
    return was.is;
}
}  // namespace hold4
