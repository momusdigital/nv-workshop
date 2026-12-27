// ws_ghost.inc: a see-through copy of a piece (tools/ghost_esp.py; a STAT at 0xE000 | the piece's id & 0xFFF), and the soft
// green shell the aimed piece wears (since 26 Dec; before, thin green lines: "the green outline ... looks pretty bad"). Two uses:
//
// 1. Where a piece was destroyed (the creator, 24 Dec): "you can either repair or scrap it. And if you scrap it, you get
//    nothing back, but repairing it just makes it easier for you just to walk around pressing R to be able to repair your base".
//    ws_break.inc leaves the copy where the piece stood; aimed at, it wears the shell too. It has no collision and is no piece: nothing counts it, cuts the
//    navmesh for it or walks round it. In build mode, aimed at: R builds the piece again for a repair's price, X clears it
//    away. The game keeps it in the save as any placed ref; what piece it stands for is its base. A piece built where one
//    stands clears it too. It shows in build mode alone (the creator, 26 Dec: "That should only show when you're in the build
//    mode"): Show below.
// 2. A placed piece under build mode's crosshair wears the shell (Fallout 4 outlines it). The first way was an effect
//    shader, which draws the piece's own faces again at the same depth and flickered all over it (outline_esp.py).
//
// A turret whose floor is gone blows up and leaves its copy, which can be built again once there is a floor under it
// ("If their floor is blown out, the turret is destroyed. There's like an explosion"): Perch below. "Outline" below is the copy.

namespace ghost
{
const UInt32 kFirst = 0xE000u, kEnd = 0xF000u, kTurrets = 0xD000u;
const UInt32 kTurretBlast = 0x000CDA77;  // FalloutNV.esm HVTurretExplosion: the look and the sound, no force and no damage
const int kCoats = 2;         // of a box's thin edges; a piece's shell is one
UInt32 g_aimed = 0;           // the one under build mode's crosshair
bool g_wear = false;          // ... and it hasn't its lines yet
int g_left = 0, g_rebuilt = 0, g_cleared = 0, g_refused = 0, g_blown = 0;  // tests

UInt32 Low(void* ref) { return ref && BaseForm(ref) ? FormID(BaseForm(ref)) & 0xFFFFFFu : 0; }
bool Is(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    if (!b || FormType(b) != 0x20 || (FormID(b) & 0xFFFFFFu) < kFirst || (FormID(b) & 0xFFFFFFu) >= kEnd)
        return false;
    const char* file = *(const char**)((char*)b + 0x10);
    return file && !_stricmp(file + 0x20, "NVWorkshop.esp");
}
UInt32 BaseOf(UInt32 piece) { return ModID(0xFE000000u | kFirst | (piece & 0xFFFu)); }  // the outline of a piece's base
UInt32 PieceOf(void* ref)  // the piece's base an outline stands for: pieces are 800.., turrets D000..
{
    const UInt32 low = Low(ref) & 0xFFFu;
    return ModID(0xFE000000u | (low < 0x800u ? kTurrets | low : low));
}
const std::vector<float>* Box(UInt32 piece)
{
    const auto it = g_bounds.find(piece & 0xFFFFFFu);
    return it == g_bounds.end() ? nullptr : &it->second;
}
std::vector<void*> Standing()  // the outlines standing in the world
{
    std::vector<void*> v;
    refs::Walk(refs::kOurs, [&](void* f) {
        if (Is(f) && !build::IsGone(f))
            v.push_back(f);
    });
    return v;
}
// Drawn in build mode, hidden outside it. Every frame: a cell that comes in brings its outlines' 3D as the mesh has it, shown.
std::vector<UInt32> g_all;  // the outlines standing, by id
DWORD g_allAt = 0;          // looked for at; 0: look again now
void Show()
{
    const DWORD now = GetTickCount();
    if (!g_allAt || now - g_allAt >= 250)
    {
        g_all.clear(), g_allAt = now ? now : 1;
        for (void* g : Standing())
            g_all.push_back(FormID(g));
    }
    for (UInt32 id : g_all)
    {
        void* g = LookupForm(id);
        char* root = g && Is(g) ? (char*)Get3D(g) : nullptr;
        if (!root)
            continue;
        UInt32& f = *(UInt32*)(root + 0x30);  // NiAVObject flags, 1: hidden
        f = build::g_mode ? f & ~1u : f | 1u;
    }
}
void Middle(const float* pos, float yaw, const std::vector<float>& B, float out[3])
{
    const float lx = (B[0] + B[3]) / 2, ly = (B[1] + B[4]) / 2, c = cosf(yaw), s = sinf(yaw);
    out[0] = pos[0] + lx * c + ly * s, out[1] = pos[1] - lx * s + ly * c, out[2] = pos[2] + (B[2] + B[5]) / 2;
}

// ---------------------------------------------------------------------------------------------------
// The lines on a placed piece

struct Xf  // NiTransform: NiAVObject's local one at +0x34, its world one at +0x68
{
    float r[3][3];
    float t[3];
    float s;
};
Xf operator*(const Xf& a, const Xf& b)
{
    Xf c;
    for (int i = 0; i < 3; ++i)
    {
        c.t[i] = a.t[i] + a.s * (a.r[i][0] * b.t[0] + a.r[i][1] * b.t[1] + a.r[i][2] * b.t[2]);
        for (int j = 0; j < 3; ++j)
            c.r[i][j] = a.r[i][0] * b.r[0][j] + a.r[i][1] * b.r[1][j] + a.r[i][2] * b.r[2][j];
    }
    c.s = a.s * b.s;
    return c;
}
struct Worn
{
    std::vector<void*> node;
    std::vector<Xf> at;  // where each stands on the thing; empty: where the thing itself is
    Xf was = {};         // the thing's own place when they were last put there
};
std::map<UInt32, Worn> g_worn;  // ref -> its lines (several: a settler's bed and job are lit with it)

void NiRelease(void* o)
{
    if (o && InterlockedDecrement((volatile LONG*)((char*)o + 4)) == 0)
        (*(void(__thiscall**)(void*))(*(char**)o + 4))(o);  // NiRefObject::DeleteThis
}
void Detach(void*& n)
{
    if (!n)
        return;
    if (void* parent = *(void**)((char*)n + 0x18))  // (none any more: its cell went, and took it off)
    {
        void* out = nullptr;
        ((void(__thiscall*)(void*, void*, void**))(*(char***)parent)[0xE4 / 4])(parent, n, &out);  // NiNode::DetachChild
        NiRelease(out);
    }
    NiRelease(n);
    n = nullptr;
}
void Drop(Worn& w)
{
    for (void*& n : w.node)
        Detach(n);
    w.node.clear();
}
void TakeOff(UInt32 id)
{
    const auto it = g_worn.find(id);
    if (it != g_worn.end())
        Drop(it->second), g_worn.erase(it);
}
void TakeOffAll()
{
    for (auto& kv : g_worn)
        Drop(kv.second);
    g_worn.clear();
}
void Put(void* node, const Xf& at)  // a node's place in its parent, drawn there from this frame on
{
    alignas(16) UInt8 room[0x50] = {};
    *(Xf*)((char*)node + 0x34) = at;
    ((void*(__thiscall*)(void*, float, int, int))0x0043D410)(room, 0.f, 0, 0);     // NiUpdateData
    ((void(__thiscall*)(void*, void*))0x00A59C60)(node, room);                     // NiAVObject::Update
}
// where the piece is now: a held or moved one takes its lines along; false when it has none to go with
bool Place(UInt32 id, Worn& w)
{
    void* r = LookupForm(id);
    char* root = r && !build::IsGone(r) ? (char*)Get3D(r) : nullptr;
    void* parent = root ? *(void**)(root + 0x18) : nullptr;
    if (!parent || w.node.empty() || *(void**)((char*)w.node[0] + 0x18) != parent)
        return false;
    const Xf here = *(const Xf*)(root + 0x34);
    if (!memcmp(&w.was, &here, sizeof here))
        return true;
    w.was = here;
    for (size_t i = 0; i < w.node.size(); ++i)
        Put(w.node[i], w.at.empty() ? here : here * w.at[i]);
    return true;
}
void Follow()
{
    for (auto it = g_worn.begin(); it != g_worn.end();)
        if (Place(it->first, it->second))
            ++it;
        else
            Drop(it->second), it = g_worn.erase(it);
}

// the mesh of a thing's lines: a piece's, or the piece's an outline stands for, or that of one of New Vegas's own
// scrappable things (v<base>.nif, FalloutNV.esm's); "" when this data has none (the caller falls back)
std::string LinesOf(void* ref)
{
    char path[64] = "";
    void* base = BaseForm(ref);
    if (Is(ref) || build::IsPiece(ref))
    {
        const UInt32 piece = Is(ref) ? PieceOf(ref) & 0xFFFFFFu : Low(ref);
        void* own = LookupForm(BaseOf(piece));
        if (own && FormType(own) == 0x20)
            snprintf(path, sizeof path, "nvws\\ghost\\%06x.nif", (unsigned)piece);
    }
    else if (base && FormID(base) < 0x01000000u)
    {
        static std::map<UInt32, bool> have;
        const UInt32 id = FormID(base);
        snprintf(path, sizeof path, "nvws\\ghost\\v%06x.nif", (unsigned)id);
        auto it = have.find(id);
        if (it == have.end())
            it = have.emplace(id, GetFileAttributesA((g_dir + "Data\\meshes\\" + path).c_str()) != INVALID_FILE_ATTRIBUTES).first;
        if (!it->second)
            path[0] = 0;
    }
    return path;
}
// the lines' colour: green, or one of the twins the mesh carries hidden (ghost_esp.py): red for a carried piece that can't go
// there (state 2), yellow for the world's scrap (4: SetSelectedEditItem 0x1402077d0's 1.0, 0.843, 0)
void PaintNode(void* n, int st)
{
    const auto at = [](void* p, unsigned i) -> void* {  // NiNode::GetAt, within its child list
        return p && i < *(UInt16*)((char*)p + 0xA4) ? ((void*(__thiscall*)(void*, unsigned))0x0043B4A0)(p, i) : nullptr;
    };
    void* in = at(n, 0);
    unsigned show = st == 2 ? 1 : st == 4 ? 2 : 0;
    if (!at(in, show))  // (outlines of an older data build: green alone)
        show = 0;
    for (unsigned i = 0; i < 3; ++i)
        if (void* s = at(in, i))
        {
            UInt32& f = *(UInt32*)((char*)s + 0x30);  // NiAVObject flags, 1: hidden
            f = i == show ? f & ~1u : f | 1u;
        }
}
void Paint(UInt32 id, int st)
{
    const auto w = g_worn.find(id);
    if (w != g_worn.end())
        for (void* n : w->second.node)
            PaintNode(n, st);
}
// A box's twelve edges round what the thing draws, for one of New Vegas's own that has no lines: another mod put its own mesh
// there (a car mod's wrecks, 24 Dec; their records hold no size, so the loaded triangles are measured). Each edge is
// bar.nif (ghost_esp.py), one unit long and wide, stretched by its matrix.
std::vector<Xf> BoxEdges(char* root)
{
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    const Xf w = *(const Xf*)(root + 0x68);
    WalkNiTree(root, 0, [&](char* n) {
        const char** rtti = ((const char**(__thiscall*)(void*))(*(void***)n)[2])(n);  // NiObject::GetRTTI: its name first
        if (!rtti || !rtti[0] || strncmp(rtti[0], "NiTri", 5) || (*(UInt32*)(n + 0x30) & 1))
            return;
        const char* d = *(char**)(n + 0xB8);                   // NiGeometry's data: vertex count +8, vertices +20
        const float* v = d ? *(const float**)(d + 0x20) : nullptr;
        if (!v || w.s <= 0.f)
            return;
        const Xf g = *(const Xf*)(n + 0x68);
        for (int k = *(const UInt16*)(d + 8); k > 0; --k, v += 3)
        {
            float q[3];
            for (int i = 0; i < 3; ++i)
                q[i] = g.t[i] + g.s * (g.r[i][0] * v[0] + g.r[i][1] * v[1] + g.r[i][2] * v[2]) - w.t[i];
            for (int i = 0; i < 3; ++i)
            {
                const float x = (w.r[0][i] * q[0] + w.r[1][i] * q[1] + w.r[2][i] * q[2]) / w.s;
                lo[i] = std::min(lo[i], x), hi[i] = std::max(hi[i], x);
            }
        }
    });
    std::vector<Xf> out;
    if (!(hi[0] > lo[0]))
        return out;
    const float diag = sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]));
    const float wide = 2.f * std::min(1.1f, std::max(0.35f, 0.004f * diag));  // ghost_esp.py mesh()'s
    for (int i = 0; i < 3; ++i)
        lo[i] -= 1.f, hi[i] += 1.f;
    for (int a = 0; a < 3; ++a)
        for (int k = 0; k < 4; ++k)
        {
            const int b = (a + 1) % 3, c = (a + 2) % 3;
            Xf e = {};
            e.s = 1.f;
            e.r[a][0] = hi[a] - lo[a] + wide, e.r[b][1] = wide, e.r[c][2] = wide;
            e.t[a] = (lo[a] + hi[a]) / 2.f, e.t[b] = k & 1 ? hi[b] : lo[b], e.t[c] = k & 2 ? hi[c] : lo[c];
            out.push_back(e);
        }
    return out;
}

// a mesh of ours loaded onto a node, with a count of its own; null when it didn't load
void* Attach(void* parent, const char* path)
{
    void* n = ((void*(__cdecl*)(const char*))0x0081e460)(path);  // LoadAndCloneModel
    if (!n)
    {
        Log("ghost: %s didn't load", path);
        return nullptr;
    }
    InterlockedIncrement((volatile LONG*)((char*)n + 4));
    ((void(__thiscall*)(void*, void*, int))(*(char***)parent)[0xDC / 4])(parent, n, 1);  // NiNode::AttachChild
    // render state for a tree we loaded ourselves, as EnsureLightingProperty 0x004B6F90 does it after attaching
    ((void(__thiscall*)(void*))0x00A5A040)(n);
    ((void(__cdecl*)(void*, bool, bool))0x00B57E30)(n, false, false);
    return n;
}

bool Wear(void* ref)
{
    if (!ref)
        return false;
    TakeOff(FormID(ref));
    char* root = (char*)Get3D(ref);
    void* parent = root ? *(void**)(root + 0x18) : nullptr;
    if (!parent)
        return false;
    std::string path = LinesOf(ref);
    Worn w;
    if (path.empty() && FormType(ref) == kFormType_Reference && !build::IsPiece(ref) && !Is(ref))
    {
        path = "nvws\\ghost\\bar.nif";
        const std::vector<Xf> box = BoxEdges(root);
        for (int k = 0; k < kCoats; ++k)
            w.at.insert(w.at.end(), box.begin(), box.end());
        if (box.empty())
            path.clear();
    }
    if (path.empty())
        return false;
    for (size_t k = w.at.empty() ? 1 : w.at.size(); k > 0; --k)
    {
        void* n = Attach(parent, path.c_str());
        if (!n)
        {
            Drop(w);
            return false;
        }
        w.node.push_back(n);
    }
    if (!Place(FormID(ref), w))
    {
        Log("ghost: %s didn't go on %08X", path.c_str(), FormID(ref));
        Drop(w);
        return false;
    }
    g_worn[FormID(ref)] = w;
    return true;
}

// ---------------------------------------------------------------------------------------------------
// Where a piece was destroyed

// a new ref of `base` at a spot, or null (as build::RemadeHere finds the one it made)
void* Make(UInt32 base, const float at[3], float yaw)
{
    std::set<UInt32> before;
    build::ForEachDynRef([&](void* f) {
        if (FormID(BaseForm(f)) == base)
            before.insert(FormID(f));
    });
    placer::PlaceAtMe(base, at, yaw);
    void* made = nullptr;
    build::ForEachDynRef([&](void* f) {
        if (!made && FormID(BaseForm(f)) == base && !build::IsGone(f) && !before.count(FormID(f)))
            made = f;
    });
    if (made)
        MoveStaticRef(made, at[0], at[1], at[2], yaw * 57.29578f);
    return made;
}

// the piece is about to be deleted: its outline stands there from now on
void Leave(void* piece)
{
    const UInt32 base = BaseOf(Low(piece));
    void* own = LookupForm(base);
    if (!own || FormType(own) != 0x20)
        return;
    const float* p = RefPos(piece);
    const float at[3] = {p[0], p[1], p[2]};
    void* g = Make(base, at, RefRot(piece)[2]);
    if (!g)
    {
        Log("ghost: no outline could be left for %08X", FormID(piece));
        return;
    }
    build::Persist(g);
    g_allAt = 0, Show();
    ++g_left;
    Log("ghost: %08X stands where %08X (base %08X) was destroyed", FormID(g), FormID(piece), FormID(BaseForm(piece)));
}

// is there anything under a piece at this spot? rays from 16 over its bottom to 24 under it, at its middle and its four
// corners pulled in to 0.9 (build::SettledOn's); two of the five are enough
bool Held(const float* pos, float yaw, const std::vector<float>& B, float bottom, void* skip, std::string* what = nullptr)
{
    const float c = cosf(yaw), s = sinf(yaw), mx = (B[0] + B[3]) / 2, my = (B[1] + B[4]) / 2, hx = (B[3] - B[0]) * 0.45f,
                hy = (B[4] - B[1]) * 0.45f;
    int n = 0;
    for (int i = 0; i < 5; ++i)
    {
        const float lx = mx + (i ? (i & 1 ? -hx : hx) : 0.f), ly = my + (i ? (i & 2 ? -hy : hy) : 0.f);
        const float x = pos[0] + lx * c + ly * s, y = pos[1] - lx * s + ly * c;
        const float from[3] = {x, y, pos[2] + bottom + 16.f}, to[3] = {x, y, pos[2] + bottom - 24.f};
        float hit[3];
        int layer = -1;
        void* on = nullptr;
        if (!RaycastSkip(Player(), from, to, hit, &layer, skip, nullptr, &on))
            continue;
        if (layer == 4 && !(on && build::IsPiece(on) && !build::IsGone(on)))  // loose things, a broken floor's boards too
            continue;
        ++n;
        if (what)
            *what += " layer " + std::to_string(layer) + " at " + std::to_string((int)(hit[2] - pos[2] - bottom));
    }
    return n >= 2;
}

wsdaily::RepairQuote QuoteOf(void* g) { return wsdaily::QuoteBase(PieceOf(g), settlers::SiteOfRef(g)); }

bool Rebuild(void* g)
{
    const UInt32 base = PieceOf(g);
    void* b = LookupForm(base);
    const std::vector<float>* B = Box(base);
    if (!b)
        return false;
    const float* p = RefPos(g);
    const float at[3] = {p[0], p[1], p[2]}, yaw = RefRot(g)[2];
    if ((base & 0xFFFFFFu) >= kTurrets && B && !Held(at, yaw, *B, (*B)[2], nullptr))
    {
        ++g_refused;
        build::Msg("Rebuild what it stood on first.");
        return false;
    }
    const int site = settlers::SiteOfRef(g);
    const wsdaily::RepairQuote q = QuoteOf(g);
    if (!q.ok)
    {
        ++g_refused;
        build::Msg("Can't rebuild it: %s.", wsdaily::QuoteText(q, true).c_str());
        return false;
    }
    void* made = Make(base, at, yaw);
    if (!made)
        return false;
    stock::Take(q.cost, site);
    build::DeleteRef(g);
    g_aimed = 0;
    build::Placed(made);
    for (auto fn : build::g_onBuilt)
        fn(made);
    build::CheckStack(made, build::ForcedStack(made));
    settlers::Recalculate();
    ++g_rebuilt;
    build::Msg("Rebuilt (%s).", wsdaily::QuoteText(q, false).c_str());
    Log("ghost: %08X (base %08X) built again for %s", FormID(made), base, wsdaily::QuoteText(q, false).c_str());
    return true;
}

// the outline the crosshair's ray crosses first, before `to` (what the ray met, or its end). One the eye is inside of (a
// prefab room's) only when no other is met.
void* Under(const float from[3], const float to[3])
{
    const float d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    void *best = nullptr, *round = nullptr;
    float at = 2.f;
    for (void* r : Standing())
    {
        const std::vector<float>* B = Box(PieceOf(r));
        if (!B)
            continue;
        float l[3], ld[3], t0 = 0.f, t1 = 1.f;
        RefLocal(r, from, d, l, ld);
        for (int k = 0; k < 3 && t0 <= t1; ++k)
        {
            const float lo = (*B)[k] - 4.f, hi = (*B)[k + 3] + 4.f;
            if (fabsf(ld[k]) < 1e-4f)
            {
                if (l[k] < lo || l[k] > hi)
                    t0 = 2.f;
                continue;
            }
            const float a = (lo - l[k]) / ld[k], b = (hi - l[k]) / ld[k];
            t0 = std::max(t0, std::min(a, b)), t1 = std::min(t1, std::max(a, b));
        }
        if (t0 > t1)
            continue;
        if (t0 <= 0.f)
            round = r;
        else if (t0 < at)
            at = t0, best = r;
    }
    return best ? best : round;
}

// how much of box A (of ref a) lies in box B (of ref b): of its 5 x 5 x 5 points, the part within `pad` of B
float Within(void* a, const std::vector<float>& A, void* b, const std::vector<float>& B, float pad)
{
    int in = 0;
    const float up[3] = {0.f, 0.f, 1.f}, yaw = RefRot(a)[2];
    for (int k = 0; k < 125; ++k)
    {
        const std::vector<float> P = {A[0] + (A[3] - A[0]) * (k % 5) / 4.f, A[1] + (A[4] - A[1]) * (k / 5 % 5) / 4.f, A[2] + (A[5] - A[2]) * (k / 25) / 4.f};
        const std::vector<float> dot = {P[0], P[1], P[2], P[0], P[1], P[2]};
        float w[3], l[3], ld[3];
        Middle(RefPos(a), yaw, dot, w);
        RefLocal(b, w, up, l, ld);
        in += l[0] > B[0] - pad && l[0] < B[3] + pad && l[1] > B[1] - pad && l[1] < B[4] + pad && l[2] > B[2] - pad && l[2] < B[5] + pad;
    }
    return in / 125.f;
}

// build::CrosshairPiece, in build mode: the piece it found, or null when an outline stands before it (a piece standing in
// the outline, a bed in a lost room, wins). `met`: the ray met
// something at `to`
void* Before(void* piece, const float from[3], const float to[3])
{
    const UInt32 was = g_aimed;
    g_aimed = 0;
    if (void* g = from ? Under(from, to) : nullptr)
    {
        float l[3], ld[3];
        const float up[3] = {0.f, 0.f, 1.f};
        RefLocal(g, to, up, l, ld);
        const std::vector<float>& B = *Box(PieceOf(g));
        bool in = piece != nullptr;
        for (int k = 0; k < 3; ++k)
            in = in && l[k] > B[k] - 2.f && l[k] < B[k + 3] + 2.f;
        if (!in)
            g_aimed = FormID(g);
    }
    if (g_aimed != was)
    {
        TakeOff(was);
        if (g_aimed)  // (in place of a piece's: build's own highlight goes with its target)
            g_wear = true;
    }
    return g_aimed ? nullptr : piece;
}

// the key bar's texts for the outline aimed at; "" for none
std::string Hint()
{
    void* g = g_aimed ? LookupForm(g_aimed) : nullptr;
    if (!g || !Is(g))
        return "";
    static UInt32 at = 0;
    static DWORD when = 0;
    static bool ok = false;
    if (g_aimed != at || GetTickCount() - when > 500)
        at = g_aimed, when = GetTickCount(), ok = QuoteOf(g).ok;
    return std::string(ok ? "" : "~") + "R) REBUILD   X) CLEAR   TAB) LEAVE";
}

// build mode, every frame, after the crosshair
void Keys()
{
    static UInt32 told = 0;
    const bool r = KeyPressed(wsdaily::kRepairKey), x = g_aimed && KeyPressed('X');
    void* g = g_aimed ? LookupForm(g_aimed) : nullptr;
    if (!g || !Is(g) || build::IsGone(g))
    {
        g_aimed = 0;
        if (told)
            clutter::HudDropPrompt(), told = 0;
        return;
    }
    clutter::g_yield = true;  // R and X are this one's
    if (g_wear)
        g_wear = false, Wear(g);
    if (told != g_aimed)
    {
        told = g_aimed;
        const wsdaily::RepairQuote q = QuoteOf(g);
        const std::string name = menu::PieceName(PieceOf(g)), say = q.ok ? "R) Rebuild (" + wsdaily::QuoteText(q, false) + ")" :
            "Rebuilding needs " + wsdaily::QuoteText(q, true);
        clutter::HudMessage((name + " destroyed. " + say).c_str(), true);
    }
    else
        clutter::HudKeepPrompt();
    if (menu::KeysElsewhere() || menu::ConfirmBusy())
        return;
    if (r)
        Rebuild(g);
    else if (x)
    {
        Log("ghost: %08X cleared", g_aimed);
        build::DeleteRef(g);
        ++g_cleared, g_aimed = 0;
        build::Msg("Cleared.");
    }
}

// a piece built or moved to where an outline's piece stood: that one is replaced (the new one takes most of its room, or
// stands mostly within it and is no small thing beside it: a fence in a wall's place, not a bed in a lost room)
void Placed(void* ref)
{
    const std::vector<float>* B = BoundsOf(ref);
    if (!B || !build::IsPiece(ref))
        return;
    const auto size = [](const std::vector<float>& b) {
        return sqrtf((b[3] - b[0]) * (b[3] - b[0]) + (b[4] - b[1]) * (b[4] - b[1]) + (b[5] - b[2]) * (b[5] - b[2]));
    };
    for (void* g : Standing())
    {
        const std::vector<float>* G = Box(PieceOf(g));
        if (!G)
            continue;
        if (Within(g, *G, ref, *B, 6.f) > 0.5f || (size(*B) > 0.5f * size(*G) && Within(ref, *B, g, *G, 6.f) > 0.5f))
        {
            Log("ghost: %08X replaced by %08X", FormID(g), FormID(ref));
            build::DeleteRef(g);
        }
    }
}

// ---------------------------------------------------------------------------------------------------
// Turrets whose floor is gone

struct Look
{
    DWORD due, until;
};
std::map<UInt32, Look> g_perch;  // turrets whose floor just broke: looked at while its boards fall away (kFall)
const DWORD kFall = 6000;
// (By where they stand as well as by the stack's links: a base built by script has none, 24 Dec. Held decides.)
void Shaken(void* floor)
{
    const Look due{GetTickCount() + 500, GetTickCount() + kFall};
    for (void* t : build::StackedOn(floor, true))
        if (wsdaily::IsTurret(t))
            g_perch[FormID(t)] = due;
    const std::vector<float>* B = BoundsOf(floor);
    if (!B)
        return;
    build::ForEachPlaced([&](void* t) {
        if (!wsdaily::IsTurret(t))
            return;
        const float none[3] = {};
        float l[3], ld[3];
        RefLocal(floor, RefPos(t), none, l, ld);
        bool on = true;
        for (int k = 0; k < 3; ++k)
            on = on && l[k] > (*B)[k] - 64.f && l[k] < (*B)[k + 3] + 64.f;
        if (on)
            g_perch[FormID(t)] = due;
    });
}
void Perch(DWORD now, std::map<std::string, int>& names, DWORD& namedAt)
{
    for (auto it = g_perch.begin(); it != g_perch.end();)
    {
        if ((int)(now - it->second.due) < 0)
        {
            ++it;
            continue;
        }
        void* t = LookupForm(it->first);
        const Look look = it->second;
        it->second.due = now + 250;
        const std::vector<float>* B = t && !build::IsGone(t) && build::IsPiece(t) && Get3D(t) ? BoundsOf(t) : nullptr;
        std::string on;
        const bool held = B && Held(RefPos(t), RefRot(t)[2], *B, BaseZ(t), t, &on);
        if (held && (int)(now - look.until) < 0)
        {
            ++it;
            continue;
        }
        it = g_perch.erase(it);
        if (held)
            Log("ghost: turret %08X still stands on something:%s", FormID(t), on.c_str());
        if (!B || held)
            continue;
        float at[3];
        Middle(RefPos(t), RefRot(t)[2], *B, at);
        Log("ghost: turret %08X has nothing under it any more: blown up", FormID(t));
        placer::PlaceAtMe(kTurretBlast, at, 0.f);
        const std::string name = menu::PieceName(FormID(BaseForm(t)));
        Leave(t);
        build::Removed(t);
        build::DeleteRef(t);
        ++names[name.empty() ? "TURRET" : name], namedAt = now, ++g_blown;
        settlers::Recalculate();
    }
}

void Tick()
{
    static bool hooked = false;
    if (!hooked)
        hooked = true, build::AddPlacedHook(Placed);
    if (g_aimed && !build::g_mode)
        TakeOff(g_aimed), g_aimed = 0;
    Show();
    Follow();
}
void OnMsg(NVSEMessage* msg)
{
    if (msg && (msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu))
        TakeOffAll(), g_perch.clear(), g_aimed = 0, g_all.clear(), g_allAt = 0;
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t)
{
    if (t[0] != "ws_ghost")  // ws_ghost: the outlines standing, the one aimed at, the piece wearing its own
        return 0;
    if (t.size() > 1 && t[1] == "clear")  // the outlines away, for the next part of a test
        for (void* g : Standing())
            build::DeleteRef(g);
    if (t.size() > 2 && t[1] == "leave")  // a piece goes as if destroyed, for a look at what it leaves
        if (void* r = ResolveRefToken(t[2]); r && build::IsPiece(r))
            Leave(r), build::Removed(r), build::DeleteRef(r);
    const std::vector<void*> stand = Standing();
    std::string s;
    int loaded = 0, shown = 0;  // with their 3D; drawn
    for (void* g : stand)
    {
        char b[96];
        const float* p = RefPos(g);
        snprintf(b, sizeof b, " %08X=%06X@%.0f,%.0f,%.0f", (unsigned)FormID(g), (unsigned)(PieceOf(g) & 0xFFFFFFu), p[0], p[1], p[2]);
        s += b;
        if (const char* root = (const char*)Get3D(g))
            ++loaded, shown += !(*(const UInt32*)(root + 0x30) & 1);
    }
    modlab::Out("ws_ghost: %d standing%s; aimed %08X; worn by %08X", (int)stand.size(), s.c_str(), (unsigned)g_aimed, (unsigned)(g_worn.empty() ? 0 : g_worn.begin()->first));
    modlab::Value("ws_ghost_standing", (float)stand.size());
    modlab::Value("ws_ghost_loaded", (float)loaded);
    modlab::Value("ws_ghost_shown", (float)shown);
    modlab::Value("ws_ghost_left", (float)g_left);
    modlab::Value("ws_ghost_rebuilt", (float)g_rebuilt);
    modlab::Value("ws_ghost_cleared", (float)g_cleared);
    modlab::Value("ws_ghost_refused", (float)g_refused);
    modlab::Value("ws_ghost_blown", (float)g_blown);
    modlab::Value("ws_ghost_aimed", g_aimed ? 1.f : 0.f);
    modlab::Value("ws_ghost_worn", (float)g_worn.size());
    return 1;
}
#endif
}  // namespace ghost
