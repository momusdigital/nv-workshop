// ws_attack.inc: a settlement attack with the player there (replaces ws_daily.inc's STUB(attack-spawn)).
//
// F4 starts its attack quest and the fight decides (WorkshopAttackScript; the rules and citations are in
// ws_attack_map.h, B's research in lanes/research/attack_player_present.md). Here:
// - Begin (ws_daily.inc AttackNearby, the strength after the quest's roll): pick the attacker type for the strength
//   (Data\NVWorkshop\attacks.txt from tools/attacks.py, game-derived, not in git) and the group size; pending.
// - Start, on a tick out of menu mode (no spawning while the sleep or wait menu is up, was 51-52, 68-72) and, for a
//   night-only type, at night (was 60-66): RecordAttack (days since the attack 0, was 77); spawn points on an arc
//   beyond the area away from the player, grounded, on the navmesh of their cell when one is found within 8 steps
//   toward the centre (the ground within 64 units of the triangle, so not a rock's or roof's top), and inside the
//   player's 5x5 loaded cells; one PlaceAtMe of a leveled list per call, the player's
//   place lent, until the group size is reached. The engine places a whole list entry at one point and returns only
//   the last ref, so the spawned actors are the created ones that weren't there before the call. Each goes
//   into NVWSAttackerFaction (NVWorkshop.esp FACT 0xF2F0, tools/settlers_esp.py: enemy to the settlers and the
//   player) and walks to the workbench (SetLinkedRef + the settlers' travel-to-linked package); inside the area 20 s
//   and not in combat: StartCombat on the nearest living settler, else the player. Settlers essential for the fight
//   (kSettlersEssential, CONFIRM(creator); the esp clears the flag on the 24 settler bases, so the end sets it back 0).
// - Each second: Decide (ws_attack_map.h). Won, every attacker dead or removed: lastAttack Won (the greeting's event),
//   no ResolveAttack, no damage, no theft (was 106-114), the HUD line. The player left, the workbench's cell out of the
//   player's loaded grid (F4's Is3DLoaded, was 108; an interior counts): the living attackers removed, then ws_daily's
//   ResolveAway at the full strength (was 106-110). An attacker that fled or got stuck is still alive: from 90 s in, a
//   line every 30 s says how many are left and where the nearest is, and at F4's 15 game hours (was 37-45) the
//   attackers give up: Won, "The attackers on X gave up." (review B6, 20 Dec; F4's timer starts the attack's end the
//   same way). Settlers back to mortal and EvaluatePackage once at the end.
// - Bodies stay for looting; a whole day after the fight that left the latest of them, with the player away, they are
//   disabled and marked for delete.
// - <save>.nvws ("attack") keeps the state, the attacker and body ids and the bases made essential; after a load the refs
//   are looked up again (a missing one is gone) and a load away from the settlement resolves as "the player left".
//   A load, a quit to the menu or a new game first sets the bases this fight made essential back to mortal (the flag is
//   on the base form, which a load may not revert); a fight that comes back with the save sets its own bases again at
//   PostLoadGame. A pending attack whose type is gone from attacks.txt resolves off-screen at the next tick.
// Not done: F4's piece damage during a won fight (destruction stages; New Vegas pieces have none), quest objectives
// and markers (hostiles show on the compass), gratitude lines beyond the "won" event, waves (F4 has none).
// APPROX(grids) (uGridsToLoad 5). Any owned settlement can be attacked (g_site below, since
// multi_daily), one live attack at a time (APPROX(one-live-attack)).
namespace wsattack
{
namespace am = nvws::attack;

const UInt32 kAttackerFactionLow = 0xF2F0;  // NVWSAttackerFaction (tools/settlers_esp.py ATTACKER)

enum State { kNone = 0, kPending = 1, kFighting = 2 };

struct Attacker
{
    UInt32 ref = 0;
    UInt32 base = 0;     // 52d: its base when it spawned (0: a record from before 52d)
    DWORD insideAt = 0;  // when it came inside (0: not now)
    bool forced = false;                // StartCombat sent
};

// the attack's settlement (MULTI_DAILY.md): -1 Wolfhorn. Its rows of attacks.txt are the table; while an attack is on,
// its code runs with that site selected in ws_daily (wsdaily::At), so ResolveAway, the Carry and the greeting values
// are that settlement's. APPROX(one-live-attack): one live attack at a time; another settlement's attack meanwhile
// resolves off-screen (Begin).
int g_site = -1;
int Site() { return g_site >= 0 ? g_site : settlers::WolfSite(); }
std::string SiteId()
{
    const settle::Settlement* s = settle::Get(Site());
    return s ? s->id : "wolfhorn";
}

std::vector<am::Entry> g_table;
int g_tableSite = -2;  // the site whose rows g_table holds (-2: none read yet)
// Fallout 4's WorkshopActorAlert (AVIF 0024974A), set on the workbench at stage 20 when the workshop isn't loaded, cleared
// at stage 100 (the attackers are dead) or 1000: the settlers walk about with their weapons out (settlers::kPkgAlert). A raid
// that starts with the player there has none
bool g_alert = false;  // the live fight began as an announced one
int g_state = kNone, g_strength = 0, g_size = 0, g_entry = -1;
float g_startDays = 0.f;
std::vector<Attacker> g_attackers;
std::vector<UInt32> g_bodies, g_essential;
float g_bodiesAt = -1.f;  // days passed when the fight that left the latest bodies ended
std::map<UInt32, int> g_bodySite;  // a body -> the site of its fight (none: Site()); review9 N3
std::map<UInt32, UInt32> g_bodyBase;  // 52d: a body -> its base (none, or 0: a record from before 52d)
int g_lostPending = -1;   // a pending attack read back without its type: its strength, resolved off-screen next tick
bool g_timerLogged = false;
DWORD g_fightSince = 0, g_lastWhere = 0;  // the fight's start (real ms) and the last "attackers left" line
bool g_gaveUp = false;  // the fight ended at the timer
// tests
int g_spawned = 0, g_wins = 0, g_lefts = 0, g_timeouts = 0, g_offMesh = 0, g_noTable = 0, g_cleaned = 0;
int g_trimmed = 0;  // tests: spawned past the group size and removed (a pack from the last list)
int g_skippedOld = 0;  // tests: refs in the new-id window that weren't this spawn's (dead, a settler, a body, ours)

void ReadTable(const std::string& id, std::vector<am::Entry>& table)  // settlement id's rows
{
    table.clear();
    std::string path = g_dir + "Data\\NVWorkshop\\attacks.txt";
    FILE* f = fopen(path.c_str(), "r");
    if (!f)
    {
        Log("attack: no %s (tools/attacks.py): attacks with the player near resolve off-screen", path.c_str());
        return;
    }
    char line[512];
    while (fgets(line, sizeof line, f))
    {
        std::vector<std::string> t;
        for (char* p = strtok(line, " \t\r\n"); p; p = strtok(nullptr, " \t\r\n"))
            t.push_back(p);
        // @attack <settlement> <weak|strong> <type> <most> <day|night> <list> [list ...]
        if (t.size() < 7 || t[0] != "@attack" || t[1] != id)
            continue;
        am::Entry e;
        e.strong = t[2] == "strong";
        e.type = t[3];
        e.most = atoi(t[4].c_str());
        e.night = t[5] == "night";
        for (size_t i = 6; i < t.size(); ++i)
            if (UInt32 id = strtoul(t[i].c_str(), nullptr, 16))
                if (LookupForm(id))
                    e.lists.push_back(id);
        table.push_back(e);
    }
    fclose(f);
    Log("attack: %u attacker types for %s", (unsigned)table.size(), id.c_str());
}
void LoadTable()
{
    if (g_tableSite == Site())
        return;
    g_tableSite = Site();
    ReadTable(SiteId(), g_table);
}

// the live attack's attacker (am::AttackerCode)
int Kind() { return g_entry >= 0 && g_entry < (int)g_table.size() ? am::AttackerCode(g_table[g_entry].type) : 0; }

// who comes for an attack that never had attackers here (ws_daily.inc ResolveAway): F4's quest has its own kind also
// when it is resolved away
int AttackerAt(int site, int strength)
{
    const settle::Settlement* s = settle::Get(site);
    if (!s)
        return 0;
    std::vector<am::Entry> t;
    ReadTable(s->id, t);
    const int k = am::Pick(t, strength, wsdaily::Die());
    return k < 0 ? 0 : am::AttackerCode(t[k].type);
}

const settle::Settlement* Area() { return settle::Get(Site()); }

// TESWorldSpace::GetCellAtGridPosition (0x005875a0): the world's cell at a grid position, if it has one
void* CellAtGrid(void* world, int x, int y)
{
    return world ? ((void*(__thiscall*)(void*, int, int))0x005875a0)(world, x, y) : nullptr;
}
inline int Grid(float v) { return (int)floorf(v / wsdaily::kCellSize); }

// a spawn point near (x, y): grounded, inside the player's loaded 5x5 cells, on its cell's navmesh (the ground at the
// triangle's height, am::OnMesh) if any of 8 steps of 250 units toward the centre finds one. False: no ground at all.
bool SpawnSpot(const settle::Settlement& s, float x, float y, float out[3])
{
    void* p = Player();
    void* pc = p ? ParentCell(p) : nullptr;
    if (!pc || wsdaily::CellInterior(pc))
        return false;
    void* world = wsdaily::CellWorld(pc);
    int gx = wsdaily::CellX(pc), gy = wsdaily::CellY(pc);
    float dx = s.cx - x, dy = s.cy - y, d = sqrtf(dx * dx + dy * dy);
    if (d < 1.f)
        d = 1.f;
    bool any = false;
    for (int k = 0; k <= 8; ++k)
    {
        float q[3] = {x + dx / d * 250.f * k, y + dy / d * 250.f * k, RefPos(p)[2]};
        if (abs(Grid(q[0]) - gx) > 2 || abs(Grid(q[1]) - gy) > 2)
            continue;
        if (!GroundAt(p, q[0], q[1], q[2], &q[2]))
            continue;
        if (!any)
            out[0] = q[0], out[1] = q[1], out[2] = q[2], any = true;
        void* cell = CellAtGrid(world, Grid(q[0]), Grid(q[1]));
        UInt16 t = 0;
        void* m = cell ? navmesh::MeshAt(cell, q, &t) : nullptr;
        if (m)
        {
            const navmesh::Tri& tr = navmesh::T(m)[t];
            float tz = (navmesh::V(m)[tr.v[0]].z + navmesh::V(m)[tr.v[1]].z + navmesh::V(m)[tr.v[2]].z) / 3.f;
            if (am::OnMesh(q[2], tz))
            {
                out[0] = q[0], out[1] = q[1], out[2] = q[2];
                return true;
            }
        }
    }
    if (any)
        ++g_offMesh, Log("attack: no navmesh found near (%.0f, %.0f): spawning on the ground at (%.0f, %.0f)", x, y,
                         out[0], out[1]);
    return any;
}

// PlaceAtMe of a leveled list at pt (through the placer); the new actors it made: those that weren't there before. (Until
// 21 Dec less the ids of the attackers and bodies kept: the game gives a freed ref's id to a new one, so new attackers with an
// old body's id were skipped: raids_test, two deathclaws at Junction 15 "0 spawned", and the raid went by dice in front of
// the player.)
void Spawn(UInt32 list, const float pt[3], std::vector<UInt32>& out)
{
    void* p = Player();
    if (!p)
        return;
    std::set<void*> was;  // (nothing is freed during the call)
    refs::Walk(refs::kActor, [&](void* f) { was.insert(f); });
    const float at[3] = {pt[0], pt[1], pt[2] + 10.f};
    placer::PlaceAtMe(list, at, RefRot(p)[2]);
    refs::Walk(refs::kActor, [&](void* f) {
        const UInt32 id = FormID(f);
        if (was.count(f))
            return;
        if (settlers::IsDead(f) || std::find(out.begin(), out.end(), id) != out.end())
        {
            ++g_skippedOld;
            return;
        }
        // the body that had this id is gone
        g_bodies.erase(std::remove(g_bodies.begin(), g_bodies.end(), id), g_bodies.end());
        g_bodySite.erase(id), g_bodyBase.erase(id);
        // wherever it stands: the game spreads a leveled list's actors 19 to 640 units about (until 23 Dec those past 300
        // weren't ours: of 12 raiders 4 counted, "defended" with 8 alive, and the others stayed for good)
        out.push_back(id);
    });
}

std::vector<void*> LivingSettlers()
{
    std::vector<void*> v;
    for (const auto& s : settlers::g_settlers)
        if (void* a = LookupForm(s.ref))
            if (!settlers::IsDead(a))
                v.push_back(a);
    return v;
}

// an actor's health (ActorValueOwner at +0xA4, vtable slot 2 as ws_daily's Charisma; Health is actor value 16)
int HealthOf(void* a)
{
    void* avo = (char*)a + 0xA4;
    return ((int(__thiscall*)(void*, int))(*(void***)avo)[2])(avo, 16);
}

void SetSettlersEssential(bool on)
{
    void* p = Player();
    if (!p)
        return;
    if (on)
    {
        g_essential.clear();
        for (const auto& s : settlers::g_settlers)
            if (LookupForm(s.ref) && !settlers::IsDead(LookupForm(s.ref)))
                g_essential.push_back(s.base);
    }
    if (!on)  // a settler the fight knocked down (essential, health 0) died the moment it was mortal again (10 Dec):
              // F4's settlers get up after a fight (protected, out of bleedout), so it gets its health back first
        for (const auto& st : settlers::g_settlers)
            if (void* a = LookupForm(st.ref))
                if (FormType(a) == kFormType_Character && !settlers::IsDead(a) &&
                    std::find(g_essential.begin(), g_essential.end(), st.base) != g_essential.end())
                {
                    int hp = HealthOf(a);
                    if (hp <= 0)
                        RunCmd(a, "ResetHealth");
                    Log("attack: settler %08X health %d at the end of the fight%s", st.ref, hp,
                        hp <= 0 ? ": knocked down, health back before it is mortal" : "");
                }
    // D2 (20 Dec): settlers are protected all the time (KillHook below), so the end of a fight no longer makes them
    // mortal: only the knocked-down ones get their health back, as F4's get up after the fight
    Log("attack: %u settler bases %s", (unsigned)g_essential.size(), on ? "in the fight" : "out of the fight");
    if (!on)
        g_essential.clear();
}

// D2, the creator 20 Dec: settlers protected "just like Fallout 4" (F4's Protected flag: only the player can kill
// them; any other damage leaves them down, and they get up). New Vegas has Essential only: Actor::SetActorLifeState
// (0x008a1800) turns dying or dead (1, 2) into unconscious (6) when bEssentialTakeNoDamage:GamePlay is on (the
// default) and the actor is essential (0x0087f3d0: the player's teammate, its base's TESActorBaseData flag 0x2 at
// base+0x34 (GetFlag 0x00461580 reads +4 of +0x30), or the ref's flag at +0x140 bit 31). Every death goes through
// KillActor 0x0089d900 (__thiscall Actor, killer, damage; ret 8; 11 callers: health damage 0x00898650, scripts'
// Kill 0x005be2a0 / 0x005be4f0, value effects, projectiles' detonation, the task queue), which calls
// SetActorLifeState. So the settler bases are essential always (settlers_esp.py ACBS 0x2, and set on every load for
// saves from before), and KillHook clears a settler base's flag for the length of a KillActor whose killer is the
// player: the player's kill goes through, anyone else's knocks the settler down.
inline bool IsSettlerBase(void* b)
{
    if (!b)
        return false;
    const UInt32 id = FormID(b), first = settlers::SettlerBase(0), copies = settlers::SettlerBase(settlers::kSettlerSources);
    return (id >= first && id < first + (UInt32)settlers::kSettlerSources) ||
           (id >= copies && id < copies + (UInt32)(settlers::kOwnSettlers - settlers::kSettlerSources));
}
typedef void(__thiscall* KillFn)(void*, void*, float);
KillFn g_killOrig = nullptr;
volatile LONG g_playerKills = 0, g_protectedHits = 0;
// the bases of settlers the player killed: their flag stays off. The dying actor goes on to SetActorLifeState(2) later,
// from its process (0x008b01c0, ProcessLists 0x...6128 in processlists.cpp), and an essential base there turns the
// death into unconscious (20 Dec: restoring the flag right after KillActor crashed the game in the lab). Each settler
// holds a base of its own (ws_settlers.inc ResetNames), so the base is the dead settler's alone until it is free again.
std::set<UInt32> g_killedBases;
// and who died on each: its body holds the base off too, settler or not (21 Dec: an actor of a settler base that no
// settler record names, settlers_test's control, got up again when the 5 s pass found its base free 1.3 s after the
// kill, before its process finished the death)
std::map<UInt32, UInt32> g_killedActor;
// both sets: KillActor is called on the AI threads too (it queues itself to the main thread there, 0x008C7AA0 and
// 0x0087AFF0, and the queue calls it again, 0x0087C334), so the hook runs on them
std::mutex g_killLock;
void __fastcall KillHook(void* actor, void*, void* killer, float damage)
{
    if (actor && FormType(actor) == kFormType_Character)
    {
        void* b = BaseForm(actor);
        if (IsSettlerBase(b))
        {
            if (killer && killer == Player())
            {
                std::lock_guard<std::mutex> lk(g_killLock);
                *(UInt32*)((char*)b + 0x34) &= ~2u;
                g_killedBases.insert(FormID(b));
                g_killedActor[FormID(b)] = FormID(actor);
                InterlockedIncrement(&g_playerKills);
            }
            else
                InterlockedIncrement(&g_protectedHits);
        }
    }
    g_killOrig(actor, killer, damage);
}
bool g_killHooked = false;
void InstallKillHook()  // KillActor
{
    static const UInt8 want[] = {0x53, 0x8B, 0xDC, 0x83, 0xEC, 0x08};  // push ebx; mov ebx, esp; sub esp, 8
    g_killHooked = patches::Detour(0x0089D900, want, sizeof want, (void*)KillHook, (void**)&g_killOrig,
                                   "you can't kill settlers (they fall and get up again)");
    if (g_killHooked)
        Log("attack: settlers protected (KillActor 0089D900 hooked: only the player's kills go through)");
}
// the settler bases essential (saves from before D2 hold SetEssential 0 on them): on every load and every 5 s, every
// base but those of settlers the player killed (still held by the settler or its body) and bodies from before D2
void ProtectSettlerBases()
{
    std::lock_guard<std::mutex> lk(g_killLock);
    int n = 0;
    for (int i = 0; i < settlers::kOwnSettlers; ++i)
    {
        const UInt32 id = settlers::SettlerBase(i);
        bool body = false;
        for (const settlers::Corpse& c : settlers::g_corpses)
            body |= c.base == id;
        for (const settlers::Corpse& c : settlers::g_loadedCorpses)
            body |= c.base == id;
        if (g_killedBases.count(id))
        {
            bool held = body;
            for (const settlers::Settler& t : settlers::g_settlers)
                held |= t.base == id;
            auto k = g_killedActor.find(id);
            if (k != g_killedActor.end())
                if (void* a = LookupForm(k->second))  // its body, still there (not deleted)
                    held |= FormType(a) == kFormType_Character && BaseForm(a) && FormID(BaseForm(a)) == id &&
                            !(*(UInt32*)((char*)a + 0x08) & 0x20);
            if (held)
                continue;
            g_killedBases.erase(id);  // free again: the next settler on it is protected
            g_killedActor.erase(id);
        }
        else if (body)
            continue;
        if (void* b = LookupForm(id))
            if (FormType(b) == 0x2A && !(*(UInt32*)((char*)b + 0x34) & 2))
                *(UInt32*)((char*)b + 0x34) |= 2, ++n;
    }
    if (n)
        Log("attack: %d settler bases made essential (a save from before D2, or a base free again)", n);
}

// 52d: an attacker or body by its stored id, only while the id still names an actor of the base it spawned with
void* Ours(UInt32 id, UInt32 base, const char* what)
{
    return StoredRef(id, what, [base](void* r, void* b) {
        return (FormType(r) == kFormType_Character || FormType(r) == kFormType_Creature) && (!base || FormID(b) == base);
    });
}
UInt32 BodyBase(UInt32 id)
{
    auto it = g_bodyBase.find(id);
    return it == g_bodyBase.end() ? 0 : it->second;
}

// pending -> fighting (step 2 of B's flow)
void Start()
{
    const settle::Settlement* s = Area();
    void* p = Player();
    const am::Entry* e = g_entry >= 0 && g_entry < (int)g_table.size() ? &g_table[g_entry] : nullptr;
    if (!s || !p || !e || e->lists.empty())  // (no lists: the spawn below would divide by their number)
    {
        Log("attack: can't start (settlement %d, entry %d): resolved off-screen", s ? 1 : 0, g_entry);
        g_state = kNone;
        wsdaily::ResolveAway(g_strength, Kind());
        return;
    }
    wsdaily::g_carry.daysSinceLastAttack = 0;  // RecordAttack (was 77)
    wsdaily::g_carry.attacker = Kind();
    std::vector<float> xy;
    am::SpawnPoints(am::PointCount(g_size), s->cx, s->cy, s->r, RefPos(p)[0], RefPos(p)[1], xy);
    std::vector<std::array<float, 3>> pts;
    for (size_t i = 0; i + 1 < xy.size(); i += 2)
    {
        float q[3];
        if (SpawnSpot(*s, xy[i], xy[i + 1], q))
            pts.push_back({q[0], q[1], q[2]});
    }
    void* fac = LookupForm(ModID(0xFE000000u | kAttackerFactionLow));
    if (!fac)
        Log("attack: NVWorkshop.esp has no NVWSAttackerFaction (%08X): run tools/settlers_esp.py; the attackers keep "
            "their own factions",
            ModID(0xFE000000u | kAttackerFactionLow));
    void* anchor = settlers::Anchor();
    g_attackers.clear();
    std::vector<UInt32> ids;
    for (int call = 0; !pts.empty() && (int)ids.size() < g_size && call < 2 * g_size; ++call)
    {
        UInt32 list = e->lists[(size_t)(wsdaily::Die() * (float)e->lists.size()) % e->lists.size()];
        Spawn(list, pts[call % pts.size()].data(), ids);
    }
    // a pack from the last list can pass the group: F4 enables only as many as it has aliases (was 127-130)
    for (size_t keep = am::KeepAttackers(ids.size(), g_size); ids.size() > keep; ids.pop_back())
        if (void* a = LookupForm(ids.back()))
        {
            DropRef(a);
            ++g_trimmed;
        }
    for (UInt32 id : ids)
    {
        void* a = LookupForm(id);
        if (!a)
            continue;
        if (fac)
            RunCmd(a, "AddToFaction %08X 0", FormID(fac));
        if (anchor)
        {
            RunCmd(a, "SetLinkedRef %08X", FormID(anchor));
            RunCmd(a, "AddScriptPackage %08X", settlers::kPkgPost);
            RunCmd(a, "EvaluatePackage");
        }
        Attacker at;
        at.ref = id;
        at.base = BaseForm(a) ? FormID(BaseForm(a)) : 0;  // 52d
        g_attackers.push_back(at);
    }
    g_spawned += (int)g_attackers.size();
    Log("attack: strength %d, %s (%s list), group %d: %u spawned at %u points", g_strength, e->type.c_str(),
        e->strong ? "strong" : "weak", g_size, (unsigned)g_attackers.size(), (unsigned)pts.size());
    if (g_attackers.empty())
    {
        Log("attack: nothing spawned: resolved off-screen");
        g_state = kNone;
        wsdaily::ResolveAway(g_strength, Kind());
        return;
    }
    if (am::kSettlersEssential)
        SetSettlersEssential(true);
    g_state = kFighting;
    g_startDays = settlers::DaysPassed();
    g_fightSince = GetTickCount(), g_lastWhere = 0;
    settlers::Msg("%s is under attack!", s->name.c_str());
    wsdaily::WriteVars();
}

// pending: the type and size for strength s at settlement site (no rolls when type is given: the test verb)
void Begin(int site, int strength, const std::string& type)
{
    if (g_state != kNone)
    {
        if (site != Site())  // APPROX(one-live-attack): F4's attack quest is busy; this one resolves off-screen
        {
            Log("attack: an attack of strength %d on settlement %d while %s's is %s: resolved off-screen", strength,
                site, SiteId().c_str(), g_state == kPending ? "pending" : "on");
            wsdaily::At at(site);
            wsdaily::ResolveAway(strength);
            return;
        }
        Log("attack: an attack of strength %d while one is %s: ignored", strength,
            g_state == kPending ? "pending" : "on");
        return;
    }
    g_site = site;
    LoadTable();
    wsdaily::At at(Site());
    g_entry = -1;
    if (!type.empty())
    {
        for (size_t i = 0; i < g_table.size() && g_entry < 0; ++i)
            if (g_table[i].type == type && !g_table[i].lists.empty() &&
                g_table[i].strong == (strength >= am::kStrongFrom))
                g_entry = (int)i;
        for (size_t i = 0; i < g_table.size() && g_entry < 0; ++i)
            if (g_table[i].type == type && !g_table[i].lists.empty())
                g_entry = (int)i;
    }
    else
        g_entry = am::Pick(g_table, strength, wsdaily::Die());
    if (g_entry < 0)
    {
        ++g_noTable;
        Log("attack: no attacker type for strength %d at %s: resolved off-screen", strength, SiteId().c_str());
        wsdaily::ResolveAway(strength);
        return;
    }
    g_strength = strength;
    g_size = am::GroupSize(g_table[g_entry].most, strength);
    g_state = kPending, g_alert = false;
    Log("attack: strength %d with the player near: %s, group %d, pending", strength, g_table[g_entry].type.c_str(),
        g_size);
}

void Finish(am::End how)
{
    const size_t bodiesBefore = g_bodies.size();
    std::vector<void*> living;
    for (const Attacker& at : g_attackers)
        if (void* a = Ours(at.ref, at.base, "attack: attacker"))  // 52d: another form's id is dropped
        {
            if (settlers::IsDead(a))
                g_bodies.push_back(at.ref), g_bodySite[at.ref] = Site(), g_bodyBase[at.ref] = at.base;
            else if (!(*(UInt32*)((char*)a + 0x08) & 0x820))
                living.push_back(a);
        }
    for (void* a : living)  // left behind by the player: disabled (was 109)
        DropRef(a);
    g_attackers.clear();
    g_state = kNone;
    g_timerLogged = false;
    if (g_bodies.size() > bodiesBefore)
        g_bodiesAt = settlers::DaysPassed();  // a fight that leaves bodies restarts the day for all (B's review3 F8)
    if (!g_essential.empty())
        SetSettlersEssential(false);
    for (void* a : LivingSettlers())
        RunCmd(a, "EvaluatePackage");  // nobody stays alert with a weapon out
    const settle::Settlement* s = Area();
    const char* name = s ? s->name.c_str() : "The settlement";
    if (how == am::End::PlayerLeft)
    {
        ++g_lefts;
        Log("attack: the player left with %u attackers alive: resolved off-screen at the full strength %d",
            (unsigned)living.size(), g_strength);
        wsdaily::ResolveAway(g_strength, Kind());  // was 106-110
        raidquest::End(Site(), !wsdaily::g_lastResult.attackersWin);
        return;
    }
    ++g_wins;
    wsdaily::g_carry.lastAttack = nvws::dialogue::LastAttack::Won;  // no ResolveAttack: no damage, no theft
    wsdaily::WriteVars();
    raidquest::End(Site(), true);
    settlers::Msg(g_gaveUp ? "The attackers on %s gave up." : "%s has been defended.", name);
    Log("attack: %s (%u removed at the end)", g_gaveUp ? "the attackers gave up" : "defended", (unsigned)living.size());
    g_gaveUp = false;
}

// F4's workshopRef.Is3DLoaded() (was 108): the attack's settlement's cell in the player's loaded grid
bool WorkshopLoaded()
{
    void* p = Player();
    void* cell = p ? ParentCell(p) : nullptr;
    if (!cell)
        return false;
    if (wsdaily::CellInterior(cell))
        return false;
    const UInt32 mk = wsdaily::MarkerOf(Site());
    void* marker = mk ? LookupForm(mk) : nullptr;
    void* mcell = marker ? ParentCell(marker) : nullptr;
    void* world = mcell ? wsdaily::CellWorld(mcell) : nullptr;
    const bool same = !world || wsdaily::CellWorld(cell) == world;
    float c[2];
    if (!wsdaily::CentreOf(Site(), c))
        return false;
    return am::WorkshopLoaded(false, same, wsdaily::CellX(cell), wsdaily::CellY(cell), Grid(c[0]), Grid(c[1]));
}

void Fight(DWORD now)
{
    const settle::Settlement* s = Area();
    void* p = Player();
    if (!s || !p)
        return;
    std::vector<am::View> vs;
    std::vector<void*> targets = LivingSettlers();
    for (Attacker& at : g_attackers)
    {
        am::View v;
        void* a = Ours(at.ref, at.base, "attack: attacker");
        v.removed = !a || (*(UInt32*)((char*)a + 0x08) & 0x820);
        v.dead = a && !v.removed && settlers::IsDead(a);
        if (a && !v.removed && !v.dead)
        {
            float* ap = RefPos(a);
            v.inside = settle::Inside(*s, ap);
            at.insideAt = v.inside ? (at.insideAt ? at.insideAt : now) : 0;
            if (v.inside && !at.forced && (float)(now - at.insideAt) / 1000.f >= am::kForceCombatSecs &&
                settle::Cond(settle::InCombat(), a) == 0)
            {
                void* best = p;
                float bd = 1e18f;
                for (void* t : targets)
                {
                    float* tp = RefPos(t);
                    float ex = tp[0] - ap[0], ey = tp[1] - ap[1], d2 = ex * ex + ey * ey;
                    if (d2 < bd)
                        bd = d2, best = t;
                }
                RunCmd(a, "StartCombat %08X", FormID(best));
                at.forced = true;
                Log("attack: %08X not fighting after %.0f s inside: StartCombat on %08X", at.ref, am::kForceCombatSecs,
                    FormID(best));
            }
        }
        vs.push_back(v);
    }
    // where the rest are (F4 marks its Attackers alias as quest targets): every 30 s from 90 s into the fight, the HUD
    // says how many are left and where the nearest is (review B7, 20 Dec: a coyote stuck on a rock kept the fight open
    // with nothing to find it by)
    if (now - g_fightSince >= 90000 && now - g_lastWhere >= 30000)
    {
        g_lastWhere = now;
        const float* pp = RefPos(p);
        int left = 0;
        float bd = 1e30f, bx = 0.f, by = 0.f;
        for (const Attacker& at : g_attackers)
            if (void* a = Ours(at.ref, at.base, "attack: attacker"))
                if (!(*(UInt32*)((char*)a + 0x08) & 0x820) && !settlers::IsDead(a))
                {
                    ++left;
                    const float* ap = RefPos(a);
                    const float dx = ap[0] - pp[0], dy = ap[1] - pp[1], d2 = dx * dx + dy * dy;
                    if (d2 < bd)
                        bd = d2, bx = dx, by = dy;
                }
        if (left)
        {
            static const char* const kDir[8] = {"north", "north-east", "east", "south-east", "south", "south-west",
                                                "west", "north-west"};
            const float deg = fmodf(atan2f(bx, by) * 57.29578f + 360.f + 22.5f, 360.f);
            settlers::Msg("%d attacker%s left; the nearest %.0f yards to the %s.", left, left == 1 ? "" : "s",
                          sqrtf(bd) / 64.f /* 64 units a yard */, kDir[(int)(deg / 45.f) & 7]);
        }
    }
    float hours = (settlers::DaysPassed() - g_startDays) * 24.f;
    const bool loaded = WorkshopLoaded();
    if (am::TimerPassed(hours) && !g_timerLogged && loaded)
    {
        // F4 stops its attack quest when the aliases unload after the timer (was 37-45). Here a fight still open after
        // those hours ends: whoever is left gave up (removed, as when the player leaves), no damage, no theft. Review
        // B7, 20 Dec: else a stuck attacker kept the settlers essential and every later attack ignored
        g_timerLogged = true;
        ++g_timeouts;
        Log("attack: %.0f game hours: the attackers still alive gave up", hours);
        g_gaveUp = true;
        Finish(am::End::Won);
        return;
    }
    // the player away (an interior, a few cells out): nothing until the 15 hours have passed, and back before that the
    // fight is still on (WorkshopAttackScript: StartAttack's timer, and only its end sets StopQuestWhenAliasesUnloaded;
    // the review, 21 Dec: one step indoors ended a raid at once, by dice, at its full strength)
    am::End e = am::Decide(vs, loaded || !am::TimerPassed(hours));
    if (e != am::End::None)
        Finish(e);
}

void CleanBodies()
{
    if (g_bodies.empty() || !am::BodiesDue(settlers::DaysPassed(), g_bodiesAt))
        return;
    for (UInt32 id : g_bodies)  // the player near any body's settlement: they stay
    {
        auto it = g_bodySite.find(id);
        if (wsdaily::PlayerNear(it != g_bodySite.end() ? it->second : Site()))
            return;
    }
    for (UInt32 id : g_bodies)
        if (void* a = Ours(id, BodyBase(id), "attack: body"))  // 52d
            DropRef(a), ++g_cleaned;
    Log("attack: %u attacker bodies removed (a day passed with the player away)", (unsigned)g_bodies.size());
    g_bodies.clear(), g_bodySite.clear(), g_bodyBase.clear();
    g_bodiesAt = -1.f;
}

// the actor's combat target (Actor vtable slot 0x10B, GetCombatTarget: fallout/ai/actor_rtti_character.h, after
// IsInCombat 0x10A; xNVSE's Actor has the same slot)
void* CombatTarget(void* a)
{
    return a ? ((void*(__thiscall*)(void*))(*(void***)a)[0x10B])(a) : nullptr;
}

// The player's own never turn on the player (the creator, 24 Dec: "the settlement NPCs that are part of my settlement turn
// hostile to me after some friendly fire"). Two parts, both the game's own:
// - each settler and turret ignores friendly hits (SetIgnoreFriendlyHits' form flag 0x100000: a friend's or ally's hit
//   by the player returns before the alarm, 0x00898a6f, and at a kill, 0x0089e22c);
// - one that has turned already is calmed for good. A hit put an assault (crime 3, 0x008c0460) on the actor's extra data 0x35,
//   and with one there it is hostile to the player whatever else is said (IsHostileTo 0x008b06d0 -> 0x008bffc0). The rule
//   before this (B14, 20 Dec) stopped its combat and left the assault, so it was back a second later, 60 times over
//   (in the lab, 24 Dec 04:15). The assaults are taken off as StopCombatAlarm does for the player (0x00972986: 0x008bcb40, then
//   0x0041cf30 on the extra data), for this actor alone, so that raiders fight on.
// APPROX(never-hostile): Fallout 4's settlers fight back when the player keeps at them
const UInt32 kIgnoreFriendlyHits = 0x100000;
bool AssaultedByPlayer(void* a) { return ((bool(__thiscall*)(void*))0x008bffc0)(a); }
void ForgetAssaults(void* a)
{
    ((void(__thiscall*)(void*))0x008bcb40)(a);
    ((void(__thiscall*)(void*, void*))0x0041cf30)(((void*(__thiscall*)(void*))0x005d43c0)(a), a);
}
int g_forgiven = 0;  // tests
int Forgive()
{
    int n = 0;
    auto calm = [&](void* a, const char* what) {
        if (!a || build::IsGone(a) || settlers::IsDead(a))
            return;
        *(UInt32*)((char*)a + 0x08) |= kIgnoreFriendlyHits;
        if (!Get3D(a))
            return;
        const bool assault = AssaultedByPlayer(a), fights = CombatTarget(a) == Player();
        if (!assault && !fights)
            return;
        ForgetAssaults(a);
        if (fights)
            RunCmd(a, "StopCombat");
        ++n, ++g_forgiven;
        Log("attack: %s %08X forgives the player (%s%s)", what, FormID(a), assault ? "a hit on it" : "", fights ? ", was fighting" : "");
    };
    for (const settlers::Settler& st : settlers::g_settlers)
        calm(LookupForm(st.ref), "settler");
    build::ForEachPlaced([&](void* f) {
        if (IsActorRef(f))
            calm(f, "turret");
    });
    return n;
}

void AwayTick();  // D4, below
void Tick()
{
    if (settlers::g_rebuild)  // a load: wait until ws_settlers has its settlers back
        return;
    DWORD now = GetTickCount();
    static DWORD lastProtect = 0;
    if (now - lastProtect > 5000)
        lastProtect = now, ProtectSettlerBases();
    if (settle::LoadSettling())  // 51j: attackers placed, bodies and leftover attackers deleted, once the cells settle
        return;
    static DWORD last = 0;
    if (now - last < 1000)
        return;
    last = now;
    Forgive();
    AwayTick();
    wsdaily::At at(Site());  // the attack's settlement for everything below
    if (g_lostPending >= 0)
    {
        Log("attack: the saved pending attack's type is gone from attacks.txt: resolved off-screen at %d", g_lostPending);
        wsdaily::ResolveAway(g_lostPending);
        g_lostPending = -1;
    }
    if (g_state == kPending)
    {
        bool menuMode = *(bool*)0x011DEA2B;  // the sleep and wait menus too: no start while the player waits
        const am::Entry& e = g_table[g_entry];
        if (!menuMode && (!e.night || am::NightHour(settlers::GameHour())))
            Start();
    }
    else if (g_state == kFighting)
        Fight(now);
    CleanBodies();
}

// D4 (the creator, 20 Dec: raids while away as F4). F4's attack quest, read from the scripts and the quests' compiled
// stage fragments (QF_WorkshopRaiderAttack01NEW_001125E2 and the other 12, tools/pexdump.py; QUST 001125E2's stages):
//   stage 10 (start-up): Startup, StartTimerGameTime(24 game hours)
//   stage 20, set by the attackers' alias loading (the player near: DefaultCollectionAliasOnLoad StageToSet 20) or by
//     the timer (OnTimerGameTime -> TryToStartAttack, was 37-74; not while the player waits or sleeps, retried every
//     0.1 h): CancelTimer; if the workshop isn't loaded and is the player's, the "needs help" message, objective 10
//     shown, WorkshopActorAlert 1; then StartAttack (attackers enabled, the timer again at 15 h, was 75-104)
//   the second timer: the quest stops once its aliases unload; stage 1000 (shut-down): CheckResolveAttack (attackers
//     disabled, ResolveAttack's dice, was 106-114); objective shown: the lose message if the attackers won, else the
//     win message
// Here: a roll with the player away is queued on its site (wsdaily::QueueAway, stage 10); each second, a waiting attack
// whose settlement the player is near starts live (Begin, then Start as the pending path does); else stage 10 turns
// 20 after 24 game hours (the message), and stage 20 resolves off-screen after 15 (ResolveAway and the result's
// message). No change while the sleep or wait menu is open. The objective: ws_raidquest.inc.
int g_awayStarts = 0, g_awayTold = 0, g_awayResolved = 0, g_awaySite = -1;  // tests
void AwayTick()
{
    wsdaily::Ensure();
    const float now = settlers::DaysPassed();
    const bool waiting = ((bool(__cdecl*)(UInt32))0x00702450)(1012);  // IsMenuOpen(SleepWaitMenu): PlayerIsWaiting
    for (int i = 0; i < (int)wsdaily::g_sites.size(); ++i)
    {
        nvws::daily::Site& w = wsdaily::g_sites[i];
        raidquest::Check(i, (w.awayStage == 20 && wsdaily::Active(i)) || (g_state != kNone && g_site == i));
        if (!w.awayStage)
            continue;
        const char* name = wsdaily::NameOf(i);
        if (!wsdaily::Active(i))  // the settlement isn't the player's any more (stage 20 asks OwnedByPlayer)
        {
            Log("attack: the waiting attack on %s dropped: not the player's settlement", name);
            w.awayStage = 0;
            continue;
        }
        if (wsdaily::PlayerNear(i))  // the attackers' alias loads: stage 20 with the workshop loaded, a live fight
        {
            if (g_state != kNone || waiting)
                continue;  // one live attack at a time: this one waits for it
            const int st = w.awayStrength;
            const bool told = w.awayStage == 20;
            Log("attack: the player came to %s with its attack waiting (stage %d, %.1f h in): live", name, w.awayStage,
                (now - w.awayAt) * 24.f);
            w.awayStage = 0;
            ++g_awayStarts;
            Begin(i, st, "");
            g_alert = told && g_state != kNone;
            continue;
        }
        if (waiting)
            continue;
        if (w.awayStage == 10 && now - w.awayAt >= 24.f / 24.f)
        {
            w.awayStage = 20, w.awayAt = now;
            ++g_awayTold;
            settlers::Msg("%s is under attack and needs your help!", name);
            raidquest::Show(i);
            Log("attack: the waiting attack on %s started away (stage 20, strength %d): the player told", name,
                w.awayStrength);
        }
        else if (w.awayStage == 20 && now - w.awayAt >= 15.f / 24.f)
        {
            const int st = w.awayStrength;
            w.awayStage = 0;
            ++g_awayResolved;
            wsdaily::At at(i);
            wsdaily::ResolveAway(st);
            settlers::Msg(wsdaily::g_lastResult.attackersWin ? "%s fell to the attackers." :
                          "%s fought off the attackers.", name);
            raidquest::End(i, !wsdaily::g_lastResult.attackersWin);
        }
    }
}

// ---- the save's section "attack"

// the game state is about to go (a load, a quit to the menu, a new game): the bases this fight made essential go back
// to mortal first, since the flag is on the base form and a load may not revert it (B's review3 F2)
void Reset()
{
    if (!g_essential.empty())
        SetSettlersEssential(false);
    g_state = kNone, g_strength = 0, g_size = 0, g_entry = -1, g_startDays = 0.f, g_alert = false;
    g_attackers.clear(), g_bodies.clear(), g_essential.clear(), g_bodySite.clear(), g_bodyBase.clear();
    g_bodiesAt = -1.f, g_lostPending = -1, g_timerLogged = false;
    g_site = -1;
    // who the player killed is the game's that goes: reloaded, that settler lives and is protected again (the review,
    // 21 Dec: it stayed mortal until a restart). A body of the loaded save keeps its base off through the record
    std::lock_guard<std::mutex> lk(g_killLock);
    g_killedBases.clear(), g_killedActor.clear();
}

// PostLoadGame: a fight that came back with the save makes its own bases essential again
void Restore()
{
    if (g_state != kFighting || g_essential.empty())
        return;
    void* p = Player();
    if (!p)
        return;
    for (UInt32 b : g_essential)
        RunCmd(p, "SetEssential %08X 1", b);
    Log("attack: %u settler bases essential again for the loaded fight", (unsigned)g_essential.size());
}

void Write()
{
    if (g_state == kNone && g_bodies.empty() && g_essential.empty())
        return;
    auto f = savefile::Begin("attack");
    f.Put("@version 1\n@site %s\n", SiteId().c_str());  // first: Read loads that site's table (MULTI_DAILY)
    f.Put("@live %d %d %d %.6f %s\n", g_state, g_strength, g_size, g_startDays,
            g_entry >= 0 && g_entry < (int)g_table.size() ? g_table[g_entry].type.c_str() : "-");
    if (g_alert)
        f.Put("@alert\n");
    for (const Attacker& at : g_attackers)
        f.Put("@attacker %08X %08X\n", at.ref, at.base);  // 52d: the base after the id (older builds read the id)
    for (UInt32 b : g_bodies)
    {
        auto it = g_bodySite.find(b);
        const settle::Settlement* bs = settle::Get(it != g_bodySite.end() ? it->second : Site());
        f.Put("@body %08X %s %08X\n", b, bs ? bs->id.c_str() : "wolfhorn", BodyBase(b));  // 52d: base last
    }
    for (UInt32 b : g_essential)
        f.Put("@essential %08X\n", b);
    f.Put("@bodiesat %.6f\n", g_bodiesAt);
}

void Read()
{
    Reset();
    auto f = savefile::Get("attack");
    if (!f)
        return;
    LoadTable();
    char line[256], type[64];
    unsigned id;
    int old = -1;
    while (f.Line(line, sizeof line))
    {
        if (sscanf(line, "@site %63s", type) == 1)  // a record without it (version 1 before MULTI_DAILY): Wolfhorn's
        {
            int i = settle::Find(type);
            g_site = i >= 0 ? i : -1;
            LoadTable();
        }
        else if (sscanf(line, "@live %d %d %d %f %63s", &g_state, &g_strength, &g_size, &g_startDays, type) == 5)
        {
            // (an entry none of whose lists is loaded in this game is no entry, as in Begin and am::Pick)
            g_entry = -1;
            for (size_t i = 0; i < g_table.size() && g_entry < 0; ++i)
                if (g_table[i].type == type && !g_table[i].lists.empty() &&
                    g_table[i].strong == (g_strength >= am::kStrongFrom))
                    g_entry = (int)i;
            for (size_t i = 0; i < g_table.size() && g_entry < 0; ++i)
                if (g_table[i].type == type && !g_table[i].lists.empty())
                    g_entry = (int)i;
        }
        else if (!strncmp(line, "@alert", 6))
            g_alert = true;
        else if (sscanf(line, "@attacker %x", &id) == 1)
        {
            Attacker at;
            at.ref = id;
            unsigned base = 0;
            if (sscanf(line, "@attacker %*x %x", &base) == 1)  // 52d (none: a record from before)
                at.base = base;
            g_attackers.push_back(at);
        }
        else if (sscanf(line, "@body %x", &id) == 1)
        {
            g_bodies.push_back(id);
            int i = sscanf(line, "@body %*x %63s", type) == 1 ? settle::Find(type) : -1;
            g_bodySite[id] = i >= 0 ? i : Site();  // no id (before N3): the record's @site
            unsigned base = 0;
            if (sscanf(line, "@body %*x %*s %x", &base) == 1)  // 52d (none: a record from before)
                g_bodyBase[id] = base;
        }
        else if (sscanf(line, "@essential %x", &id) == 1)
        {
            // a settler base, by the slot our esp had when this was saved: its slot now (Restore would otherwise make
            // another mod's actor essential for good after a load order change)
            const UInt32 now = ModID(0xFE000000u | (id & 0xFFFFFFu));
            if (settlers::BaseIndex(now) >= 0)
                g_essential.push_back(now);
        }
        else if (sscanf(line, "@bodiesat %f", &g_bodiesAt) == 1)
            ;
        else if (sscanf(line, "@bodiesday %d", &old) == 1)  // before: a calendar day
            g_bodiesAt = old < 0 ? -1.f : (float)old;
    }
    if (g_state == kPending && g_entry < 0)  // its type is gone from attacks.txt: resolved off-screen next tick
        g_lostPending = g_strength, g_state = kNone;
    Log("attack: <- state %d, strength %d, %u attackers, %u bodies, %u essential", g_state, g_strength,
        (unsigned)g_attackers.size(), (unsigned)g_bodies.size(), (unsigned)g_essential.size());
}

void OnMsg(NVSEMessage* msg)
{
    if (!msg)
        return;
    switch (msg->type)
    {
    case kMessage_SaveGame:
        Write();
        break;
    case kMessage_PreLoadGame:
        Read();
        break;
    case kMessage_PostLoadGame:
        Restore();
        ProtectSettlerBases();
        break;
    case kMessage_ExitToMainMenu:
    case kMessage_NewGame:
        Reset();
        break;
    }
}

#ifdef NVWS_TESTBUS
bool Value(void* a, const std::string& prop, float& v)
{
    (void)a;
    if (prop == "ws_attack_state") v = (float)g_state;
    else if (prop == "ws_raid_objective") v = (float)raidquest::State(settle::Current());  // 1 shown, 2 done
    else if (prop == "ws_raid_up")  // how many settlements' objectives are up
    {
        v = 0.f;
        for (int i = 0; i < (int)settle::All().size(); ++i)
            v += raidquest::State(i) == 1 ? 1.f : 0.f;
    }
    else if (prop == "ws_raid_shows") v = (float)raidquest::g_shows;
    else if (prop == "ws_raid_dones") v = (float)raidquest::g_dones;
    else if (prop == "ws_raid_hides") v = (float)raidquest::g_hides;
    else if (prop == "ws_attack_strength") v = (float)g_strength;
    else if (prop == "ws_attack_size") v = (float)g_size;
    else if (prop == "ws_attack_count") v = (float)g_attackers.size();
    else if (prop == "ws_attack_alive")
    {
        int n = 0;
        for (const Attacker& at : g_attackers)
            if (void* r = Ours(at.ref, at.base, "attack: attacker"))
                n += !(*(UInt32*)((char*)r + 0x08) & 0x820) && !settlers::IsDead(r);
        v = (float)n;
    }
    else if (prop == "ws_attack_spawned") v = (float)g_spawned;
    else if (prop == "ws_attack_forgiven") v = (float)g_forgiven;
    else if (prop == "ws_attack_wins") v = (float)g_wins;
    else if (prop == "ws_attack_lefts") v = (float)g_lefts;
    else if (prop == "ws_attack_timeouts") v = (float)g_timeouts;
    else if (prop == "ws_attack_bodies") v = (float)g_bodies.size();
    else if (prop == "ws_attack_cleaned") v = (float)g_cleaned;
    else if (prop == "ws_attack_trimmed") v = (float)g_trimmed;
    else if (prop == "ws_attack_offmesh") v = (float)g_offMesh;
    else if (prop == "ws_attack_essential") v = (float)g_essential.size();
    else if (prop == "ws_attack_killhook") v = g_killHooked ? 1.f : 0.f;
    else if (prop == "ws_attack_playerkills") v = (float)g_playerKills;
    else if (prop == "ws_attack_protectedhits") v = (float)g_protectedHits;
    else if (prop == "ws_attack_skippedold") v = (float)g_skippedOld;
    else if (prop == "ws_attack_loaded") v = WorkshopLoaded() ? 1.f : 0.f;
    else if (prop == "ws_attack_awaystage")
        v = g_awaySite >= 0 && g_awaySite < (int)wsdaily::g_sites.size() ? (float)wsdaily::g_sites[g_awaySite].awayStage
                                                                          : 0.f;
    else if (prop == "ws_attack_awaystarts") v = (float)g_awayStarts;
    else if (prop == "ws_attack_awaytold") v = (float)g_awayTold;
    else if (prop == "ws_attack_awayresolved") v = (float)g_awayResolved;
    else if (prop == "ws_attack_awayqueued") v = (float)wsdaily::g_awayQueued;
    else
        return false;
    return true;
}

int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD now)
{
    const std::string& c = t[0];
    if (c.compare(0, 9, "ws_attack") != 0)
        return 0;
    wsdaily::Rest();  // the test verbs act on the selected site (ws_daily_site); a live attack on its own
    wsdaily::At at(g_state != kNone ? Site() : wsdaily::g_at);
    if (c == "ws_attack_start" && t.size() >= 2)  // S [type]: a live attack of strength S now (no rolls, no wait)
    {
        Begin(wsdaily::g_at, atoi(t[1].c_str()), t.size() >= 3 ? t[2] : "");
        if (g_state == kPending)
            Start();
        modlab::Out("ws_attack_start: state %d, strength %d, type %s, group %d, %u attackers", g_state, g_strength,
                    g_entry >= 0 ? g_table[g_entry].type.c_str() : "-", g_size, (unsigned)g_attackers.size());
        return 1;
    }
    if (c == "ws_attack_away" && t.size() >= 2)  // S: an attack of strength S rolled away at the selected site (D4)
    {
        g_awaySite = wsdaily::g_at;
        wsdaily::QueueAway(atoi(t[1].c_str()));
        modlab::Out("ws_attack_away: site %d stage %d", g_awaySite, wsdaily::g_sites[g_awaySite].awayStage);
        return 1;
    }
    if (c == "ws_attack_state")  // the attack and each attacker: id, base, dead, inside, in combat, distance to bench
    {
        const settle::Settlement* s = Area();
        void* an = settlers::Anchor(Site());
        modlab::Out("ws_attack_state: state %d, strength %d, group %d, %u attackers, %u bodies, %.1f h since the "
                    "start, near %d, loaded %d",
                    g_state, g_strength, g_size, (unsigned)g_attackers.size(), (unsigned)g_bodies.size(),
                    g_state == kFighting ? (settlers::DaysPassed() - g_startDays) * 24.f : 0.f,
                    wsdaily::PlayerNear(Site()) ? 1 : 0, WorkshopLoaded() ? 1 : 0);
        for (const Attacker& at : g_attackers)
        {
            void* a = Ours(at.ref, at.base, "attack: attacker");
            if (!a)
            {
                modlab::Out("  %08X gone", at.ref);
                continue;
            }
            float* ap = RefPos(a);
            float d = an ? settlers::Dist2(a, an) : 0.f;
            modlab::Out("  %08X base %08X dead %d removed %d inside %d combat %d forced %d dist %.0f", at.ref,
                        BaseForm(a) ? FormID(BaseForm(a)) : 0, settlers::IsDead(a) ? 1 : 0,
                        (*(UInt32*)((char*)a + 0x08) & 0x820) ? 1 : 0, s && settle::Inside(*s, ap) ? 1 : 0,
                        settle::Cond(settle::InCombat(), a) != 0 ? 1 : 0, at.forced ? 1 : 0, sqrtf(d));
        }
        (void)now;
        return 1;
    }
    return 0;
}
#endif
}  // namespace wsattack

// Fallout 4's WorkshopActorAlert is 1 on this settlement's workbench
bool settlers::OnAlert(int site)
{
    if (site < 0)
        return false;
    if (wsattack::g_alert && wsattack::g_state != wsattack::kNone && wsattack::g_site == site)
        return true;
    return site < (int)wsdaily::g_sites.size() && wsdaily::g_sites[site].awayStage == 20 && wsdaily::Active(site);
}
