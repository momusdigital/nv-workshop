// ws_use.inc: the pieces the player uses by hand (23 Dec, the creator: "the water pumps in the ground aren't something
// you can interact with"). Included after ws_page.inc, inside nvworkshop.cpp's anonymous namespace.
//
// tools/use_esp.py makes them New Vegas activators (their prompts and sounds are the game's) and lists them in
// Data\NVWorkshop\use.txt; without that file nothing here runs. The player's activations come from ws_menu.inc's hook on
// TESObjectREFR::Activate, through trade::OnActivate.
//
// - crop (F4's FLOR): picked, one item (stores.txt's @produce, the workbench's own harvest). F4's WorkshopObjectScript:
//   OnActivate writes the time (wo 392-394), HandleWorkshopReset makes it ripe again a day later if a settler works it
//   (floraResetHarvestDays 1), a newly built plant starts picked (HandleCreation), a damaged one is picked
//   (HandleDestruction). A picked plant is SetDestroyed, New Vegas's way to take a prompt away (its own plants'), and is
//   kept with its day in <save>.nvws ("use"). F4 looks when the player comes into the settlement, and a new plant has no harvest
//   time yet, so it is ripe at the next visit (Arrived). APPROX(ripe-check): ours looks every 2 s as well, so a plant a
//   day old is ripe for a player who never left.
// - pump: New Vegas's purified water on the record; the game does it. A damaged one is refused, as everything here.
// - bell (F4's WorkshopSummonedByBell): the settlement's settlers come to it for half a game hour, then go back.
//   Each rolls how near it comes, as F4's (WorkshopBellDistance: within 500, 300 or 150). APPROX(bell-crowd): the New
//   Vegas packages used are within 512, 256 and 64. One put into command mode leaves the call.
// - radio: E turns it on and off. New Vegas keeps that in the mesh's open state (TESObjectACTI::Activate 0x5113f0), which
//   F4's meshes don't have, so it is kept here. jukebox: only with power, on when the power comes (a receiver's switch,
//   power.txt sw 2), F4's. The game turns a set off with its cell; Tick turns it on again.
namespace items
{
void Lend(void* station);  // ws_items.inc: the workbench's goods at hand while the crafting menu is up
}
namespace use
{
enum Kind { kNone, kCrop, kPump, kBell, kRadio, kJukebox, kSwitch, kStation };
std::map<UInt32, Kind> g_kind;   // piece base (24 bits) -> what it is
bool g_loaded = false;
std::map<UInt32, float> g_picked;  // plant -> the day it was picked (GameDaysPassed)
std::set<UInt32> g_new;            // of those, the ones never harvested: ripe when the player next comes here
std::map<UInt32, int> g_near;      // settlers called by the bell -> WorkshopBellDistance; -1: left the call
std::set<UInt32> g_radioOn;        // the radios turned on
UInt32 g_bell = 0;                 // the bell rung last
int g_bellSite = -1;
float g_bellUntil = 0;             // game day its call ends
int g_picks = 0, g_ripened = 0, g_rings = 0;  // tests
const float kRegrowDays = 1.f;            // floraResetHarvestDays
const float kBellDays = 0.5f / 24.f;      // WorkshopSummonedByBell's timer, half a game hour
const UInt32 kPickSound = 0x00178878;     // OBJPickPlant
const UInt32 kSwitchSound = 0x00036C2A;   // the radios' own

void LoadTable()
{
    if (g_loaded)
        return;
    g_loaded = true;
    std::vector<std::string> lines;
    if (!menu::ReadLines(g_dir + "Data\\NVWorkshop\\use.txt", lines))
    {
        Log("use: no use.txt (tools/use_esp.py): crops, pumps, bells and radios are for looks");
        return;
    }
    static const std::map<std::string, Kind> names = {{"crop", kCrop}, {"pump", kPump}, {"bell", kBell},
                                                      {"radio", kRadio}, {"jukebox", kJukebox}, {"switch", kSwitch},
                                                      {"station", kStation}, {"bench", kStation}};
    for (const std::string& l : lines)
    {
        unsigned id;
        char k[16];
        if (sscanf(l.c_str(), "%x %15s", &id, k) == 2 && names.count(k))
            g_kind[id & 0xFFFFFFu] = names.at(k);
    }
    Log("use: %u pieces are used by hand", (unsigned)g_kind.size());
}

Kind KindOf(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    if (!b || !build::IsPieceBase(b))
        return kNone;
    LoadTable();
    auto it = g_kind.find(FormID(b) & 0xFFFFFFu);
    return it == g_kind.end() ? kNone : it->second;
}

// a radio set (an ACTI with a station, RNAM) on or off, what its own activation calls; SetBroadcastState is for stations
const UInt32 kSetRadio = 0x008325b0;    // __cdecl (ref, on)
const UInt32 kRadioRecord = 0x00832930;  // __cdecl (ref): its receiver, or null; +1C on
// Radio New Vegas's transmitter is off until the story turns it on, and a set tuned to it is silent (CreateRadioStationState
// 0x832cb0 finds no station): until then the sets play Mojave Music Radio. The station is the base's (TESObjectACTI, RNAM).
void Tune(void* base)
{
    const UInt32 kRNV = 0x0014DF02, kRNVTransmitter = 0x0014DF03, kMojave = 0x0016B46F;
    void* tx = LookupForm(kRNVTransmitter);
    void *rnv = LookupForm(kRNV), *mojave = LookupForm(kMojave);
    if (!tx || !rnv || !mojave)
        return;
    static std::map<UInt32, void**> field;  // where each base keeps it, found once by its value (a TACT is nothing else's there)
    void**& f = field[FormID(base)];
    for (int off = 0x60; !f && off < 0x90; off += 4)  // sizeof(TESObjectACTI) 144
        if (*(void**)((char*)base + off) == rnv)
            f = (void**)((char*)base + off);
    if (f)  // (none: a set that was tuned to Mojave Music to begin with)
        *f = build::FormFlags(tx) & 0x800 ? mojave : rnv;
}
void SetRadio(void* ref, bool on)
{
    if (on)
        Tune(BaseForm(ref));
    ((void(__cdecl*)(void*, bool))kSetRadio)(ref, on);
    static std::map<UInt32, bool> last;  // a set that can't play is asked again every 2 s: said once
    if (auto it = last.find(FormID(ref)); it == last.end() || it->second != on)
        Log("use: %08X %s", FormID(ref), on ? "turned on" : "turned off");
    last[FormID(ref)] = on;
}
bool Playing(void* ref)
{
    char* rec = ((char*(__cdecl*)(void*))kRadioRecord)(ref);
    return rec && rec[0x1c] != 0;
}

void Pick(void* ref, float day)
{
    g_picked[FormID(ref)] = day;
    RunCmd(ref, "SetDestroyed 1");
}

// a settler has it as its job (F4's IsActorAssigned)
bool Worked(UInt32 id)
{
    for (const settlers::Settler& s : settlers::g_settlers)
        if (std::find(s.work.begin(), s.work.end(), id) != s.work.end())
            return true;
    return false;
}

void Ring(void* bell)
{
    g_bell = FormID(bell);
    g_bellSite = settle::Current();
    g_bellUntil = settlers::DaysPassed() + kBellDays;
    g_near.clear();
    ++g_rings;
    Log("use: bell %08X rung at settlement %d", g_bell, g_bellSite);
}

// the bell a settler is called to now, or 0 (settlers::UpdateAI asks first)
UInt32 CalledTo(int site, UInt32 settler, UInt32* pkg)
{
    if (!g_bell || site != g_bellSite)
        return 0;
    auto n = g_near.find(settler);
    if (n == g_near.end())
        n = g_near.emplace(settler, std::min(2, (int)(settlers::Rand01() * 3.f))).first;
    if (n->second < 0)
        return 0;
    *pkg = n->second == 0 ? settlers::kPkgIdle : n->second == 1 ? settlers::kPkgBedside : settlers::kPkgPost;
    void* b = LookupForm(g_bell);
    if (!b || KindOf(b) != kBell || build::IsGone(b) || settlers::DaysPassed() >= g_bellUntil)
    {
        g_bell = 0;
        return 0;
    }
    return g_bell;
}

// New Vegas's own workbench, campfires and reloading bench (FalloutNV.esm's activators whose script runs ShowRecipeMenu)
bool GameStation(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    for (UInt32 id : {0x00075005u, 0x0013E3FAu, 0x0013E3FCu, 0x0013E3FDu, 0x0013E3FEu, 0x0015361Fu})
        if (b && FormID(b) == id)
            return true;
    return false;
}

// the player used it: true when nothing is left for the game to do
bool OnActivate(void* ref)
{
    if (!g_hold.active && !build::g_mode && GameStation(ref))
    {
        items::Lend(ref);  // one inside an owned settlement: the workbench's goods are at hand there too
        return false;
    }
    const Kind k = ref && !g_hold.active && !build::g_mode ? KindOf(ref) : kNone;
    if (k == kNone)
        return false;
    const UInt32 id = FormID(ref);
    if (wsdaily::g_damage.count(id))
    {
        clutter::HudMessage(k == kCrop ? "Damaged: there is nothing to pick." : "Damaged: repair it in build mode.", false, 2.f);
        return true;
    }
    if (k == kCrop)
    {
        if (g_picked.count(id))
            return true;
        stores::Load();
        auto it = stores::g_t.produce.find(FormID(BaseForm(ref)) & 0xFFFFFFu);
        if (it == stores::g_t.produce.end())
            return true;
        RunCmd(Player(), "AddItem %08X 1", it->second);
        RunCmd(ref, "PlaySound %08X", kPickSound);
        Pick(ref, settlers::DaysPassed());
        ++g_picks;
        // F4's WorkshopObjectScript::OnActivate: a piece that can't produce has the player say why (PlayerComment); of those
        // the player can use, a crop is the one that needs a settler. APPROX(comment): a line on the HUD, no voice
        if (!Worked(id))
            clutter::HudMessage("No settler works this plant: it won't grow back.", false, 3.f);
        Log("use: %08X picked: %08X", id, it->second);
        return true;
    }
    if (k == kRadio)
    {
        if (!g_radioOn.erase(id))
            g_radioOn.insert(id);
        SetRadio(ref, g_radioOn.count(id) != 0);
        RunCmd(ref, "PlaySound %08X", kSwitchSound);
        return true;
    }
    if (k == kBell)
        Ring(ref);  // and the game plays its sound
    if (k == kStation)
        items::Lend(ref);  // and the game opens its crafting menu
    if (k == kSwitch)  // a generator, a switched pylon, the breaker box (F4: WorkshopSwitchActivatorKeyword)
    {
        const bool on = power::g_off.count(id) != 0;
        power::SetSwitch(ref, on);
        RunCmd(ref, "PlaySound %08X", kSwitchSound);
        clutter::HudMessage(on ? "Switched on." : "Switched off.", false, 1.5f);
        return true;
    }
    if (k == kJukebox)
    {
        auto p = power::g_powered.find(id);
        const bool off = power::g_off.count(id) != 0;
        if (off || (p != power::g_powered.end() && p->second))
            power::SetSwitch(ref, off);  // Tick tells the music
        else
            clutter::HudMessage("It has no power.", false, 2.f);
        return true;
    }
    return false;
}

void Built(void* ref)
{
    if (KindOf(ref) == kCrop)
        Pick(ref, settlers::DaysPassed()), g_new.insert(FormID(ref));  // HandleCreation: SetHarvested(True)
}

// the player came into settlement i (ResetWorkshop: HandleWorkshopReset, wo 778-786): Tick shows it once it is loaded
void Arrived(int site)
{
    for (auto it = g_new.begin(); it != g_new.end();)
    {
        void* r = LookupForm(*it);
        if (r && KindOf(r) == kCrop && settlers::SiteOfRef(r) == site && Worked(*it))
            g_picked[*it] = 0.f, it = g_new.erase(it);
        else
            ++it;
    }
}

void Deleted(UInt32 id)
{
    g_picked.erase(id), g_new.erase(id);
    g_radioOn.erase(id);
    if (g_bell == id)
        g_bell = 0;
}

void Tick()
{
    static bool hooked = false;
    if (!hooked)
        hooked = true, build::AddBuiltHook(Built), build::AddDeletedHook(Deleted);
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    if (now - last < 2000 || settlers::g_rebuild)
        return;
    last = now;
    LoadTable();
    if (g_kind.empty())
        return;
    const float day = settlers::DaysPassed();
    for (auto it = g_picked.begin(); it != g_picked.end();)
    {
        void* r = LookupForm(it->first);
        if (r && KindOf(r) != kCrop)  // another ref's id now
        {
            it = g_picked.erase(it);
            continue;
        }
        if (r && Get3D(r) && day >= it->second + kRegrowDays && Worked(it->first) && !wsdaily::g_damage.count(it->first))
        {
            RunCmd(r, "SetDestroyed 0");
            ++g_ripened;
            Log("use: %08X is ripe again", it->first);
            g_new.erase(it->first);
            it = g_picked.erase(it);
            continue;
        }
        ++it;
    }
    auto keep = [](UInt32 id, Kind kind, bool on) {
        void* r = LookupForm(id);
        if (!r || KindOf(r) != kind || !Get3D(r))
            return;
        on = on && !wsdaily::g_damage.count(id);
        if (Playing(r) != on)
            SetRadio(r, on);
    };
    for (const auto& kv : power::g_powered)
        keep(kv.first, kJukebox, kv.second);
    for (UInt32 id : g_radioOn)
        keep(id, kRadio, true);
}

// the save's section "use": a line per picked plant, "ref day" (and "ref -2" when it was never harvested), and per
// radio that is on, "ref -1"
void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_SaveGame)
    {
        auto f = savefile::Begin("use");
        for (const auto& kv : g_picked)
            f.Put("%08X %.4f\n", kv.first, kv.second);
        for (UInt32 id : g_new)
            f.Put("%08X -2\n", id);
        for (UInt32 id : g_radioOn)
            f.Put("%08X -1\n", id);
        return;
    }
    if (msg->type != kMessage_PreLoadGame && msg->type != kMessage_NewGame && msg->type != kMessage_ExitToMainMenu)
        return;
    g_picked.clear(), g_new.clear(), g_radioOn.clear(), g_bell = 0;
    auto f = savefile::Get("use");
    char line[64];
    unsigned id;
    float day;
    while (f.Line(line, sizeof line))
        if (sscanf(line, "%x %f", &id, &day) != 2)
            continue;
        else if (day < -1.5f)
            g_new.insert(id);
        else if (day < 0)
            g_radioOn.insert(id);
        else
            g_picked[id] = day;
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)
{
    if (t[0] == "ws_use")  // the counts, and what the piece given is
    {
        void* r = t.size() > 1 ? ResolveRefToken(t[1]) : nullptr;
        modlab::Out("ws_use: kind %d, picked %d of %u, %d picks, %d ripened, bell %08X", (int)KindOf(r),
                    r && g_picked.count(FormID(r)) ? 1 : 0, (unsigned)g_picked.size(), g_picks, g_ripened, g_bell);
        modlab::Value("ws_use_kind", (float)KindOf(r));
        modlab::Value("ws_use_picked", r && g_picked.count(FormID(r)) ? 1.f : 0.f);
        modlab::Value("ws_use_picks", (float)g_picks);
        modlab::Value("ws_use_ripened", (float)g_ripened);
        modlab::Value("ws_use_bell", g_bell ? 1.f : 0.f);
        modlab::Value("ws_use_playing", r && Playing(r) ? 1.f : 0.f);
        modlab::Value("ws_use_sound", r && power::g_sounds.count(FormID(r)) ? 1.f : 0.f);
        void* snd = r && power::g_sounds.count(FormID(r)) ? LookupForm(power::g_sounds[FormID(r)]) : nullptr;
        modlab::Value("ws_use_heard", snd && power::Plays(snd) ? 1.f : 0.f);
        return 1;
    }
    if (t[0] == "ws_use_age" && t.size() > 1)  // ws_use_age DAYS: the picked plants were picked that much earlier
    {
        for (auto& kv : g_picked)
            kv.second -= (float)atof(t[1].c_str());
        return 1;
    }
    if (t[0] == "ws_use_bellend")  // half a game hour is over
    {
        g_bellUntil = 0;
        return 1;
    }
    return 0;
}
#endif
}  // namespace use

// (power::HandUsed, settlers::CalledTo and trade::PieceUsed: ws_devices.inc, which asks both)
void settlers::LeaveBell(UInt32 settler) { use::g_near[settler] = -1; }
void wsdaily::CropsOnArrival(int site) { use::Arrived(site); }
