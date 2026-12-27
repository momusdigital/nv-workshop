// ws_bodies.inc: what lies about in a settlement and won't lie still (the creator, 26 Dec):
//
// 1. A corpse caught in a wall: "one mutant that's kind of phasing through one of the settlement walls ... it's constantly
//    clipping through, and it's like smacking against something constantly". Its hand had gone 20 units through a guard
//    tower's thin wall, the rest of it lay outside: the joints pull, the wall pushes, a thud each time, for ever. It is moved
//    out by as much as its worst limb is in, and put to sleep if it still won't rest. A blast or a push wakes it as ever.
// 2. A dead turret that dropped through its floor: "One of the turrets on the east side was inside of the wall underneath it
//    until I repaired it". Dead, its body is a ragdoll like any creature's; Fallout 4's stay where they are built. It is put
//    back on its post.
// 3. NV Destruction's fallen boards where a piece is built again: "the broken items as part of the destruction mod are like
//    colliding with the items I placed to repair them with". What lies in the new piece's room is taken away (Clear).
//    NV Destruction keeps a list of its loose pieces and drops one whose node hangs on nothing any more, body and all
//    (its SyncPieces); one that fell off a piece still standing beside is that piece's: it is put outside instead.

namespace bodies
{
bool g_off = false;  // tests: as before 26 Dec, to see the fault
int g_freed = 0, g_slept = 0, g_reset = 0, g_cleared = 0, g_shoved = 0;  // tests

struct Body
{
    char* node;
    void* bhk;  // bhkRigidBody
    char* hk;   // hkpRigidBody: its motion's type at +0xE8 (4 keyframed, 5 fixed), linear and turning speed at +0x1B0, +0x1C0
};
bool Loose(const Body& b)
{
    const UInt8 t = *(UInt8*)(b.hk + 0xE8);
    return t && t != 4 && t != 5;
}
Body BodyOf(char* node)
{
    char* co = *(char**)(node + 0x1C);
    void* b = co ? *(void**)(co + 0x10) : nullptr;
    return {node, b, b ? *(char**)((char*)b + 8) : nullptr};
}
std::vector<Body> Of(void* root)
{
    std::vector<Body> v;
    WalkNiTree((char*)root, 0, [&](char* n) {
        const Body b = BodyOf(n);
        if (b.hk)
            v.push_back(b);
    });
    return v;
}
const float* At(const Body& b) { return (const float*)(b.node + 0x8C); }  // its node's place in the world
const char* Name(const Body& b)
{
    const char* s = *(const char**)(b.node + 8);
    return s ? s : "";
}
void Shift(const Body& b, const float d[3])  // in game units; bhkRigidBody's own place setter scales them
{
    const float* p = At(b);
    alignas(16) float to[4] = {p[0] + d[0], p[1] + d[1], p[2] + d[2], 0.f};
    ((void(__thiscall*)(void*, const float*))0x005610F0)(b.bhk, to);
    memset(b.hk + 0x1B0, 0, 32);
}
void Wake(const Body& b) { ((void(__thiscall*)(void*))0x00C9C1D0)(b.hk); }   // hkpEntity::activate
void Sleep(const Body& b)                                                    // hkpEntity::deactivate, with its island
{
    memset(b.hk + 0x1B0, 0, 32);
    ((void(__thiscall*)(void*))0x00C9C240)(b.hk);
}

// ---------------------------------------------------------------------------------------------------
// Corpses and dead turrets

const float kNear = 4000.f;    // from the player: beyond it a thud isn't heard
const DWORD kStep = 100, kSettleMs = 4000, kWindowMs = 3000;
const float kMoves = 2.f;      // units a limb wanders in a window before it counts as restless (one asleep: 0; the creator's: 87)
const float kStays = 8.f;      // and yet ends up no farther than this from where it was, or than a quarter of the way it went (one caught
                               // deep thrashes: 400 units in 1.5 s, 20 from where it began): not falling, not pushed along
const float kMost = 48.f;      // moved out by no more than this at a time
struct Dead
{
    DWORD since = 0, window = 0;
    std::vector<float> first, last;  // each body's place, at the window's start and at the last look
    std::vector<float> path;
    int tries = 0, sleeps = 0;
};
std::map<UInt32, Dead> g_dead;

bool IsDeadActor(void* a)
{
    const UInt32 s = *(UInt32*)((char*)a + 0x108);  // Actor's life state: 1 dying, 2 dead
    return s == 1 || s == 2;
}
// how far a limb is through one of our pieces, seen from the corpse's middle: the way back out of it
bool ThroughWall(void* actor, const float from[3], const float to[3], float back[3], UInt32* which)
{
    float hit[3];
    int layer = -1;
    void* on = nullptr;
    if (!RaycastSkip(Player(), from, to, hit, &layer, actor, nullptr, &on) || !on || !build::IsPiece(on) || build::IsGone(on))
        return false;
    const float dx = hit[0] - to[0], dy = hit[1] - to[1], d = sqrtf(dx * dx + dy * dy);
    if (d < 1.f)  // under or over it, not through it
        return false;
    const float k = std::min(kMost, d + 8.f) / d;
    back[0] = dx * k, back[1] = dy * k, back[2] = 0.f;
    *which = FormID(on);
    return true;
}
void Unstick(void* a, Dead& d, const std::vector<Body>& bs)
{
    int mid = 0;  // its middle: the spine, or the first body
    for (size_t i = 0; i < bs.size(); ++i)
        if (!strcmp(Name(bs[i]), "Bip01 Spine1") || (!mid && !strcmp(Name(bs[i]), "Bip01 Spine")))
            mid = (int)i;
    float most = 0.f, by[3] = {0.f, 0.f, 0.f};
    UInt32 in = 0;
    const char* limb = "";
    if (d.tries < 3)
        for (size_t i = 0; i < bs.size(); ++i)
        {
            float back[3];
            UInt32 which = 0;
            if ((int)i == mid || !ThroughWall(a, At(bs[mid]), At(bs[i]), back, &which))
                continue;
            const float n = sqrtf(back[0] * back[0] + back[1] * back[1]);
            if (n > most)
                most = n, by[0] = back[0], by[1] = back[1], in = which, limb = Name(bs[i]);
        }
    if (most > 0.f)
    {
        ++d.tries, ++g_freed;
        by[2] = 2.f;
        for (const Body& b : bs)
            Shift(b, by);
        for (const Body& b : bs)
            Wake(b);
        Log("bodies: %08X lay with its %s through %08X: moved out by %.0f %.0f", FormID(a), limb, in, by[0], by[1]);
        return;
    }
    ++d.sleeps, ++g_slept;
    for (const Body& b : bs)
        if (Loose(b))
            Sleep(b);
    if (d.sleeps <= 3)
        Log("bodies: %08X wouldn't lie still: put to sleep", FormID(a));
}
// a dead turret whose body is off its post: all of it back by as much
bool OnPost(void* a, const std::vector<Body>& bs)
{
    if ((FormID(BaseForm(a)) & 0xFFFFFFu) >> 8 != 0xD0 || !build::IsPiece(a))
        return true;
    const float* p = RefPos(a);
    const float* q = At(bs[0]);  // Bip01 NonAccum: the whole turret's, at its feet
    const float d[3] = {p[0] - q[0], p[1] - q[1], p[2] - q[2]};
    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 12.f * 12.f)
        return true;
    ++g_reset;
    for (const Body& b : bs)
        Shift(b, d);
    for (const Body& b : bs)
        if (Loose(b))
            Sleep(b);
    Log("bodies: dead turret %08X was %.0f %.0f %.0f off its post: put back", FormID(a), -d[0], -d[1], -d[2]);
    return false;
}
void Tick()
{
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    if (g_off || now - last < kStep || !Player() || settle::LoadSettling())
        return;
    last = now;
    const float* me = RefPos(Player());
    // who lies dead here: looked for every two seconds (without refs::'s own list each look is a search of the form ids), then only watched
    static std::vector<UInt32> dead;
    static DWORD looked = 0;
    if (now - looked >= 2000)
    {
        looked = now, dead.clear();
        build::ForEachActorRef([&](void* a) {
            const float* p = RefPos(a);
            if (a != Player() && IsDeadActor(a) && Get3D(a) && fabsf(p[0] - me[0]) < kNear && fabsf(p[1] - me[1]) < kNear &&
                settle::At(p) >= 0)
                dead.push_back(FormID(a));
        });
    }
    std::set<UInt32> here;
    for (UInt32 id : dead)
    {
        void* a = LookupForm(id);
        if (!a || !IsActorRef(a) || build::IsGone(a) || !IsDeadActor(a) || !Get3D(a))
            continue;
        here.insert(id);
        const std::vector<Body> bs = Of(Get3D(a));
        if (bs.empty())
            continue;
        Dead& d = g_dead[id];
        if (!d.since || d.first.size() != bs.size() * 3)  // new, or a limb came off
            d.since = now, d.window = 0;
        if (now - d.since < kSettleMs)
        {
            d.first.assign(bs.size() * 3, 0.f);
            continue;
        }
        if (!OnPost(a, bs))
        {
            d.window = 0;
            continue;
        }
        std::vector<float> at;
        for (const Body& b : bs)
            at.insert(at.end(), At(b), At(b) + 3);
        if (!d.window)
        {
            d.window = now, d.first = d.last = at, d.path.assign(bs.size(), 0.f);
            continue;
        }
        const auto apart = [](const float* p, const float* q) {
            return sqrtf((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]));
        };
        for (size_t i = 0; i < bs.size(); ++i)
            d.path[i] += apart(&at[i * 3], &d.last[i * 3]);
        d.last = at;
        if (now - d.window < kWindowMs)
            continue;
        float most = 0.f;
        bool moved = false;
        for (size_t i = 0; i < bs.size(); ++i)
        {
            most = std::max(most, d.path[i]);
            moved = moved || apart(&at[i * 3], &d.first[i * 3]) > std::max(kStays, d.path[i] / 4.f);
        }
        d.window = 0;
        if (most > kMoves && !moved)
            Unstick(a, d, bs);
        else if (most <= kMoves)
            d.tries = d.sleeps = 0;  // at rest: whatever moves it next starts afresh
    }
    for (auto it = g_dead.begin(); it != g_dead.end();)
        it = here.count(it->first) ? std::next(it) : g_dead.erase(it);
}

// ---------------------------------------------------------------------------------------------------
// What lies in a new piece's room

bool IsKind(char* n, const char* kind)
{
    const char** rtti = ((const char**(__thiscall*)(void*))(*(void***)n)[2])(n);  // NiObject::GetRTTI: its name first
    return rtti && rtti[0] && !strcmp(rtti[0], kind);
}
// the box round what a node draws, in the node's own space; false: nothing drawn
bool DrawnBox(char* node, float lo[3], float hi[3])
{
    struct M { float r[3][3], t[3], s; };  // NiTransform
    const M w = *(const M*)(node + 0x68);
    for (int i = 0; i < 3; ++i)
        lo[i] = 1e9f, hi[i] = -1e9f;
    if (w.s <= 0.f)
        return false;
    WalkNiTree(node, 0, [&](char* n) {
        const char** rtti = ((const char**(__thiscall*)(void*))(*(void***)n)[2])(n);
        if (!rtti || !rtti[0] || strncmp(rtti[0], "NiTri", 5))
            return;
        const char* d = *(char**)(n + 0xB8);  // NiGeometry's data: vertex count +8, vertices +20
        const float* v = d ? *(const float**)(d + 0x20) : nullptr;
        if (!v)
            return;
        const M g = *(const M*)(n + 0x68);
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
    return hi[0] > lo[0];
}
// is any of a fallen piece within the box B of `piece`: 9 x 5 x 3 points of its own box
bool LiesIn(char* node, void* piece, const std::vector<float>& B, float pad)
{
    float lo[3], hi[3];
    if (!DrawnBox(node, lo, hi))
        return false;
    int o[3] = {0, 1, 2};  // its longest side gets the most points
    std::sort(o, o + 3, [&](int a, int b) { return hi[a] - lo[a] > hi[b] - lo[b]; });
    const int n[3] = {9, 5, 3};
    const float* r = (const float*)(node + 0x68);
    const float *t = r + 9, s = r[12], up[3] = {0.f, 0.f, 1.f};
    for (int k = 0; k < 135; ++k)
    {
        const int at[3] = {k % 9, k / 9 % 5, k / 45};
        float q[3], w[3], l[3], ld[3];
        for (int i = 0; i < 3; ++i)
            q[o[i]] = lo[o[i]] + (hi[o[i]] - lo[o[i]]) * at[i] / (n[i] - 1.f);
        for (int i = 0; i < 3; ++i)
            w[i] = t[i] + s * (r[i * 3] * q[0] + r[i * 3 + 1] * q[1] + r[i * 3 + 2] * q[2]);
        RefLocal(piece, w, up, l, ld);
        if (l[0] > B[0] - pad && l[0] < B[3] + pad && l[1] > B[1] - pad && l[1] < B[4] + pad && l[2] > B[2] - pad && l[2] < B[5] + pad)
            return true;
    }
    return false;
}
// out of the piece by its thin side, the side it is on already
void Outside(const Body& b, void* piece, const std::vector<float>& B)
{
    float l[3], ld[3];
    const float up[3] = {0.f, 0.f, 1.f}, yaw = RefRot(piece)[2];
    RefLocal(piece, At(b), up, l, ld);
    const int k = B[3] - B[0] < B[4] - B[1] ? 0 : 1;
    const float mid = (B[k] + B[k + 3]) / 2.f, room = *(float*)(*(char**)(b.node + 0x20) ? *(char**)(b.node + 0x20) + 12 : (char*)&kStays);
    float d[2] = {0.f, 0.f};
    d[k] = l[k] < mid ? B[k] - 4.f - std::min(room, 64.f) - l[k] : B[k + 3] + 4.f + std::min(room, 64.f) - l[k];
    const float c = cosf(yaw), s = sinf(yaw), by[3] = {d[0] * c + d[1] * s, -d[0] * s + d[1] * c, 2.f};
    Shift(b, by);
    Wake(b);
}
// a piece was built, or is whole again: the fallen pieces lying in its room, taken out (or only counted)
int Clear(void* piece, bool count = false)
{
    if (g_off && !count)
        return 0;
    char* root = piece ? (char*)Get3D(piece) : nullptr;
    const auto box = root && BaseForm(piece) ? g_bounds.find(FormID(BaseForm(piece)) & 0xFFFFFFu) : g_bounds.end();
    if (box == g_bounds.end())
        return 0;
    std::set<char*> hang;  // the cells' nodes: a wall's boards can hang on the next cell's
    const float* p = RefPos(piece);
    build::ForEachPlaced([&](void* f) {
        char* r = fabsf(RefPos(f)[0] - p[0]) < 1024.f && fabsf(RefPos(f)[1] - p[1]) < 1024.f ? (char*)Get3D(f) : nullptr;
        if (char* parent = r ? *(char**)(r + 0x18) : nullptr)
            hang.insert(parent);
    });
    if (char* parent = *(char**)(root + 0x18))
        hang.insert(parent);
    int gone = 0;
    for (char* parent : hang)
    {
        std::vector<char*> in;
        char** kids = *(char***)(parent + 0xA0);
        for (UInt16 i = 0, n = *(UInt16*)(parent + 0xA6); kids && i < n; ++i)
            if (char* c = kids[i])
                if (IsKind(c, "BSFadeNode"))  // (its object, at +0xCC: none, or the piece it fell off)
                {
                    const Body b = BodyOf(c);
                    void* of = *(void**)(c + 0xCC);
                    if (b.hk && Loose(b) && of != piece && (!of || build::IsPiece(of)) && (!of || Get3D(of) != c) &&
                        LiesIn(c, piece, box->second, -2.f))
                        in.push_back(c);
                }
        for (char* c : in)
        {
            if (count)
            {
                ++gone;
                continue;
            }
            if (*(void**)(c + 0xCC))
            {
                Outside(BodyOf(c), piece, box->second), ++g_shoved;
                continue;
            }
            void* out = nullptr;
            ((void(__thiscall*)(void*, void*, void**))(*(char***)parent)[0xE4 / 4])(parent, c, &out);  // NiNode::DetachChild
            if (out && InterlockedDecrement((volatile LONG*)((char*)out + 4)) == 0)
                (*(void(__thiscall**)(void*))(*(char**)out + 4))(out);
            ++gone, ++g_cleared;
        }
    }
    if (gone && !count)
        Log("bodies: %d fallen pieces taken out of %08X's room", gone, FormID(piece));
    return gone;
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)
{
    if (t[0] == "ws_bodies_off")  // ws_bodies_off 1: none of this
    {
        g_off = t.size() > 1 && t[1] == "1";
        return 1;
    }
    if (t[0] == "ws_bodies_set" && t.size() > 5)  // ws_bodies_set REF BODY X Y Z: one body there, its name with _ for spaces
    {
        void* r = ResolveRefToken(t[1]);
        std::string n = t[2];
        std::replace(n.begin(), n.end(), '_', ' ');
        if (void* root = r ? Get3D(r) : nullptr)
            for (const Body& b : Of(root))
                if (n == Name(b))
                {
                    const float d[3] = {(float)atof(t[3].c_str()) - At(b)[0], (float)atof(t[4].c_str()) - At(b)[1], (float)atof(t[5].c_str()) - At(b)[2]};
                    Shift(b, d);
                    Wake(b);
                }
        return 1;
    }
    if (t[0] == "ws_bodies_loose")  // what lies loose within 600 of the player: its kind of node, its ref, its place
    {
        std::set<char*> hang;
        build::ForEachPlaced([&](void* f) {  // every branch of every cell there is: up from a piece to the world's node, down two
            char* q = (char*)Get3D(f);
            for (int i = 0; q && i < 3; ++i)
                q = *(char**)(q + 0x18);
            if (!q || !hang.empty())
                return;
            for (UInt16 i = 0, m = *(UInt16*)(q + 0xA6); i < m; ++i)
                if (char* cell = (*(char***)(q + 0xA0))[i]; cell && ((void*(__thiscall*)(void*))(*(void***)cell)[3])(cell))
                    for (UInt16 k = 0, e = *(UInt16*)(cell + 0xA6); k < e; ++k)
                        if (char* c = (*(char***)(cell + 0xA0))[k]; c && ((void*(__thiscall*)(void*))(*(void***)c)[3])(c))
                            hang.insert(c);
        });
        int n = 0;
        for (char* parent : hang)
        {
            char** kids = *(char***)(parent + 0xA0);
            for (UInt16 i = 0, m = *(UInt16*)(parent + 0xA6); kids && i < m; ++i)
                if (char* c = kids[i])
                {
                    const Body b = BodyOf(c);
                    const float *p = At(b), *me = RefPos(Player());
                    if (!b.hk || !Loose(b) || fabsf(p[0] - me[0]) > 600.f || fabsf(p[1] - me[1]) > 600.f)
                        continue;
                    ++n;
                    const char** rtti = ((const char**(__thiscall*)(void*))(*(void***)c)[2])(c);
                    void* of = IsKind(c, "BSFadeNode") ? *(void**)(c + 0xCC) : nullptr;
                    modlab::Out("ws_bodies_loose: %s [%s] of %08X at %.1f %.1f %.1f motion %d", rtti && rtti[0] ? rtti[0] : "?", Name(b), of ? FormID(of) : 0,
                                p[0], p[1], p[2], *(UInt8*)(b.hk + 0xE8));
                }
        }
        modlab::Value("ws_bodies_loose", (float)n);
        return 1;
    }
    if (t[0] != "ws_bodies")  // ws_bodies [REF]: the counts, where the ref's bodies are, and what lies loose in a piece's room
        return 0;
    modlab::Value("ws_bodies_freed", (float)g_freed);
    modlab::Value("ws_bodies_slept", (float)g_slept);
    modlab::Value("ws_bodies_reset", (float)g_reset);
    modlab::Value("ws_bodies_cleared", (float)g_cleared);
    modlab::Value("ws_bodies_shoved", (float)g_shoved);
    void* r = t.size() > 1 ? ResolveRefToken(t[1]) : nullptr;
    void* root = r ? Get3D(r) : nullptr;
    if (!root)
        return 1;
    if (build::IsPiece(r))
        modlab::Value("ws_bodies_in", (float)Clear(r, true));
    for (const Body& b : Of(root))
        modlab::Out("ws_bodies: [%s] at %.1f %.1f %.1f motion %d", Name(b), At(b)[0], At(b)[1], At(b)[2], *(UInt8*)(b.hk + 0xE8));
    return 1;
}
#endif
}  // namespace bodies
