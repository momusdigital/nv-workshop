// ws_navbuild.inc: the settlement's navmesh, as Fallout 4 keeps one: the ground round what the player built and the floors,
// stairs and doorways of it, in one piece. This file is the engine side (included into nvworkshop.cpp's anonymous namespace
// after ws_navmesh.inc, whose engine helpers it uses); ws_navbuild.h is the geometry, ws_navworld.h what passes between.
namespace navbuild
{
namespace nb = nvws::navb;

struct ClosedDoor  // NavMeshClosedDoorInfo and NavMeshTriangleDoorPortal's size
{
    UInt32 door;
    UInt16 tri, pad;
};
struct Extra  // EdgeExtraInfo
{
    int type;
    void* info;
    UInt16 tri, pad;
};
static_assert(sizeof(ClosedDoor) == 8 && sizeof(Extra) == 12, "navmesh record sizes");
inline navmesh::SArr* Extras(void* m) { return (navmesh::SArr*)((char*)m + 0x48); }
inline navmesh::SArr* LoadDoors(void* m) { return (navmesh::SArr*)((char*)m + 0x58); }
inline navmesh::SArr* ClosedDoors(void* m) { return (navmesh::SArr*)((char*)m + 0x68); }
inline void UndoAll(void* m) { ((void(__thiscall*)(void*))0x006993c0)(m); }

// Every loaded navmesh within a cell of the pieces (the engine's 5x5 cells at most)
void* CellAt(void* world, int x, int y)
{
    return world ? ((void*(__thiscall*)(void*, int, int))0x005875a0)(world, x, y) : nullptr;
}
int GridX(void* cell) { return ((int(__thiscall*)(void*))0x00544c30)(cell); }
int GridY(void* cell) { return ((int(__thiscall*)(void*))0x00544c60)(cell); }

void Read(void* m, void* cell, bool interior, nb::Mesh& o)
{
    o.id = FormID(m), o.cell = FormID(cell), o.interior = interior;
    if (!interior)
        o.gx = GridX(cell), o.gy = GridY(cell);
    static_assert(sizeof(nb::P3) == sizeof(navmesh::Vtx) && sizeof(nb::NTri) == sizeof(navmesh::Tri), "the engine's records");
    o.v.resize(navmesh::Verts(m)->size), o.t.resize(navmesh::Tris(m)->size);
    if (!o.v.empty())
        memcpy(o.v.data(), navmesh::V(m), o.v.size() * sizeof(nb::P3));
    if (!o.t.empty())
        memcpy(o.t.data(), navmesh::T(m), o.t.size() * sizeof(nb::NTri));
    const Extra* x = (const Extra*)Extras(m)->buf;
    for (UInt32 i = 0; i < Extras(m)->size; ++i)
        o.x.push_back({x[i].type, x[i].info ? *(UInt32*)x[i].info : 0u, x[i].tri});
    const ClosedDoor* d = (const ClosedDoor*)ClosedDoors(m)->buf;
    for (UInt32 i = 0; i < ClosedDoors(m)->size; ++i)
        o.closed.push_back({d[i].door, d[i].tri});
    const ClosedDoor* l = (const ClosedDoor*)LoadDoors(m)->buf;  // {reference, triangle}
    for (UInt32 i = 0; i < LoadDoors(m)->size; ++i)
        o.teleport.push_back({l[i].door ? FormID((void*)(uintptr_t)l[i].door) : 0u, l[i].tri});
}

bool (*g_skipPiece)(void* ref) = nullptr;  // a piece that stands in no way any more (a wall broken through)
void Pieces(nb::World& w)
{
    build::ForEachPlaced([&](void* f) {
        // (turrets too, actors that they are: they never leave their place. Left out, ways went through them, and people stood
        // against one all night: 24 Dec, three settlers in three tests at the same turret)
        if (!Get3D(f) || (g_skipPiece && g_skipPiece(f)))
            return;
#ifdef NVWS_TESTBUS
        static const bool noTurrets = GetFileAttributesA("LLBus\\turretbug") != INVALID_FILE_ATTRIBUTES;
        if (noTurrets && IsActorRef(f))
            return;
#endif
        if (g_hold.active && (FormID(f) == g_hold.refID || HoldCarries(FormID(f))))
            return;  // in the player's hands, with what it carries: in nobody's way until it is set down
        nb::Piece p;
        const float* q = RefPos(f);
        p.ref = FormID(f), p.base = FormID(BaseForm(f)) & 0xFFFFFFu;
        p.x = q[0], p.y = q[1], p.z = q[2], p.yaw = RefRot(f)[2];
        p.door = !build::IsDoorRef(f) ? nb::kNoDoor : build::DoorStandsOpen(f) ? nb::kDoorOpen : nb::kDoorClosed;
        w.pieces.push_back(p);
    });
    const size_t built = w.pieces.size();
    for (int i = 0; i < menu::NSites() && built; ++i)  // the workbench by them (ReadShapes has its box)
    {
        void* b = LookupForm(menu::BenchAt(i).id);
        if (!b || !BaseForm(b) || !Get3D(b) || build::IsGone(b) || std::hypot(RefPos(b)[0] - w.pieces[0].x, RefPos(b)[1] - w.pieces[0].y) > 9000.f)
            continue;
        nb::Piece p;
        const float* q = RefPos(b);
        p.ref = FormID(b), p.base = FormID(BaseForm(b)) & 0xFFFFFFu;
        p.x = q[0], p.y = q[1], p.z = q[2], p.yaw = RefRot(b)[2], p.door = nb::kNoDoor;
        w.pieces.push_back(p);
    }
}

// the cells of the pieces and those round them, each once
std::vector<void*> Cells(const nb::World& w)
{
    std::vector<void*> out;
    void* pl = Player();
    void* pc = pl ? ParentCell(pl) : nullptr;
    if (!pc)
        return out;
    void* world = nullptr;
    if (settle::CellOf(pl, &world) == nvws::benches::kCellInterior)
        return {pc};
    const int gx = GridX(pc), gy = GridY(pc);
    std::set<std::pair<int, int>> at;
    for (const nb::Piece& p : w.pieces)
        for (int i = -1; i <= 1; ++i)
            for (int j = -1; j <= 1; ++j)
                at.insert({(int)floorf(p.x / 4096.f) + i, (int)floorf(p.y / 4096.f) + j});
    for (auto& c : at)
        if (abs(c.first - gx) <= 2 && abs(c.second - gy) <= 2)
            if (void* cell = CellAt(world, c.first, c.second))
                out.push_back(cell);
    return out;
}

template <class Fn>
void EachMesh(void* cell, Fn&& fn)
{
    navmesh::SArr* arr = (navmesh::SArr*)navmesh::CellNavArray(cell);
    if (arr && arr->buf && arr->size <= 64)
        for (UInt32 i = 0; i < arr->size; ++i)
            if (void* m = ((void**)arr->buf)[i])
                if (navmesh::OwningCell(m) == cell && navmesh::InfoOf(m))
                    fn(m);
}

// ---------------------------------------------------------------------------------------------------
// Keeping it (24 Dec). Each navmesh round the pieces is remembered as the game's file has it (every obstacle's cut undone,
// on a copy); whenever the pieces change, the whole settlement is made anew from those by Builder on a thread of its own
// (about 30 ms), and the navmeshes that came out different are swapped in together, in one frame, between the obstacle
// manager's tasks and with pathing paused (the gates: ws_navgate_map.h).
//  - Our pieces are no obstacles of the engine's then (build::g_navOwns), so nothing of ours is cut or undone by it; what
//    is there of the engine's own (New Vegas's movable things, a door's open leaf) is handed to its task for that navmesh
//    again after the swap (type ADD), and lies over ours, last in and first out, as its undo data wants.
//  - Doors stay the engine's: a closed one's strip carries the closed-door mark (NavMeshClosedDoorInfo) already, and
//    AddDoorObstacle leaves a triangle that has it alone; opening and closing go on as with any door.
//  - A cell that loads again has the file's navmesh again: seen by our corners missing (Holds), and made anew.
//  - Fallout 4's NVNM triangles or the boxes missing, or a build that fails three times: the engine's own cuts alone, so
//    nobody finds a way up onto a built floor until the next load (Off).
struct Kept
{
    nb::Mesh base;          // as the file has it
    std::vector<Extra> xs;  // its portals as the engine has them (navmeshes not loaded have an info too)
    nb::Mesh built;         // as it went in last
    bool on = false;        // built is in the game, as far as we know
};
std::map<UInt32, Kept> g_kept;

struct Job
{
    nb::World w;
    UInt32 sig = 0;
    std::vector<nb::Mesh> out;
    nb::Stats st;
    bool ok = false;
    float ms = 0;
    std::atomic<bool> done{false};
};
std::shared_ptr<Job> g_job;
nvws::navgate::Gate g_gate;
bool g_pauseAsked = false, g_offForGood = false;
DWORD g_askedAt = 0, g_nextLook = 0, g_sigAt = 0, g_nextTry = 0;
UInt32 g_sig = 0, g_doneSig = 0;  // the settlement as last looked at; as last built
int g_mended = 0, g_builds = 0, g_swaps = 0, g_fails = 0, g_readded = 0, g_flushes = 0;
float g_buildMs = 0, g_applyMs = 0;
nb::Stats g_last;
std::vector<nb::Piece> g_hasPieces;  // of the last build (the tests' ws_navb_has)
std::atomic<bool> g_narrow{false};  // a navmesh of ours is in the game

bool HaveShapes()
{
    static const bool have = [] {
        const std::string d = g_dir + "Data\\NVWorkshop\\";
        bool ok = true;
        for (const char* f : {"navmesh.txt", "boxes.txt", "pieces.tsv"})
            ok &= GetFileAttributesA((d + f).c_str()) != INVALID_FILE_ATTRIBUTES;
#ifdef NVWS_TESTBUS
        ok &= GetFileAttributesA((g_dir + "LLBus\\nav_old").c_str()) == INVALID_FILE_ATTRIBUTES;  // to measure without
#endif
        Log("navbuild: %s", ok ? "the settlement's navmesh is made from the pieces' own walkable triangles"
                               : "off (no navmesh.txt): the engine's cuts alone, no way up onto built floors");
        return ok;
    }();
    return have;
}
bool On() { return !g_offForGood && HaveShapes(); }
bool Owns(void* ref) { return On() && !build::IsDoorRef(ref); }

UInt32 Hash(UInt32 h, const void* p, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        h = (h ^ ((const unsigned char*)p)[i]) * 16777619u;
    return h;
}

// Is what went in still in the live navmesh? The engine's cuts copy it and append; a reload has the file's.
bool Holds(void* live, const Kept& k)
{
    const size_t v0 = k.base.v.size(), v1 = k.built.v.size();
    if (!k.on || navmesh::Verts(live)->size < v1 || navmesh::Tris(live)->size < k.built.t.size())
        return false;
    if (v1 > v0)
        return !memcmp(navmesh::V(live) + v0, k.built.v.data() + v0, (v1 - v0) * sizeof(nb::P3));
    // No corner added (the neighbour of one that was built on: only what its triangles meet differs): is it back to the
    // file's where the two differ first? Asked as "is it ours?", such a one never was, and went in again every 0.4 s for as
    // long as the player stood there (24 Dec: 281 times in one test).
    for (size_t t = 0; t < k.base.t.size(); ++t)
        if (memcmp(&k.built.t[t], &k.base.t[t], sizeof(nb::NTri)))
            return memcmp(&navmesh::T(live)[t], &k.base.t[t], sizeof(nb::NTri)) != 0;
    if (Extras(live)->size < k.built.x.size())
        return false;
    for (size_t i = 0; i < k.base.x.size() && i < k.built.x.size(); ++i)
        if (k.built.x[i].tri != k.base.x[i].tri)
            return ((Extra*)Extras(live)->buf)[i].tri != k.base.x[i].tri;
    return true;  // nothing differs
}
// the same file's navmesh as the one remembered?
bool SameFile(void* live, const Kept& k)
{
    const size_t n = k.base.v.size();
    return n && navmesh::Verts(live)->size >= n && navmesh::Tris(live)->size >= k.base.t.size() &&
           !memcmp(navmesh::V(live), k.base.v.data(), n * sizeof(nb::P3));
}

void Remember(void* m, void* cell, bool interior)
{
    Kept k;
    void* work = navmesh::NavMeshCtor(navmesh::GameNew(0x108));
    void* slot = work;
    navmesh::IncRef(work);
    navmesh::CopyTo(m, &slot);
    UndoAll(work);
    Read(work, cell, interior, k.base);
    k.base.id = FormID(m);
    if (const int n = nb::Mend(k.base))
        Log("navbuild: navmesh %08X came back half undone: %d links put right", k.base.id, n), g_mended += n;
    k.base.teleport.clear();  // (the engine's copy leaves the load doors out)
    const ClosedDoor* l = (const ClosedDoor*)LoadDoors(m)->buf;
    for (UInt32 i = 0; i < LoadDoors(m)->size; ++i)
        k.base.teleport.push_back({l[i].door ? FormID((void*)(uintptr_t)l[i].door) : 0u, l[i].tri});
    const Extra* x = (const Extra*)Extras(work)->buf;
    k.xs.assign(x, x + Extras(work)->size);
    navmesh::PtrRelease(&slot);
    g_kept[k.base.id] = k;
}

void ReleasePause()
{
    if (!g_pauseAsked)
        return;
    g_pauseAsked = false;
    void* pm = navmesh::PathMgr();
    void* mgr = GetNavMeshObstacleManager();
    if (pm && (!mgr || navmesh::ObsState(mgr) == 0))
        navmesh::PathResume(pm);
}

// Until the next load: every piece an obstacle of the engine again
void Off(const char* why)
{
    if (g_offForGood)
        return;
    g_offForGood = true;
    ReleasePause();
    Log("navbuild: off (%s): the engine's cuts alone from here, no way up onto built floors", why);
    std::vector<void*> all;
    build::ForEachPlaced([&](void* f) {
        if (!IsActorRef(f) && !build::IsDoorRef(f) && Get3D(f))
            all.push_back(f);
    });
    for (void* f : all)
        build::RegisterObstacle(f);
}

inline void SetSize(navmesh::SArr* a, UInt32 fn, UInt32 n) { ((void(__thiscall*)(void*, UInt32, bool))fn)(a, n, false); }

// One navmesh as m says, in place of the live one (main thread, pathing paused, no obstacle task about)
bool Install(void* live, const nb::Mesh& m, const Kept& k, const std::map<UInt32, void*>& infos)
{
    void* info = navmesh::InfoOf(live);
    // the engine's own cuts in it, to be made again
    std::vector<void*> cuts;
    navmesh::SArr* undo = (navmesh::SArr*)((char*)live + 0xD0);
    for (UInt32 i = 0; i < undo->size; ++i)
        if (char* e = ((char**)undo->buf)[i])
            if (*(int*)(e + 8) == 1)
                if (void* o = *(void**)(e + 0xC))
                    InterlockedIncrement((volatile LONG*)((char*)o + 4)), cuts.push_back(o);
    void* work = navmesh::NavMeshCtor(navmesh::GameNew(0x108));
    void* slot = work;
    navmesh::IncRef(work);
    navmesh::CopyTo(live, &slot);
    UndoAll(work);
    navmesh::VertSetSize(work, (UInt32)m.v.size());
    navmesh::TriSetSize(work, (UInt32)m.t.size());
    SetSize(Extras(work), 0x00694b10, (UInt32)m.x.size());
    SetSize(ClosedDoors(work), 0x006950f0, (UInt32)m.closed.size());
    bool ok = navmesh::Verts(work)->size == m.v.size() && navmesh::Tris(work)->size == m.t.size() &&
              Extras(work)->size == m.x.size() && ClosedDoors(work)->size == m.closed.size();
    if (ok)
    {
        memcpy(navmesh::V(work), m.v.data(), m.v.size() * sizeof(nb::P3));
        memcpy(navmesh::T(work), m.t.data(), m.t.size() * sizeof(nb::NTri));
        for (size_t i = 0; i < m.x.size(); ++i)
        {
            Extra e = {};
            auto f = infos.find(m.x[i].mesh);
            if (i < k.xs.size())
                e = k.xs[i];
            else if (f != infos.end())
                e.type = m.x[i].type, e.info = f->second, e.tri = m.x[i].tri;
            ((Extra*)Extras(work)->buf)[i] = e;
        }
        for (size_t i = 0; i < m.closed.size(); ++i)
            ((ClosedDoor*)ClosedDoors(work)->buf)[i] = {m.closed[i].door, m.closed[i].tri, 0};
        ((void(__thiscall*)(void*))0x006959b0)(work);  // the look-up grid anew
        // the corners to peek round (cover) are kept by vertex and triangle number: made anew here (emptied, the engine
        // would make them on whichever pathing thread asks first)
        ((void(__thiscall*)(void*))0x00699b60)(work);
        alignas(8) unsigned char shell[0x60] = {};     // the engine's swap reads a task, so a made one
        *(void**)(shell + 0x18) = info;
        *(void**)(shell + 0x1C) = live;
        navmesh::IncRef(live);
        *(void**)(shell + 0x20) = work;
        navmesh::IncRef(work);
        shell[0x54] = 1;
        ok = navmesh::EngineSwap(shell);
        navmesh::PtrRelease((void**)(shell + 0x1C));
        navmesh::PtrRelease((void**)(shell + 0x20));
    }
    navmesh::PtrRelease(&slot);
    void* mgr = GetNavMeshObstacleManager();
    for (void* o : cuts)
    {
        if (ok && mgr)
        {
            void* task = ((void*(__thiscall*)(void*, void*))0x006c5ef0)(mgr, info);
            if (task && ((bool(__thiscall*)(void*, void**, int))0x006c7a30)(task, &o, 0x10))
                ++g_readded;
        }
        if (InterlockedDecrement((volatile LONG*)((char*)o + 4)) == 0)
            ((void(__thiscall*)(void*))(*(void***)o)[1])(o);  // NiRefObject::DeleteThis
    }
    return ok;
}

bool Same(const nb::Mesh& a, const nb::Mesh& b)
{
    return a.v.size() == b.v.size() && a.t.size() == b.t.size() && a.x.size() == b.x.size() && a.closed.size() == b.closed.size() &&
           !memcmp(a.v.data(), b.v.data(), a.v.size() * sizeof(nb::P3)) && !memcmp(a.t.data(), b.t.data(), a.t.size() * sizeof(nb::NTri)) &&
           std::equal(a.x.begin(), a.x.end(), b.x.begin(), [](const nb::EdgeExtra& p, const nb::EdgeExtra& q) {
               return p.type == q.type && p.mesh == q.mesh && p.tri == q.tri;
           }) &&
           std::equal(a.closed.begin(), a.closed.end(), b.closed.begin(),
                      [](const nb::DoorTri& p, const nb::DoorTri& q) { return p.door == q.door && p.tri == q.tri; });
}

// every navmesh of a finished job, in one frame; false: something is not as it was, look again
bool Apply(Job& j)
{
    std::map<UInt32, void*> infos;
    for (const nb::Mesh& m : j.w.meshes)
    {
        void* live = LookupForm(m.id);
        auto k = g_kept.find(m.id);
        if (!live || !navmesh::InfoOf(live) || !navmesh::OwningCell(live) || k == g_kept.end() || !SameFile(live, k->second))
            return false;
        infos[m.id] = navmesh::InfoOf(live);
    }
    std::set<UInt32> changed;
    for (const nb::Mesh& m : j.out)
        changed.insert(m.id);
    for (const nb::Mesh& m : j.w.meshes)  // what is no longer built on goes back to the file's
        if (g_kept[m.id].on && !changed.count(m.id))
            j.out.push_back(g_kept[m.id].base);
    int swaps = 0;
    for (const nb::Mesh& m : j.out)
    {
        Kept& k = g_kept[m.id];
        void* live = LookupForm(m.id);
        const bool back = !changed.count(m.id);
        if (back ? !Holds(live, k) : Holds(live, k) && Same(k.built, m))
        {
            k.on = !back;
            continue;
        }
        if (!Install(live, m, k, infos))
            return Off("the engine refused a navmesh"), true;
        k.on = !back;
        if (k.on)
            k.built = m;
        ++swaps;
    }
    g_swaps += swaps;
    bool any = false;
    for (auto& k : g_kept)
        any |= k.second.on;
    g_narrow = any;
    Log("navbuild: %d navmeshes swapped in (%u pieces; %d clusters, %d regions, %d triangles of the ground cut, %d made, %d on "
        "pieces, %d under doors, %d joined, %d portals lost; built in %.0f ms)", swaps, (unsigned)j.w.pieces.size(), j.st.clusters,
        j.st.regions, j.st.cut, j.st.made, j.st.onPieces, j.st.doors, j.st.joined, j.st.lostPortals, j.ms);
    return true;
}

// Our doors' ids out of the navmeshes: before a load, and a deleted one's, freed 3 s later. Pathing looks a closed door up
// by its form id and takes whatever form has it for a door's reference (NavMeshSearchEdges::FindEdgeConnections 0x006a6fa0);
// 0 is nobody. Out of the remembered navmesh as well: the next build isn't the same then, and goes in.
void ForgetDoors(UInt32 one = 0)
{
    auto ours = [&](UInt32 id) { return one ? id == one : id >> 24 == 0xFF; };
    for (auto& k : g_kept)
    {
        std::vector<nb::DoorTri>& closed = k.second.built.closed;
        if (std::none_of(closed.begin(), closed.end(), [&](const nb::DoorTri& t) { return ours(t.door); }))
            continue;
        void* live = k.second.on ? LookupForm(k.first) : nullptr;
        if (!live || !navmesh::InfoOf(live) || !Holds(live, k.second))
            continue;
        ClosedDoor* d = (ClosedDoor*)ClosedDoors(live)->buf;
        for (UInt32 i = 0; i < ClosedDoors(live)->size; ++i)
            if (ours(d[i].door))
                d[i].door = 0;
        for (nb::DoorTri& t : closed)
            if (ours(t.door))
                t.door = 0;
    }
}

std::atomic<bool> g_working{false};  // a build is on its thread (one that outlives a load too: the shapes are shared)
void Work(std::shared_ptr<Job> j)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    static nb::Shapes shapes;  // one job at a time
    static int read = 0;
    const DWORD t0 = GetTickCount();
    try
    {
        if (!read)
            read = nb::ReadShapes(g_dir + "Data\\NVWorkshop\\", shapes) ? 1 : -1;
        if (read > 0)
        {
            nb::Builder b(j->w, shapes);
            j->ok = b.Run(j->out);
            j->st = b.st;
        }
        else
            j->st.why = "the shapes can't be read";
    }
    catch (...)
    {
        j->ok = false, j->st.why = "out of memory";
    }
    j->ms = (float)(GetTickCount() - t0);
    j->done = true;
    g_working = false;
}

void Tick()
{
    if (!On())
        return;
    static bool hooked = false;
    if (!hooked)
        hooked = true, build::AddDeletedHook([](UInt32 id) { ForgetDoors(id); });
    void* mgr = GetNavMeshObstacleManager();
    void* pm = navmesh::PathMgr();
    const DWORD now = GetTickCount();
    if (!Player() || !ParentCell(Player()) || !mgr || !pm ||
        nvws::navgate::HoldAI(false, settle::MsSinceCellChange()) != nvws::navgate::kAIGo)
    {
        ReleasePause();
        g_gate = nvws::navgate::Gate();
        return;
    }
    nvws::navgate::Obs obs = navmesh::Observe(mgr);
    obs.addedRefs = nvws::navgate::AddedChanged(obs.added, obs.addedSig, g_gate);
    const bool quiet = nvws::navgate::Quiet(obs), settled = nvws::navgate::Settled(quiet, now, g_gate);

    if (!g_job)
    {
        if (now < g_nextLook || g_working)
            return;
        g_nextLook = now + 400;
        std::shared_ptr<Job> j = std::make_shared<Job>();
        Pieces(j->w);
        bool any = !j->w.pieces.empty();
        if (!any)
            for (auto& k : g_kept)
                any |= k.second.on;
        if (!any)
            return;
        UInt32 sig = 2166136261u;
        for (const nb::Piece& p : j->w.pieces)
        {
            const int q[7] = {(int)p.ref, (int)p.base, (int)(p.x * 4), (int)(p.y * 4), (int)(p.z * 4), (int)(p.yaw * 500), p.door != nb::kNoDoor};
            sig = Hash(sig, q, sizeof q);
        }
        void* world = nullptr;
        const bool inside = settle::CellOf(Player(), &world) == nvws::benches::kCellInterior;
        // round the pieces, and wherever something of ours still is
        std::vector<void*> cells = Cells(j->w);
        if (j->w.pieces.empty())
            for (auto& k : g_kept)
                if (void* m = k.second.on ? LookupForm(k.first) : nullptr)
                    if (navmesh::OwningCell(m) && std::find(cells.begin(), cells.end(), navmesh::OwningCell(m)) == cells.end())
                        cells.push_back(navmesh::OwningCell(m));
        bool gone = false;  // what was in is not any more (a cell loaded again)
        int read = 0;
        for (void* c : cells)
            EachMesh(c, [&](void* m) {
                const UInt32 id = FormID(m);
                auto k = g_kept.find(id);
                if (k == g_kept.end() || !SameFile(m, k->second))
                {
                    if (++read > 3)
                        return;  // the rest next time: each is a copy
                    Remember(m, c, inside);
                    k = g_kept.find(id);
                }
                else if (k->second.on && !Holds(m, k->second))
                    k->second.on = false, gone = true;
                sig = Hash(sig, &id, 4);
                j->w.meshes.push_back(k->second.base);
            });
        if (read > 3)
        {
            g_nextLook = now + 50;
            return;
        }
        if (gone)
            g_doneSig = 0;
        if (sig != g_sig)
            g_sig = sig, g_sigAt = now;
        if (sig == g_doneSig || now - g_sigAt < 700 || now < g_nextTry || j->w.meshes.empty())
            return;
        j->sig = sig;
        g_job = j;
        ++g_builds;
        g_working = true;
        std::thread(Work, j).detach();
        return;
    }
    if (!g_job->done)
        return;
    if (!g_job->ok)
    {
        Log("navbuild: %s (%u pieces)", g_job->st.why.c_str(), (unsigned)g_job->w.pieces.size());
        g_job.reset();
        g_nextTry = now + 5000;
        for (auto k = g_kept.begin(); k != g_kept.end();)  // (what isn't in the game is taken from it anew)
            k = k->second.on ? std::next(k) : g_kept.erase(k);
        if (++g_fails >= 3)
            Off("three builds in a row failed");
        return;
    }
    // Where the game cuts round something of its own without end, the quiet moment never comes: at Mojave Drive-in two
    // navmeshes always have a task, and the settlement's own never went in (24 Dec). After 3 s, as the game does after a
    // load: every task finished, with pathing paused, in one go (ForceUpdate), and ours in behind them in the same frame.
    static DWORD readyAt = 0;
    static const Job* ready = nullptr;
    if (ready != g_job.get())
        ready = g_job.get(), readyAt = now;
    if (!g_pauseAsked && !settled && now - readyAt > 3000)
    {
        LARGE_INTEGER f, a, b;
        QueryPerformanceFrequency(&f), QueryPerformanceCounter(&a);
        navmesh::ObsForceUpdate(mgr);
        navmesh::PathPause(pm);
        while (!navmesh::PathPaused(pm) && GetTickCount() - now < 1000)
            ((void(__thiscall*)(void*))0x006ebc50)(pm);  // the requests under way are answered (what ForceUpdate waits with)
        nvws::navgate::Obs after = navmesh::Observe(mgr);
        const bool in = navmesh::PathPaused(pm) && nvws::navgate::Quiet(after);
        if (in && Apply(*g_job))
            g_doneSig = g_job->sig, g_fails = 0, g_buildMs = g_job->ms, g_last = g_job->st, g_hasPieces = g_job->w.pieces;
        else
            g_nextTry = now + 3000;
        navmesh::PathResume(pm);
        QueryPerformanceCounter(&b);
        g_applyMs = (float)((b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart);
        ++g_flushes;
        Log("navbuild: the game's own cuts here never end: flushed for ours, %s (%.0f ms)", in ? "in" : "not in this time", g_applyMs);
        g_job.reset(), ready = nullptr;
        g_nextLook = now + 400;
        return;
    }
    if (!g_pauseAsked)
    {
        if (!settled)
            return;
        navmesh::PathPause(pm);
        g_pauseAsked = true, g_askedAt = now;
        return;
    }
    if (!navmesh::PathPaused(pm))
    {
        if (now - g_askedAt > 5000)
        {
            ReleasePause();
            Log("navbuild: pathing didn't pause in 5 s");
        }
        return;
    }
    if (quiet)
    {
        LARGE_INTEGER f, a, b;
        QueryPerformanceFrequency(&f), QueryPerformanceCounter(&a);
        if (Apply(*g_job))
            g_doneSig = g_job->sig, g_fails = 0, g_buildMs = g_job->ms, g_last = g_job->st, g_hasPieces = g_job->w.pieces;
        else
            g_nextTry = now + 1000, Log("navbuild: the cells changed meanwhile: again");
        QueryPerformanceCounter(&b);
        g_applyMs = (float)((b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart);
        g_job.reset();
        g_nextLook = now + 400;
    }
    ReleasePause();
}

// Narrow passages. The engine rounds the corners of its way at 1.2 times the request's radius (0x006aeba0: 33 units for a
// person), and where two corners lie nearer than twice that it finds no way at all, although the triangles join: beside a
// prefab stair, past an open door's leaf. There the way is the shortest one through the same triangles (ws_navway.h); a
// piece's floor already keeps from what is solid.
std::atomic<int> g_narrowAsked{0};
struct RouteTri  // NavMeshTriangleReference in a route, 0x14
{
    void* mesh;
    UInt16 tri, pad;
    UInt32 rest[3];
};
static_assert(sizeof(RouteTri) == 0x14, "route record size");

bool ShortestWay(const float* from, const float* to, const navmesh::SArr& route, std::vector<nvws::navway::Stop>& way)
{
    using nvws::navway::P;
    const RouteTri* r = (const RouteTri*)route.buf;
    if (!route.size || route.size > 4096)
        return false;
    auto at = [](const RouteTri& a, int k) {
        const navmesh::Vtx& v = navmesh::V(a.mesh)[navmesh::T(a.mesh)[a.tri].v[k % 3]];
        return P{v.x, v.y, v.z};
    };
    for (UInt32 i = 0; i < route.size; ++i)
        if (!r[i].mesh || r[i].tri >= navmesh::Tris(r[i].mesh)->size)
            return false;
    std::vector<nvws::navway::Edge> edges;
    for (UInt32 i = 0; i + 1 < route.size; ++i)
    {
        const navmesh::Tri& t = navmesh::T(r[i].mesh)[r[i].tri];
        int e = -1;
        if (r[i].mesh == r[i + 1].mesh)
            for (int k = 0; k < 3; ++k)
                if (t.n[k] == r[i + 1].tri && !(t.flags & (1u << k)))
                    e = k;
        if (e < 0)  // into another navmesh: the side nearest one of the next triangle's
        {
            float best = 1e9f;
            for (int k = 0; k < 3; ++k)
                for (int m = 0; m < 3; ++m)
                {
                    const float d = nvws::navway::Flat(at(r[i], k), at(r[i + 1], m + 1)) + nvws::navway::Flat(at(r[i], k + 1), at(r[i + 1], m));
                    if (d < best)
                        best = d, e = k;
                }
            if (best > 64.f)
                return false;
        }
        const P a = at(r[i], e), b = at(r[i], e + 1), c = at(r[i], e + 2);
        edges.push_back(nvws::navway::Side(a, b, c) > 0 ? nvws::navway::Edge{b, a} : nvws::navway::Edge{a, b});
    }
    way = nvws::navway::Pull({from[0], from[1], from[2]}, {to[0], to[1], to[2]}, edges, 12.f, 8.f);
    return way.size() >= 2;
}

// PathSmootherPOVSearch's way through a route (0x006ad770), for all three that ask: a way to a place, to a near enough
// one, and away from one
typedef bool(__thiscall* SmoothFn)(void* self, void* request, void* route, void* links, const float* start, const float* goal,
                                   void* way, void* bad, void* infos);
__attribute__((force_align_arg_pointer)) bool __fastcall SmoothHook(void* self, void*, void* request, void* route, void* links,
                                                                     const float* start, const float* goal, void* way, void* bad,
                                                                     void* infos)
{
    navmesh::SArr &points = *(navmesh::SArr*)((char*)way + 0x20), *shut = (navmesh::SArr*)bad;
    const UInt32 points0 = points.size, shut0 = shut ? shut->size : 0;
    if (((SmoothFn)0x006ad770)(self, request, route, links, start, goal, way, bad, infos))
        return true;
    std::vector<nvws::navway::Stop> stops;
    if (!g_narrow || *(const float*)((char*)request + 0x68) > 40.f || !ShortestWay(start, goal, *(navmesh::SArr*)route, stops))
        return false;  // (bigger creatures keep the engine's answer)
    ++g_narrowAsked;
    while (points.size > points0)
        ((void(__thiscall*)(void*))0x006c9350)(way);  // the points of its failed try
    if (shut)
        shut->size = shut0;
    const RouteTri* r = (const RouteTri*)((navmesh::SArr*)route)->buf;
    const UInt32 last = ((navmesh::SArr*)route)->size - 1;
    const float straight[3] = {0, 0, 0};
    for (const auto& s : stops)
    {
        char at[0x28] = {};
        ((void*(__thiscall*)(void*, const float*, void*))0x006dcf20)(at, &s.p.x, navmesh::InfoOf(r[std::min((UInt32)s.tri, last)].mesh));
        ((void*(__thiscall*)(void*, void*, const float*))0x0069f920)(way, at, straight);
        ((void(__thiscall*)(void*))0x004ff7e0)(at);
    }
    return true;
}

void HookNarrow()
{
    static bool done = false;
    if (done || !On())
        return;
    done = true;
    bool ok = true;
    for (UInt32 at : {0x006CDB05u, 0x006D10E4u, 0x006D2B4Cu})
        ok &= patches::Own(at, 0x006AD770, (void*)&SmoothHook, "settlers may not find a way through narrow passages");
    if (ok)
        Log("navbuild: narrow passages: the shortest way through where the engine finds none");
}

// the engine's own way for an actor, from where it stands or from another place (one just moved there still has its old
// place's triangle for a frame): its points, and the triangles it starts and ends on (0xFFFF: nobody can walk there)
struct Way
{
    struct Point { float x, y, z; bool door; };
    bool found = false;
    UInt32 from = 0xFFFF, to = 0xFFFF;
    float radius = 0;
    std::vector<Point> at;
};
Way WayTo(void* actor, const float* to, const float* from = nullptr)
{
    Way w;
    char request[0xB0] = {}, way[0x44] = {}, goal[0x28] = {}, start[0x28] = {};
    ((void*(__thiscall*)(void*))0x006e2420)(request);
    ((void(__thiscall*)(void*, void*))0x006e29f0)(request, actor);
    if (from)
    {
        ((void*(__thiscall*)(void*, const float*, void*))0x006dce10)(start, from, actor);
        ((void(__thiscall*)(void*, void*))0x006dcce0)(request + 0x0C, start);  // as 0x006e29f0 puts the actor's own there
    }
    ((void*(__thiscall*)(void*, const float*, void*))0x006dce10)(goal, to, actor);
    ((void(__thiscall*)(void*, void*))0x006d1bc0)(request, goal);
    ((void*(__thiscall*)(void*))0x006e7650)(way);
    w.found = ((bool(__cdecl*)(void*, void*))0x006d0900)(request, way);
    w.radius = *(float*)(request + 0x68);
    w.from = *(UInt16*)(request + 0x0C + 0x24), w.to = *(UInt16*)(request + 0x34 + 0x24);
    const navmesh::SArr& nodes = *(navmesh::SArr*)(way + 0x20);
    for (UInt32 i = 0; w.found && i < nodes.size; ++i)
    {
        const char* n = (const char*)nodes.buf + i * 0x3C;
        const float* p = (const float*)(n + 8);
        w.at.push_back({p[0], p[1], p[2], *(void**)(n + 0x38) != nullptr});
    }
    ((void(__thiscall*)(void*))0x006e7720)(way);
    ((void(__thiscall*)(void*))0x006e2620)(request);
    return w;
}

void OnMsg(NVSEMessage* msg)
{
    build::g_navOwns = Owns;  // before the first frame of a game: build::Tick runs before this file's, and made every
                              // piece of a save loaded from the main menu an obstacle of the engine
    HookNarrow();
    if (msg->type == kMessage_PreLoadGame || msg->type == kMessage_ExitToMainMenu || msg->type == kMessage_NewGame)
    {
        // the navmeshes may outlive the load with what is in them (nothing of it is the engine's to undo); the pieces won't
        // be the same, so all is looked at again
        ReleasePause();
        ForgetDoors();
        g_offForGood = false;  // (every piece is an obstacle or not anew after a load)
        g_job.reset();  // (a build under way ends on its own copy)
        g_doneSig = g_sig = 0, g_nextTry = 0, g_fails = 0;
        g_gate = nvws::navgate::Gate();
    }
}

#ifdef NVWS_TESTBUS
void (*g_addTargets)(nb::World& w) = nullptr;  // the settlers' (ws_settlers.inc comes later)

int Verb(const std::vector<std::string>& t)
{
    // ws_navb_dump NAME [base]: the navmeshes round the pieces as they are now (base: with every obstacle cut undone, on
    // copies), the pieces and the settlers' targets, into LLBus\nav_NAME.txt (tools/nav_reach.py, tools/navbuild)
    if (t[0] == "ws_navb_dump" && t.size() >= 2)
    {
        const bool base = t.size() >= 3 && t[2] == "base";
        nb::World w;
        Pieces(w);
        void* world = nullptr;
        const bool inside = Player() && settle::CellOf(Player(), &world) == nvws::benches::kCellInterior;
        for (void* c : Cells(w))
            EachMesh(c, [&](void* m) {
                w.meshes.emplace_back();
                if (!base)
                    return Read(m, c, inside, w.meshes.back());
                auto kept = g_kept.find(FormID(m));
                if (kept != g_kept.end() && SameFile(m, kept->second))
                    return (void)(w.meshes.back() = kept->second.base);
                void* work = navmesh::NavMeshCtor(navmesh::GameNew(0x108));
                void* slot = work;
                navmesh::IncRef(work);
                navmesh::CopyTo(m, &slot);
                UndoAll(work);
                Read(work, c, inside, w.meshes.back());
                w.meshes.back().id = FormID(m);
                navmesh::PtrRelease(&slot);
            });
        if (g_addTargets)
            g_addTargets(w);
        const std::string path = g_dir + "LLBus\\nav_" + t[1] + ".txt";
        const bool ok = nb::Save(w, path.c_str());
        size_t tris = 0;
        for (auto& m : w.meshes)
            tris += m.t.size();
        modlab::Out("ws_navb_dump %s: %u navmeshes, %u triangles, %u pieces, %u targets%s", path.c_str(), (unsigned)w.meshes.size(),
                    (unsigned)tris, (unsigned)w.pieces.size(), (unsigned)w.targets.size(), ok ? "" : ": not written");
        modlab::Value("ws_navb_dump", ok ? 1.f : 0.f);
        return 1;
    }
    // ws_navb_path ACTOR X Y Z: the engine's own way there for that actor, its points and the doors it takes
    if (t[0] == "ws_navb_path" && t.size() >= 5)
    {
        void* actor = modlab::Target(t[1]);
        if (!actor)
            return modlab::Out("ws_navb_path: no actor %s", t[1].c_str()), 1;
        const float to[3] = {(float)atof(t[2].c_str()), (float)atof(t[3].c_str()), (float)atof(t[4].c_str())};
        const Way w = WayTo(actor, to);
        std::string s;
        float end = 1e9f;
        for (const Way::Point& p : w.at)
        {
            char b[80];
            snprintf(b, sizeof b, " (%.0f,%.0f,%.0f)%s", p.x, p.y, p.z, p.door ? "door" : "");
            s += b;
            end = std::sqrt((p.x - to[0]) * (p.x - to[0]) + (p.y - to[1]) * (p.y - to[1]) + (p.z - to[2]) * (p.z - to[2]));
        }
        modlab::Out("ws_navb_path: %s, %u points, ends %.0f away, radius %.1f, triangles %u to %u:%s", w.found ? "found" : "none",
                    (unsigned)w.at.size(), end, w.radius, w.from, w.to, s.c_str());
        modlab::Value("ws_navb_path", end);
        return 1;
    }
    if (t[0] == "ws_navb_has")  // ws_navb_has [REF]: is that piece in the settlement's navmesh as it stands; how many are
    {
        size_t n = 0;
        std::set<UInt32> g_has;
        for (const nb::Piece& p : g_hasPieces)
            g_has.insert(p.ref);
        if (t.size() >= 2)
            n = On() && g_has.count(modlab::Hex(t[1])) ? 1 : 0;
        else
            build::ForEachPlaced([&](void* f) { n += On() && g_has.count(FormID(f)) ? 1 : 0; });
        modlab::Out("ws_navb_has: %u", (unsigned)n);
        modlab::Value("ws_navb_has", (float)n);
        return 1;
    }
    // ws_navb: how it stands
    if (t[0] == "ws_navb")
    {
        int on = 0;
        for (auto& k : g_kept)
            if (void* m = k.second.on ? LookupForm(k.first) : nullptr)
                on += Holds(m, k.second);
        const bool idle = On() && g_doneSig && g_doneSig == g_sig && !g_job;
        modlab::Out("ws_navb: %s, %s; %d builds, %d swaps, %d in the game, %d of the engine's cuts made again; build %.0f ms, apply %.2f ms; "
                    "%d on pieces, %d doors, %d joined, %d portals lost; %d narrow ways", On() ? "on" : "off", idle ? "done" : "at work", g_builds, g_swaps, on, g_readded,
                    g_buildMs, g_applyMs, g_last.onPieces, g_last.doors, g_last.joined, g_last.lostPortals, (int)g_narrowAsked);
        modlab::Value("ws_navb", idle ? 1.f : 0.f);
        modlab::Value("ws_navb_in", (float)on);
        modlab::Value("ws_navb_builds", (float)g_builds);
        modlab::Value("ws_navb_flushes", (float)g_flushes);
        modlab::Value("ws_navb_apply", g_applyMs);
        return 1;
    }
    return 0;
}
#endif
}  // namespace navbuild
