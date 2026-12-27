// ws_navmesh.inc: the engine's navmesh as ws_navbuild.inc and ws_attack.inc read and change it: its records, the calls that
// copy and swap one, the pause of the pathing threads, and the stages of the obstacle manager's work.
//
// Included into nvworkshop.cpp's anonymous namespace. NAVMESH.md section 6 has how each was found.
// Test bus verbs: ws_nav_pick, ws_nav_pose, ws_nav_world, ws_nav_at, ws_nav_door.
namespace navmesh
{
// ---- engine (FalloutNV.exe 1.4.0.525; NAVMESH.md has the decomp names)
struct Vtx
{
    float x, y, z;
};
struct Tri
{
    UInt16 v[3];   // edge e runs v[e] -> v[(e + 1) % 3]
    UInt16 n[3];   // neighbour across edge e: a triangle, 0xFFFF none, or an EdgeExtraInfo index if flag bit e is set
    UInt32 flags;  // 0x20: removed by an obstacle cut
};
static_assert(sizeof(Vtx) == 12 && sizeof(Tri) == 16, "navmesh record sizes");
struct SArr  // BSSimpleArray
{
    void* vtbl;
    void* buf;
    UInt32 size;
    UInt32 cap;
};
const UInt16 kNone = 0xFFFF;

inline SArr* Verts(void* m) { return (SArr*)((char*)m + 0x28); }
inline SArr* Tris(void* m) { return (SArr*)((char*)m + 0x38); }
inline Vtx* V(void* m) { return (Vtx*)Verts(m)->buf; }
inline Tri* T(void* m) { return (Tri*)Tris(m)->buf; }
inline void* InfoOf(void* m) { return *(void**)((char*)m + 0x104); }
inline void* OwningCell(void* m) { return *(void**)((char*)m + 0x24); }
inline void* CellNavArray(void* cell) { return cell ? *(void**)((char*)cell + 0x64) : nullptr; }  // 0x0070ec90

inline void* GameNew(UInt32 n) { return ((void*(__cdecl*)(UInt32))0x00aa13e0)(n); }
inline void* NavMeshCtor(void* p) { return ((void*(__thiscall*)(void*))0x0068eb80)(p); }
inline void IncRef(void* mesh) { ((void(__thiscall*)(void*))0x0040f6e0)((char*)mesh + 0x1C); }  // NiRefObject at +0x1C
inline void PtrRelease(void** slot) { ((void(__thiscall*)(void**))0x0042fa40)(slot); }  // ~NiPointer<NavMesh>
inline void CopyTo(void* src, void** dstSlot) { ((void(__thiscall*)(void*, void**))0x006942e0)(src, dstSlot); }
inline void VertSetSize(void* m, UInt32 n) { ((void(__thiscall*)(void*, UInt32, bool))0x00694890)(Verts(m), n, false); }
inline void TriSetSize(void* m, UInt32 n) { ((void(__thiscall*)(void*, UInt32, bool))0x006949d0)(Tris(m), n, false); }
inline UInt16 FindTri(void* m, const float* pt)
{
    return ((UInt16(__thiscall*)(void*, const float*, void*))0x00696a50)(m, pt, nullptr);
}
inline bool EngineSwap(void* shell) { return ((bool(__thiscall*)(void*))0x006c85e0)(shell); }
inline void* PathMgr() { return ((void*(__cdecl*)())0x0047d0b0)(); }
inline void PathPause(void* pm) { ((void(__thiscall*)(void*))0x006ebc70)(pm); }
inline bool PathPaused(void* pm) { return ((bool(__thiscall*)(void*))0x006ebc90)(pm); }
inline void PathResume(void* pm) { ((void(__thiscall*)(void*))0x006ebcd0)(pm); }
inline int ObsState(void* mgr) { return *(int*)((char*)mgr + 0x190); }                         // 1 = waiting to swap
inline UInt32 ObsProcessed(void* mgr) { return ((UInt32(__thiscall*)(void*))0x006c3920)(mgr); }
inline UInt32 ObsInFlight(void* mgr) { return ((UInt32(__thiscall*)(void*))0x006c3970)(mgr); }
// The stages before those two (ws_navgate_map.h): +0x2C refs to add and +0x34 form ids to remove (BSSimpleList: empty
// when its first node holds nothing and links nowhere), +0x12C the pending task per NavMeshInfo (NiTPointerMap: the
// count at +0xC). Read on the main thread, where they are written.
inline bool ObsListBusy(void* mgr, UInt32 off)
{
    void** l = (void**)((char*)mgr + off);
    return l[0] || l[1];
}
// 34: +0x2C's refs, walked as ProcessAddedRefs walks it (item, next; a null item is the empty head), at most kMax.
// Their count, and a hash for AddedChanged.
unsigned ObsAddedRefs(void* mgr, unsigned* sig)
{
    const unsigned kMax = 4096;
    unsigned n = 0;
    *sig = 0;
    for (void** node = (void**)((char*)mgr + 0x2C); node && n < kMax; node = (void**)node[1])
    {
        if (!node[0])
            continue;
        ++n, *sig = nvws::navgate::AddedSig(*sig, (unsigned)(uintptr_t)node[0]);
    }
    return n;
}
inline UInt32 ObsPending(void* mgr) { return *(UInt32*)((char*)mgr + 0x12C + 0xC); }
// NavMeshObstacleManager::ForceUpdate (0x006c39c0): the engine's own flush, which TES runs on the main thread after a
// cell grid reload (tes.cpp): waits for started tasks, pauses pathing, takes in the pending refs and tasks, swaps
// every result in, resumes pathing.
inline void ObsForceUpdate(void* mgr) { ((void(__thiscall*)(void*))0x006c39c0)(mgr); }

// The live navmesh under a world point in a cell (the one whose triangle there is nearest in height)
void* MeshAt(void* cell, const float pt[3], UInt16* triOut = nullptr)
{
    SArr* arr = (SArr*)CellNavArray(cell);
    if (!arr || !arr->buf || arr->size > 64)
        return nullptr;
    void* best = nullptr;
    float bestDz = 1e9f;
    for (UInt32 i = 0; i < arr->size; ++i)
    {
        void* m = ((void**)arr->buf)[i];
        if (!m || OwningCell(m) != cell || !Tris(m)->size)
            continue;
        UInt16 t = FindTri(m, pt);
        if (t == kNone || t >= Tris(m)->size)
            continue;
        const Tri& tr = T(m)[t];
        float cz = (V(m)[tr.v[0]].z + V(m)[tr.v[1]].z + V(m)[tr.v[2]].z) / 3.f;
        if (fabsf(cz - pt[2]) < bestDz)
        {
            bestDz = fabsf(cz - pt[2]), best = m;
            if (triOut)
                *triOut = t;
        }
    }
    return best;
}

// Every stage of the obstacle manager's work, ours first (ws_navgate_map.h)
nvws::navgate::Obs Observe(void* mgr)
{
    nvws::navgate::Obs o;
    {
        std::lock_guard<std::mutex> lk(build::g_queueLock);
        o.ourLoads = (unsigned)build::g_loaded.size();
    }
    o.added = ObsAddedRefs(mgr, &o.addedSig);  // 34: busy only while it changes (Tick: AddedChanged)
    o.removedIDs = ObsListBusy(mgr, 0x34), o.pending = ObsPending(mgr);
    o.started = ObsInFlight(mgr), o.processed = ObsProcessed(mgr), o.state = ObsState(mgr);
    return o;
}

#ifdef NVWS_TESTBUS
std::map<std::string, UInt32> g_roles;  // picked refs by role name

// ---- frame helpers: local (frame piece axes) <-> world, as SnapWorld / InsideRefBounds
struct Frame
{
    float ox, oy, oz, c, s;
    void ToWorld(float lx, float ly, float& wx, float& wy) const { wx = ox + lx * c + ly * s, wy = oy - lx * s + ly * c; }
    void ToLocal(float wx, float wy, float& lx, float& ly) const
    {
        float dx = wx - ox, dy = wy - oy;
        lx = dx * c - dy * s, ly = dx * s + dy * c;
    }
};
Frame FrameOf(void* ref)
{
    float* p = RefPos(ref);
    float psi = RefRot(ref)[2];
    return Frame{p[0], p[1], p[2], cosf(psi), sinf(psi)};
}

int Verb(const std::vector<std::string>& t)
{
    const std::string& c = t[0];
    if (c.rfind("ws_nav_", 0) != 0)
        return 0;
    // ws_nav_pick ROLE: remember the newest placed ref under a role name
    if (c == "ws_nav_pick" && t.size() >= 2)
    {
        std::lock_guard<std::mutex> lk(g_refLock);
        g_roles[t[1]] = g_lastPlacedRefID;
        modlab::Out("ws_nav_pick %s = %08X (base %08X)", t[1].c_str(), g_lastPlacedRefID, g_lastPlacedBaseID);
        modlab::Value("ws_nav_pick", (float)(g_lastPlacedRefID & 0xFFFFFF));
        return 1;
    }
    auto role = [&](const std::string& n) -> void* {
        auto it = g_roles.find(n);
        return it == g_roles.end() ? ResolveRefToken(n) : LookupForm(it->second);
    };
    // ws_nav_pose ROLE FRAMEROLE LX LY LZ: put a piece at a point in another's axes, same heading
    if (c == "ws_nav_pose" && t.size() >= 6)
    {
        void* r = role(t[1]);
        void* f = role(t[2]);
        if (!r || !f)
            return modlab::Out("ws_nav_pose: no such ref"), 1;
        Frame F = FrameOf(f);
        float wx, wy;
        F.ToWorld((float)atof(t[3].c_str()), (float)atof(t[4].c_str()), wx, wy);
        MoveStaticRef(r, wx, wy, F.oz + (float)atof(t[5].c_str()), RefRot(f)[2] * 57.29578f);
        modlab::Out("ws_nav_pose %s at %.1f %.1f %.1f", t[1].c_str(), wx, wy, F.oz + (float)atof(t[5].c_str()));
        return 1;
    }
    // ws_nav_world FRAMEROLE LX LY LZ: a point in a piece's axes, as world values ws_nav_wx/wy/wz
    if (c == "ws_nav_world" && t.size() >= 5)
    {
        void* f = role(t[1]);
        if (!f)
            return modlab::Out("ws_nav_world: no such ref"), 1;
        Frame F = FrameOf(f);
        float wx, wy;
        F.ToWorld((float)atof(t[2].c_str()), (float)atof(t[3].c_str()), wx, wy);
        float wz = F.oz + (float)atof(t[4].c_str());
        modlab::Out("ws_nav_world %.1f %.1f %.1f", wx, wy, wz);
        modlab::Value("ws_nav_wx", wx), modlab::Value("ws_nav_wy", wy), modlab::Value("ws_nav_wz", wz);
        return 1;
    }
    // ws_nav_at X Y Z: the live navmesh's triangle for that point (0x00696a50)
    if (c == "ws_nav_at" && t.size() >= 4)
    {
        float pt[3] = {(float)atof(t[1].c_str()), (float)atof(t[2].c_str()), (float)atof(t[3].c_str())};
        void* p = Player();
        void* cell = p ? ParentCell(p) : nullptr;
        UInt16 tri = kNone;
        void* m = MeshAt(cell, pt, &tri);
        float cz = 0.f;
        UInt32 tflags = 0;
        if (m && tri != kNone)
        {
            const Tri& tr = T(m)[tri];
            tflags = tr.flags;  // 0x1000: closed for a door (NavMesh::AddDoorObstacle 0x006997e0)
            cz = (V(m)[tr.v[0]].z + V(m)[tr.v[1]].z + V(m)[tr.v[2]].z) / 3.f;
        }
        modlab::Out("ws_nav_at %.0f %.0f %.0f: navmesh %08X tri %u (z %.1f) flags %08X", pt[0], pt[1], pt[2],
                    m ? FormID(m) : 0, tri, cz, tflags);
        modlab::Value("ws_nav_flags", (float)tflags);
        modlab::Value("ws_nav_tri", tri == kNone ? -1.f : (float)tri);
        modlab::Value("ws_nav_triz", cz);
        return 1;
    }
    // ws_nav_door REF: a door's open state (TESObjectREFR GetOpenState 0x0047b250: 1 open, 2 opening, 3 closed,
    // 4 closing), for settler_door_test
    if (c == "ws_nav_door" && t.size() >= 2)
    {
        void* r = LookupForm(strtoul(t[1].c_str(), nullptr, 16));
        int st = r ? ((int(__cdecl*)(void*))0x0047b250)(r) : -1;
        modlab::Out("ws_nav_door %s: %d", t[1].c_str(), st);
        modlab::Value("ws_nav_door", (float)st);
        return 1;
    }
    return 0;
}
#endif
}  // namespace navmesh
