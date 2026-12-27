// ws_settlers.inc: Settlers and the settlement's ratings (phase 2, PHASE2.md sections 1-3). First stage: food, water,
// defense and beds summed from the placed pieces with Fallout 4's values, shown on the workbench menu's top screen; the
// first settlers: they arrive, take a free bed, are assigned to a placed piece, work there by day and sleep in their bed
// at night. Second stage: powered pieces (purifiers, traps, the beacon) count only while their grid is powered
// (power::g_powered); settlers walk up to a job on a built floor over the pieces' own walkable triangles
// (ws_navbuild.inc); happiness moves once a game day as in F4; a powered recruitment beacon draws settlers.
//
// Included into nvworkshop.cpp's anonymous namespace (one translation unit), after ws_menu.inc, ws_build.inc,
// ws_navbuild.inc and ws_power.inc, so their namespaces are usable here. One feature per file so parallel sessions
// don't edit the same file: keep this feature's code, state, verbs (prefix ws_settle) and values in here.
//
// How it works:
// - Ratings: Data\NVWorkshop\ratings.txt (tools/ratings.py, from Fallout4.esm's own values: lanes/tools/
//   workshop_values.py; game-derived, never git). A line: <piece fid, low 24 bits> then key value pairs: food water
//   safety beds happy radio scavenge (F4's ScavengeGeneral: the scavenging station, 2), and flags work (needs a settler: F4's WorkshopWorkObject), power (needs power: F4's
//   WorkshopCanBePowered), bed.
// - Totals: F4's RecalculateResources (0x1401f5d40, decompiled 19 Dec) zeroes the workshop's rating values (each one's
//   damage taken off first, 0x140210950), adds every linked object's through a visitor (0x140226790), then
//   counts the food and water in the workshop's containers and sets MissingFood / MissingWater to the settlers less
//   the robots less (stored + produced), MissingBeds to the population less the beds, each at least 0: the rules
//   ws_hud_map.h's markers use (checked 20 Dec; the plugin has no robots). The visitor (0x140210840, read 24 Dec) adds
//   an object's base values and takes them off again unless Workshop::CanProduce (0x1401f6290: not damaged, a living
//   owner if it is a work object, power if it needs any): every placed piece (build::ForEachPlaced) adds its values. As in F4, a piece that needs a settler (crops, guard posts) counts only while
//   a settler works it, and a powered piece (purifiers, traps, the beacon) only while its grid is powered; both are
//   shown apart, as "unworked" and "needs power". The line also has power made/needed, happiness (and the target it is
//   heading for) and the beacon.
// - Happiness and the beacon: F4's WorkshopScript.DailyUpdate once a game day (DayWatch: GameDaysPassed's whole part
//   went up; a wait or a sleep of several days runs one update each, up to 7), run by the exact port
//   (lanes/port/settlement_math.h) in ws_daily.inc, as are the target, workshop close, work assignment and beds.
// - Several settlements (MULTI_DAILY.md): a piece belongs to the settlement whose area it is in (settle::At), a settler to
//   its home (set when it arrives; a provisioner's is its line's home). Totals, happiness and assignment are for the
//   selected settlement, g_site, which ws_daily.inc selects (wsdaily::Use). APPROX(no-area): a piece outside every
//   area, and a settler with no home, count as Wolfhorn's, as everything did before.
// - Shown: the stat bar's totals (menuinfo::Stats), and arrivals are HUD messages
//   (QueueUIMessage 0x007052f0, as build::Msg).
// - Settlers: NVWorkshop.esp's 264 settler NPCs (tools/settlers_esp.py: NPC_ 0xF201..0xF218 and 0xF600..0xF6EF, copies of New Vegas's
//   generic townsfolk), one base each, so a bed can be owned by exactly one settler: New Vegas's ownership
//   (ExtraOwnership) names a base form, not a ref (F4's SetActorRefOwner has no New Vegas twin). The bases are the
//   esp's, never FalloutNV.esm's: a settler's name is its base's FULL, and renaming a New Vegas base would rename its
//   other refs too. Recruit() places one 1,000 units out from the workbench (PlaceAtMe through the placer, as
//   build::PlaceAhead) and it walks in.
// - Names: each settler gets a name when it arrives (first name by the base's sex and a surname, or a ghoul nickname),
//   put on its base, kept in <save>.nvws ("settlers") and put back after a load (section Names).
// - Beds: a settler without a bed gets the nearest free one (F4's TryToAssignBeds), owned through SetOwner 0x00567ad0;
//   ownership is read back with 0x00567770 (the ref's own owner, without GetOwner's cell fallback).
// - Work: Assign(settler, piece) as F4's AssignActorToObject: a bed becomes its bed; a work object becomes its work,
//   taken from whoever had it; a crop also takes the nearest unworked crops up to 6 food (F4's multi-resource rule;
//   the caps are WorkshopParent's quest data, QUST 0002058E maxProductionPerNPC: food 6, safety 6).
// - AI: New Vegas has one linked ref per actor and its default packages use it, so the hour picks the target
//   (ws_hours_map.h, Fallout 4's own packages: bed 0:00 to 6:00, work 7:00 to 24:00, the bar from 20:00 if there is one,
//   guards at their posts day and night): the bed with DefaultSleepAlwaysLinkedRef (000765F2) (a converted bed only once it is real furniture, FURN, with
//   markers; else a bedside wait), otherwise the work object with DefaultSandboxLinkedMarker256 (00123C90) (a guard
//   post, or any job on a built floor: DefaultTravelToLinkedPackage64, 0017BA1E), or the workbench with
//   DefaultSandboxLinkedMarker512 (000F37D2) when it has no work. JIP NVSE's SetLinkedRef, then AddScriptPackage and
//   EvaluatePackage, only when the choice changes.
// - Saving: the settlers, their beds and their work go in <save>.nvws ("settlers"; ws_save.inc), with happiness and the day of the
//   last daily update; bed ownership is also on the beds themselves. A save without the record (made before this file)
//   finds its settlers again by base.
namespace supply  // ws_supply.inc (phase 3): a provisioner's home settlement (-1: not a provisioner)
{
int HomeOf(UInt32 settler);
}  // namespace supply

namespace trade
{
bool IsStore(void* ref);  // ws_trade.inc: a shop stall or counter
bool IsBar(void* ref);    // a food and drink stall
UInt32 BarFor(int site, UInt32 settler);  // the bar this settler spends its evening at, or 0
}  // namespace trade

namespace people  // ws_people.inc
{
UInt32 Pack(UInt32 pkg);                 // the package given for a vanilla one: ours, which lets them talk
bool ShopOpen(void* store, float hour);  // F4's hours
UInt32 ShopSpot(void* store);            // the marker behind the counter (0: none yet)
UInt32 WorkSpot(void* a, void* work);    // the marker beside a piece whose middle nobody can walk to (0: the piece itself)
void Forget();                           // at a load
int Bedside(void* bed, const float* pos, float* at, float reach = 200.f, void* who = nullptr);  // where to stand to lie down
UInt32 BedSides(void* bed);               // the sides of a bed that a wall shuts are marked used
}  // namespace people

namespace wsdaily
{
void SettlerDied(int site);  // ws_daily.inc: F4's death modifier on the home's happiness
}

namespace page { inline bool MenuMode(); }  // ws_page.inc
namespace settlers
{
// ---------------------------------------------------------------------------------------------------
// Values

// NVWorkshop.esp's settler bases (tools/settlers_esp.py: NPC_ 0xF201 + i, EDID NVWS_Settler_<Role>_<n>, FULL
// "Settler"): non-unique, friendly, one per settler (beds are owned by base, and a settler's name is its base's FULL).
// Named with slot FE, so SettlerBase() turns them into the esp's slot (ModID, nvworkshop.cpp). In order: F201..F205
// guards, F206 farmer, F207..F20A farmers, F20B..F20D merchants, F20E..F20F doctors, F210..F217 workers (F214 the ghoul),
// F218 farmer.
// 20 Dec (QUESTIONS.md 4a): copies of the 24, so every settlement can reach F4's own cap (10 + Charisma) at once:
// settler i >= 24 is NPC_ 0xF600 + (i - 24), a copy of source i % 24 (its face and role). Recruit prefers a source no
// settler of that settlement has, so faces repeat across settlements, not within one.
const UInt32 kOwnSettlerFirst = 0xFE00F201;
const UInt32 kOwnSettlerCopyFirst = 0xFE00F600;
const int kSettlerSources = 24;
const int kOwnSettlers = 24 * 11;  // 264: 12 settlements at 22 each (settlers_esp.py COPIES)
const int kMaxSettlers = kOwnSettlers;
const char* const kEspSettlerName = "Settler";  // the bases' FULL in the esp (settlers_esp.py FULL_NAME)
const UInt32 kPkgSleep = 0x000765F2;  // DefaultSleepAlwaysLinkedRef
const UInt32 kPkgWork = 0x00123C90;   // DefaultSandboxLinkedMarker256
const UInt32 kPkgIdle = 0x000F37D2;   // DefaultSandboxLinkedMarker512
const UInt32 kPkgBedside = 0x00129113;  // DefaultSandboxLinkedMarker256NoSleepNoWander: a bed it can't lie in
const UInt32 kPkgShop = 0x0017BA1F;     // a shopkeeper at its counter (DefaultTravelToLinkedPackage64Sell; ours stands on the marker)
// Fallout 4's WorkshopAlertSandbox 0024974B: weapon out, walking about the settlement and nothing else (people_esp.py's own
// record; no vanilla package is like it)
const UInt32 kPkgAlert = 0xFE00F804;
const float kAlertRadius = 2000.f;      // people_esp.py ALERT's
const UInt32 kPkgPost = 0x0017BA1E;     // DefaultTravelToLinkedPackage64: a guard post, or a job on a built floor (a
                                        // 256 sandbox counts the ground under a 224-high floor as there)
// 23 Dec (the creator: shopkeepers wandered off, the 256 sandbox's doing): a shop has its own spot behind the counter
// (people::ShopSpot) and package (people::Pack: ours, of radius 0). The street vendors' 0017BA1F itself isn't for
// AddScriptPackage: without "must complete" it is over on arrival and the settler wandered up to 435 off (talk_test.py)
#ifdef NVWS_TESTBUS
const UInt32 kGetTalking = 0x005a1150;  // GetTalkingValue (IsTalking)
#endif
const UInt32 kGlobalGameHour = 0x38;  // TESGlobal GameHour (value at +0x24)
const float kArriveDist = 1000.f;
float g_arriveDist = 0.f;  // tests: the last recruit's start, from the player (it walks in at once: read it here)
// the stray rule's distance (farther than this from its target: the package is put back) is nvws::navgate::StrayDist:
// 350 for the 256 sandboxes (work, bedside; 450 in 51e, 350 since 51h), 600 for the rest
const UInt32 kGlobalDaysPassed = 0x39;  // TESGlobal GameDaysPassed
const UInt8 kFormTypeFurniture = 0x27;   // TESFurniture (FURN)

// Fallout 4's daily update: its constants are in lanes/port/settlement_math.h (ws_daily.inc runs it)
const float kStartHappiness = 50.f;
const int kMaxCatchUpDays = 7;         // days run at once after a wait or a sleep (F4: one only, however long)

inline float Dist2(void* a, void* b)
{
    float *p = RefPos(a), *q = RefPos(b);
    return (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]);
}
inline float Dist(void* a, void* b) { return sqrtf(Dist2(a, b)); }

// ws_use.inc: the bell this settler is called to, or 0, and the package for how near it waits
UInt32 CalledTo(int site, UInt32 settler, UInt32* pkg);
void LeaveBell(UInt32 settler);  // commanded: not called any more (F4's WorkshopBellNPCsScript)
bool OnAlert(int site);  // ws_attack.inc: a raid was announced here while the player was away, and isn't over
UInt32 SentTo(UInt32 settler);  // ws_devices.inc: the siren this one is on the way to switch, or 0
float GameHour()
{
    void* g = LookupForm(kGlobalGameHour);
    return g ? *(float*)((char*)g + 0x24) : 12.f;
}

const UInt32 kGlobalTimescale = 0x3A;  // TESGlobal TimeScale (value at +0x24)
const DWORD kClockGuardMs = 3000;
float* TimescaleValue()
{
    void* g = LookupForm(kGlobalTimescale);
    return g ? (float*)((char*)g + 0x24) : nullptr;
}
float Timescale()
{
    float* v = TimescaleValue();
    return v ? *v : 30.f;
}
#ifdef NVWS_TESTBUS
// Tests' clock jumps under the default timescale (12 Dec). The low process catches an unloaded actor up by the game time
// since its last update, in real seconds: LowProcess::GetActorTimeDelta (0x00907260) is hours x 3600 / TimeScale. Tests
// run at timescale 1, so a jump of 10 hours is 36,000 s, and ProcessPatrol (0x009121e0) walks every patrolling actor's
// legs for that long in one update, a move task each (QueueActorLocationTask 0x0087b650 and kin): over 233,000 packed
// tasks in a frame filled the task queue's 8 MB scrap heap (Push 0x00877BE0 with a NULL node: NVAC's 00877C6D), each
// failed push a slow repaired exception (a 21 s frame), and the nodes left in the queue were never freed: later moves
// were dropped (the farmer never went to its bed; the suite froze after a purifier send). At the default 30 the same
// jump is 1,200 s. So a jump holds the timescale at 30 for 3 s (the catch-up took under 2), and gives back the value
// before it, or one a test set in the meantime (`set gamehour`, then `set timescale to 1`).
DWORD g_clockGuardUntil = 0;
float g_clockRestore = 30.f;
void ClockJump()
{
    float* v = TimescaleValue();
    if (!v)
        return;
    if (!g_clockGuardUntil)
        g_clockRestore = *v;
    *v = 30.f;
    g_clockGuardUntil = GetTickCount() + kClockGuardMs;
    if (!g_clockGuardUntil)
        g_clockGuardUntil = 1;
}
void ClockGuardTick()  // every frame, before the low process's next updates
{
    if (!g_clockGuardUntil)
        return;
    float* v = TimescaleValue();
    if (!v)
        return;
    if (*v != 30.f)  // a test's own `set timescale` in the window: kept for the end, 30 until then
        g_clockRestore = *v, *v = 30.f;
    if ((LONG)(GetTickCount() - g_clockGuardUntil) >= 0)
    {
        *v = g_clockRestore;
        g_clockGuardUntil = 0;
        Log("settlers: the clock guard's timescale back to %.0f", g_clockRestore);
    }
}
#else
inline void ClockJump() {}
#endif

// the ref's own owner (ExtraOwnership), without GetOwner's (0x00567790) cell and encounter zone fallback
inline void* OwnerOf(void* ref) { return ((void*(__thiscall*)(void*))0x00567770)(ref); }
inline void SetOwner(void* ref, void* owner) { ((void(__thiscall*)(void*, void*))0x00567ad0)(ref, owner); }

// the script condition functions' own evaluators, called as the console calls them (only thisObject is read)
double ScriptFn(UInt32 addr, void* ref)
{
    double r = 0;
    UInt32 off = 0;
    ((bool(__cdecl*)(void*, void*, void*, void*, void*, void*, double*, UInt32*))addr)(nullptr, nullptr, ref, nullptr,
                                                                                       nullptr, nullptr, &r, &off);
    return r;
}
inline int Sleeping(void* actor) { return (int)ScriptFn(0x005c6e10, actor); }  // GetSleeping: 3 asleep
inline int Sitting(void* actor) { return (int)ScriptFn(0x005c6e30, actor); }   // GetSitting: 3 seated

inline bool IsDead(void* actor) { return actor && ScriptFn(0x005c6a50, actor) != 0; }  // GetDead

float DaysPassed()
{
    void* g = LookupForm(kGlobalDaysPassed);
    return g ? *(float*)((char*)g + 0x24) : 0.f;
}

void Msg(const char* fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    ((bool(__cdecl*)(const char*, UInt32, const char*, const char*, float, bool))0x007052f0)(buf, 0, nullptr, nullptr,
                                                                                               3.f, false);
    Log("settlers: %s", buf);
#ifdef NVWS_TESTBUS
    modlab::Out("ws_settle msg: %s", buf);
#endif
}

// ---------------------------------------------------------------------------------------------------
// Ratings per piece

struct Rating
{
    float food = 0, water = 0, safety = 0, beds = 0, happy = 0, radio = 0, scavenge = 0;
    bool work = false, power = false, bed = false;
    bool frn = false;  // a bed whose mesh has New Vegas furniture markers (BSFurnitureMarker): it can be slept in
};
std::map<UInt32, Rating> g_rate;  // piece base, low 24 bits
bool g_rateLoaded = false;

void LoadRatings()
{
    if (g_rateLoaded)
        return;
    g_rateLoaded = true;
    std::string path = g_dir + "Data\\NVWorkshop\\ratings.txt";
    FILE* f = fopen(path.c_str(), "r");
    if (!f)
    {
        Log("settlers: no %s (no piece has a rating)", path.c_str());
        return;
    }
    char line[512];
    while (fgets(line, sizeof line, f))
    {
        std::vector<std::string> t;
        for (char* p = strtok(line, " \t\r\n"); p; p = strtok(nullptr, " \t\r\n"))
            t.push_back(p);
        if (t.empty() || t[0][0] == '#')
            continue;
        Rating r;
        for (size_t i = 1; i + 1 < t.size(); i += 2)
        {
            float v = (float)atof(t[i + 1].c_str());
            const std::string& k = t[i];
            if (k == "food") r.food = v;
            else if (k == "water") r.water = v;
            else if (k == "safety") r.safety = v;
            else if (k == "beds") r.beds = v;
            else if (k == "happy") r.happy = v;
            else if (k == "radio") r.radio = v;
            else if (k == "scavenge") r.scavenge = v;
            else if (k == "work") r.work = v != 0;
            else if (k == "power") r.power = v != 0;
            else if (k == "bed") r.bed = v != 0;
            else if (k == "frn") r.frn = v != 0;
        }
        g_rate[strtoul(t[0].c_str(), nullptr, 16) & 0xFFFFFFu] = r;
    }
    fclose(f);
    Log("settlers: ratings for %u pieces", (unsigned)g_rate.size());
}

const Rating* RateOf(void* ref)
{
    LoadRatings();
    void* b = ref ? BaseForm(ref) : nullptr;
    if (!b || !build::IsPieceBase(b))
        return nullptr;
    auto it = g_rate.find(FormID(b) & 0xFFFFFFu);
    return it == g_rate.end() ? nullptr : &it->second;
}

// ---------------------------------------------------------------------------------------------------
// Settlers

struct Settler
{
    UInt32 ref = 0, base = 0, bed = 0;
    std::vector<UInt32> work;  // the first is where it stands; the rest are the extra crops it tends
    UInt32 aiTarget = 0, aiPkg = 0;
    void* aiPtr = nullptr;  // 44c: what LookupForm(aiTarget) gave when the link was set (TargetLost compares, never reads)
    DWORD aiAt = 0;
    float aiDist = 0;  // how far its target was then
    DWORD bedsideAt = 0;  // since when it stands by its bed, awake
    int bedsideN = 0;     // how often it was set there this night
    UInt32 bedFor = 0;    // on its way to this bed: the nearest it came, and when
    float bedBest = 0.f;
    DWORD bedBestAt = 0;
    int stuckN = 0;  // looks in a row (5 s apart) that found it strayed and on the same spot
    float stuckAt[2] = {};
    DWORD shutAt = 0;  // the last look at whether it is shut in (one short of the stray rule's distance), and as above
    int shutN = 0;
    float shutIn[2] = {};
    int aiN = 0;                       // packages this module gave it (UpdateAI, UnlinkPlayer); tests: ws_settle_ainum
    bool aiForce = false;              // 44e: a forced re-pick asked while packages were held, done once they aren't
    DWORD orderedAt = 0;               // when the player last gave it a job or a bed (F4's 120 s at it, day or night)
    DWORD heldAt = 0;                  // 44e: the hold window its held line was logged for (once per window)
    DWORD born = 0;
    std::string name;  // its base's FULL while it lives here (Names); "" when it has none (a save from before names)
    int home = -1;     // its settlement (settle:: index), set on arrival; -1: Wolfhorn's (APPROX(no-area))
    bool fresh = false;  // F4's bNewSettler: the beacon drew it and it hasn't asked for work yet (ws_ask.inc)
};
std::vector<Settler> g_settlers;
// another feature drives this settler's packages (ws_supply.inc sets it: supply::OwnsAI, a provisioner's line or one
// its record restores after a load): UpdateAI and Tick's re-pathing leave it alone. It stays a settler (record, base,
// counted in the population); its work is cleared before its line starts, and it keeps its bed.
bool (*g_aiOwnedBy)(UInt32 settlerRef) = nullptr;
int (*g_guests)(int site) = nullptr;  // people of a settlement who aren't settlers: companions (ws_companions.inc)
std::set<UInt32> g_askHeld;  // the new settlers on their way to the player (ws_ask.inc): left alone too
const UInt32 kXMarker = 0x0000003B;  // XMarker (STAT)
// the XMarkers a settler walks to: a commanded one's (ws_command.inc), the newcomers' (ws_ask.inc). Persistent, so a save
// has them; their ids go with the settlers' record, and the load deletes them
UInt32 g_walkMarks[2] = {};
std::vector<UInt32> g_loadedMarks;
UInt32 g_commandHeld = 0;  // D3: the settler in F4's command state (ws_command.inc): UpdateAI leaves it alone
// the other direction: the settlers module needs a settler back from its owner (a job given to a provisioner, a dismiss).
// ws_supply.inc sets it: supply::ReleaseAI ends the settler's line as F4's UnassignActor does (wp 879 -> 1291-1306),
// not as a death. Nothing happens for a settler no feature owns.
void (*g_aiRelease)(UInt32 settlerRef, const char* why) = nullptr;
std::vector<Settler> g_loadedRecord;  // read from <save>.nvws ("settlers") at PreLoadGame, applied at PostLoadGame

// A dead settler on one of the esp's bases, while its body is still there: it keeps its base (and so its name) held, so
// the next recruit doesn't take the base and rename the body, and a load doesn't reset it to "Settler". Oldest first.
// When only bodies hold the free bases, Recruit removes the oldest body to free one (recruiting never blocks).
struct Corpse
{
    UInt32 ref = 0, base = 0;
    std::string name;
};
std::vector<Corpse> g_corpses;
std::vector<Corpse> g_loadedCorpses;  // read with the record, applied at PostLoadGame
bool g_haveRecord = false, g_rebuild = false;

Settler* Find(UInt32 ref)
{
    for (Settler& s : g_settlers)
        if (s.ref == ref)
            return &s;
    return nullptr;
}

// who works this piece (0: nobody)
UInt32 WorkerOf(UInt32 piece)
{
    for (const Settler& s : g_settlers)
        for (UInt32 w : s.work)
            if (w == piece)
                return s.ref;
    return 0;
}

inline UInt32 SettlerBase(int i)
{
    return ModID(i < kSettlerSources ? kOwnSettlerFirst + (UInt32)i : kOwnSettlerCopyFirst + (UInt32)(i - kSettlerSources));
}

int BaseIndex(UInt32 base)
{
    if (EspSlot() < 0 || base >> 24 != (UInt32)EspSlot())  // no esp (one slot scan, not 24), or another file's base
        return -1;
    UInt32 low = base & 0xFFFFFFu, first = kOwnSettlerFirst & 0xFFFFFFu, copy = kOwnSettlerCopyFirst & 0xFFFFFFu;
    if (low >= first && low < first + (UInt32)kSettlerSources)
        return (int)(low - first);
    if (low >= copy && low < copy + (UInt32)(kMaxSettlers - kSettlerSources))
        return kSettlerSources + (int)(low - copy);
    return -1;
}

// ---------------------------------------------------------------------------------------------------
// Names (the list: ws_settler_names.h, generated by gen_settler_names.py from lanes/data/settler_names.json)
//
// New Vegas has no name of a reference's own: a ref shows its base's FULL (the REFR name getter 0x0055d520 is
// TESFullName::GetFullName(ref->base); there is no ExtraTextDisplayData), so with a base per settler, naming the base
// names the settler. As the engine's SetActorFullName does (opcode 0x111C, 0x005d1920): TESFullName::SetFullName
// (0x00489100, copies the string) on the actor base's TESFullName (+0xD0), then MarkChanged(0x20) (TESForm vtable
// +0x48).
// The change flag makes the save keep the base's FULL: TESActorBase::LoadGame (0x005f1fd0) reads it back when 0x20 is
// set. The plugin also keeps the name in <save>.nvws ("settlers") and puts it back after a load. Every base gets the esp's FULL
// back before a load (without a change flag) and on a new game, so a FULL found after a load came from that save; a
// base no named settler or body holds gets the esp's FULL then too, so a name never carries over from another save.
#include "ws_settler_names.h"

inline int SexOf(void* base) { return ((int(__thiscall*)(void*))0x005f0cc0)(base); }  // TESActorBase::GetSex: 1 female
inline const char* FullNameOf(void* base)  // TESFullName +0xD0: vtable, then BSStringT (its char* first)
{
    const char* n = *(const char**)((char*)base + 0xD0 + 4);
    return n ? n : "";
}

// mark: set the change flag, so the save keeps the name (a reset before a load sets none: that game is going away)
void SetBaseName(void* base, const char* name, bool mark = true)
{
    if (!base || !strcmp(FullNameOf(base), name))  // unchanged: no new change flag (one from a load may already be set)
        return;
    ((void(__thiscall*)(void*, const char*))0x00489100)((char*)base + 0xD0, name);
    typedef void(__thiscall * MarkChangedFn)(void*, UInt32);
    if (mark)
        (*(MarkChangedFn*)(*(char**)base + 0x48))(base, 0x20);
}

// the FULL a load gave this base, if it isn't the esp's own ("" when it is)
std::string RestoredName(void* base)
{
    const char* n = base ? FullNameOf(base) : "";
    return strcmp(n, kEspSettlerName) ? std::string(n) : std::string();
}

bool IsGhoulBase(UInt32 base)
{
    int i = BaseIndex(base);  // a copy is a ghoul when its source is
    UInt32 src = i >= 0 ? SettlerBase(i % kSettlerSources) : base;
    for (UInt32 low : kGhoulBaseLows)
        if (src == ModID(0xFE000000u | low))
            return true;
    return false;
}

// a living settler, or a body still lying there, already called this (a whole name, or a first name or nickname it
// starts with)
bool NameTaken(const char* n)
{
    size_t k = strlen(n);
    auto is = [&](const std::string& m) { return !m.compare(0, k, n) && (m.size() == k || m[k] == ' '); };
    for (const Settler& s : g_settlers)
        if (is(s.name))
            return true;
    for (const Corpse& c : g_corpses)
        if (is(c.name))
            return true;
    return false;
}

// a name for a new settler on this base: a ghoul nickname on a ghoul base, else a first name for the base's sex (names
// tagged "either" fit both) and a surname; never a first name or nickname a living settler has
std::string PickName(void* base)
{
    static UInt32 seed = GetTickCount() | 1;
    auto roll = [](int n) { return (int)(((seed = seed * 1664525u + 1013904223u) >> 8) % (UInt32)n); };
    std::vector<const char*> pool;
    if (IsGhoulBase(FormID(base)))
    {
        for (const char* n : kGhoulNicknames)
            if (!NameTaken(n))
                pool.push_back(n);
        if (!pool.empty())
            return pool[roll((int)pool.size())];
    }
    int sex = SexOf(base);  // 0 male, 1 female (anything else: either-tagged names only)
    for (const FirstName& f : kFirstNames)
        if ((f.sex == 2 || f.sex == sex) && !NameTaken(f.name))
            pool.push_back(f.name);
    if (pool.empty())  // more settlers than names: repeats allowed
        for (const FirstName& f : kFirstNames)
            if (f.sex == 2 || f.sex == sex)
                pool.push_back(f.name);
    return std::string(pool[roll((int)pool.size())]) + " " + kSurnames[roll(kNumSurnames)];
}

std::string g_nextName;  // ws_merchant.inc: the next newcomer's

// put a name on its base (only the esp's bases: a New Vegas base kept from an older save is never renamed)
void ApplyName(UInt32 base, const std::string& name)
{
    if (!name.empty() && BaseIndex(base) >= 0)
        SetBaseName(LookupForm(base), name.c_str());
}
void ApplyName(const Settler& s) { ApplyName(s.base, s.name); }

// a living settler or a body on this base
bool BaseUsed(UInt32 base)
{
    for (const Settler& s : g_settlers)
        if (s.base == base)
            return true;
    for (const Corpse& c : g_corpses)
        if (c.base == base)
            return true;
    return false;
}

// every settler base no named settler or body holds gets the esp's FULL back (mark false: before a load, see above)
void ResetNames(bool mark = true)
{
    for (int i = 0; i < kMaxSettlers; ++i)
    {
        UInt32 b = SettlerBase(i);
        bool held = false;
        for (const Settler& s : g_settlers)
            held |= s.base == b && !s.name.empty();
        for (const Corpse& c : g_corpses)
            held |= c.base == b && !c.name.empty();
        if (!held)
            SetBaseName(LookupForm(b), kEspSettlerName, mark);
    }
}

// ---------------------------------------------------------------------------------------------------
// Settlements (MULTI_DAILY.md)

int g_site = 0;  // the settlement Totals, happiness and assignment are for now (wsdaily::Use selects it)

// Wolfhorn Ranch's index (clutter.txt's first @settlement); 0 when the table has no Wolfhorn
int WolfSite()
{
    int i = settle::Find("wolfhorn");
    return i >= 0 ? i : 0;
}
// the settlement a placed piece belongs to: the area it is in, else Wolfhorn (APPROX(no-area))
int SiteOfRef(void* r)
{
    int i = r ? settle::At(RefPos(r)) : -1;
    return i >= 0 ? i : WolfSite();
}
// a settler's settlement: a provisioner's line home, else its own home, else Wolfhorn
int SiteOf(const Settler& s)
{
    int h = supply::HomeOf(s.ref);
    if (h >= 0)
        return h;
    return s.home >= 0 ? s.home : WolfSite();
}
// a settler from a record without homes (version 2): where its work, bed or body is
int GuessHome(const Settler& s)
{
    UInt32 at = !s.work.empty() ? s.work[0] : s.bed ? s.bed : s.ref;
    return SiteOfRef(LookupForm(at));
}

// the anchor settlers gather at: the settlement's workbench (BENCHES.md; F4's settlers sandbox round the bench and
// its centre marker), else another settlement's map marker. Without either: the player when it is near the settlement
// (one of its placed pieces within 4,000 units, or nothing placed there yet); away from it (another cell, an interior),
// its first placed piece: idle settlers stay home, as in F4, rather than follow the player off. site -1: the selected
// one.
// 44: the ref build::DeleteRef is deleting right now (links::BeforeGone): never the anchor
void* g_going = nullptr;
#ifdef NVWS_TESTBUS
// ws_settle_gather 1: lab runs without a workbench (settlers_test) idle at a spot. 44e: never the player itself (a
// package on the player while its cells attached was round 49's third exit): an XMarker placed where the player stood
// when gather was set, persistent, so it stays put through a coc and is never in a cell change.
bool g_gatherAtPlayer = false;
UInt32 g_gatherMarker = 0;
UInt32 g_gatherLast = 0;  // 44f (review41 N3): the marker of the game before a load: a save made with it still has it
#endif
void* Anchor(int site = -1)
{
    if (site < 0)
        site = g_site;
    void* b = menu::WorkbenchOf(site);
    void* m = nullptr;
    if (const settle::Settlement* st = settle::Get(site))
        m = st->marker ? LookupForm(st->marker) : nullptr;
    void* p = Player();
    // 44c: Wolfhorn's marker is an anchor when the scene is at the ranch (the player, or a placed piece, in its area);
    // not for the lab's stand-in scene at Goodsprings, outside every area (nvws::benches::MarkerAway). Only looked at
    // when the bench can't be the anchor; the pieces only when the player isn't there, since that scan reads every FF id.
    bool away = false;
    if (site == WolfSite() && m && (!b || b == g_going))
    {
        const bool playerIn = p && settle::At(RefPos(p)) == site;
        bool inArea = false;
        if (!playerIn)
            build::ForEachPlaced([&](void* f) {
                if (!inArea && f != g_going && SiteOfRef(f) == site)
                    inArea = settle::At(RefPos(f)) == site;
            });
        away = nvws::benches::MarkerAway(true, inArea, playerIn);
    }
    switch (nvws::benches::PickAnchor(b != nullptr, b && b == g_going, m && m != g_going, away))
    {
    case nvws::benches::kAnchorBench: return b;
    case nvws::benches::kAnchorMarker: return m;
    default: break;
    }
#ifdef NVWS_TESTBUS
    if (g_gatherAtPlayer)
        if (void* gm = g_gatherMarker ? LookupForm(g_gatherMarker) : nullptr)
            if (gm != g_going && !build::IsGone(gm))
                return gm;
#endif
    void* first = nullptr;
    bool home = false;  // (not `near`: a macro in the Windows headers)
    // 44e (review40's lead): the player is near a piece only outside in the piece's worldspace; from an interior its
    // coordinates are another space's (round 49: "strayed 66769 from 00000014" from the saloon)
    void* pw = nullptr;
    const bool outside = p && settle::CellOf(p, &pw) == nvws::benches::kCellExterior;
    build::ForEachPlaced([&](void* f) {
        if (SiteOfRef(f) != site || f == g_going)
            return;
        if (!first)
            first = f;
        void* fw = nullptr;
        home = home || (outside && Dist(p, f) < 4000.f && (settle::CellOf(f, &fw), fw == pw));
    });
    // 44e: never the player (through 44d the player near the pieces was the anchor; IdleAt then gave no package in a
    // release build, and the test bus's gather packaged on the player). None now: the same no package in release.
    return home ? nullptr : first;
}

// 44f (review41 R1): where something is placed near the settlement: the anchor, else the player, as Anchor's fallback
// was through 44d. Only for a position (Recruit, brahmin::Add, ws_settle_placenpc, ws_settle_distanchor): never a
// package target or a link (those take Anchor, which is never the player). Through 44e's null, Recruit placed no one at
// the lab's Goodsprings scene with no bench (walk_unload_test, trade_test: "a settler arrives" failed).
void* AnchorSpot(int site = -1)
{
    void* a = Anchor(site);
    return a ? a : Player();
}

// ---------------------------------------------------------------------------------------------------
// Totals

// a powered piece's grid makes what its users need (power::Pass, every 250 ms)
bool Powered(void* f)
{
    auto it = power::g_powered.find(FormID(f));
    return it != power::g_powered.end() && it->second;
}

// a piece settlers can be assigned to: F4's work objects (WorkshopWorkObject: crops, guard posts, stalls). A purifier
// isn't one: its water needs power only
bool Assignable(const Rating* r) { return r && r->work; }

struct Totals
{
    float food = 0, foodIdle = 0, water = 0, waterPower = 0, safety = 0, safetyIdle = 0, safetyPower = 0, beds = 0,
          shelteredBeds = 0,  // the beds that pass Fallout 4's shelter test (Sheltered below)
          happy = 0, radio = 0, radioPower = 0, powerMade = 0, powerNeeded = 0;
    float scavenge = 0;  // F4's ScavengeGeneral: the worked scavenging stations (WorkshopScript ws 728)
    int pop = 0, pieces = 0, rated = 0, bedsOwned = 0, unassigned = 0;
    float target = 0;  // the happiness F4's daily update would aim at now (WorkshopRatingHappinessTarget)
} g_tot;
DWORD g_lastCalc = 0;

// happiness (F4's WorkshopRatingHappiness), the day of the last daily update, the last beacon roll (tests)
float g_happy = kStartHappiness;
int g_lastDay = -1;
float g_lastRoll = -1.f, g_lastChance = -1.f;
int g_updates = 0, g_attracted = 0;
float g_forceRoll = -1.f;  // tests: >= 0 replaces the die (ws_settle_roll)

// The exact port's hooks (ws_daily.inc, included after this file; settlement_math.h does the work): the target the
// menu shows, the daily update, assigning a work piece, and the beds; and an attack's damage on the pieces.
float PortTarget(const Totals& t);
void PortDayWatch(int prevDay);  // the staggered daily updates of every settlement (prevDay -1: sync, no update)
float PortWolfHappy();           // Wolfhorn's happiness (the record's @state), whichever settlement is selected
void PortSetWolfHappy(float h);  // and the record's value back into it
bool PortAssignWork(Settler& s, void* piece);
void PortAssignBeds();
void PortDamageTotals(Totals& t);
void PortStores(int& food, int& water);  // ws_daily.inc: the food and water in the settlement's stores (F4 counts them)

// the happiness F4's daily update would aim at now: the refresh F4 runs when workshop mode closes (ws 315), on a copy
float TargetOf(const Totals& t) { return PortTarget(t); }

// Fallout 4's shelter test for a bed (Workshop::CheckBed 0x140210d50, decompiled 19 Dec): a bed in an interior cell is
// sheltered; outdoors, a sphere a quarter of the bed's smaller side across, at the middle of its box, is cast from the
// bed's top straight up fWorkshopShelterCheckHeight (500, exe default, no Fallout4.esm override), and the bed is
// sheltered when the cast hits (the four sphere instances the code builds sit on the same point, so the ">= 3 hits"
// rule means any hit). Unsheltered, the bed's RESOURCE_BED is damaged by 1: it still counts as a bed, not as a
// sheltered one; the test runs again whenever the totals are made, and a bed without 3D keeps its last answer (the
// function returns early without 3D). APPROX(shelter-ray): New Vegas has no sphere cast here, so five rays stand in
// (the middle and four points at the sphere's radius), each past the bed's own collision, hitting static, animated
// static, terrain or ground (lab 20 Dec: a plain ray met the mattress 0.4 over its box's top).
const float kShelterCheckHeight = 500.f;  // fWorkshopShelterCheckHeight
std::unordered_map<UInt32, bool> g_sheltered;  // bed ref -> sheltered at its last test (default: sheltered)
[[maybe_unused]] bool g_shelterProbe = false;                  // tests (ws_settle_shelter REF): log each ray

bool Sheltered(void* bed)
{
    const UInt32 id = FormID(bed);
    void* cell = ParentCell(bed);
    if (cell && ((bool(__thiscall*)(void*))0x00425fd0)(cell))  // TESObjectCELL::IsCellInterior
        return g_sheltered[id] = true;
    const std::vector<float>* bb = BoundsOf(bed);
    void* p = Player();
    if (!Get3D(bed) || !bb || bb->size() < 6 || !p)
    {
        auto it = g_sheltered.find(id);
        return it == g_sheltered.end() ? true : it->second;
    }
    const std::vector<float>& B = *bb;
    const float* pos = RefPos(bed);
    const float psi = RefRot(bed)[2], c = cosf(psi), s = sinf(psi);
    const float lx = (B[0] + B[3]) / 2, ly = (B[1] + B[4]) / 2;
    const float r = fminf(B[3] - B[0], B[4] - B[1]) * 0.25f;  // min(halfX, halfY) * 0.5
    const float top = pos[2] + B[5] + 1.f;
    const float offs[5][2] = {{0, 0}, {r, 0}, {-r, 0}, {0, r}, {0, -r}};
    bool hit = false;
    for (const auto& o : offs)
    {
        float x = lx + o[0], y = ly + o[1];
        float from[3] = {pos[0] + x * c + y * s, pos[1] - x * s + y * c, top};
        float to[3] = {from[0], from[1], top + kShelterCheckHeight};
        float h[3];
        int layer = -1;
        void* hr = nullptr;
        const bool got = RaycastSkip(p, from, to, h, &layer, bed, nullptr, &hr);  // past the bed's own collision
#ifdef NVWS_TESTBUS
        if (g_shelterProbe)
            modlab::Out("ws_settle_shelter %08X: ray (%.1f %.1f %.1f) up %.0f: %s layer %d at z %.1f ref %08X base %08X",
                        id, from[0], from[1], from[2], kShelterCheckHeight, got ? "hit" : "clear", layer,
                        got ? h[2] : 0.f, hr ? FormID(hr) : 0u, hr && BaseForm(hr) ? FormID(BaseForm(hr)) : 0u);
#endif
        if (got && (layer == 1 || layer == 2 || layer == 13 || layer == nvws::daily::kLayerLand))
        {
            hit = true;
            break;
        }
    }
    return g_sheltered[id] = hit;
}

void Recalculate()
{
    Totals t;
    build::ForEachPlaced([&](void* f) {
        if (SiteOfRef(f) != g_site)  // the selected settlement's pieces (MULTI_DAILY.md)
            return;
        ++t.pieces;
        if (const power::Info* pi = power::InfoOf(f))
            t.powerMade += pi->made, t.powerNeeded += pi->needed;
        const Rating* r = RateOf(f);
        if (!r)
            return;
        ++t.rated;
        bool worked = !r->work || WorkerOf(FormID(f));
        bool on = !r->power || Powered(f);
        if (!on)
        {
            t.waterPower += r->water;
            t.safetyPower += r->safety;
            t.radioPower += r->radio;
        }
        else
        {
            (worked ? t.food : t.foodIdle) += r->food;
            t.water += r->water;
            (worked ? t.safety : t.safetyIdle) += r->safety;
            t.radio += r->radio;
        }
        t.beds += r->beds;
        if (r->beds > 0 && Sheltered(f))
            t.shelteredBeds += r->beds;
        if (r->bed && OwnerOf(f))
            ++t.bedsOwned;
        if (worked && on)
            t.happy += r->happy, t.scavenge += r->scavenge;  // a station counts while a settler works it
    });
    for (const Settler& s : g_settlers)
        if (SiteOf(s) == g_site && LookupForm(s.ref))
            ++t.pop, t.unassigned += s.work.empty() ? 1 : 0;
    if (const int n = g_guests ? g_guests(g_site) : 0)
        t.pop += n, t.unassigned += n;
    PortDamageTotals(t);  // damaged pieces count their rating less the damage
    t.target = TargetOf(t);
    g_tot = t;
    g_lastCalc = GetTickCount();
}

// for other features (ws_menuinfo.inc): the settlement's happiness as the daily update keeps
// it (-1: no settlers yet), and the target it is moving to (F4's HappinessTarget, from the current totals)
float HappinessTarget()
{
    Recalculate();
    return g_tot.pop > 0 ? g_tot.target : -1.f;
}

std::string Num(float v)
{
    char b[32];
    if (fabsf(v - roundf(v)) < 0.05f)
        snprintf(b, sizeof b, "%.0f", v);
    else
        snprintf(b, sizeof b, "%.1f", v);
    return b;
}

// What the selected settlement is short of, by F4's red markers (ws_hud_map.h): " food water beds defense power", or "".
// Stored food and water count; power is short on a grid that can't feed its users. From the totals Recalculate left.
std::string Needs()
{
    const Totals& t = g_tot;
    int storedFood = 0, storedWater = 0;
    PortStores(storedFood, storedWater);
    std::string need;
    if (nvws::hud::ShortFood(t.pop, t.food, storedFood))
        need += " food";
    if (nvws::hud::ShortWater(t.pop, t.water, storedWater))
        need += " water";
    if (nvws::hud::ShortBeds(t.pop, t.beds))
        need += " beds";
    if (nvws::hud::ShortDefense(t.pop, t.safety))
        need += " defense";
    if (nvws::hud::ShortPower(power::g_gridSums, g_site))
        need += " power";
    return need;
}

// the menu's line: "Food 2 (+1 unworked)  Water 3  Beds 2  Defense 0 (+2 unmanned)  Power 3/1  Happiness 50 (to 64)
// Settlers 1  Beacon on", and "Needs food water beds defense power" under it for F4's red markers
std::string Header()
{
    Recalculate();
    const Totals& t = g_tot;
    std::string s = "Food " + Num(t.food);
    if (t.foodIdle > 0)
        s += " (+" + Num(t.foodIdle) + " unworked)";
    s += "  Water " + Num(t.water);
    if (t.waterPower > 0)
        s += " (+" + Num(t.waterPower) + " needs power)";
    s += "  Beds " + Num(t.beds) + "  Defense " + Num(t.safety);
    if (t.safetyIdle > 0)
        s += " (+" + Num(t.safetyIdle) + " unmanned)";
    if (t.safetyPower > 0)
        s += " (+" + Num(t.safetyPower) + " needs power)";
    if (t.powerMade > 0 || t.powerNeeded > 0)
        s += "  Power " + Num(t.powerMade) + "/" + Num(t.powerNeeded);
    if (t.pop > 0)
    {
        s += "  Happiness " + Num(floorf(g_happy));
        if (nvws::hud::Trend(g_happy, t.target) != 0)  // F4's arrow: the whole numbers differ (ws_hud_map.h)
            s += " (to " + Num(floorf(t.target)) + ")";
    }
    s += "  Settlers " + std::to_string(t.pop);
    if (t.radio > 0)
        s += "  Beacon on";
    else if (t.radioPower > 0)
        s += "  Beacon (needs power)";
    const std::string need = Needs();
    if (!need.empty())
        s += "\nNeeds" + need;
    return s;
}

// ---------------------------------------------------------------------------------------------------
// Assignment

// the settlers module picks this settler's packages again: its next UpdateAI sends one (an owner's line ended, a held
// settler let go). Every hand-back goes through here, so none keeps a stale target that UpdateAI would take as sent.
void Release(Settler& s) { s.aiTarget = 0, s.aiPkg = 0; }

void ReleaseBed(Settler& s)
{
    if (void* b = s.bed ? LookupForm(s.bed) : nullptr)
        if (OwnerOf(b) == LookupForm(s.base))
            SetOwner(b, nullptr);
    s.bed = 0;
}

void TakeBed(Settler& s, void* bed)
{
    for (Settler& o : g_settlers)
        if (o.bed == FormID(bed) && &o != &s)
            o.bed = 0, o.aiTarget = 0;
    ReleaseBed(s);
    SetOwner(bed, LookupForm(s.base));
    s.bed = FormID(bed);
    s.aiTarget = 0;  // look again
}

// a bed that is gone or no longer its own is dropped; then F4's TryToAssignBeds (ws_daily.inc): each settler without a
// bed, in order, takes the first free bed in list order
void AssignBeds()
{
    for (Settler& s : g_settlers)
    {
        void* a = LookupForm(s.ref);
        if (!a)
            continue;
        if (s.bed)
        {
            void* b = LookupForm(s.bed);
            if (b && !build::IsGone(b) && OwnerOf(b) == LookupForm(s.base))
                continue;
            s.bed = 0, s.aiTarget = 0;
        }
    }
    PortAssignBeds();
}

void Unassign(UInt32 piece)
{
    for (Settler& s : g_settlers)
    {
        auto it = std::find(s.work.begin(), s.work.end(), piece);
        if (it == s.work.end())
            continue;
        bool first = it == s.work.begin();
        s.work.erase(it);
        if (first)
            s.aiTarget = 0;
    }
}

// saves from before 24 Dec can hold a purifier as a settler's job: no longer one
void DropOldJobs(Settler& s)
{
    const size_t n = s.work.size();
    s.work.erase(std::remove_if(s.work.begin(), s.work.end(), [](UInt32 w) {
                     const Rating* r = RateOf(LookupForm(w));
                     return r && !r->work;
                 }), s.work.end());
    if (s.work.size() != n)
        s.aiTarget = 0, Log("settlers: %08X leaves %u jobs that take no one", s.ref, (unsigned)(n - s.work.size()));
}

// F4's AssignActorToObject, the parts phase 2 has: a bed, or one work object (crops: and more crops up to the cap)
bool Assign(Settler& s, void* piece, std::string* why)
{
    const Rating* r = RateOf(piece);
    if (!r || (!r->bed && !Assignable(r)))
    {
        if (why)
            *why = "can't be assigned";
        return false;
    }
    if (r->bed)
    {
        TakeBed(s, piece);  // a bed keeps a provisioner's line (F4 assigns beds to caravan actors too)
        return true;
    }
    // F4's AssignActorToObject unassigns the actor from what it had (wp 879), and UnassignActor's caravan part ends a
    // provisioner's line (wp 1291-1306): first, so the port sees a settler of its home settlement (PortAssignWork's
    // move-home test) and trade::Sync never sees a vendor on the road (review10 F1)
    if (g_aiRelease)
        g_aiRelease(s.ref, "given a job");
    if (r->work)  // F4's work objects: AssignActorToObjectPUBLIC, crops under the 6-food cap (ws_daily.inc)
    {
        if (PortAssignWork(s, piece))
        {
            DropOldJobs(s);
            return true;
        }
    }
    if (why)
        *why = "the port didn't assign it";
    return false;
}

// ---------------------------------------------------------------------------------------------------
// what this settler does now (ws_hours_map.h)
nvws::hours::Doing DoingNow(const Settler& s)
{
    nvws::hours::Who w;
    void* work = s.work.empty() ? nullptr : LookupForm(s.work[0]);
    const Rating* r = work ? RateOf(work) : nullptr;
    w.worker = work != nullptr;
    w.guard = r && r->safety > 0;
    w.barKeeper = work && trade::IsBar(work);
    w.ordered = s.orderedAt && GetTickCount() - s.orderedAt < (DWORD)(nvws::hours::kOrderedSeconds * 1000.f);
    const float h = GameHour();
    w.barHere = h >= 20.f && trade::BarFor(SiteOf(s), s.ref) != 0;
    return nvws::hours::At(h, w);
}

std::map<UInt32, bool> g_stairs;  // piece fid (low 24 bits) -> a stair (pieces.tsv EDID "...Stair..." or "...Steps...")
bool g_stairsLoaded = false;
// 44e: HoldAI's window. 44f (review41 R2): the clock is settle::CellClock's, one for every module
bool g_aiAwayLogged = false;

bool IsStair(void* ref)
{
    if (!g_stairsLoaded)
    {
        g_stairsLoaded = true;
        std::vector<std::string> lines;
        if (menu::ReadLines(g_dir + "Data\\NVWorkshop\\pieces.tsv", lines) && lines.size() > 1)
        {
            std::vector<std::string> cols = menu::SplitTab(lines[0]);
            int cf = (int)(std::find(cols.begin(), cols.end(), "fid") - cols.begin());
            int ce = (int)(std::find(cols.begin(), cols.end(), "edid") - cols.begin());
            for (size_t i = 1; i < lines.size(); ++i)
            {
                std::vector<std::string> v = menu::SplitTab(lines[i]);
                if ((int)v.size() <= std::max(cf, ce))
                    continue;
                std::string e = v[ce];
                std::transform(e.begin(), e.end(), e.begin(), ::tolower);
                if (e.find("stair") != std::string::npos || e.find("steps") != std::string::npos)
                    g_stairs[(UInt32)strtoul(v[cf].c_str(), nullptr, 16) & 0xFFFFFFu] = true;
            }
        }
        Log("settlers: %u stair pieces", (unsigned)g_stairs.size());
    }
    void* b = ref ? BaseForm(ref) : nullptr;
    return b && g_stairs.count(FormID(b) & 0xFFFFFFu);
}

float TopOf(void* ref)
{
    const std::vector<float>* bb = BoundsOf(ref);
    return RefPos(ref)[2] + (bb ? (*bb)[5] : 0.f);
}

// the placed floor a piece stands on (its origin just above the floor's top, inside its box), else null
void* SupportOf(void* piece)
{
    float* p = RefPos(piece);
    float pt[3] = {p[0], p[1], p[2] - 6.f};
    void* best = nullptr;
    float bestTop = -1e30f;
    build::ForEachPlaced([&](void* f) {
        if (f == piece || IsStair(f) || !InsideRefBounds(f, pt, 12.f))
            return;
        float top = TopOf(f);
        if (top <= p[2] + 16.f && top > bestTop)
            bestTop = top, best = f;
    });
    return best;
}

// ---------------------------------------------------------------------------------------------------
// AI: the hour picks the linked ref and the package

#ifdef NVWS_TESTBUS
std::vector<UInt32> g_held;  // ws_settle_hold: settlers UpdateAI leaves alone (the console's package stays)
inline bool Held(UInt32 ref) { return std::find(g_held.begin(), g_held.end(), ref) != g_held.end(); }
#endif

// TESObjectREFR::GetLinkedRef (0x00569b80, thiscall: the ref's ExtraLinkedRef, as the console's GetLinkedRef,
// 0x005ce6b0, reads it). Extra data only, so it works on an unloaded actor.
inline void* LinkedRef(void* ref) { return ref ? ((void*(__thiscall*)(void*))0x00569b80)(ref) : nullptr; }

// A settler linked to the player (an idle package from before the anchor guard: an old save, or a bench deleted while
// it was loaded) would follow the player while unloaded, since the walk_unload patch lets unloaded settlers run their
// packages. Undone loaded or not (no 3D gate; both console functions work on a persistent unloaded actor), and after a
// load, where aiTarget is 0, so the link itself is read: the script package off, the link to its bed or job, or none.
std::vector<UInt32> g_unlinkLogged;  // logged once per settler per game (OnMsg clears it)
void UnlinkPlayer(Settler& s, void* a)
{
#ifdef NVWS_TESTBUS
    if (g_gatherAtPlayer)
        return;
#endif
    void* pl = Player();
    if (!a || !pl || LinkedRef(a) != pl)
        return;
    UInt32 to = s.bed ? s.bed : !s.work.empty() ? s.work[0] : 0;
    RunCmd(a, "RemoveScriptPackage");
    if (to && LookupForm(to))
        RunCmd(a, "SetLinkedRef %08X", to);
    else
        RunCmd(a, "SetLinkedRef");  // JIP's optional ref: none clears the link
    if (std::find(g_unlinkLogged.begin(), g_unlinkLogged.end(), s.ref) == g_unlinkLogged.end())
    {
        g_unlinkLogged.push_back(s.ref);
        Log("settlers: %08X idle package on the player removed (no workbench): 3d %d, linked to %08X", s.ref,
            Get3D(a) ? 1 : 0, to);
    }
    s.aiTarget = 0, s.aiPkg = 0, s.aiAt = GetTickCount(), ++s.aiN;
}

// With no workbench the anchor falls back to the player. A settler isn't given its idle package there: linked to the
// player, an unloaded settler (No Low Level Processing is off since the walk_unload patch) would follow the player
// across the map in low process. Test builds can ask for the old gather-at-player with ws_settle_gather 1.
inline bool IdleAt(void* anchor)
{
#ifdef NVWS_TESTBUS
    if (g_gatherAtPlayer)
        return anchor != nullptr;
#endif
    return anchor && anchor != Player();
}


// the settlement's worldspace, from its map marker or bench (persistent: known unloaded); null when neither is known
void* SiteWorld(int site)
{
    const settle::Settlement* st = site >= 0 ? settle::Get(site) : nullptr;
    void* r = st && st->marker ? LookupForm(st->marker) : nullptr;
    if (!r && site >= 0)
        r = menu::WorkbenchOf(site);
    void* w = nullptr;
    if (r)
        settle::CellOf(r, &w);
    return w;
}

// 44e: are this settler's packages held now (nvws::navgate::HoldAI)? why: the player's side of it, for the log
nvws::navgate::AIHold HoldFor(const Settler& s, const char** why = nullptr)
{
    void* pw = nullptr;
    const int pk = settle::CellOf(Player(), &pw);
    const bool away = nvws::navgate::PlayerAway(pk == nvws::benches::kCellInterior, pk == nvws::benches::kCellExterior,
                                                pw, SiteWorld(SiteOf(s)));
    const nvws::navgate::AIHold h = nvws::navgate::HoldAI(away, settle::MsSinceCellChange());
    if (why)
        *why = h == nvws::navgate::kAIHoldCell   ? "the player's cell changed under 2 s ago"
               : pk == nvws::benches::kCellInterior ? "the player is in an interior"
                                                    : "the player is in another worldspace";
    return h;
}

void UpdateAI(Settler& s, bool force)
{
    if (g_aiOwnedBy && g_aiOwnedBy(s.ref))
        return;
    if (g_commandHeld && s.ref == g_commandHeld)
        return;
    if (g_askHeld.count(s.ref))
        return;
#ifdef NVWS_TESTBUS
    if (Held(s.ref))  // every caller: Tick, the navmesh re-pick, bed removal, the assign and sleepat verbs
        return;
#endif
    void* a = LookupForm(s.ref);
    if (!a || !Get3D(a) || IsDead(a))
        return;
    void* bed = s.bed ? LookupForm(s.bed) : nullptr;
    void* work = s.work.empty() ? nullptr : LookupForm(s.work[0]);
    if (bed && (bed == g_going || (build::FormFlags(bed) & build::kFlagDeleted)))  // 44: never link to a deleted ref
        bed = nullptr;
    if (work && (work == g_going || (build::FormFlags(work) & build::kFlagDeleted)))
        work = nullptr;
    // Fallout 4: the raid's quest (priority 42) gives the alert package, so it comes before the bell's (WorkshopParent, 41),
    // work and sleep
    void* post = OnAlert(SiteOf(s)) ? Anchor(SiteOf(s)) : nullptr;
    UInt32 target = 0, pkg = 0;
    if (IdleAt(post))
        target = FormID(post), pkg = kPkgAlert;
    else if (UInt32 siren = SentTo(s.ref))
        target = siren, pkg = kPkgPost;  // on the way to switch it
    if (!target)
        target = CalledTo(SiteOf(s), s.ref, &pkg);  // a bell rung (ws_use.inc) comes before work and sleep
    const nvws::hours::Doing doing = DoingNow(s);
    if (target)
        ;
    else if (bed && doing == nvws::hours::kSleep)
    {
        // a New Vegas bed (not a piece) has its markers; a converted one only once the converter writes them (PHASE2.md
        // step 2): without them the sleep package fails at the bed and the actor goes back to its own packages (the
        // Goodsprings settlers walked home, 6,000 units, 10 Dec), so it waits by the bed instead
        const Rating* r = RateOf(bed);
        void* bb = BaseForm(bed);
        bool furniture = bb && FormType(bb) == kFormTypeFurniture;  // the converter's real FURN beds (markers)
        target = s.bed, pkg = !r || r->frn || furniture ? kPkgSleep : kPkgBedside;
    }
    else if (doing == nvws::hours::kBar)
        target = trade::BarFor(SiteOf(s), s.ref), pkg = kPkgIdle;
    else if (work && doing == nvws::hours::kWork && trade::IsStore(work) && people::ShopSpot(work))
        target = people::ShopSpot(work), pkg = kPkgShop;  // behind the counter as long as it works, open or not
    else if (work && doing == nvws::hours::kWork)
    {
        const Rating* r = RateOf(work);
        bool post = (r && r->safety > 0) || SupportOf(work) || trade::IsStore(work);  // (a stall without its spot yet)
        target = s.work[0], pkg = post ? kPkgPost : kPkgWork;
        if (!trade::IsStore(work))
            if (const UInt32 beside = people::WorkSpot(a, work))
                target = beside;
    }
    else if (void* an = Anchor(SiteOf(s)); IdleAt(an))
        target = FormID(an), pkg = kPkgIdle;
    force = force || s.aiForce;
    if (!target || (!force && target == s.aiTarget && pkg == s.aiPkg))
        return;
    const char* why = "";
    if (HoldFor(s, &why) != nvws::navgate::kAIGo)  // 44e: kept for later; Tick asks again every frame
    {
        s.aiForce = force;
        if (s.heldAt != settle::CellChangedAt())
        {
            s.heldAt = settle::CellChangedAt();
            Log("settlers: %08X's package to %08X held (%s)", s.ref, target, why);
        }
        return;
    }
    if (pkg == kPkgSleep && !Sleeping(a))
        people::BedSides(bed);
    RunCmd(a, "SetLinkedRef %08X", target);
    RunCmd(a, "AddScriptPackage %08X", people::Pack(pkg));
    RunCmd(a, "EvaluatePackage");
    s.aiForce = false;
    s.aiTarget = target, s.aiPkg = pkg, s.aiPtr = LookupForm(target), s.aiAt = GetTickCount(), ++s.aiN;
    s.aiDist = s.aiPtr ? Dist(a, s.aiPtr) : 0.f;
    Log("settlers: %08X -> %08X with package %08X (hour %.1f)", s.ref, target, pkg, GameHour());
}

// 44: a settler linked to a ref that is going (build::DeleteRef, gone = it) or whose package target no longer resolves
// (gone = nullptr, goneID its id): linked again, loaded or not (both console functions work on a persistent unloaded
// actor, as UnlinkPlayer), to its anchor without that ref, else to its bed or job, else nothing, and its package
// evaluated again at once, before the AI next reads the link.
int g_bedJams = 0;  // people set at their bed's side from a jam on the way (tests)
int g_reanchored = 0;  // tests: ws_settle_reanchored
void Reanchor(Settler& s, void* a, void* gone, UInt32 goneID, const char* why)
{
    if (!a)
        return;
    void* an = Anchor(SiteOf(s));
    UInt32 to = 0, pkg = 0, linked = 0;
    if (IdleAt(an) && an != gone && FormID(an) != goneID)
        to = FormID(an), pkg = kPkgIdle;
    if (pkg)
    {
        RunCmd(a, "SetLinkedRef %08X", to);
        RunCmd(a, "AddScriptPackage %08X", people::Pack(pkg));
        linked = to;
    }
    else
    {
        RunCmd(a, "RemoveScriptPackage");
        UInt32 rest = s.bed && s.bed != goneID ? s.bed : !s.work.empty() && s.work[0] != goneID ? s.work[0] : 0;
        if (rest && LookupForm(rest))
            RunCmd(a, "SetLinkedRef %08X", rest), linked = rest;
        else
            RunCmd(a, "SetLinkedRef");  // JIP's optional ref: none clears the link
    }
    RunCmd(a, "EvaluatePackage");
    // 44c (review35 R3): the link set here is watched too, the bed or job of the no-idle branch included (through 44 its
    // aiTarget was 0, so the second line never looked at it); aiPkg 0 there, so UpdateAI still gives it its package
    s.aiTarget = linked, s.aiPkg = pkg, s.aiPtr = linked ? LookupForm(linked) : nullptr, s.aiAt = GetTickCount(), ++s.aiN;
    ++g_reanchored;
    Log("settlers: %08X was linked to %08X (%s): now %08X%s", s.ref, goneID, why, to, pkg ? "" : " (no idle anchor)");
}

// 44c (review35's small one): a settler another feature drives (a provisioner, supply::OwnsAI) or a test holds keeps
// its package, as in Tick and UpdateAI; but a link to the ref that is going can't be left (the link would point at
// freed memory a frame later: 44's exit), so only the link moves, to the anchor without that ref, else none. The owner
// then sees a link it didn't set and issues its own again (supply: "linked to X, not Y: its package again").
void Relink(Settler& s, void* a, void* gone, UInt32 goneID, const char* why)
{
    if (!a)
        return;
    void* an = Anchor(SiteOf(s));
    const bool to = an && an != gone && FormID(an) != goneID && an != Player();
    if (to)
        RunCmd(a, "SetLinkedRef %08X", FormID(an));
    else
        RunCmd(a, "SetLinkedRef");  // JIP's optional ref: none clears the link
    if (HoldFor(s) == nvws::navgate::kAIGo)  // 44f (review41 N1): held, the owner's package after the hold (supply's)
        RunCmd(a, "EvaluatePackage");
    // 44d (review38 S1): the link set here is the record (aiPkg 0: the feature's package isn't ours, so UpdateAI gives
    // the settler its own once the feature lets go); through 44c it stayed on the ref going
    s.aiTarget = to ? FormID(an) : 0, s.aiPtr = to ? an : nullptr, s.aiPkg = 0, s.aiAt = GetTickCount();
    ++g_reanchored;
    Log("settlers: %08X was linked to %08X (%s): now %08X, its package kept (%s)", s.ref, goneID, why,
        to ? FormID(an) : 0, g_aiOwnedBy && g_aiOwnedBy(s.ref) ? "another feature drives it" : "held by a test");
}

// 44f (review41 N1): Reanchor or Relink while packages are held (HoldFor: the player away, or its cell settling). A
// link to a ref that is gone can't stay (44's exit: the AI would read freed memory), so the link still moves, to its
// bed or job (not the ref going), else none; but no AddScriptPackage or EvaluatePackage now (round 49's third exit was
// a package while the cells attached). aiForce: UpdateAI picks again once the hold ends (a provisioner: supply sees
// the link moved and issues its own again, after supply's own hold).
void MoveLinkHeld(Settler& s, void* a, UInt32 goneID, const char* why)
{
    if (!a)
        return;
    UInt32 rest = s.bed && s.bed != goneID ? s.bed : !s.work.empty() && s.work[0] != goneID ? s.work[0] : 0;
    if (rest && !LookupForm(rest))
        rest = 0;
    if (rest)
        RunCmd(a, "SetLinkedRef %08X", rest);
    else
        RunCmd(a, "SetLinkedRef");  // JIP's optional ref: none clears the link
    s.aiTarget = rest, s.aiPkg = 0, s.aiPtr = rest ? LookupForm(rest) : nullptr, s.aiAt = GetTickCount();
    s.aiForce = true;
    ++g_reanchored;
    Log("settlers: %08X was linked to %08X (%s): link moved to %08X, its package once the hold ends", s.ref, goneID,
        why, rest);
}

// 44c (review35 R3): links restored by a load are watched as well. Rebuild's settlers come back with aiTarget 0, the
// link the save restored still on the actor; read once here, right after the load (Tick's first pass). The player's
// link is UnlinkPlayer's, so not watched.
// 44d (review38 S2, N1): nvws::benches::PlanLoadedLink. Nothing is freed yet, but menu's AdoptOldBench may already have
// deleted an old save's workbench this frame, before the settlers existed for BeforeGone: a link flagged deleted is
// re-anchored at once. A link that isn't a reference, or whose id resolves to another ref, is cleared.
void WatchLoadedLinks()
{
    void* pl = Player();
    for (Settler& s : g_settlers)
        if (void* a = LookupForm(s.ref))
            if (void* ln = s.aiTarget ? nullptr : LinkedRef(a))
                if (ln != pl)
                {
                    const UInt8 ft = FormType(ln);
                    const UInt32 id = FormID(ln);
                    const bool isRef = ft == kFormType_Reference || ft == kFormType_Character || ft == kFormType_Creature;
                    switch (nvws::benches::PlanLoadedLink(isRef, LookupForm(id) == ln,
                                                          (build::FormFlags(ln) & build::kFlagDeleted) != 0))
                    {
                    case nvws::benches::kLoadedWatch:
                        s.aiTarget = id, s.aiPkg = 0, s.aiPtr = ln, s.aiAt = GetTickCount();
                        break;
                    case nvws::benches::kLoadedReanchor:
                        // 44f (review41 N1): right after a load the cell clock holds (settle's PreLoadGame): the link
                        // alone moves, the package once the cells settle
                        if (HoldFor(s) != nvws::navgate::kAIGo)
                            MoveLinkHeld(s, a, id, "deleted before the settlers' load");
                        else if (g_aiOwnedBy && g_aiOwnedBy(s.ref))  // 44e (review40 N1): as BeforeGone, only the link
                            Relink(s, a, ln, id, "deleted before the settlers' load");
                        else
                            Reanchor(s, a, ln, id, "deleted before the settlers' load");
                        break;
                    case nvws::benches::kLoadedClear:
                        RunCmd(a, "SetLinkedRef");  // JIP's optional ref: none clears the link
                        if (HoldFor(s) == nvws::navgate::kAIGo)  // 44f (N1): held, no EvaluatePackage; the pick later
                            RunCmd(a, "EvaluatePackage");
                        else
                            s.aiForce = true;
                        Log("settlers: %08X's loaded link %08X (type %02X) isn't a ref that resolves to itself: cleared",
                            s.ref, id, (unsigned)ft);
                        break;
                    }
                }
}

// ---------------------------------------------------------------------------------------------------
// Arrival

// PlaceAtMe of `base` at (x, y, z), through the placer (51m). Returns the new ref of that base and form type (kFormType_Character for an NPC, kFormType_Reference for an object).
// TESObjectREFR::SetRefPersists (0x00565480, thiscall, one bool): true sets form flag 0x400 and moves a ref in a normal
// exterior cell into the worldspace's persistent cell (0x00587ff0), so a cell reset never deletes or moves it back.
// PlaceAtMe makes a generic NPC non-persistent (lanes/research/persistence.md, recommendation 1).
inline void SetRefPersists(void* ref, bool on)
{
    ((void(__thiscall*)(void*, bool))0x00565480)(ref, on);
}
const UInt32 kFlagPersistent = 0x400;
bool Persists(void* r) { return r && (build::FormFlags(r) & kFlagPersistent); }
// on or off, logged; off before a settler is deleted (a persistent ref isn't)
void Persist(void* a, bool on)
{
    if (a && Persists(a) != on)
    {
        SetRefPersists(a, on);
        Log("settlers: %08X %s", FormID(a), Persists(a) ? "persistent" : "no longer persistent");
    }
}

// nearRef: the settlement's anchor. With the player outside that anchor's worldspace (an interior, Freeside, a DLC) the
// PlaceAtMe runs on the anchor, so the new ref is made in the settlement's world, then set to x y z (20 Dec, review B1:
// the player's place, lent through the placer, put a settler drawn while the player was indoors in the player's cell)
bool SameWorld(void* a, void* b)
{
    void *wa = nullptr, *wb = nullptr;
    return settle::CellOf(a, &wa) == nvws::benches::kCellExterior &&
           settle::CellOf(b, &wb) == nvws::benches::kCellExterior && wa && wa == wb;
}

void* PlaceAt(UInt32 base, UInt8 type, float x, float y, float z, void* nearRef = nullptr)
{
    void* p = Player();
    if (!p)
        return nullptr;
    auto ids = [&]() {  // the base's refs; the new one is the id that wasn't there before (FF ids are reused: 20)
        std::vector<unsigned> v;
        refs::Walk(type == kFormType_Reference ? refs::kDyn : refs::kActor, [&](void* f) {
            if (FormType(f) == type && FormID(BaseForm(f)) == base)
                v.push_back(FormID(f));
        });
        return v;
    };
    const std::vector<unsigned> before = ids();
    const float at[3] = {x, y, z};
    const bool fromAnchor = nearRef && nearRef != p && !SameWorld(p, nearRef);
    if (fromAnchor)
        RunCmd(nearRef, "PlaceAtMe %08X 1", base);
    else
        placer::PlaceAtMe(base, at, RefRot(p)[2]);
    const UInt32 found = PickNewRef("settlers: PlaceAt", base, before, ids());
    void* a = found ? LookupForm(found) : nullptr;
    if (a && fromAnchor)
    {
        RunCmd(a, "SetPos X %.1f", x), RunCmd(a, "SetPos Y %.1f", y), RunCmd(a, "SetPos Z %.1f", z);
        Log("settlers: %08X made at the anchor %08X (the player is in another world or indoors), set to %.0f %.0f %.0f",
            found, FormID(nearRef), x, y, z);
    }
    return a;
}

// The way in for one who comes to a settlement (24 Dec, Base campground: a newcomer was put on whatever ground lay 1,000 out,
// and three of them stood in a pit between rocks for good): round the anchor from the side given, the first place that has
// walkable ground under it and a way from there to the anchor. The actor stands there after it. Fallout 4's workshops have a
// marker for this (WorkshopLinkSpawn); APPROX(arrive-spot): New Vegas's places have none.
bool PutOnWayIn(void* a, const float* ap, float dx, float dy)
{
    static const float turn[] = {0, 20, -20, 40, -40, 65, -65, 90, -90, 120, -120, 150, -150, 180}, out[] = {1.f, 0.7f, 0.4f};
    // first a way at the body's own width: finding none, the engine looks again with width 0, and that one leads through slits
    // nobody fits (24 Dec, Wolfhorn: a newcomer stood before one all night)
    for (int any = 0; any < 2; ++any)
    for (float r : out)
        for (float t : turn)
        {
            const float c = cosf(t * 0.0174533f), sn = sinf(t * 0.0174533f);
            const float x = ap[0] + (dx * c - dy * sn) * kArriveDist * r, y = ap[1] + (dx * sn + dy * c) * kArriveDist * r;
            float z = ap[2];
            if (!GroundAt(Player(), x, y, ap[2], &z))
                continue;
            const float at[3] = {x, y, z + 10.f};
            const navbuild::Way w = navbuild::WayTo(Get3D(a) ? a : Player(), ap, at);  // (one just made has no body yet: width 0)
            if (!w.found || w.from == 0xFFFF || w.at.empty() || (!any && w.radius <= 0.f))
                continue;
            const auto& e = w.at.back();
            if (std::hypot(e.x - ap[0], e.y - ap[1]) > 250.f || fabsf(e.z - ap[2]) > 150.f)
                continue;  // (as near as it gets, and that is somewhere else)
            RunCmd(a, "SetPos X %.1f", x), RunCmd(a, "SetPos Y %.1f", y), RunCmd(a, "SetPos Z %.1f", z + 10.f);
            Log("settlers: %08X comes in from %.0f %.0f %.0f (turned %.0f, %.0f out%s)", FormID(a), x, y, z, t, kArriveDist * r, any ? ", by a narrow way" : "");
            return true;
        }
    return false;
}

// a new settler, 700 units out from the workbench, walking in. Returns its ref id (0: none).
const float kNoGroundOut = 64.f, kNoGroundUp = 64.f;  // a recruit with no ground read: beside the anchor, over it

UInt32 Recruit()
{
    if ((int)g_settlers.size() >= kMaxSettlers)
    {
        Log("settlers: no settler base left");
        return 0;
    }
    UInt32 base = 0;
    bool here[kSettlerSources] = {};  // the faces this settlement already has (copies share their source's)
    for (const Settler& s : g_settlers)
        if (SiteOf(s) == g_site && BaseIndex(s.base) >= 0)
            here[BaseIndex(s.base) % kSettlerSources] = true;
    for (int pass = 0; pass < 2 && !base; ++pass)  // a face new to this settlement first, then any free base
        for (int i = 0; i < kMaxSettlers && !base; ++i)
        {
            UInt32 b = SettlerBase(i);
            if ((pass || !here[i % kSettlerSources]) && !BaseUsed(b) && LookupForm(b))
                base = b;
        }
    while (!base && !g_corpses.empty())  // only bodies hold the rest: the oldest body goes, and frees its base
    {
        Corpse c = g_corpses.front();
        g_corpses.erase(g_corpses.begin());
        if (void* r = StoredRefOf(c.ref, c.base, "settlers: body"))  // 52d: still this settler's body
        {
            links::BeforeGone(r);  // 44b: a dead provisioner's pack brahmin, or anything else linked to the body
            Persist(r, false);
            DropRef(r);
        }
        Log("settlers: removed the body of %s (%08X) to free base %08X", c.name.empty() ? "a settler" : c.name.c_str(),
            c.ref, c.base);
        if (!BaseUsed(c.base) && LookupForm(c.base))
            base = c.base;
    }
    if (!base)
    {
        Log("settlers: no settler base left (or NVWorkshop.esp has no NPC_ %08X..: tools/settlers_esp.py)",
            SettlerBase(0));
        return 0;
    }
    void* an = AnchorSpot();  // 44f (review41 R1): a place, so the player when there's no anchor
    void* p = Player();
    if (!an || !p)
        return 0;
    float* ap = RefPos(an);
    // from the side away from the player, so it is seen walking in
    float* pp = RefPos(p);
    float dx = ap[0] - pp[0], dy = ap[1] - pp[1], d = sqrtf(dx * dx + dy * dy);
    if (d < 1.f)
        dx = 0.f, dy = 1.f, d = 1.f;
    float x = ap[0] + dx / d * kArriveDist, y = ap[1] + dy / d * kArriveDist, z = ap[2];
    // no ground under that spot (the settlement isn't loaded, or the player is elsewhere): by the anchor, a little over
    // its height, not 1,000 out at the anchor's height on a slope (review B13: Wolfhorn's ground spans 9,000-12,500);
    // the actor drops onto the ground when the cell loads
    if (!SameWorld(p, an) || !GroundAt(p, x, y, ap[2], &z))
        x = ap[0] + dx / d * kNoGroundOut, y = ap[1] + dy / d * kNoGroundOut, z = ap[2] + kNoGroundUp;
    void* a = PlaceAt(base, kFormType_Character, x, y, z + 10.f, an);
    g_arriveDist = sqrtf((x - pp[0]) * (x - pp[0]) + (y - pp[1]) * (y - pp[1]));  // tests: where it was put, from the player
    if (!a)
    {
        Log("settlers: PlaceAtMe %08X made no actor", base);
        return 0;
    }
    if (SameWorld(p, an) && std::hypot(x - ap[0], y - ap[1]) > kNoGroundOut + 1.f && !PutOnWayIn(a, ap, dx / d, dy / d))
        Log("settlers: no way in found round %.0f %.0f: %08X stays where it is", ap[0], ap[1], FormID(a));
    SetRefPersists(a, true);  // right after PlaceAtMe (persistence.md): kept through cell resets while the player is away
    Settler s;
    s.ref = FormID(a);
    s.base = base;
    s.born = GetTickCount();
    s.name = g_nextName.empty() ? PickName(LookupForm(base)) : g_nextName;
    s.home = g_site;  // the settlement whose beacon drew it
    ApplyName(s);
    g_settlers.push_back(s);
    const settle::Settlement* home = settle::Get(g_site);
    Log("settlers: %08X (base %08X) is %s, at settlement %d", s.ref, s.base, s.name.c_str(), g_site);
    Msg("%s has arrived at %s.", s.name.c_str(), home ? home->name.c_str() : "Wolfhorn Ranch");
    AssignBeds();
    return s.ref;
}

void Dismiss(Settler& s)
{
    if (g_aiRelease)  // a provisioner's line ends as an unassign, not a loss (review10 N1)
        g_aiRelease(s.ref, "dismissed");
    ReleaseBed(s);
    if (void* a = StoredRefOf(s.ref, s.base, "settlers: settler"))  // 52d: still this settler
    {
        links::BeforeGone(a);  // 44b: what follows it moves before the free (its pack went with g_aiRelease's Stop)
        RunCmd(a, "RemoveScriptPackage");
        Persist(a, false);  // a persistent ref isn't deleted
        DropRef(a);
    }
}

// ---------------------------------------------------------------------------------------------------
// The daily update (F4's WorkshopScript.DailyUpdate, all of it: settlement_math.h through ws_daily.inc): once a game day
// (GameDaysPassed's whole part goes up; several after a wait or a sleep, up to a week). Rand01 is its die.

UInt32 g_rng = 0;
float Rand01()
{
    if (g_forceRoll >= 0.f)
        return g_forceRoll;
    if (!g_rng)
        g_rng = GetTickCount() | 1u;
    g_rng ^= g_rng << 13, g_rng ^= g_rng >> 17, g_rng ^= g_rng << 5;
    return (g_rng >> 8) / 16777216.f;
}

// g_lastDay is the game's whole day (the record, trade's restock timers). The daily updates themselves are per settlement,
// staggered as F4's (ws_daily.inc PortDayWatch, ws_daily_map.h PassPlan): Wolfhorn's at the day boundary, as before.
void DayWatch()
{
    int day = (int)floorf(DaysPassed());
    if (g_lastDay < 0 || day < g_lastDay)  // first look, or a load of an older save without the record
    {
        g_lastDay = day;
        PortDayWatch(-1);
        return;
    }
    int prev = g_lastDay;
    g_lastDay = day;
    PortDayWatch(prev);
}

// ---------------------------------------------------------------------------------------------------
// The record: <save>.nvws, section "settlers" (ws_save.inc).
// A line per settler: ref base bed work...  (hex form ids; created refs keep their ids across save and load), and one
// line "@state happiness lastday" for the settlement. Version 2 (names) adds "@version 2" first and "@name ref name"
// after a named settler's line, and "@corpse ref name" for each dead settler whose body still holds its base (the name
// may be empty). A record without @version is version 1 and its settlers have no names. Every @ line parses as ref 0 in
// the version 1 reader, which skips it, so an older plugin still reads a version 2 record. Version 3 (MULTI_DAILY.md)
// adds "@home ref id" (the settler's settlement by its clutter.txt id); @state keeps Wolfhorn's happiness. A settler
// with no @home (version 2) gets the settlement of its work, bed or body (GuessHome).
const int kRecordVersion = 3;
std::map<UInt32, std::string> g_loadedHomes;
float g_loadedHappy = kStartHappiness;
int g_loadedDay = -1;

void WriteSettlers()
{
    auto f = savefile::Begin("settlers");
    f.Put("@version %d\n", kRecordVersion);
    f.Put("@state %.0f %d\n", PortWolfHappy(), g_lastDay);
    for (const Settler& s : g_settlers)
    {
        f.Put("%08X %08X %08X", s.ref, s.base, s.bed);
        for (UInt32 w : s.work)
            f.Put(" %08X", w);
        f.Put("\n");
        if (!s.name.empty())
            f.Put("@name %08X %s\n", s.ref, s.name.c_str());
        if (const settle::Settlement* h = settle::Get(SiteOf(s)))
            f.Put("@home %08X %s\n", s.ref, h->id.c_str());
        if (s.fresh)
            f.Put("@new %08X\n", s.ref);
    }
    for (UInt32 m : g_walkMarks)
        if (m)
            f.Put("@marker %08X\n", m);
    for (const Corpse& c : g_corpses)
        f.Put("@corpse %08X %s\n", c.ref, c.name.c_str());
    Log("settlers: %u settlers, %u bodies written", (unsigned)g_settlers.size(), (unsigned)g_corpses.size());
}

void ReadSettlers()
{
    g_loadedRecord.clear();
    g_loadedCorpses.clear();
    g_loadedHomes.clear();
    g_loadedMarks.clear();
    g_haveRecord = false;
    g_loadedHappy = kStartHappiness, g_loadedDay = -1;
    auto f = savefile::Get("settlers");
    if (!f)
        return;
    char line[1024];
    int version = 1;
    std::map<UInt32, std::string> names;
    std::set<UInt32> fresh;
    while (f.Line(line, sizeof line))
    {
        float h;
        int day, n = 0;
        unsigned ref;
        if (sscanf(line, "@version %d", &version) == 1)
            continue;
        if (sscanf(line, "@state %f %d", &h, &day) == 2)
        {
            g_loadedHappy = h, g_loadedDay = day;
            continue;
        }
        if (sscanf(line, "@name %x %n", &ref, &n) == 1 && n > 0)
        {
            std::string nm = line + n;
            while (!nm.empty() && (nm.back() == '\n' || nm.back() == '\r' || nm.back() == ' '))
                nm.pop_back();
            names[(UInt32)ref] = nm;
            continue;
        }
        char hid[64];
        if (sscanf(line, "@home %x %63s", &ref, hid) == 2)
        {
            g_loadedHomes[(UInt32)ref] = hid;
            continue;
        }
        if (sscanf(line, "@corpse %x %n", &ref, &n) == 1 && n > 0)
        {
            Corpse c;
            c.ref = (UInt32)ref;
            c.name = line + n;
            while (!c.name.empty() && (c.name.back() == '\n' || c.name.back() == '\r' || c.name.back() == ' '))
                c.name.pop_back();
            g_loadedCorpses.push_back(c);
            continue;
        }
        if (sscanf(line, "@marker %x", &ref) == 1)
        {
            g_loadedMarks.push_back((UInt32)ref);
            continue;
        }
        if (sscanf(line, "@new %x", &ref) == 1)
        {
            fresh.insert((UInt32)ref);
            continue;
        }
        if (line[0] == '@')  // a line from a newer version
            continue;
        std::vector<UInt32> v;
        for (char* p = strtok(line, " \t\r\n"); p; p = strtok(nullptr, " \t\r\n"))
            v.push_back(strtoul(p, nullptr, 16));
        if (v.size() < 3 || !v[0])
            continue;
        Settler s;
        s.ref = v[0], s.base = v[1], s.bed = v[2];
        s.work.assign(v.begin() + 3, v.end());
        g_loadedRecord.push_back(s);
    }
    for (Settler& s : g_loadedRecord)
    {
        auto it = names.find(s.ref);
        if (it != names.end())
            s.name = it->second;
        s.fresh = fresh.count(s.ref) != 0;
    }
    g_haveRecord = true;
    Log("settlers: %u settlers, %u named, %u bodies read (version %d)", (unsigned)g_loadedRecord.size(),
        (unsigned)names.size(), (unsigned)g_loadedCorpses.size(), version);
}

// whom an actor was told to look at (Look 0x005c9790: ExtraTarget 0x46), or null
void* LooksAt(void* a)
{
    void* x = ((void*(__thiscall*)(void*, UInt32))0x00410220)(((void*(__thiscall*)(void*))0x005d43c0)(a), 0x46);
    return x ? *(void**)((char*)x + 0x0C) : nullptr;
}

// after a load: the record's settlers, or (a save without the record) every live actor of a settler base
void Rebuild()
{
    people::Forget();
    g_settlers.clear();
    g_corpses.clear();
    PortSetWolfHappy(g_loadedHappy), g_lastDay = g_loadedDay;
    if (g_haveRecord)
    {
        for (Settler s : g_loadedRecord)
            if (void* a = LookupForm(s.ref))
                if (FormType(a) == kFormType_Character)
                {
                    if (BaseForm(a))
                        s.base = FormID(BaseForm(a));  // the base as loaded: the esp's slot can change between sessions
                    if (BaseIndex(s.base) < 0)  // somebody else: the record is another save's (the review, 21 Dec)
                    {
                        Log("settlers: %08X in the record is no settler (base %08X): left alone", s.ref, s.base);
                        continue;
                    }
                    s.aiTarget = 0, g_settlers.push_back(s);
                }
        for (Corpse c : g_loadedCorpses)  // a body still lying there keeps its base and name (F1)
            if (void* a = LookupForm(c.ref))
                if (FormType(a) == kFormType_Character && BaseForm(a) && !build::IsGone(a) && IsDead(a))
                {
                    c.base = FormID(BaseForm(a));
                    if (BaseIndex(c.base) >= 0)
                        g_corpses.push_back(c);
                }
    }
    // then anyone of a settler base the record doesn't name (no record, or one cut short: the review, 21 Dec)
    {
        const bool had = g_haveRecord;
        std::set<UInt32> known, bases;
        for (const Settler& t : g_settlers)
            known.insert(t.ref), bases.insert(t.base);
        for (const Corpse& t : g_corpses)
            known.insert(t.ref), bases.insert(t.base);
        refs::Walk(refs::kActor, [&](void* f) {
            if (FormType(f) != kFormType_Character || build::IsGone(f))
                return;
            UInt32 b = FormID(BaseForm(f));
            if (BaseIndex(b) < 0)
                return;
            if (had)
            {
                // with a record: only the living, a persistent ref (as every settler is), on a base nobody has
                if (known.count(FormID(f)) || bases.count(b) || IsDead(f) || !RefPersists(f))
                    return;
                Log("settlers: %08X (base %08X) wasn't in the record: taken in", FormID(f), b);
                bases.insert(b);
            }
            if (IsDead(f))  // a body: it keeps the name the save gave its base (F1, F2)
            {
                Corpse c;
                c.ref = FormID(f), c.base = b, c.name = RestoredName(BaseForm(f));
                g_corpses.push_back(c);
                return;
            }
            Settler s;
            s.ref = FormID(f), s.base = b;
            s.name = RestoredName(BaseForm(f));  // the name the save gave the base (F2)
            build::ForEachPlaced([&](void* p) {
                const Rating* r = RateOf(p);
                if (r && r->bed && OwnerOf(p) == BaseForm(f))
                    s.bed = FormID(p);
            });
            g_settlers.push_back(s);
        });
    }
    for (Settler& s : g_settlers)  // its settlement: the record's @home, else where its work, bed or body is
    {
        auto h = g_loadedHomes.find(s.ref);
        s.home = h != g_loadedHomes.end() ? settle::Find(h->second) : -1;
        if (s.home < 0)
            s.home = GuessHome(s);
    }
    g_loadedHomes.clear();
    for (Settler& s : g_settlers)
        DropOldJobs(s);
    // an esp-base settler with no name (a record from before names): the name the save gave its base, else a new one
    // (F3)
    for (Settler& s : g_settlers)
        if (s.name.empty() && BaseIndex(s.base) >= 0)
            if (void* b = LookupForm(s.base))
            {
                s.name = RestoredName(b);
                if (s.name.empty())
                    s.name = PickName(b);
                Log("settlers: %08X (base %08X) is %s (named after the load)", s.ref, s.base, s.name.c_str());
            }
    for (const Settler& s : g_settlers)
        ApplyName(s);
    for (const Corpse& c : g_corpses)
        ApplyName(c.base, c.name);
    ResetNames();
    for (Settler& s : g_settlers)  // a save from before settlers were made persistent
        if (void* a = LookupForm(s.ref))
            if (!IsDead(a))
            {
                Persist(a, true);
                // saved while commanded (ws_command.inc Start's SetRestrained 1, an actor life state the game saves):
                // the command didn't come back with the load, and they stood still for good (the review, 21 Dec)
                if (settle::CondExec(0x005d09c0, a) != 0)  // GetRestrained
                    RunCmd(a, "SetRestrained 0"), Log("settlers: %08X let go (saved while commanded)", s.ref);
                if (LooksAt(a))  // (or while it asked for work; and saves from before 25 Dec, where nothing ended it)
                    RunCmd(a, "StopLook");
            }
    for (UInt32 id : g_loadedMarks)
        if (void* m = LookupForm(id))
            if (BaseForm(m) && FormID(BaseForm(m)) == kXMarker && !build::IsGone(m))
            {
                for (Settler& s : g_settlers)
                    if (void* a = LookupForm(s.ref))
                        if (LinkedRef(a) == m)
                            RunCmd(a, "SetLinkedRef"), s.aiTarget = 0;
                SetRefPersists(m, false), build::DeleteRef(m);
                Log("settlers: the marker %08X of a walk that was saved is deleted", id);
            }
    g_loadedMarks.clear();
    Log("settlers: after load %u settlers, %u bodies (%s)", (unsigned)g_settlers.size(), (unsigned)g_corpses.size(),
        g_haveRecord ? "record" : "found by base");
    g_loadedCorpses.clear();
    g_loadedRecord.clear();
}

// ---------------------------------------------------------------------------------------------------
// Hooks

void OnPieceRemoved(void* ref)
{
    UInt32 id = FormID(ref);
    Unassign(id);
    for (Settler& s : g_settlers)
        if (s.bed == id)
        {
            if (OwnerOf(ref) == LookupForm(s.base))
                SetOwner(ref, nullptr);
            s.bed = 0, s.aiTarget = 0;
            // build calls this before it disables the bed: a new target now, so a sleeper gets up (deleting a New Vegas
            // bed someone was asleep in crashed the game in a test, 10 Dec; whether this is enough once the converted
            // beds are real furniture is still to check)
            UpdateAI(s, true);
        }
}

void OnPiecePlaced(void* ref)
{
    const Rating* r = RateOf(ref);
    if (r && r->bed)
        AssignBeds();
}

bool g_hooked = false;

#ifdef NVWS_TESTBUS
// ---------------------------------------------------------------------------------------------------
// Lab only: the walk-unload check (tools/walk_unload_test.py, SUPPLY_WALK_PLAN.md test 1). No walking code: the test
// sends a settler with the console; these verbs only hold it out of UpdateAI, log where it is, and read or flip its
// base's No Low Level Processing flag.

// TESActorBaseData flags (ACBS) on an NPC_: TESNPC + 0x30 is TESActorBaseData (after TESBoundAnimObject, 0x30), its
// flags at +4 (xNVSE GameForms.h; the record's ACBS flags as settlers_esp.py writes them). 0x200 No Low Level Processing.
const UInt32 kAcbsNoLowLevel = 0x200;
inline UInt32* BaseFlags(void* actor)
{
    void* b = actor ? BaseForm(actor) : nullptr;
    return b && FormType(b) == 0x2A ? (UInt32*)((char*)b + 0x34) : nullptr;
}
// The actor's own runs-in-low byte (MobileObject + 0x87; read by 0x00437bb0). The low and middle-low process lists run
// an unloaded actor's update only while it is set (0x0096b050, 0x0096b470). The engine computes it from the base flag
// (!(flags & 0x200)) only when the ref's base is set (0x00575690) or at ref init (0x0055d760): flipping the base alone
// leaves an existing actor as it was (Opus B, review5 F1).
inline UInt8* RunsLow(void* actor) { return actor ? (UInt8*)((char*)actor + 0x87) : nullptr; }

// ws_settle_lowflag's flips, each base's flags as they were before its first flip. The base isn't reread from the esp
// on a load and the verb marks no change, so a flip would outlive a load: put back on a load, a new game and the main
// menu (review5 F6), unless flipped with `keep` (LAB_CHECKS 15w: the esp's own path, flip, save, load).
std::vector<std::pair<UInt32, UInt32>> g_flipped;  // base id, original flags
bool g_flipKeep = false;
void RestoreFlips(bool load)
{
    if (load && g_flipKeep)
    {
        Log("settlers: lowflag flips kept through this load (%u bases)", (unsigned)g_flipped.size());
        return;
    }
    for (auto& f : g_flipped)
        if (void* b = LookupForm(f.first); b && FormType(b) == 0x2A)
        {
            *(UInt32*)((char*)b + 0x34) = f.second;
            Log("settlers: lowflag base %08X flags back to %08X", f.first, f.second);
        }
    g_flipped.clear(), g_flipKeep = false;
}

// the actor's process level, 0 high .. 3 low (MobileObject + 0x68 the process, its level at + 0x28: xNVSE
// GameProcess.h; logged only, -1 without a process)
inline int ProcessLevel(void* actor)
{
    void* p = actor ? *(void**)((char*)actor + 0x68) : nullptr;
    return p ? (int)*(UInt32*)((char*)p + 0x28) : -1;
}

struct Track
{
    UInt32 ref = 0;
    float start[3] = {0, 0, 0}, last[3] = {0, 0, 0};
    float moved = 0;  // start to now, straight line
    int lines = 0;
} g_track;

void TrackLine(const char* why)
{
    void* a = g_track.ref ? LookupForm(g_track.ref) : nullptr;
    if (!a)
        return;
    float* p = RefPos(a);
    float dx = p[0] - g_track.start[0], dy = p[1] - g_track.start[1];
    g_track.moved = sqrtf(dx * dx + dy * dy);
    float sx = p[0] - g_track.last[0], sy = p[1] - g_track.last[1];
    UInt32* f = BaseFlags(a);
    void* cell = ParentCell(a);
    Log("settlers: track %s %08X at %.0f %.0f %.0f step %.0f moved %.0f cell %08X 3d %d proc %d lowflag %d runslow %d "
        "persists %d hour %.2f days %.3f", why, g_track.ref, p[0], p[1], p[2], sqrtf(sx * sx + sy * sy), g_track.moved,
        cell ? FormID(cell) : 0u, Get3D(a) ? 1 : 0, ProcessLevel(a), f ? ((*f & kAcbsNoLowLevel) ? 1 : 0) : -1,
        *RunsLow(a) ? 1 : 0, RefPersists(a) ? 1 : 0, GameHour(), DaysPassed());
    for (int k = 0; k < 3; ++k)
        g_track.last[k] = p[k];
    ++g_track.lines;
}
#endif

void Tick()
{
#ifdef NVWS_TESTBUS
    ClockGuardTick();
#endif
    if (!g_hooked)
    {
        g_hooked = true;
        build::AddPlacedHook(OnPiecePlaced);
        build::AddRemovedHook(OnPieceRemoved);
        build::AddRemadeHook([](UInt32 was, UInt32 made) {  // a broken stall or guard post repaired: its settler keeps it
            for (Settler& s : g_settlers)
            {
                if (s.bed == was)
                    s.bed = made, s.aiTarget = 0;
                for (UInt32& w : s.work)
                    if (w == was)
                        w = made, s.aiTarget = 0;
            }
        });
    }
    if (g_rebuild)
    {
        g_rebuild = false;
        Rebuild();
        WatchLoadedLinks();  // 44c: before AssignBeds and UpdateAI, which set their own links (watched in UpdateAI)
        AssignBeds();
    }
    DWORD now = GetTickCount();
    static DWORD last = 0;
    if (now - last < 1000)
        return;
    last = now;
#ifdef NVWS_TESTBUS
    if (g_track.ref)
        TrackLine("tick");
#endif
    // the dead and the deleted leave
    for (size_t i = 0; i < g_settlers.size();)
    {
        void* a = LookupForm(g_settlers[i].ref);
        if (!a || (build::FormFlags(a) & build::kFlagDeleted) || IsDead(a))
        {
            Log("settlers: %08X is gone (%s)", g_settlers[i].ref,
                !a ? "no form" : (build::FormFlags(a) & build::kFlagDeleted) ? "deleted" : "dead");
            if (a && !(build::FormFlags(a) & build::kFlagDeleted) && IsDead(a))
                wsdaily::SettlerDied(SiteOf(g_settlers[i]));  // review B11, 20 Dec: F4's HandleActorDeath -20
            ReleaseBed(g_settlers[i]);
            if (a && !(build::FormFlags(a) & build::kFlagDeleted) && BaseIndex(g_settlers[i].base) >= 0)
            {  // its body holds the base (and the name) until it is gone (F1)
                Corpse c;
                c.ref = g_settlers[i].ref, c.base = g_settlers[i].base, c.name = g_settlers[i].name;
                g_corpses.push_back(c);
            }
            g_settlers.erase(g_settlers.begin() + i);
        }
        else
            ++i;
    }
    for (size_t i = 0; i < g_corpses.size();)
    {
        void* a = LookupForm(g_corpses[i].ref);
        if (!a || build::IsGone(a))
        {
            UInt32 b = g_corpses[i].base;
            g_corpses.erase(g_corpses.begin() + i);
            if (!BaseUsed(b))
                SetBaseName(LookupForm(b), kEspSettlerName);
        }
        else
            ++i;
    }
    static DWORD lastBeds = 0;
    if (now - lastBeds > 5000)
        lastBeds = now, AssignBeds();
    if (!settle::LoadSettling())  // 51j: a day's update can place a settler and delete a body
        DayWatch();
    bool anyAway = false;
    for (Settler& s : g_settlers)
    {
        if (g_aiOwnedBy && g_aiOwnedBy(s.ref))  // a provisioner: its own feature keeps it on the road
            continue;
#ifdef NVWS_TESTBUS
        if (Held(s.ref))
            continue;
#endif
        // a script package that ends or fails hands the actor back to its base's own packages: put it back
        void* a = LookupForm(s.ref);
        // 44, the second line: a package target that no longer resolves by its id (freed after a delete that didn't
        // go through build::DeleteRef). Checked by id only: the link may point at freed memory, so it isn't read.
        // 44e: packages held (the player away, or its cell just changed): no stray, below or player-link re-package
        // either (round 49: "strayed 630" and a new package every 5 s for 50 s while the player was in the saloon)
        const nvws::navgate::AIHold hold = HoldFor(s);
        // 44f (review41 N1): held, the second line moves the link only (MoveLinkHeld), the package at the hold's end
        if (a && !IsDead(a) && nvws::benches::TargetLost(s.aiTarget, s.aiPtr, LookupForm(s.aiTarget)))
        {
            const char* why =
                LookupForm(s.aiTarget) ? "its target id is another ref now" : "its target no longer resolves";
            if (hold == nvws::navgate::kAIGo)
                Reanchor(s, a, nullptr, s.aiTarget, why);
            else
                MoveLinkHeld(s, a, s.aiTarget, why);
        }
        anyAway = anyAway || hold == nvws::navgate::kAIHoldAway;
        if (hold != nvws::navgate::kAIGo)
            continue;
        if (a && !IsDead(a))
            UnlinkPlayer(s, a);
        void* tg = s.aiTarget ? LookupForm(s.aiTarget) : nullptr;
        if (page::MenuMode())
            s.aiAt = now;  // a menu stops the game: nobody walks, nobody strays (24 Dec: a package anew every 5 s under one)
        // to bed, there, and not in it: set at a free side, off its height after 2 s, a step short of it (furniture in the
        // way) after 15; the game sets people it doesn't show right into their beds
        float side[3];
        const int at = a && tg && s.aiPkg == kPkgSleep && !page::MenuMode() && Dist(a, tg) < 150.f && !IsDead(a) && !Sleeping(a) && Get3D(a)
                           ? people::Bedside(tg, RefPos(a), side, 200.f, a) : 0;
        if (!at)
            s.bedsideAt = 0, s.bedsideN = !a || Sleeping(a) || s.aiPkg != kPkgSleep ? 0 : s.bedsideN;
        else if (!s.bedsideAt)
            s.bedsideAt = now;
        else if ((int)(now - s.bedsideAt) > (at == 1 || s.bedsideN ? 2000 : 15000))
        {
            Log("settlers: %08X stands at its bed %08X, %.0f from its side and %.0f off its height: set there", s.ref, s.aiTarget,
                std::hypot(RefPos(a)[0] - side[0], RefPos(a)[1] - side[1]), RefPos(a)[2] - side[2]);
            // from the second time across as well: 24 off beside a second bed, it was lifted onto that one's edge again and again
            if (at == 2 || ++s.bedsideN > 1)
                RunCmd(a, "SetPos X %.1f", side[0]), RunCmd(a, "SetPos Y %.1f", side[1]);
            RunCmd(a, "SetPos Z %.1f", side[2]);
            s.bedsideAt = now + 3000;
        }
        // on its way to bed and no nearer for 75 s (three in a doorway wait for one another all night: Base drivein, one
        // night in four, 24 Dec): set at the bed's side, after 45 when the player isn't looking. APPROX(bed-jam)
        if (!a || !tg || s.aiPkg != kPkgSleep || IsDead(a) || Sleeping(a) || !Get3D(a) || settle::Cond(settle::InCombat(), a) != 0)
            s.bedFor = 0;
        else if (s.bedFor != s.aiTarget || Dist(a, tg) < s.bedBest - 40.f || page::MenuMode())
        {
            if (s.bedFor != s.aiTarget || Dist(a, tg) < s.bedBest)
                s.bedBest = Dist(a, tg);
            s.bedFor = s.aiTarget, s.bedBestAt = now;
        }
        else if (s.bedBest < 1500.f && now - s.bedBestAt > (SnapPointInView(RefPos(a)) || SnapPointInView(RefPos(tg)) ? 75000u : 45000u) &&
                 people::Bedside(tg, RefPos(a), side, 2000.f, a))
        {
            Log("settlers: %08X came no nearer than %.0f to its bed %08X: set at its side", s.ref, s.bedBest, s.aiTarget);
            RunCmd(a, "SetPos X %.1f", side[0]), RunCmd(a, "SetPos Y %.1f", side[1]), RunCmd(a, "SetPos Z %.1f", side[2]);
            s.bedFor = 0, s.bedsideAt = 0, ++g_bedJams;
        }
        const float strayAt = s.aiPkg == kPkgShop ? 100.f : s.aiPkg == kPkgAlert ? kAlertRadius + 100.f : nvws::navgate::StrayDist(s.aiPkg == kPkgWork || s.aiPkg == kPkgBedside);  // 51e
        bool stray = a && tg && now - s.aiAt > 5000 && Dist(a, tg) > strayAt;
        // 23 Dec: one on its way is no stray (a package put on again every 5 s starts its path over): judged by how much
        // nearer it came in those 5 s
        if (stray && Dist(a, tg) < s.aiDist - 100.f)
            stray = false, s.aiAt = now, s.aiDist = Dist(a, tg);
        if (stray)
        {
            Log("settlers: %08X strayed %.0f from %08X (over %.0f)", s.ref, Dist(a, tg), s.aiTarget, strayAt);
            const float* at0 = RefPos(a);
            s.stuckN = std::hypot(at0[0] - s.stuckAt[0], at0[1] - s.stuckAt[1]) < 30.f ? s.stuckN + 1 : 1;
            s.stuckAt[0] = at0[0], s.stuckAt[1] = at0[1];
            // half a minute on one spot, and nobody can walk there (a save from before PutOnWayIn has some in a pit, 24 Dec)
            void* home = Anchor(SiteOf(s));
            auto cutOff = [&] {  // (width 0, the engine's second look: only a slit leads out)
                const navbuild::Way w = navbuild::WayTo(a, RefPos(home));
                return w.from == 0xFFFF || (w.radius <= 0.f && Dist(a, home) > 600.f);
            };
            if (s.stuckN >= 6 && home && SameWorld(a, home) && Get3D(a) && !IsDead(a) && settle::Cond(settle::InCombat(), a) == 0 && cutOff())
            {
                s.stuckN = 0;
                const float dx = at0[0] - RefPos(home)[0], dy = at0[1] - RefPos(home)[1], d = std::hypot(dx, dy);
                Log("settlers: %08X stands at %.0f %.0f %.0f, where nobody can walk: taken out", s.ref, at0[0], at0[1], at0[2]);
                if (d > 1.f)
                    PutOnWayIn(a, RefPos(home), dx / d, dy / d);
            }
            // half a minute on one spot with a way open before it (the bell, 24 Dec: once in some 300 walks, and not again from
            // the same spot): set a step along it. APPROX(way-jam)
            else if (s.stuckN >= 6 && SameWorld(a, tg) && Get3D(a) && !IsDead(a) && !Sleeping(a) && settle::Cond(settle::InCombat(), a) == 0)
            {
                const navbuild::Way w = navbuild::WayTo(a, RefPos(tg));
                for (const auto& n : w.at)
                {
                    const float d = std::hypot(n.x - at0[0], n.y - at0[1]);
                    if (!w.found || w.radius <= 0.f || n.door)
                        break;
                    if (d < 40.f)
                        continue;
                    const float k = std::min(1.f, 60.f / d);  // (the line to the way's next corner lies in the map)
                    const float to[3] = {at0[0] + (n.x - at0[0]) * k, at0[1] + (n.y - at0[1]) * k, std::max(at0[2], at0[2] + (n.z - at0[2]) * k) + 5.f};
                    Log("settlers: %08X stood still at %.0f %.0f %.0f: set a step on, at %.0f %.0f", s.ref, at0[0], at0[1], at0[2], to[0], to[1]);
                    RunCmd(a, "SetPos X %.1f", to[0]), RunCmd(a, "SetPos Y %.1f", to[1]), RunCmd(a, "SetPos Z %.1f", to[2]);
                    s.stuckN = 0;
                    break;
                }
            }
        }
        else if (a && tg && Dist(a, tg) <= strayAt)
            s.stuckN = 0;
        // one nearer than that is where its package lets it be, unless it is shut in: a gate's open leaf against a house
        // (24 Dec: a guard stood 582 from its post, behind one, a whole day). Half a minute on one spot, more than its
        // work's own round from its target, and no way to that nor to the workbench: taken out. APPROX(shut-in)
        if (a && tg && !stray && now - s.shutAt >= 5000)
        {
            const float* p = RefPos(a);
            const float d = Dist(a, tg);
            const bool still = !page::MenuMode() && d > nvws::navgate::StrayDist(true) && std::hypot(p[0] - s.shutIn[0], p[1] - s.shutIn[1]) < 30.f;
            s.shutAt = now, s.shutN = still ? s.shutN + 1 : 0, s.shutIn[0] = p[0], s.shutIn[1] = p[1];
            void* home = Anchor(SiteOf(s));
            auto noWay = [&](void* to) {
                const navbuild::Way w = navbuild::WayTo(a, RefPos(to));
#ifdef NVWS_TESTBUS
                Log("settlers: %08X on one spot, %.0f from its target: way to %08X %s, radius %.1f, triangles %u to %u", s.ref, d, FormID(to),
                    w.found ? "found" : "none", w.radius, w.from, w.to);
#endif
                return !w.found;
            };
            if (s.shutN >= 6 && home && SameWorld(a, tg) && SameWorld(a, home) && Get3D(a) && Get3D(home) && !IsDead(a) && !Sleeping(a) &&
                settle::Cond(settle::InCombat(), a) == 0 && noWay(tg) && noWay(home))
            {
                const float dx = p[0] - RefPos(home)[0], dy = p[1] - RefPos(home)[1], l = std::hypot(dx, dy);
                Log("settlers: %08X is shut in at %.0f %.0f %.0f, no way to %08X: taken out", s.ref, p[0], p[1], p[2], s.aiTarget);
                s.shutN = 0;
                if (l > 1.f)
                    PutOnWayIn(a, RefPos(home), dx / l, dy / l);
            }
        }
        UpdateAI(s, stray);
    }
    if (anyAway != g_aiAwayLogged)  // 44e: once per trip
    {
        g_aiAwayLogged = anyAway;
        Log(anyAway ? "settlers: packages held while the player is away from the settlement's worldspace"
                    : "settlers: the player is back: packages resume (after the cell settles)");
    }
}

void OnMsg(NVSEMessage* msg)
{
    if (!msg)
        return;
#ifdef NVWS_TESTBUS
    if (msg->type == kMessage_PreLoadGame || msg->type == kMessage_ExitToMainMenu || msg->type == kMessage_NewGame)
    {
        // test switches end with the game they ran in. 44f (review41 N3): the marker's id is kept for the next gather,
        // which deletes it if the loaded game has it (settlers_test saves with gather on, loads, and gathers again)
        if (g_gatherMarker)
            g_gatherLast = g_gatherMarker;
        g_held.clear(), g_track = Track(), g_gatherAtPlayer = false, g_gatherMarker = 0;
        RestoreFlips(msg->type == kMessage_PreLoadGame);
    }
#endif
    switch (msg->type)
    {
    case kMessage_SaveGame:
        WriteSettlers();
        break;
    case kMessage_PreLoadGame:
        g_aiAwayLogged = false;  // 44e (44f: the window's clock is settle's, restarted by its own PreLoadGame)
        g_settlers.clear();
        g_corpses.clear();
        g_unlinkLogged.clear();
        ResetNames(false);  // every base back to the esp's FULL, so a name found after the load came from that save (F2)
        ReadSettlers();
        break;
    case kMessage_PostLoadGame:
        g_rebuild = true;
        break;
    case kMessage_ExitToMainMenu:
    case kMessage_NewGame:
        g_settlers.clear();
        g_corpses.clear();
        g_unlinkLogged.clear();
        ReadSettlers();
        if (msg->type == kMessage_NewGame)  // (a load gets its names in Rebuild)
            ResetNames();
        g_happy = kStartHappiness, g_lastDay = -1;
        break;
    }
}

#ifdef NVWS_TESTBUS
// ws_navb_dump's targets: where each settler is, its bed and its work
void NavTargets(nvws::navb::World& w)
{
    auto add = [&](const char* kind, UInt32 who, UInt32 ref) {
        void* r = ref ? LookupForm(ref) : nullptr;
        if (r && Get3D(r))  // (one save can hold several settlements: those round the player)
            w.targets.push_back({kind, who, ref, RefPos(r)[0], RefPos(r)[1], RefPos(r)[2]});
    };
    for (const Settler& s : g_settlers)
    {
        add("settler", s.ref, s.ref), add("bed", s.ref, s.bed);
        for (UInt32 id : s.work)
            add("job", s.ref, id);
    }
}
const bool g_navTargets = (navbuild::g_addTargets = NavTargets, true);

void* RefArg(const std::string& tok)
{
    if (tok == "crosshair")
        return build::CrosshairPiece();
    return ResolveRefToken(tok);
}

void Report()
{
    for (const Settler& s : g_settlers)
    {
        void* a = LookupForm(s.ref);
        void* t = s.aiTarget ? LookupForm(s.aiTarget) : nullptr;
        modlab::Out("ws_settle_list: %08X base %08X bed %08X work %08X (%u) target %08X pkg %08X dist %.0f sleeping %d "
                    "sitting %d 3d %d",
                    s.ref, s.base, s.bed, s.work.empty() ? 0u : s.work[0], (unsigned)s.work.size(), s.aiTarget, s.aiPkg,
                    a && t ? Dist(a, t) : -1.f, a ? Sleeping(a) : -1, a ? Sitting(a) : -1, a && Get3D(a) ? 1 : 0);
    }
}

int Verb(const std::vector<std::string>& t, const std::string& line, void* a, DWORD now)
{
    (void)line, (void)a, (void)now;
    const std::string& c = t[0];
    if (c.rfind("ws_settle", 0) != 0)
        return 0;
    if (c == "ws_settle_shelter" && t.size() >= 2)  // REF: run the shelter test on a bed, logging its rays
    {
        void* r = LookupForm((UInt32)strtoul(t[1].c_str(), nullptr, 16));
        if (!r)
            return modlab::Out("ws_settle_shelter: no ref %s", t[1].c_str()), 1;
        g_shelterProbe = true;
        const bool sh = Sheltered(r);
        g_shelterProbe = false;
        const std::vector<float>* bb = BoundsOf(r);
        modlab::Out("ws_settle_shelter %08X: %s (3D %d, bounds %s, cell interior %d)", FormID(r),
                    sh ? "sheltered" : "unsheltered", Get3D(r) ? 1 : 0, bb ? "yes" : "no",
                    ParentCell(r) && ((bool(__thiscall*)(void*))0x00425fd0)(ParentCell(r)) ? 1 : 0);
        modlab::Value("ws_settle_shelter", sh ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_settle_totals")
    {
        std::string h = Header();
        std::replace(h.begin(), h.end(), '\n', ' ');
        modlab::Out("ws_settle_totals: %s", h.c_str());
        modlab::Value("ws_settle_food", g_tot.food);
        modlab::Value("ws_settle_foodidle", g_tot.foodIdle);
        modlab::Value("ws_settle_water", g_tot.water);
        modlab::Value("ws_settle_waterpower", g_tot.waterPower);
        modlab::Value("ws_settle_safety", g_tot.safety);
        modlab::Value("ws_settle_safetyidle", g_tot.safetyIdle);
        modlab::Value("ws_settle_safetypower", g_tot.safetyPower);
        modlab::Value("ws_settle_beds", g_tot.beds);
        modlab::Value("ws_settle_sheltered", g_tot.shelteredBeds);
        modlab::Value("ws_settle_bedsowned", (float)g_tot.bedsOwned);
        modlab::Value("ws_settle_happy", g_tot.happy);
        modlab::Value("ws_settle_pop", (float)g_tot.pop);
        modlab::Value("ws_settle_pieces", (float)g_tot.pieces);
        modlab::Value("ws_settle_rated", (float)g_tot.rated);
        modlab::Value("ws_settle_radio", g_tot.radio);
        modlab::Value("ws_settle_radiopower", g_tot.radioPower);
        modlab::Value("ws_settle_scavenge", g_tot.scavenge);
        modlab::Value("ws_settle_powermade", g_tot.powerMade);
        modlab::Value("ws_settle_powerneeded", g_tot.powerNeeded);
        modlab::Value("ws_settle_target", g_tot.target);
        modlab::Value("ws_settle_happiness", g_happy);
        modlab::Value("ws_settle_unassigned", (float)g_tot.unassigned);
        return 1;
    }
    // ws_settle_happy: happiness, its target, the day counter, the last beacon roll (as values)
    if (c == "ws_settle_happy")
    {
        Recalculate();
        modlab::Out("ws_settle_happy: happiness %.0f target %.1f days %.3f lastday %d updates %d attracted %d roll %.3f "
                    "chance %.3f", g_happy, g_tot.target, DaysPassed(), g_lastDay, g_updates, g_attracted, g_lastRoll,
                    g_lastChance);
        modlab::Value("ws_settle_happiness", g_happy);
        modlab::Value("ws_settle_target", g_tot.target);
        modlab::Value("ws_settle_days", DaysPassed());
        modlab::Value("ws_settle_lastday", (float)g_lastDay);
        modlab::Value("ws_settle_updates", (float)g_updates);
        modlab::Value("ws_settle_attracted", (float)g_attracted);
        modlab::Value("ws_settle_roll", g_lastRoll);
        modlab::Value("ws_settle_chance", g_lastChance);
        return 1;
    }
    // ws_settle_advance N: N days on, as a wait or a sleep moves them: GameHour + 24 N (the engine rolls the calendar
    // over and recomputes GameDaysPassed from it; writing GameDaysPassed itself, or the console's `set`, doesn't last)
    if (c == "ws_settle_advance" && t.size() >= 2)
    {
        void* g = LookupForm(kGlobalGameHour);
        ClockJump();
        if (g)
            *(float*)((char*)g + 0x24) += 24.f * (float)atof(t[1].c_str());
        modlab::Out("ws_settle_advance: hour %.3f, days %.3f", GameHour(), DaysPassed());
        return 1;
    }
    // ws_settle_sethour H: the console's `set gamehour to H` (a lower hour is the next day's, as there), under ClockJump's
    // timescale guard; bt.run sends it for every `con set gamehour`
    if (c == "ws_settle_sethour" && t.size() >= 2)
    {
        void* g = LookupForm(kGlobalGameHour);
        ClockJump();
        const float h = (float)atof(t[1].c_str());
        if (g)
            *(float*)((char*)g + 0x24) = h;
        modlab::Out("ws_settle_sethour: hour %.3f, days %.3f, timescale %.0f held for %u ms", GameHour(), DaysPassed(),
                    Timescale(), (unsigned)kClockGuardMs);
        return 1;
    }
    if (c == "ws_settle_clock")  // read only: the hour, the day count and the timescale (a save's own, after a load)
    {
        modlab::Out("ws_settle_clock: hour %.3f, days %.3f, timescale %.3f", GameHour(), DaysPassed(), Timescale());
        modlab::Value("ws_settle_clock_timescale", Timescale());
        return 1;
    }
    if (c == "ws_settle_sethappy" && t.size() >= 2)  // tests: a known starting happiness
    {
        g_happy = (float)atof(t[1].c_str());
        modlab::Out("ws_settle_sethappy: %.0f", g_happy);
        return 1;
    }
    if (c == "ws_settle_roll" && t.size() >= 2)  // tests: the beacon's die fixed at X (0..1), or -1 random again
    {
        g_forceRoll = (float)atof(t[1].c_str());
        modlab::Out("ws_settle_roll: %.3f", g_forceRoll);
        return 1;
    }
    if (c == "ws_settle_rating" && t.size() >= 2)  // ws_settle_rating REF|BASE: the table's line for it
    {
        void* r = RefArg(t[1]);
        UInt32 low = r && IsPieceRefType(FormType(r)) && BaseForm(r) ? FormID(BaseForm(r)) & 0xFFFFFFu
                                                                            : modlab::Hex(t[1]) & 0xFFFFFFu;
        LoadRatings();
        auto it = g_rate.find(low);
        if (it == g_rate.end())
            modlab::Out("ws_settle_rating %06X: none", low);
        else
        {
            const Rating& q = it->second;
            modlab::Out("ws_settle_rating %06X: food %g water %g safety %g beds %g happy %g work %d power %d bed %d", low,
                        q.food, q.water, q.safety, q.beds, q.happy, (int)q.work, (int)q.power, (int)q.bed);
        }
        modlab::Value("ws_settle_hasrating", it == g_rate.end() ? 0.f : 1.f);
        return 1;
    }
    if (c == "ws_settle_recruit")
    {
        UInt32 id = Recruit();
        modlab::Out("ws_settle_recruit: %08X, put %.0f from the player", id, g_arriveDist);
        modlab::Value("ws_settle_arrive", g_arriveDist);
        modlab::Value("ws_settle_new", (float)(id & 0xFFFFFFu));
        return 1;
    }
    if (c == "ws_settle_assign" && t.size() >= 3)  // ws_settle_assign SETTLER PIECE|crosshair
    {
        void* sr = ResolveRefToken(t[1]);
        Settler* s = sr ? Find(FormID(sr)) : nullptr;
        void* p = RefArg(t[2]);
        std::string why;
        bool ok = s && p && Assign(*s, p, &why);
        if (ok)
            UpdateAI(*s, true);
        modlab::Out("ws_settle_assign: %s%s", ok ? "ok" : "refused", why.empty() ? "" : (": " + why).c_str());
        modlab::Value("ws_settle_ok", ok ? 1.f : 0.f);
        if (s)
            modlab::Value("ws_settle_worknum", (float)s->work.size());
        return 1;
    }
    // ws_settle_placenpc BASE: an actor of BASE placed 600 units from the anchor as PlaceAtMe leaves it (not a settler,
    // not persistent): the cell-reset test's control
    if (c == "ws_settle_placenpc" && t.size() >= 2)
    {
        void* an = AnchorSpot();  // 44f (review41 R1): a place
        float* ap = an ? RefPos(an) : nullptr;
        float z = ap ? ap[2] : 0.f;
        if (ap)
            GroundAt(Player(), ap[0] + 600.f, ap[1], ap[2], &z);
        void* base = LookupForm(modlab::Hex(t[1]));
        void* a = ap && base ? PlaceAt(FormID(base), kFormType_Character, ap[0] + 600.f, ap[1], z + 10.f) : nullptr;
        modlab::Out("ws_settle_placenpc: %08X", a ? FormID(a) : 0);
        return 1;
    }
    // ws_settle_ref REF: is it there, deleted or disabled, dead, persistent (by its id, so a freed form shows as gone)
    if (c == "ws_settle_combat" && t.size() >= 2)  // REF: in combat, would attack the player (fixes_test, 20 Dec)
    {
        void* r = ResolveRefToken(t[1]);
        const double ic = r ? settle::Cond(settle::InCombat(), r) : -1, sa = r ? settle::Cond(settle::ShouldAttack(), r) : -1;
        modlab::Value("ws_settle_incombat", (float)ic);
        modlab::Value("ws_settle_shouldattack", (float)sa);
        void* ct = r && IsActorRef(r) ? ((void*(__thiscall*)(void*))(*(void***)r)[0x10B])(r) : nullptr;  // GetCombatTarget
        modlab::Value("ws_settle_targetplayer", ct && ct == Player() ? 1.f : 0.f);
        modlab::Out("ws_settle_combat %s: in combat %.0f, would attack the player %.0f, target %08X", t[1].c_str(), ic, sa,
                    ct ? FormID(ct) : 0u);
        return 1;
    }
    if (c == "ws_settle_owner" && t.size() >= 2)  // REF: its owner (a bed's: a settler's base, the player's 00000007)
    {
        void* r = ResolveRefToken(t[1]);
        void* o = r ? OwnerOf(r) : nullptr;
        modlab::Out("ws_settle_owner %s: %08X", t[1].c_str(), o ? FormID(o) : 0u);
        modlab::Value("ws_settle_owner", o ? (float)(FormID(o) & 0xFFFFFFu) : 0.f);
        return 1;
    }
    if (c == "ws_settle_ref" && t.size() >= 2)
    {
        void* r = ResolveRefToken(t[1]);  // an id or a harness tag
        UInt32 fl = r ? build::FormFlags(r) : 0;
        modlab::Value("ws_settle_ref_exists", r ? 1.f : 0.f);
        modlab::Value("ws_settle_ref_gone", !r || build::IsGone(r) ? 1.f : 0.f);
        modlab::Value("ws_settle_ref_dead", r && (FormType(r) == kFormType_Character || FormType(r) == kFormType_Creature) && IsDead(r) ? 1.f : 0.f);
        modlab::Value("ws_settle_ref_persist", Persists(r) ? 1.f : 0.f);
        modlab::Out("ws_settle_ref %s: %s flags %08X", t[1].c_str(), r ? "there" : "no form", fl);
        return 1;
    }
    if (c == "ws_settle_sleepat" && t.size() >= 3)  // ws_settle_sleepat SETTLER BASE: place BASE (a New Vegas bed)
    {                                                 // beside the player and make it that settler's bed
        void* sr = ResolveRefToken(t[1]);
        Settler* s = sr ? Find(FormID(sr)) : nullptr;
        void* p = Player();
        void* bed = nullptr;
        if (s && p)
        {
            float* pp = RefPos(p);
            float yaw = RefRot(p)[2], x = pp[0] + sinf(yaw) * 200.f, y = pp[1] + cosf(yaw) * 200.f, z = pp[2];
            GroundAt(p, x, y, pp[2], &z);
            bed = PlaceAt(modlab::Hex(t[2]), kFormType_Reference, x, y, z);
        }
        if (bed)
        {
            MoveStaticRef(bed, RefPos(bed)[0], RefPos(bed)[1], RefPos(bed)[2], 0.f);
            SetRefPersists(bed, true);  // not a piece, so PersistSweep never sees it: kept when its cell unloads (ws_del removes it)
            TakeBed(*s, bed);
            UpdateAI(*s, true);
        }
        modlab::Out("ws_settle_sleepat: %08X", bed ? FormID(bed) : 0u);
        modlab::Value("ws_settle_ok", bed ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_settle_ai")  // re-pick every settler's target now (after a `set gamehour`)
    {
        for (Settler& s : g_settlers)
            UpdateAI(s, true);
        Report();
        return 1;
    }
    if (c == "ws_settle_list")
    {
        Report();
        modlab::Value("ws_settle_count", (float)g_settlers.size());
        return 1;
    }
    // ws_settle_talking: the loaded settlers with a voice line playing now (GetTalkingValue, IsTalking's own test)
    if (c == "ws_settle_talking")
    {
        int n = 0;
        for (const Settler& s : g_settlers)
        {
            void* a = LookupForm(s.ref);
            double v = 0;
            if (!a || !Get3D(a) || !((bool(__cdecl*)(void*, void*, void*, double*))kGetTalking)(a, nullptr, nullptr, &v) || v == 0)
                continue;
            ++n;
            modlab::Out("ws_settle_talking: %08X", s.ref);
        }
        modlab::Value("ws_settle_talking", (float)n);
        return 1;
    }
    // walk-unload check (tools/walk_unload_test.py). ws_settle_hold SETTLER 1|0: UpdateAI leaves it alone (1) or
    // picks its target again (0)
    if (c == "ws_settle_hold" && t.size() >= 3)
    {
        void* sr = ResolveRefToken(t[1]);
        UInt32 id = sr ? FormID(sr) : 0;
        Settler* s = id ? Find(id) : nullptr;
        bool on = atoi(t[2].c_str()) != 0;
        g_held.erase(std::remove(g_held.begin(), g_held.end(), id), g_held.end());
        if (s && on)
            g_held.push_back(id);
        if (s && !on)
            Release(*s);  // look again
        modlab::Out("ws_settle_hold: %08X %s", id, !s ? "not a settler" : on ? "held" : "released");
        modlab::Value("ws_settle_ok", s ? 1.f : 0.f);
        return 1;
    }
    // ws_settle_gather 1|0: with no workbench, idle settlers gather at the player (1; settlers_test) or stand (0, as
    // the release build)
    if (c == "ws_settle_gather" && t.size() >= 2)
    {
        g_gatherAtPlayer = atoi(t[1].c_str()) != 0;
        // 44e: the spot is an XMarker where the player stands now; the last one goes (BeforeGone moves its settlers).
        // 44f (review41 N3): and the one from before a load, if the loaded game has it: an FF id is reused, so only a
        // persistent XMarker at that id (this verb's kind; nothing else here places one) is taken for it
        auto drop = [](UInt32 oid, bool check) {
            void* old = oid ? LookupForm(oid) : nullptr;
            if (!old || build::IsGone(old))
                return;
            if (check && !(BaseForm(old) && FormID(BaseForm(old)) == kXMarker && Persists(old)))
                return;
            build::DeleteRef(old);
            Log("settlers: gather marker %08X deleted%s", oid, check ? " (from before the load)" : "");
        };
        const UInt32 cur = g_gatherMarker, last = g_gatherLast;
        g_gatherMarker = 0, g_gatherLast = 0;  // first: Anchor won't name them while they go
        drop(cur, false);
        if (last != cur)
            drop(last, true);
        if (void* p = g_gatherAtPlayer ? Player() : nullptr)
        {
            const float* pp = RefPos(p);
            if (void* m = PlaceAt(kXMarker, kFormType_Reference, pp[0], pp[1], pp[2]))
            {
                SetRefPersists(m, true);  // as ws_settle_sleepat's bed: kept when its cell detaches
                g_gatherMarker = FormID(m);
                Log("settlers: gather marker %08X placed where the player stands (%.0f %.0f %.0f)", g_gatherMarker,
                    pp[0], pp[1], pp[2]);
            }
            else
                Log("settlers: no gather marker placed: idle settlers gather at the first piece");
        }
        for (Settler& s : g_settlers)
            if (s.aiPkg == kPkgIdle)
                s.aiTarget = 0;  // look again
        modlab::Out("ws_settle_gather: %d", g_gatherAtPlayer ? 1 : 0);
        modlab::Value("ws_settle_gathermarker", (float)(g_gatherMarker & 0xFFFFFF));
        return 1;
    }
    // ws_settle_track SETTLER: a log line a second (NVWorkshop.log, "settlers: track") from here; ws_settle_track off;
    // ws_settle_track: one line now, and its values
    if (c == "ws_settle_track")
    {
        if (t.size() >= 2 && t[1] == "off")
        {
            if (g_track.ref)
                TrackLine("off");
            g_track = Track();
        }
        else if (t.size() >= 2)
        {
            void* sr = ResolveRefToken(t[1]);
            g_track = Track();
            if (sr)
            {
                g_track.ref = FormID(sr);
                for (int k = 0; k < 3; ++k)
                    g_track.start[k] = g_track.last[k] = RefPos(sr)[k];
                TrackLine("start");
            }
        }
        else
            TrackLine("now");
        void* a = g_track.ref ? LookupForm(g_track.ref) : nullptr;
        UInt32* f = a ? BaseFlags(a) : nullptr;
        modlab::Out("ws_settle_track: %08X lines %d moved %.0f", g_track.ref, g_track.lines, g_track.moved);
        modlab::Value("ws_settle_trackx", a ? RefPos(a)[0] : 0.f);
        modlab::Value("ws_settle_tracky", a ? RefPos(a)[1] : 0.f);
        modlab::Value("ws_settle_trackz", a ? RefPos(a)[2] : 0.f);
        modlab::Value("ws_settle_trackmoved", g_track.moved);
        modlab::Value("ws_settle_track3d", a && Get3D(a) ? 1.f : 0.f);
        modlab::Value("ws_settle_trackproc", (float)ProcessLevel(a));
        modlab::Value("ws_settle_tracklow", f ? ((*f & kAcbsNoLowLevel) ? 1.f : 0.f) : -1.f);
        modlab::Value("ws_settle_trackrunslow", a ? (*RunsLow(a) ? 1.f : 0.f) : -1.f);
        modlab::Value("ws_settle_trackpersists", a && RefPersists(a) ? 1.f : 0.f);
        modlab::Value("ws_settle_trackhour", DaysPassed() * 24.f);  // game hours since the start, for per-hour logs
        return 1;
    }
    // ws_settle_lowflag SETTLER [0|1 [keep]]: its base's No Low Level Processing flag (ACBS 0x200) and the settler's
    // own runs-in-low byte (+0x87), read, or set: the base flag and, as the engine would compute it, that one actor's
    // byte (other actors of the base keep theirs). The base goes back on a load, a new game or the main menu; with
    // `keep`, not on a load (the engine then recomputes the byte from the flipped base)
    if (c == "ws_settle_lowflag" && t.size() >= 2)
    {
        void* sr = ResolveRefToken(t[1]);
        UInt32* f = sr ? BaseFlags(sr) : nullptr;
        if (f && t.size() >= 3)
        {
            UInt32 bid = FormID(BaseForm(sr));
            if (std::none_of(g_flipped.begin(), g_flipped.end(), [&](const std::pair<UInt32, UInt32>& p) {
                    return p.first == bid;
                }))
                g_flipped.push_back({bid, *f});
            bool on = atoi(t[2].c_str()) != 0;
            *f = on ? (*f | kAcbsNoLowLevel) : (*f & ~kAcbsNoLowLevel);
            *RunsLow(sr) = on ? 0 : 1;
            if (t.size() >= 4 && t[3] == "keep")
                g_flipKeep = true;
            Log("settlers: lowflag %08X base %08X flags %08X runslow %d%s", FormID(sr), bid, *f, *RunsLow(sr),
                g_flipKeep ? " (kept through loads)" : "");
        }
        modlab::Out("ws_settle_lowflag: %08X base flags %08X runslow %d", sr ? FormID(sr) : 0u, f ? *f : 0u,
                    sr ? (int)*RunsLow(sr) : -1);
        modlab::Value("ws_settle_lowflag", f ? ((*f & kAcbsNoLowLevel) ? 1.f : 0.f) : -1.f);
        modlab::Value("ws_settle_runslow", sr ? (*RunsLow(sr) ? 1.f : 0.f) : -1.f);
        return 1;
    }
    if (c == "ws_settle_who" && t.size() >= 2)  // ws_settle_who SETTLER: one settler's state as values
    {
        void* sr = ResolveRefToken(t[1]);
        Settler* s = sr ? Find(FormID(sr)) : nullptr;
        void* tg = s && s->aiTarget ? LookupForm(s->aiTarget) : nullptr;
        void* bed = s && s->bed ? LookupForm(s->bed) : nullptr;
        void* w = s && !s->work.empty() ? LookupForm(s->work[0]) : nullptr;
        modlab::Value("ws_settle_known", s ? 1.f : 0.f);
        modlab::Value("ws_settle_dist", sr && tg ? Dist(sr, tg) : -1.f);
        modlab::Value("ws_settle_distbed", sr && bed ? Dist(sr, bed) : -1.f);
        modlab::Value("ws_settle_distwork", sr && w ? Dist(sr, w) : -1.f);
        void* spot = AnchorSpot();  // 44f (review41 N8): the player at a fallback site, as through 44d
        modlab::Value("ws_settle_distanchor", sr && spot ? Dist(sr, spot) : -1.f);
        modlab::Value("ws_settle_sleeping", sr ? (float)Sleeping(sr) : -1.f);
        modlab::Value("ws_settle_sitting", sr ? (float)Sitting(sr) : -1.f);
        modlab::Value("ws_settle_bedowned", bed && s && OwnerOf(bed) == LookupForm(s->base) ? 1.f : 0.f);
        modlab::Value("ws_settle_bed", s ? (float)(s->bed & 0xFFFFFFu) : 0.f);
        modlab::Value("ws_settle_target", s ? (float)(s->aiTarget & 0xFFFFFFu) : 0.f);
        modlab::Value("ws_settle_pkg", s ? (float)s->aiPkg : 0.f);
        // 44: the actor's own link (low 24 bits; 0 for none) and the re-anchors so far this session
        // 44c (review35): the link is never read through (it may be freed memory): its id is the one it was set to when
        // the pointer is the one kept for it (or the player's), else -1 and the pointer in ws_settle_linkedptr
        void* ln = sr ? LinkedRef(sr) : nullptr;
        const UInt32 lnID = !ln ? 0 : ln == Player() ? 0x14 : s && s->aiTarget && ln == s->aiPtr ? s->aiTarget : 0xFFFFFFFFu;
        modlab::Value("ws_settle_linked", lnID == 0xFFFFFFFFu ? -1.f : (float)(lnID & 0xFFFFFFu));
        modlab::Value("ws_settle_linkedptr", (float)(uintptr_t)ln);
        modlab::Value("ws_settle_reanchored", (float)g_reanchored);
        modlab::Value("ws_settle_ainum", s ? (float)s->aiN : -1.f);  // packages this module gave it
        modlab::Value("ws_settle_aiowned", sr && g_aiOwnedBy && g_aiOwnedBy(FormID(sr)) ? 1.f : 0.f);  // supply
        modlab::Value("ws_settle_has3d", sr && Get3D(sr) ? 1.f : 0.f);
        modlab::Value("ws_settle_worknum", s ? (float)s->work.size() : 0.f);
        modlab::Value("ws_settle_z", sr ? RefPos(sr)[2] : 0.f);
        modlab::Value("ws_settle_persist", Persists(sr) ? 1.f : 0.f);
        modlab::Value("ws_settle_own", sr && BaseForm(sr) && BaseIndex(FormID(BaseForm(sr))) >= 0 ? 1.f : 0.f);
        modlab::Value("ws_settle_workz", w ? RefPos(w)[2] : 0.f);
        return 1;
    }
    if (c == "ws_settle_clear")  // tests: every settler leaves (disabled, deleted), beds unowned
    {
        int n = (int)g_settlers.size();
        for (Settler& s : g_settlers)
            Dismiss(s);
        g_settlers.clear();
        g_corpses.clear();  // (their bodies go with the sweep below)
        ResetNames();
        // and any settler-base actor a crashed run left behind
        refs::Walk(refs::kActor, [&](void* f) {
            if (FormType(f) != kFormType_Character || BaseIndex(FormID(BaseForm(f))) < 0 || build::IsGone(f))
                return;
            links::BeforeGone(f);  // 44b
            Persist(f, false);
            DropRef(f);
            ++n;
        });
        build::ForEachPlaced([](void* p) {
            const Rating* r = RateOf(p);
            if (r && r->bed && OwnerOf(p))
                SetOwner(p, nullptr);
        });
        g_happy = kStartHappiness, g_forceRoll = -1.f, g_updates = g_attracted = 0;
        modlab::Out("ws_settle_clear: %d", n);
        return 1;
    }
    return 0;
}

bool Value(void* a, const std::string& prop, float& v)
{
    (void)a;
    if (prop.rfind("ws_settle", 0) != 0)
        return false;
    if (prop == "ws_settle_pop")
        v = (float)g_settlers.size();
    else if (prop == "ws_settle_food")
        Recalculate(), v = g_tot.food;
    else if (prop == "ws_settle_hour")  // the game hour (tests: daylight without setting the clock back a day)
        v = GameHour();
    else
        return false;
    return true;
}
#endif
}  // namespace settlers
