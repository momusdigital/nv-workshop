// ws_solid.inc: a shape against New Vegas's Havok world. Fallout 4's workshop asks its world two things: which bodies a
// shape meets at a pose (getClosestPoints: Workshop::Update 0x1401ef4e0) and what a shape meets first on its way
// (castShape: GetGroundInfo 0x1402058d0). New Vegas's Havok 6.0 has both on hkpWorld and needs no phantom for them:
//   getClosestPoints 0x00c97850 (nothing in the game calls it; its loop is written out here, so a body's layer and ref are
//   asked before its triangles are), linearCast 0x00c92430 (the character proxy calls it, 0x00cacacc; written out too).
// Layouts read from those two and hkpWorldLinearCaster (0x00cfaed0, 0x00cfae50):
//   hkpWorld: +0x58 broadphase, +0x78 hkpProcessCollisionInput*, +0x7C the collision filter. bhkWorld+8 is the hkpWorld.
//   hkpCollidable: +0 shape, +4 shape key, +8 hkTransform*, +0xC parent, +0x14 broadphase handle, +0x1C filter word.
//   hkpCollisionInput: +0 dispatcher, +8 tolerance. Dispatcher: a byte per pair of shape types at +0x1A0 + 0x20 * a, the
//   agents' functions 0x14 apart from +0x9A0: create, getPenetrations, getClosestPoints, linearCast, flipped.
//   hkpCdPoint: +0 place, +0x10 normal (B to A) and distance (a cast: the fraction), +0x20 and +0x24 the two leaf bodies.
// No lock: as the game's own ray (TES 0x00458420) these run on the main thread, between the world's steps. A Havok unit
// is 6.999125 game units. A filter word whose group is 0 collides with every layer (0x00c84740), so layers are asked here.
namespace solid
{
const float kUnit = 6.999125f, kHk = 1.f / kUnit;
const UInt32 kNoCollision = 0x4000u;  // the filter word's bit (0x00c84740): collides with nothing

struct alignas(16) Xf  // hkTransform: three columns and a place, in Havok units
{
    float c[3][4];
    float t[4];
};
struct alignas(16) Collidable
{
    void* shape = nullptr;
    UInt32 key = 0xFFFFFFFFu;
    const Xf* at = nullptr;
    void* parent = nullptr;
    UInt32 owner = 0, bp0 = 0, bp1 = 0, filter = 0;  // +0x10, the handle +0x14, +0x18, the word +0x1C
    UInt32 rest[16] = {};
};
struct alignas(16) BoxShape  // hkpBoxShape (0x00e01410 sets its vtable and type 4; +0x10 radius, +0x20 half extents)
{
    UInt32 vt = 0x010c70b4, refs = 0x00010000, user = 0, type = 4;
    float radius = 0.f, pad[3] = {};
    float half[4] = {};
};
static_assert(sizeof(Xf) == 0x40 && offsetof(Collidable, filter) == 0x1C && sizeof(BoxShape) == 0x30, "Havok's layout");

// A piece's own bodies: their shapes and where each is in the piece's space
struct Part
{
    void* shape;
    int layer;
    Xf at;
};

// what a query met
struct Met
{
    void* ref = nullptr;     // its ref (none: the land, or a body of no ref)
    void* col = nullptr;     // its collidable
    int layer = -1;
    float depth = 0.f;       // how far in, game units (a cast: the fraction)
    float at[3] = {};        // where, in the world
    float normal[3] = {};
    int material = -1;       // the leaf's bhkShape material, where it has one
};

struct Collector  // hkpCdPointCollector: vtable (destructor, addCdPoint, reset), the distance worth reporting
{
    void* const* vt;
    float early;
    Met met;
    const std::function<bool(const Met&)>* take;  // a cast's: does this hit count?
};
void* Leafmost(char* body, char** root)
{
    void* bhk = nullptr;
    for (; body; body = *(char**)(body + 0x0C))
    {
        char* sh = *(char**)body;
        if (!bhk && sh && *(void**)(sh + 0x08))
            bhk = *(void**)(sh + 0x08);  // hkpShape's user data: its bhkShape
        *root = body;
    }
    return bhk;
}
void __thiscall Point(Collector* c, const float* p)
{
    if (!(p[7] < c->early))
        return;
    Met m;
    char* root = nullptr;
    void* bhk = Leafmost(*(char* const*)(p + 9), &root);
    if (!root)
        return;
    m.col = root;
    m.layer = (int)(*(UInt32*)(root + 0x1C) & 0x7F);
    m.material = bhk ? *(int*)((char*)bhk + 0x0C) : -1;
    for (int k = 0; k < 3; ++k)
        m.at[k] = p[k] * kUnit, m.normal[k] = p[4 + k];
    m.depth = c->take ? p[7] : -p[7] * kUnit;
    if (c->take && !(*c->take)(m))
        return;
    c->early = p[7];
    m.ref = c->met.ref;
    c->met = m;
}
void __thiscall Reset(Collector* c) { c->early = 3.402823e38f; }
void __thiscall Gone(Collector*, UInt32) {}
void* const kCollectorVt[3] = {(void*)&Gone, (void*)&Point, (void*)&Reset};

void* World(void* ref)
{
    void* cell = ref ? ParentCell(ref) : nullptr;
    void* w = cell ? ((void*(__thiscall*)(void*))0x004543c0)(cell) : nullptr;  // TESObjectCELL::GetHavokWorld
    return w ? *(void**)((char*)w + 8) : nullptr;
}

// a pose of a piece as Havok's: turned by its yaw alone (MakeBox's turn)
Xf Pose(const float pos[3], float psi)
{
    const float c = cosf(psi), s = sinf(psi);
    return {{{c, -s, 0, 0}, {s, c, 0, 0}, {0, 0, 1, 0}}, {pos[0] * kHk, pos[1] * kHk, pos[2] * kHk, 1.f}};
}
Xf Mul(const Xf& a, const Xf& b)
{
    Xf r = {};
    for (int k = 0; k < 3; ++k)
    {
        for (int j = 0; j < 3; ++j)
            r.c[j][k] = a.c[0][k] * b.c[j][0] + a.c[1][k] * b.c[j][1] + a.c[2][k] * b.c[j][2];
        r.t[k] = a.c[0][k] * b.t[0] + a.c[1][k] * b.t[1] + a.c[2][k] * b.t[2] + a.t[k];
    }
    r.t[3] = 1.f;
    return r;
}
Xf Inverse(const Xf& a)
{
    Xf r = {};
    for (int k = 0; k < 3; ++k)
        for (int j = 0; j < 3; ++j)
            r.c[j][k] = a.c[k][j];
    for (int k = 0; k < 3; ++k)
        r.t[k] = -(a.c[k][0] * a.t[0] + a.c[k][1] * a.t[1] + a.c[k][2] * a.t[2]);
    r.t[3] = 1.f;
    return r;
}

// a ref's bodies, in its own space (from its 3D's world turn and place, NiAVObject +0x68 and +0x8C)
std::vector<Part> PartsOf(void* ref)
{
    std::vector<Part> out;
    char* root = (char*)Get3D(ref);
    if (!root)
        return out;
    const float *m = (const float*)(root + 0x68), *t = (const float*)(root + 0x8C);
    Xf w = {};
    for (int k = 0; k < 3; ++k)
        w.c[0][k] = m[3 * k], w.c[1][k] = m[3 * k + 1], w.c[2][k] = m[3 * k + 2], w.t[k] = t[k] * kHk;
    const Xf inv = Inverse(w);
    WalkNiTree(root, 0, [&](char* node) {
        char* col = *(char**)(node + 0x1C);
        char* bhk = col ? *(char**)(col + 0x10) : nullptr;
        char* hkp = bhk ? *(char**)(bhk + 0x08) : nullptr;
        if (!hkp || !*(void**)(hkp + 0x10) || !*(void**)(hkp + 0x18))
            return;
        out.push_back({*(void**)(hkp + 0x10), (int)(*(UInt32*)(hkp + 0x2C) & 0x7F), Mul(inv, **(const Xf**)(hkp + 0x18))});
    });
    return out;
}

struct Body  // one of the world's
{
    char* col;
    int layer;
    void* ref;
};
// The bodies whose boxes a shape's box meets, there and all along `way` (game units), that `ask` lets through
std::vector<Body> Near(void* world, void* shape, const Xf& at, const float way[3], const std::function<bool(const Body&)>& ask)
{
    alignas(16) float box[8];
    typedef void(__thiscall * AabbFn)(void*, const Xf*, float, float*);
    ((AabbFn)(*(void***)shape)[7])(shape, &at, 0.f, box);
    for (int k = 0; k < 3; ++k)
        box[way[k] > 0.f ? 4 + k : k] += way[k] * kHk;
    struct Pair { char *a, *b; };
    static Pair room[2048];
    struct { Pair* p; int n; UInt32 cap; } pairs = {room, 0, 0x80000000u | 2048u};  // hkArray, not its memory to free
    void* bp = *(void**)((char*)world + 0x58);
    ((void(__thiscall*)(void*, const float*, void*))(*(void***)bp)[17])(bp, box, &pairs);  // querySingleAabb
    std::vector<Body> out;
    for (int i = 0; i < pairs.n; ++i)
    {
        char* h = pairs.p[i].b;
        char* col = h + *(signed char*)(h + 5);
        const UInt32 word = *(UInt32*)(col + 0x1C);
        if (!*(void**)col || (word & kNoCollision))
            continue;
        Body b = {col, (int)(word & 0x7F), clutter::RefFromCollidable(col)};
        if (ask(b))
            out.push_back(b);
    }
    if (!(pairs.cap & 0x80000000u))  // more than 2048: Havok's own memory (0x00c97cee's release)
    {
        void* mem = *(void**)((char*)((void*(__cdecl*)())0x00c85750)() + 0x10);
        ((void(__thiscall*)(void*, void*, int))(*(void***)mem)[4])(mem, pairs.p, (int)(pairs.cap & 0x3FFFFFFFu) * 8);
    }
    return out;
}
const float kStill[3] = {0.f, 0.f, 0.f};

// the agents' functions for a pair of shapes (hkpCollisionDispatcher): slot 0x9A8 getClosestPoints, 0x9AC linearCast
void* Agent(char* disp, void* a, void* b, UInt32 slot)
{
    const int f = *(UInt8*)(disp + 0x1A0 + 0x20 * *(int*)((char*)a + 0x0C) + *(int*)((char*)b + 0x0C));
    return *(void**)(disp + slot + 0x14 * f);
}

// The deepest place a shape at a pose is in a body, more than `over` game units in (0: it touches)
bool Meets(void* world, void* shape, const Xf& at, float over, const Body& b, Met* out)
{
    alignas(16) char in[0x50];
    memcpy(in, *(char**)((char*)world + 0x78), sizeof in);
    *(float*)(in + 8) = 0.f;  // tolerance: only what touches
    alignas(16) Collidable me;
    me.shape = shape, me.at = &at;
    Collector c = {kCollectorVt, -over * kHk, {}, nullptr};
    typedef void(__cdecl * PointsFn)(const void*, const void*, const void*, void*);
    ((PointsFn)Agent(*(char**)in, shape, *(void**)b.col, 0x9A8))(&me, b.col, in, &c);
    if (!c.met.col)
        return false;
    c.met.ref = b.ref, c.met.layer = b.layer;
    *out = c.met;
    return true;
}

// The first thing a shape meets among `bodies` that `take` counts, from a pose along `way` (game units). out: how far (a
// fraction), where and what. What it is in already at the start doesn't stop it (Havok: only going further in does).
struct alignas(16) CastInput  // hkpLinearCastCollisionInput, as 0x00cfaed0 fills it
{
    char in[0x50];
    float path[4];
    float extra, length;
    void* config;
    UInt32 pad;
};
static_assert(sizeof(CastInput) == 0x70, "Havok's layout");
bool Cast(void* world, void* shape, const Xf& at, const float way[3], const std::vector<Body>& bodies,
          const std::function<bool(const Met&)>& take, Met* out)
{
    char* const input = *(char**)((char*)world + 0x78);
    CastInput in = {};
    memcpy(in.in, input, sizeof in.in);
    *(float*)(in.in + 8) = 1.1920929e-07f;
    for (int k = 0; k < 3; ++k)
        in.path[k] = way[k] * kHk;
    in.length = sqrtf(in.path[0] * in.path[0] + in.path[1] * in.path[1] + in.path[2] * in.path[2]);
    in.extra = 1.1920929e-07f, in.config = *(void**)(input + 0x70);
    alignas(16) Collidable me;
    me.shape = shape, me.at = &at;
    Collector c = {kCollectorVt, 1.f, {}, nullptr};
    void* ref = nullptr;
    const std::function<bool(const Met&)> mine = [&](const Met& m) {
        Met n = m;
        n.ref = ref;
        return take(n);
    };
    c.take = &mine;
    bool any = false;
    for (const Body& b : bodies)
    {
        ref = b.ref;
        const float before = c.early;
        typedef void(__cdecl * CastFn)(const void*, const void*, const void*, void*, void*);
        ((CastFn)Agent(*(char**)in.in, shape, *(void**)b.col, 0x9AC))(&me, b.col, &in, &c, nullptr);
        if (c.early < before)
            c.met.ref = b.ref, c.met.layer = b.layer, any = true;
    }
    if (any)
        *out = c.met;
    return any;
}
}  // namespace solid
