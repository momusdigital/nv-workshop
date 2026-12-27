// ws_settlements.inc: the mod's settlements (Wolfhorn Ranch and the others), for every feature.
//
// Included into nvworkshop.cpp's anonymous namespace before ws_menu.inc, so the menu (where to put a workbench), build
// mode (whose workbench pays) and clutter (what can be scrapped) all ask the same table which settlement a point is in.
// Owned by the clutter session (nvws-clutter); the table comes from Data\NVWorkshop\clutter.txt (tools/clutterfile.py,
// game-derived, never git), whose settlement lines are:
//   @canlose                       after a @settlement: lost when its people stay unhappy (ws_unhappy.inc)
//   @settlement ID MARKER NAME...   a new settlement: short id, its map marker ref, its name
//   @area CX CY R ZMIN ZMAX         its area: a circle round (CX, CY) and a height band
//   @bench X Y YAW                  where its workbench goes (yaw in degrees)
// Each settlement's scrappable references follow its @settlement line (ws_clutter.inc reads those). A file with an
// @area and no @settlement line (the first format) is one settlement, "default".
//
// Finding and claiming them, as in Fallout 4 (wave 4):
// - Current(): the settlement the player is in (-1 none), updated every frame before any feature's tick. Every feature
//   should ask this (and Get(Current())) instead of a settlement's coordinates.
// - Discovery: the first time the player is inside a settlement's area, a HUD line names it ("unclaimed"), and its map
//   marker (the @settlement line's: all four are New Vegas's own markers) is shown on the map (ShowMap MARKER 0: on the
//   map, not yet a fast-travel point; New Vegas's own discovery still does that, with its XP, on approach).
// - Ownership: unowned until claimed. The player claims a settlement by activating its workbench (F4's OnActivate and
//   CheckOwnership, ws 353-385: TryClaim, from the menu's activation hook) with no hostile alive in the area; each
//   settlement's bench is placed by the menu when the player first comes into its area (BENCHES.md). Only while a
//   settlement's bench isn't placed yet (no ground found) does the old rule claim it: standing within kClaimReach of
//   its @bench spot for kClaimHold, no hostiles. Hostile: a loaded, living actor inside the area,
//   not a teammate, that would attack the player, whether or not it has noticed them (see Hostile()). With hostiles
//   about, standing at the bench says how many are left. The workbench: the menu's bench ref through BenchHook
//   (menu::WorkbenchOf, set at PostLoad); the @bench spot before it stands.
// - Wolfhorn Ranch is the starting settlement (BENCHES.md D6): an old save whose Wolfhorn bench stands but whose record
//   says unowned is owned at the first tick after the load (logged).
// - Owned(i) / CanBuild(): only an owned settlement allows build mode, scrapping and settlers. Clutter checks it; menu,
//   build and settlers are asked to.
// - Saved per save in <save>.nvws ("settlements") next to the save (id discovered owned lost).
namespace page
{
inline bool MenuMode();  // ws_page.inc (29: the goto's reading counts only frames of play)
}
namespace settle
{
struct Settlement
{
    std::string id, name;
    UInt32 marker = 0;
    float cx = 0.f, cy = 0.f, r = 0.f, z0 = 0.f, z1 = 0.f;
    float bench[3] = {0.f, 0.f, 0.f};  // x, y, yaw (deg)
    bool hasBench = false;
    bool canLose = false;  // @canlose: lost when its people stay unhappy (ws_unhappy.inc)
};

std::vector<Settlement> g_all;
bool g_loaded = false;

void Load(bool force = false)
{
    if (g_loaded && !force)
        return;
    g_loaded = true;
    g_all.clear();
    std::string path = g_dir + "Data\\NVWorkshop\\clutter.txt";
    FILE* f = fopen(path.c_str(), "r");
    if (!f)
        return;
    char line[512];
    while (fgets(line, sizeof line, f))
    {
        if (line[0] != '@')
            continue;
        char key[32] = {}, a[64] = {};
        unsigned mk = 0;
        int name = 0;
        if (sscanf(line, "@settlement %63s %x %n", a, &mk, &name) >= 2 && name > 0)
        {
            Settlement s;
            s.id = a;
            s.marker = mk;
            s.name = line + name;
            while (!s.name.empty() && (s.name.back() == '\n' || s.name.back() == '\r' || s.name.back() == ' '))
                s.name.pop_back();
            g_all.push_back(s);
            continue;
        }
        if (sscanf(line, "@%31s", key) != 1)
            continue;
        std::string k = key;
        if (k != "area" && k != "bench" && k != "canlose")
            continue;
        if (g_all.empty())
        {
            g_all.push_back(Settlement{});
            g_all.back().id = g_all.back().name = "default";
        }
        Settlement& s = g_all.back();
        if (k == "canlose")
            s.canLose = true;
        else if (k == "area")
            sscanf(line, "@area %f %f %f %f %f", &s.cx, &s.cy, &s.r, &s.z0, &s.z1);
        else
            s.hasBench = sscanf(line, "@bench %f %f %f", &s.bench[0], &s.bench[1], &s.bench[2]) == 3;
    }
    fclose(f);
    for (const Settlement& s : g_all)
        Log("settle: %s (%s): marker %08X, area (%.0f, %.0f) r %.0f z %.0f-%.0f, bench %s%.0f %.0f yaw %.0f", s.id.c_str(),
            s.name.c_str(), s.marker, s.cx, s.cy, s.r, s.z0, s.z1, s.hasBench ? "" : "(none) ", s.bench[0], s.bench[1],
            s.bench[2]);
}

const std::vector<Settlement>& All()
{
    Load();
    return g_all;
}

inline bool Inside(const Settlement& s, const float* p)
{
    float dx = p[0] - s.cx, dy = p[1] - s.cy;
    return dx * dx + dy * dy <= s.r * s.r && p[2] >= s.z0 && p[2] <= s.z1;
}

// the settlement a point is in (an index into All()), -1 for none
int At(const float* p)
{
    Load();
    for (size_t i = 0; i < g_all.size(); ++i)
        if (Inside(g_all[i], p))
            return (int)i;
    return -1;
}

const Settlement* Get(int i)
{
    Load();
    return i >= 0 && i < (int)g_all.size() ? &g_all[i] : nullptr;
}

int Find(const std::string& id)
{
    Load();
    for (size_t i = 0; i < g_all.size(); ++i)
        if (g_all[i].id == id)
            return (int)i;
    return -1;
}

// ---------------------------------------------------------------------------------------------------
// Discovery and ownership

struct State
{
    bool discovered = false, owned = false;
    bool lost = false;  // was owned, and its people had enough (ws_unhappy.inc)
};
std::vector<State> g_state;  // by index into All(); sized on use
int g_current = -1;          // the settlement the player is in
DWORD g_nextTick = 0;
// a goto whose ground wasn't found yet (its cells not loaded): looked for each frame (nvws::benches::StepGoto), the
// player held at holdZ meanwhile (26, review21 F1); after an interior's MoveTo, moving until in an exterior cell (F2)
struct PendingGoto
{
    bool on = false;
    float x = 0.f, y = 0.f, ref = 0.f;
    DWORD since = 0;
    bool hold = false, moving = false;
    void* world = nullptr;  // the destination's worldspace (27, G1): the MoveTo has arrived once the player is in it
    int frames = 0;         // the wait's frames, for the snap line's reading (27, G2; 29: of play, no menu up)
    unsigned liveMs = 0;    // 29 (review24 H1, H2): the wait's ms of play, for the reading's "reset" test
    DWORD lastNow = 0;      // the last frame's GetTickCount, menu or not
    float holdZ = 0.f;
    int heldAgain = 0;
    bool seen = false;  // 35: the player has been seen at the goto's spot (StepGoto's wasNear)
    bool landed = false;  // 42c: the MoveTo arrived; landedZ is the player's z then
    float landedZ = 0.f;
} g_goto;
int g_claimAt = -1;          // the settlement whose bench the player stands at
DWORD g_claimSince = 0;
DWORD g_nextHostileMsg = 0;
int g_discoveries = 0, g_claims = 0;  // tests
std::string g_lastHud;               // tests: the last HUD line this file showed
const float kClaimReach = 250.f;     // how close to the workbench claiming needs
const DWORD kClaimHold = 3000;       // and for how long (ms)
const UInt32 kGetDeadExec = 0x005c6a50;  // GetDead's evaluator (the console's call), as settlers::IsDead

// A settlement's workbench (menu::WorkbenchOf, set at PostLoad); null: none placed yet.
void* (*BenchHook)(int settlement) = nullptr;
bool g_migrate = false;  // a save was read: Tick looks for Wolfhorn's bench for a while (BENCHES.md D6)
DWORD g_migrateUntil = 0;

State& St(int i)
{
    Load();
    if (g_state.size() < g_all.size())
        g_state.resize(g_all.size());
    static State none;
    return i >= 0 && i < (int)g_state.size() ? g_state[i] : (none = State{});
}
bool Discovered(int i) { return i >= 0 && St(i).discovered; }
bool Owned(int i) { return i >= 0 && St(i).owned; }
int Current() { return g_current; }
const Settlement* CurrentSettlement() { return Get(g_current); }

void Hud(const char* fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    g_lastHud = buf;
    Log("settle: %s", buf);
    ((bool(__cdecl*)(const char*, int, const char*, const char*, float, unsigned char))0x007052f0)(buf, 0, nullptr, nullptr,
                                                                                                    3.f, 0);
}

// where the settlement's workbench is: the menu's ref if it gives one, else the @bench spot (x, y; z unknown)
bool BenchSpot(int i, float out[2])
{
    if (BenchHook)
        if (void* b = BenchHook(i))
        {
            float* bp = RefPos(b);
            out[0] = bp[0], out[1] = bp[1];
            return true;
        }
    const Settlement* s = Get(i);
    if (!s || !s->hasBench)
        return false;
    out[0] = s->bench[0], out[1] = s->bench[1];
    return true;
}

// ---- hostiles: actors whose 3D loaded (OnRefSet3D, any thread), checked on the main thread
std::mutex g_actorLock;
std::vector<UInt32> g_actors;

double CondExec(UInt32 addr, void* ref)  // a no-parameter condition, called as the console calls it
{
    double r = 0;
    UInt32 off = 0;
    ((bool(__cdecl*)(void*, void*, void*, void*, void*, void*, double*, UInt32*))addr)(nullptr, nullptr, ref, nullptr,
                                                                                       nullptr, nullptr, &r, &off);
    return r;
}

// A script function's condition evaluator, by its name, from the game's command table (xNVSE's CommandInfo: longName
// +0x00, execute +0x18, eval +0x20, 0x28 bytes each). Checked against GetDead's known evaluator.
using EvalFn = bool(__cdecl*)(void* thisObj, void* arg1, void* arg2, double* result);
EvalFn FindEval(const char* name)
{
    auto plausible = [](UInt32 p) { return p >= 0x00401000u && p < 0x01300000u; };
    UInt32 base = 0;
    for (UInt32 a = 0x0118E000u; a < 0x011A8000u && !base; a += 4)
    {
        UInt32 ln = *(UInt32*)a;
        if (plausible(ln) && !strcmp((const char*)ln, "GetDead") && *(UInt32*)(a + 0x18) == kGetDeadExec)
            base = a;
    }
    if (!base)
    {
        Log("settle: the command table was not found (GetDead): no hostile check");
        return nullptr;
    }
    for (int k = -1500; k < 1500; ++k)
    {
        UInt32 e = base + k * 0x28;
        UInt32 ln = *(UInt32*)e;
        if (plausible(ln) && !_stricmp((const char*)ln, name))
        {
            Log("settle: %s's evaluator %08X", name, *(UInt32*)(e + 0x20));
            return (EvalFn) * (UInt32*)(e + 0x20);
        }
    }
    Log("settle: no command %s", name);
    return nullptr;
}

EvalFn ShouldAttack()
{
    static bool looked = false;
    static EvalFn fn = nullptr;
    if (!looked)
        looked = true, fn = FindEval("GetShouldAttack");
    return fn;
}
EvalFn InCombat()
{
    static bool looked = false;
    static EvalFn fn = nullptr;
    if (!looked)
        looked = true, fn = FindEval("IsInCombat");
    return fn;
}
EvalFn Teammate()
{
    static bool looked = false;
    static EvalFn fn = nullptr;
    if (!looked)
        looked = true, fn = FindEval("GetPlayerTeammate");
    return fn;
}
double Cond(EvalFn fn, void* ref)
{
    double r = 0;
    if (!fn || !fn(ref, Player(), nullptr, &r))
        return 0;
    return r;
}

// Would it fight the player if they met? What the compass asks before it shows a red mark (0x008c84c0): Actor::IsHostileTo
// 0x008b06d0 (its aggression against how its faction stands to the player's); or it is fighting the player (0x008bc700);
// or it is no friend's and goes for whoever comes too near (an aggro radius, at its base's AI data +0x90): New Vegas's
// animals are "unaggressive" by the first, a gecko that bites the player too. It needn't have noticed anyone, and one that
// fights somebody else isn't hostile for that.
bool HostileToPlayer(void* a)
{
    if (a == Player())
        return false;
    int rel = 0;
    if (((bool(__thiscall*)(void*, void*, bool, int*, bool))0x008b06d0)(a, Player(), false, &rel, false) ||
        ((bool(__thiscall*)(void*, void*))0x008bc700)(a, Player()))
        return true;
    void* ai = (char*)((void*(__thiscall*)(void*))0x004181e0)(a) + 0x90;  // the actor base's TESAIForm
    return rel <= 1 && ((bool(__thiscall*)(void*))0x00705cf0)(ai) && ((UInt32(__thiscall*)(void*))0x00825c00)(ai) > 0;
}

// Hostile: one that attacks the player, noticed or not (Fallout 4's workshop waits until its location is cleared,
// CheckOwnership ws 366-385: Location.IsCleared); never the player's teammates (companions).
// Settlers are not excluded: they live only in owned settlements, and claiming is about unowned ones.
// APPROX(hostile): Fallout 4 asks for the location's own enemies, a list New Vegas lacks: here every one in the area.
bool Hostile(void* a)
{
    return Cond(Teammate(), a) == 0 && HostileToPlayer(a);
}

// living hostile actors in settlement i (loaded ones: the area is round the player when this matters)
int Hostiles(int i, std::vector<UInt32>* out = nullptr)
{
    const Settlement* s = Get(i);
    void* p = Player();
    if (!s || !p)
        return 0;
    std::vector<UInt32> ids;
    {
        std::lock_guard<std::mutex> lk(g_actorLock);
        ids = g_actors;
    }
    int n = 0;
    for (UInt32 id : ids)
    {
        void* a = LookupForm(id);
        if (!a || a == p || (FormType(a) != kFormType_Character && FormType(a) != kFormType_Creature))
            continue;
        UInt32 fl = *(UInt32*)((char*)a + 0x08);
        if ((fl & 0x820) || !Get3D(a) || !Inside(*s, RefPos(a)) || CondExec(kGetDeadExec, a) != 0)
            continue;  // deleted or disabled, unloaded, elsewhere, dead
        if (!Hostile(a))
            continue;
        ++n;
        if (out)
            out->push_back(id);
    }
    return n;
}

// D2, second part (the creator, 20 Dec): no hostile spawns inside a claimed area. F4 marks the workshop's location
// cleared when it is claimed (WorkshopParentScript ResetWorkshop: SetCleared(True) once no boss is alive; WorkshopScript
// sets it back only if the player loses it), and a cleared location's enemy spawns stay gone. New Vegas has no such
// location state, and its spawns come back with the cell (Horowitz's Vipers). The hostile actors placed inside each
// area are listed by tools/spawns.py (Data\NVWorkshop\spawns.txt: aggression 1 or more through the template, livestock
// kept; 11 on 20 Dec: Horowitz's 3 Vipers, Spring Mt.'s 6 mantises and 2 bighorners). Each second, a listed actor
// whose settlement is the player's, loaded, enabled and alive is disabled; a cell's respawn brings it back enabled, and
// it goes again. APPROX(cleared-location): F4's "cleared" isn't a state New Vegas has.
std::vector<std::pair<UInt32, std::string>> g_noSpawn;
bool g_noSpawnRead = false;
int g_spawnsCleared = 0;
int ClearSpawns()
{
    if (!g_noSpawnRead)
    {
        g_noSpawnRead = true;
        std::string path = g_dir + "Data\\NVWorkshop\\spawns.txt";
        if (FILE* f = fopen(path.c_str(), "r"))
        {
            char line[256], sid[64];
            unsigned ref;
            FileMap map;  // its @file lines: another mod's actor by the slot its file has now (the review, 21 Dec)
            while (fgets(line, sizeof line, f))
            {
                std::string s(line);
                while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
                    s.pop_back();
                if (map.Line(s))
                    continue;
                if (sscanf(line, "@nospawn %63s %x", sid, &ref) == 2)
                    if (const UInt32 now = map((UInt32)ref))
                        g_noSpawn.emplace_back(now, sid);
            }
            fclose(f);
        }
        Log("settle: %u hostile spawns kept off in claimed areas (spawns.txt)", (unsigned)g_noSpawn.size());
    }
    int n = 0;
    for (const auto& e : g_noSpawn)
    {
        const int i = Find(e.second);
        if (i < 0 || !Owned(i))
            continue;
        void* a = LookupForm(e.first);
        if (!a || (FormType(a) != kFormType_Character && FormType(a) != kFormType_Creature) || !Get3D(a))
            continue;
        const UInt32 fl = *(UInt32*)((char*)a + 0x08);
        if ((fl & 0x820) || CondExec(kGetDeadExec, a) != 0)
            continue;
        RunCmd(a, "Disable");
        ++n, ++g_spawnsCleared;
        Log("settle: hostile spawn %08X inside claimed %s: disabled", e.first, e.second.c_str());
    }
    return n;
}

void MarkerOnMap(int i)
{
    const Settlement* s = Get(i);
    if (s && s->marker && LookupForm(s->marker))
        RunCmd(Player(), "ShowMap %08X 0", s->marker);
}

// the marker's map flags (ExtraMapMarker, extra type 0x2C: its data +0x0C flags: 1 on the map, 2 fast travel), -1 none
int MarkerFlags(int i)
{
    const Settlement* s = Get(i);
    void* m = s && s->marker ? LookupForm(s->marker) : nullptr;
    if (!m)
        return -1;
    for (char* x = *(char**)((char*)m + 0x44 + 4); x; x = *(char**)(x + 8))
        if (*(UInt8*)(x + 4) == 0x2C)
        {
            char* d = *(char**)(x + 0x0C);
            return d ? *(UInt8*)(d + 0x0C) : -1;
        }
    return -1;
}

void Discover(int i)
{
    State& st = St(i);
    if (st.discovered)
        return;
    st.discovered = true;
    ++g_discoveries;
    MarkerOnMap(i);
    Hud("Settlement found: %s (unclaimed)", Get(i)->name.c_str());
}

void Claim(int i)
{
    State& st = St(i);
    if (st.owned)
        return;
    st.discovered = true;
    st.owned = true;
    ++g_claims;
    MarkerOnMap(i);
    Hud("%s is now your settlement.", Get(i)->name.c_str());  // its workbench stands already (the menu, on arrival)
}

// The player activated settlement i's workbench while it is unowned (F4's OnActivate, ws 353-358, and CheckOwnership,
// ws 366-385): claimed when no hostile is alive in its area (APPROX(hostile), as the standing rule), else the HUD says how
// many are left. F4's permanent actors and quest-gated workshops (EnableAutomaticPlayerOwnership off) have no New Vegas
// counterpart. True: owned now.
bool TryClaim(int i)
{
    if (!Get(i))
        return false;
    if (Owned(i))
        return true;
    if (int n = Hostiles(i))
    {
        Hud("Clear %s of hostiles to claim it (%d left).", Get(i)->name.c_str(), n);
        return false;
    }
    Claim(i);
    return true;
}

// the player's cell is an interior (TESObjectCELL::IsCellInterior, as the menu's bench check)
// 27 (review23 G1, G4): a ref's cell: none, an interior, or an exterior and its worldspace
// (TESObjectCELL::IsCellInterior 0x00425fd0; TESObjectCELL::GetParentWorldSpace 0x0054ddd0, null for an interior). A
// persistent ref (a map marker, the workbench) is in its worldspace's persistent cell, so its world is known unloaded.
inline int CellOf(void* ref, void** world)
{
    *world = nullptr;
    void* c = ref ? ParentCell(ref) : nullptr;
    if (!c)
        return nvws::benches::kCellNone;
    if (((bool(__thiscall*)(void*))0x00425fd0)(c))
        return nvws::benches::kCellInterior;
    *world = ((void*(__thiscall*)(void*))0x0054ddd0)(c);
    return nvws::benches::kCellExterior;
}

// 44f (review41 R2, N7): the player's cell-change clock, one for every module (settle::Tick runs first each frame).
// MsSinceCellChange() < nvws::navgate::kCellSettleMs: the cells may still be attaching (round 49's third exit was a
// package 0.73 s after a moveto back). nvws::navgate::CellRestart says what restarts it.
struct CellClock
{
    bool had = false;
    void* key = nullptr;  // the interior cell, else the worldspace
    float at[3] = {0.f, 0.f, 0.f};
    DWORD since = 0;      // GetTickCount of the last restart (0: none yet, so a fresh session isn't held)
} g_cellClock;
void StepCellClock(void* p, DWORD now)
{
    void* w = nullptr;
    const int kind = CellOf(p, &w);
    void* key = kind == nvws::benches::kCellInterior ? ParentCell(p) : w;
    const float* pp = RefPos(p);
    const float dx = pp[0] - g_cellClock.at[0], dy = pp[1] - g_cellClock.at[1], dz = pp[2] - g_cellClock.at[2];
    if (nvws::navgate::CellRestart(g_cellClock.had, kind != nvws::benches::kCellNone, g_cellClock.key, key,
                                   sqrtf(dx * dx + dy * dy + dz * dz)))
        g_cellClock.since = now;
    g_cellClock.had = kind != nvws::benches::kCellNone, g_cellClock.key = key;
    g_cellClock.at[0] = pp[0], g_cellClock.at[1] = pp[1], g_cellClock.at[2] = pp[2];
}
inline unsigned MsSinceCellChange() { return g_cellClock.since ? GetTickCount() - g_cellClock.since : 0xFFFFFFFFu; }
// a value that changes at every restart (the settlers' held line is logged once per window)
inline DWORD CellChangedAt() { return g_cellClock.since; }
// 51d: the goto's snap (the frame its cells loaded; not a clock restart: a SetPos), and a goto under way, for the
// placer (nvws::placer::HoldNow: round 51's exit at Spring Mt came in that frame)
DWORD g_gotoLandedAt = 0;
inline unsigned MsSinceGotoLanded() { return g_gotoLandedAt ? GetTickCount() - g_gotoLandedAt : 0xFFFFFFFFu; }
inline DWORD GotoLandedAt() { return g_gotoLandedAt; }
inline bool GotoOn() { return g_goto.on; }
// 51j: a load whose cells haven't settled yet (nvws::placer::LoadWaits). Round 52's load crash: the border a save kept
// was deleted inside PostLoadGame, while the loaded refs' models may still be queued (a suspect, not proven). On from
// PreLoadGame; the clock is PostLoadGame's; off at the first settled frame (nvworkshop.cpp, after the placer's hold).
bool g_loadWaits = false;
DWORD g_loadedAt = 0;
unsigned MsSinceLoad() { return GetTickCount() - g_loadedAt; }
bool LoadSettling();

// a pending goto: the player held, then on the ground once the destination's cells load (round 11's fall; 26)
void GotoTick(void* p, DWORD now)
{
    namespace bx = nvws::benches;
    float* pp = RefPos(p);
    if (g_goto.moving)  // after the MoveTo (F2): the goto goes on in the destination's worldspace (27, G1)
    {
        void* world = nullptr;
        const int kind = CellOf(p, &world);
        const float mx = pp[0] - g_goto.x, my = pp[1] - g_goto.y;
        switch (bx::StepMove(bx::GotoArrived(kind, world, g_goto.world, sqrtf(mx * mx + my * my)), now - g_goto.since))
        {
        case bx::kMoveArrived:
            Log("settle: goto: in the destination's worldspace, at %.0f %.0f %.0f, %u ms after the MoveTo", pp[0],
                pp[1], pp[2], (unsigned)(now - g_goto.since));
            g_goto.moving = false, g_goto.since = now;
            g_goto.landed = true, g_goto.landedZ = pp[2];  // 42c
            break;
        case bx::kMoveGiveUp:
            Log("settle: goto: not at the goto's spot in the destination's worldspace %u ms after the MoveTo: dropped "
                "(at %.0f %.0f %.0f)", (unsigned)(now - g_goto.since), pp[0], pp[1], pp[2]);
            g_goto.on = false;
            return;
        default:
            return;
        }
    }
    const float dx = pp[0] - g_goto.x, dy = pp[1] - g_goto.y;
    float gz = 0.f;
    // 42c: after a MoveTo, a ray from just over the landing first (a canopy over the spot: Poseidon), then the band's.
    // 42d (review42 C1): from 64 over the landing, then from 200 over it (rayFrom: 1, 2; 0: the band's)
    int rayFrom = 0;
    bool hit = false;
    if (g_goto.landed)
    {
        if (GroundAt(p, g_goto.x, g_goto.y, bx::GotoRayRefLanded(g_goto.landedZ, bx::kLandedNear), &gz))
            hit = true, rayFrom = 1;
        else if (GroundAt(p, g_goto.x, g_goto.y, bx::GotoRayRefLanded(g_goto.landedZ), &gz))
            hit = true, rayFrom = 2;
    }
    if (bx::GotoUseBand(g_goto.landed, hit))
        hit = GroundAt(p, g_goto.x, g_goto.y, g_goto.ref, &gz);
    // 29 (review24 H1): a menu or the console pauses the game, so the player can't fall: those frames don't count
    if (!page::MenuMode())
    {
        ++g_goto.frames;
        if (g_goto.lastNow)
            g_goto.liveMs += bx::LiveMsStep(now - g_goto.lastNow);  // 31 (review25 29.1): a long frame counts 100 ms
    }
    g_goto.lastNow = now;
    const unsigned ms = now - g_goto.since;
    const float dxy = sqrtf(dx * dx + dy * dy);
    if (dxy <= bx::kGotoNear)
        g_goto.seen = true;
    switch (bx::StepGoto(hit, ms, dxy, g_goto.hold, pp[2], g_goto.holdZ, g_goto.seen))
    {
    case bx::kGotoSnap:
        RunCmd(p, "SetPos Z %.1f", gz + bx::kGotoUp);
        // 27 (review23 G2): K put-backs in N frames: about one a frame means SetPos keeps the fall's speed
        Log("settle: goto: the ground at %.0f %.0f is %.0f, %u ms after the goto (its cells loaded); was at z %.0f, "
            "put back on the hold %d times in %d frames, %u ms of play (%s)%s", g_goto.x, g_goto.y, gz, ms, pp[2],
            g_goto.heldAgain, g_goto.frames, g_goto.liveMs,
            g_goto.hold ? bx::HoldReadingName(bx::ReadHold(g_goto.heldAgain, g_goto.frames, g_goto.liveMs))
                        : "no hold",
            !g_goto.landed  ? ""
            : rayFrom == 1  ? "; ray from just over the landing"
            : rayFrom == 2  ? "; ray from over the landing"
                            : "; ray from the band (none over the landing)");
        g_goto.on = false;
        g_gotoLandedAt = now ? now : 1;  // 51d: the placer holds for 2 s from here
        break;
    case bx::kGotoGiveUp:  // 27 (G5): the hold ends here, so a fall right after this line is the hold released
        if (!g_goto.seen)  // 35: never at the spot
        {
            Log("settle: goto: the player never reached %.0f %.0f in %u ms (at %.0f %.0f %.0f, %.0f off): dropped",
                g_goto.x, g_goto.y, ms, pp[0], pp[1], pp[2], dxy);
            g_goto.on = false;
            break;
        }
        Log("settle: goto: no ground at %.0f %.0f %u ms after the goto: left at z %.0f, the hold released (put back on "
            "the hold %d times in %d frames)", g_goto.x, g_goto.y, ms, pp[2], g_goto.heldAgain, g_goto.frames);
        g_goto.on = false;
        break;
    case bx::kGotoHoldAgain:  // F1: falling while the cells load: back to the hold
        if (g_goto.heldAgain++ == 0)
            Log("settle: goto: fell to z %.0f under the hold (%.0f) %u ms after the goto: put back", pp[2],
                g_goto.holdZ, ms);
        RunCmd(p, "SetPos Z %.1f", g_goto.holdZ);
        break;
    case bx::kGotoCancel:  // 35: logged (the round on 26's six gotos ended here without a line)
        Log("settle: goto: the player left the goto's spot %.0f %.0f %u ms after the goto (at %.0f %.0f, %.0f off): "
            "dropped", g_goto.x, g_goto.y, ms, pp[0], pp[1], dxy);
        g_goto.on = false;
        break;
    default:
        break;
    }
}

// 42: from ref (the bench) to (x, y), in x and y; 0 for none
inline float DxyTo(void* ref, float x, float y)
{
    if (!ref)
        return 0.f;
    const float* r = RefPos(ref);
    return sqrtf((r[0] - x) * (r[0] - x) + (r[1] - y) * (r[1] - y));
}

// Both goto verbs (ws_settlement_goto, menu's ws_menu_goto; 26, review21 F4): the player at x, y in settlement i (or
// no settlement: i out of range, then noBandRef is the ray's reference height). On the ground if it is found at once;
// else held at the bench's height (or the marker's) and snapped once the cells load (GotoTick). From an interior, a
// MoveTo first (F2). Returns false when refused; z is the height the player was set to, note the verb's line's tail.
bool StartGoto(int i, float x, float y, float noBandRef, float* zOut, const char** note)
{
    namespace bx = nvws::benches;
    void* p = Player();
    const Settlement* s = Get(i);
    void* mk = s && s->marker ? LookupForm(s->marker) : nullptr;
    void* bench = BenchHook && i >= 0 ? BenchHook(i) : nullptr;
    // 42b: by the bench (42's beside spot), the ray starts just over the bench, under a canopy over the spot (Poseidon)
    const float ref = bx::GotoRayRefNear(s && s->z1 > s->z0 ? bx::GotoRayRef(s->z0, s->z1) : noBandRef, bench != nullptr,
                                         bench ? RefPos(bench)[2] : 0.f, DxyTo(bench, x, y));
    g_goto = PendingGoto();
    *zOut = RefPos(p)[2], *note = "";
    // 27 (review23 G1): SetPos only within the destination's worldspace; from an interior or another worldspace's
    // exterior (Freeside, the Strip, a DLC world), a MoveTo
    void* world = nullptr;
    void* destWorld = nullptr;
    const int kind = CellOf(p, &world);
    if (void* d = mk ? mk : bench)
        CellOf(d, &destWorld);
    const bool inside = kind == bx::kCellInterior;
    const bool elsewhere = bx::GotoElsewhere(kind, world, destWorld);
    // 35 (round on 26): far in the same worldspace, a MoveTo too (kGotoFar)
    const float* p0 = RefPos(p);
    const float fdx = p0[0] - x, fdy = p0[1] - y, fd = sqrtf(fdx * fdx + fdy * fdy);
    const bool farOff = !elsewhere && kind == bx::kCellExterior && bx::GotoFar(fd);
    const bx::GotoVia via = bx::PlanGotoVia(elsewhere, mk != nullptr, bench != nullptr, farOff);
    if (via == bx::kViaNone)
    {
        *note = " (refused: in an interior, and no map marker or workbench to move to)";
        Log("settle: goto: refused from an interior: settlement %d has no map marker or workbench", i);
        return false;
    }
    if (via != bx::kViaHere)
    {
        // no ray from there: the hold, then the goto goes on in GotoTick once in the destination's worldspace
        const bx::GotoZ g = bx::PlanGotoZ(false, 0.f, bench != nullptr, bench ? RefPos(bench)[2] : 0.f,
                                          mk != nullptr, mk ? RefPos(mk)[2] : 0.f, DxyTo(bench, x, y));
        void* to = via == bx::kViaMarker ? mk : bench;
        const float* tp = RefPos(to);
        RunCmd(p, "MoveTo %08X %.1f %.1f %.1f", FormID(to), x - tp[0], y - tp[1], g.z - tp[2]);
        g_goto.on = true, g_goto.moving = true, g_goto.world = destWorld;
        g_goto.x = x, g_goto.y = y, g_goto.ref = ref, g_goto.since = GetTickCount();
        g_goto.hold = g.hold, g_goto.holdZ = g.z;
        char from[48];
        if (farOff)
            snprintf(from, sizeof from, "%.0f units off", fd);
        Log("settle: goto: from %s: MoveTo %s %08X, held at z %.0f (%s) until the cells load",
            inside ? "an interior" : farOff ? from : "another worldspace",
            via == bx::kViaMarker ? "the map marker" : "the workbench", FormID(to), g.z,
            g.from == bx::kFromBench ? "the workbench's height" : "the map marker's height");
        *zOut = g.z;
        *note = via == bx::kViaMarker
                    ? (inside ? " (from an interior: moved by its map marker, held until its cells load)"
                       : farOff ? " (from far off: moved by its map marker, held until its cells load)"
                              : " (from another worldspace: moved by its map marker, held until its cells load)")
                    : (inside ? " (from an interior: moved by its workbench, held until its cells load)"
                       : farOff ? " (from far off: moved by its workbench, held until its cells load)"
                              : " (from another worldspace: moved by its workbench, held until its cells load)");
        return true;
    }
    RunCmd(p, "SetPos X %.1f", x);
    RunCmd(p, "SetPos Y %.1f", y);
    float gz = 0.f;
    const bool hit = GroundAt(p, x, y, ref, &gz);
    const bx::GotoZ g = bx::PlanGotoZ(hit, gz, bench != nullptr, bench ? RefPos(bench)[2] : 0.f, mk != nullptr,
                                      mk ? RefPos(mk)[2] : 0.f, DxyTo(bench, x, y));
    if (g.setZ)
        RunCmd(p, "SetPos Z %.1f", g.z);
    g_goto.on = g.pending, g_goto.x = x, g_goto.y = y, g_goto.ref = ref, g_goto.since = GetTickCount();
    g_goto.hold = g.hold, g_goto.holdZ = g.z;
    if (g.setZ)
        *zOut = g.z;
    if (g.pending)
        Log("settle: goto: no ground at %.0f %.0f yet: %s", x, y,
            g.from == bx::kFromBench    ? "held at its workbench's height until its cells load"
            : g.from == bx::kFromMarker ? "held at its map marker's height until its cells load"
                                        : "looked for until its cells load, z kept");
    *note = g.from == bx::kFromBench    ? " (held at its workbench's height until its cells load)"
            : g.from == bx::kFromMarker ? " (held at its map marker's height until its cells load)"
            : g.from == bx::kFromKept   ? " (no ground yet: looked for until its cells load)"
                                        : "";
    return true;
}

void Tick()
{
    DWORD now = GetTickCount();
    void* p = Player();
    if (!p)
        return;
    StepCellClock(p, now);  // 44f: every frame, before every other module's tick
    g_current = At(RefPos(p));
    if (g_goto.on)
        GotoTick(p, now);
    if (now < g_nextTick)
        return;
    g_nextTick = now + 200;
    static DWORD lastClear = 0;
    if (now - lastClear >= 1000)
        lastClear = now, ClearSpawns();
    if (g_migrate && BenchHook)
    {
        // after a load: Wolfhorn, the starting settlement, with its workbench standing is owned (BENCHES.md D6; a save
        // from before 12 may say unowned, since claiming was by standing at the spot). Looked for over 15 s (the menu
        // scans at most every 2 s), then given up: a game whose Wolfhorn has no bench yet claims it at the bench.
        if (!g_migrateUntil)
            g_migrateUntil = now + 15000;
        int w = Find("wolfhorn");
        if (w < 0 || Owned(w) || St(w).lost || now > g_migrateUntil)
            g_migrate = false;
        else if (BenchHook(w))
        {
            g_migrate = false;
            St(w).discovered = St(w).owned = true;
            Log("settle: Wolfhorn Ranch has its workbench: owned (the starting settlement)");
        }
    }
    if (g_current < 0)
    {
        g_claimAt = -1;
        return;
    }
    Discover(g_current);
    // claiming by standing at the spot: only while the settlement's bench isn't placed (with one, TryClaim on activation)
    float b[2];
    float* pp = RefPos(p);
    bool atBench = !Owned(g_current) && !(BenchHook && BenchHook(g_current)) && BenchSpot(g_current, b) &&
                   (pp[0] - b[0]) * (pp[0] - b[0]) + (pp[1] - b[1]) * (pp[1] - b[1]) <= kClaimReach * kClaimReach;
    if (!atBench)
    {
        g_claimAt = -1;
        return;
    }
    if (int n = Hostiles(g_current))
    {
        g_claimAt = -1;
        if (now >= g_nextHostileMsg)
        {
            g_nextHostileMsg = now + 8000;
            Hud("Clear %s of hostiles to claim it (%d left).", Get(g_current)->name.c_str(), n);
        }
        return;
    }
    if (g_claimAt != g_current)
    {
        g_claimAt = g_current;
        g_claimSince = now;
    }
    else if (now - g_claimSince >= kClaimHold)
        Claim(g_current);
}

// ---- the save's section "settlements" (one line per settlement known to it: id discovered owned lost)
void Write()
{
    auto f = savefile::Begin("settlements");
    f.Put("NVWorkshop settlements 1\n");
    for (size_t i = 0; i < All().size(); ++i)
        f.Put("%s %d %d %d\n", g_all[i].id.c_str(), (int)St((int)i).discovered, (int)St((int)i).owned,
                (int)St((int)i).lost);
}

void Read()
{
    Load();
    g_state.assign(g_all.size(), State{});
    g_claimAt = -1;
    g_migrate = savefile::g_loading, g_migrateUntil = 0;
    auto f = savefile::Get("settlements");
    if (!f)
        return;
    char line[160], id[64];
    int d = 0, o = 0, l = 0;
    while (f.Line(line, sizeof line))
        if (line[0] != 'N' && (l = 0, sscanf(line, "%63s %d %d %d", id, &d, &o, &l) >= 3))
        {
            int i = Find(id);
            if (i >= 0)
                St(i).discovered = d != 0, St(i).owned = o != 0, St(i).lost = l != 0;
        }
}

void OnMsg(NVSEMessage* msg)
{
    switch (msg->type)
    {
    case kMessage_SaveGame:
        Write();
        break;
    case kMessage_PreLoadGame:
        {
            std::lock_guard<std::mutex> lk(g_actorLock);
            g_actors.clear();
        }
        g_goto = PendingGoto();  // 26, review21 F3: a goto doesn't outlive its game
        g_cellClock.had = false;  // 44f: the loaded game's first frame restarts the clock
        g_gotoLandedAt = 0;       // 51d
        g_loadWaits = true, g_loadedAt = GetTickCount();  // 51j
        Read();
        break;
    case kMessage_PostLoadGame:
        g_loadWaits = true, g_loadedAt = GetTickCount();  // 51j: from here (a load takes seconds)
        break;
    case kMessage_ExitToMainMenu:
    case kMessage_NewGame:
        g_loadWaits = false;  // 51j
        {
            std::lock_guard<std::mutex> lk(g_actorLock);
            g_actors.clear();
        }
        g_goto = PendingGoto();
        Read();
        break;
    case kMessage_OnRefSet3D:  // any thread
        if (msg->data && msg->dataLen >= 4)
            if (void* ref = ((void**)msg->data)[0])
                if (FormType(ref) == kFormType_Character || FormType(ref) == kFormType_Creature)
                {
                    UInt32 id = FormID(ref);
                    std::lock_guard<std::mutex> lk(g_actorLock);
                    if (std::find(g_actors.begin(), g_actors.end(), id) == g_actors.end())
                        g_actors.push_back(id);
                }
        break;
    }
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)
{
    const std::string& c = t[0];
    auto which = [&](size_t k) { return t.size() > k ? Find(t[k]) : g_current; };
    if (c == "ws_settlement_state")  // every settlement: found, owned, its marker's map flags; the player's
    {
        for (size_t i = 0; i < All().size(); ++i)
            modlab::Out("ws_settlement_state %d %s: %s%s, marker %08X flags %d, hostiles %d%s", (int)i, g_all[i].id.c_str(),
                        Discovered((int)i) ? "found" : "not found", Owned((int)i) ? ", owned" : "", g_all[i].marker,
                        MarkerFlags((int)i), (int)i == g_current ? Hostiles((int)i) : -1,
                        (int)i == g_current ? " (the player is here)" : "");
        modlab::Value("settlement_current", (float)g_current);
        modlab::Value("settlement_discoveries", (float)g_discoveries);
        modlab::Value("settlement_claims", (float)g_claims);
        modlab::Value("settlement_spawnscleared", (float)g_spawnsCleared);
        modlab::Value("settlement_nospawn", (float)g_noSpawn.size());
        return 1;
    }
    if (c == "ws_settlement_hostiles")  // ws_settlement_hostiles [ID]: the living hostiles in a settlement (default: here)
    {
        int i = which(1);
        std::vector<UInt32> ids;
        int n = Hostiles(i, &ids);
        std::string s;
        for (UInt32 id : ids)
        {
            char b[12];
            snprintf(b, sizeof b, " %08X", id);
            s += b;
        }
        modlab::Out("ws_settlement_hostiles %s: %d%s (conditions %s)", i >= 0 ? g_all[i].id.c_str() : "-", n, s.c_str(),
                    ShouldAttack() && InCombat() && Teammate() ? "found" : "MISSING");
        if (t.size() >= 3 && t[2] == "all")  // every loaded actor the plugin knows of, with the checks' answers
        {
            std::vector<UInt32> all;
            {
                std::lock_guard<std::mutex> lk(g_actorLock);
                all = g_actors;
            }
            int shown = 0;
            for (UInt32 id : all)
            {
                void* r = LookupForm(id);
                if (!r || FormType(r) < 0x3B || FormType(r) > 0x3C || !Get3D(r) || shown > 30)
                    continue;
                float* rp = RefPos(r);
                float* pp = RefPos(Player());
                if (i >= 0 ? !Inside(g_all[i], rp) : (rp[0] - pp[0]) * (rp[0] - pp[0]) + (rp[1] - pp[1]) * (rp[1] - pp[1]) > 4e7f)
                    continue;
                ++shown;
                modlab::Out("  %08X type %02X base %08X 3d %d dead %.0f combat %.0f shouldattack %.0f hostileto %d teammate %.0f -> %s", id,
                            FormType(r), BaseForm(r) ? FormID(BaseForm(r)) : 0, Get3D(r) ? 1 : 0, CondExec(kGetDeadExec, r),
                            Cond(InCombat(), r), Cond(ShouldAttack(), r), HostileToPlayer(r) ? 1 : 0, Cond(Teammate(), r),
                            r == Player() ? "the player" : Hostile(r) ? "hostile" : "not hostile");
            }
            modlab::Out("  (%u actors known)", (unsigned)all.size());
        }
        modlab::Value("settlement_hostiles", (float)n);
        return 1;
    }
    if (c == "ws_settlement_claim")  // ws_settlement_claim [ID]: claim now, skipping the bench and hostile checks (test setup)
    {
        int i = which(1);
        if (i < 0)
        {
            modlab::Out("ws_settlement_claim: no such settlement");
            return 1;
        }
        Claim(i);
        modlab::Out("ws_settlement_claim: %s owned", g_all[i].id.c_str());
        return 1;
    }
    if (c == "ws_settlement_forget")  // ws_settlement_forget [ID|all]: back to not found, unowned (tests)
    {
        Load();
        for (size_t i = 0; i < g_all.size(); ++i)
            if (t.size() < 2 || t[1] == "all" || t[1] == g_all[i].id)
                St((int)i) = State{};
        g_claimAt = -1;
        modlab::Out("ws_settlement_forget: done");
        return 1;
    }
    if (c == "ws_settlement_goto")  // ws_settlement_goto [ID] [DX DY]: the player by the workbench spot (+ offset), on the ground
    {
        int i = which(1);
        float b[2];
        if (i < 0 || !BenchSpot(i, b))
        {
            modlab::Out("ws_settlement_goto: no bench spot");
            return 1;
        }
        // 42: with no offset, beside the bench as ws_menu_goto (GotoBesideBench), not on it; an offset is from the spot
        const bool beside = t.size() < 4;
        if (!beside)
            b[0] += (float)atof(t[2].c_str()), b[1] += (float)atof(t[3].c_str());
        else
            nvws::benches::GotoBesideBench(b[0], b[1], b);
        // the ground through the area's whole height band, held at the bench's or the marker's height until the cells
        // load, by a MoveTo from an interior (StartGoto: round 11's fall; 26, review21)
        float z = 0.f;
        const char* note = "";
        if (StartGoto(i, b[0], b[1], RefPos(Player())[2] + 2000.f, &z, &note) && beside)
            RunCmd(Player(), "SetAngle Z %.1f", nvws::benches::kGotoBesideYaw);  // facing the bench
        modlab::Out("ws_settlement_goto %s: %.1f %.1f %.1f%s", g_all[i].id.c_str(), b[0], b[1], z, note);
        return 1;
    }
    if (c == "ws_settlement_cond" && t.size() >= 3)  // ws_settlement_cond FUNCTION REF: a condition on REF, the player as parameter
    {
        EvalFn fn = FindEval(t[1].c_str());
        void* r = LookupForm(modlab::Hex(t[2]));
        double v = 0;
        void* arg = t.size() >= 4 ? (void*)(uintptr_t)atoi(t[3].c_str()) : Player();  // a number: an actor value code
        bool ok = fn && r && fn(r, arg, nullptr, &v);
        modlab::Out("ws_settlement_cond %s %s: %d %.2f", t[1].c_str(), t[2].c_str(), (int)ok, v);
        modlab::Value("settlement_cond", (float)v);
        return 1;
    }
    if (c == "ws_settlement_hud")  // the last HUD line this file showed
    {
        modlab::Out("ws_settlement_hud: %s", g_lastHud.c_str());
        return 1;
    }
    if (c == "ws_settlement_bench")  // ws_settlement_bench [ID]: where claiming expects the workbench
    {
        int i = which(1);
        float b[2] = {0, 0};
        bool ok = i >= 0 && BenchSpot(i, b);
        void* br = i >= 0 && BenchHook ? BenchHook(i) : nullptr;
        modlab::Out("ws_settlement_bench %s: %s %.1f %.1f (ref %08X)", i >= 0 ? g_all[i].id.c_str() : "-",
                    ok ? (br ? "the menu's bench" : "the @bench spot") : "none", b[0], b[1], br ? FormID(br) : 0);
        modlab::Value("settlement_benchref", br ? 1.f : 0.f);
        modlab::Value("settlement_benchx", b[0]);
        modlab::Value("settlement_benchy", b[1]);
        return 1;
    }
    return 0;
}

bool Value(void* a, const std::string& prop, float& v)
{
    if (a != Player())
        return false;
    if (prop == "settlement_current")
        v = (float)g_current;
    else if (prop == "settlement_owned")  // the current settlement owned
        v = Owned(g_current) ? 1.f : 0.f;
    else if (prop == "settlement_found")
        v = Discovered(g_current) ? 1.f : 0.f;
    else if (prop == "settlement_claims")
        v = (float)g_claims;
    else
        return false;
    return true;
}
#endif
}  // namespace settle
