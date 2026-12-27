// ws_daily.inc: the settlement's daily update, assignment and greeting values, run by the exact port of Fallout 4's
// WorkshopScript / WorkshopParentScript (lanes/port/settlement_math.h, 30/30 daily cases) instead of ws_settlers.inc's
// approximations. The mapping itself is in ws_daily_map.h (no engine types; lanes/port/daily_adapter_test.cpp runs it
// on the daily cases). Included after ws_settlers.inc, inside nvworkshop.cpp's anonymous namespace.
//
// What runs here:
// - Several settlements (MULTI_DAILY.md): one Site per settlement (ws_daily_map.h; index = settle:: index, F4's
//   WorkshopID). The selected site's state lives in the globals below (g_carry, g_visit, the report) and in
//   settlers::g_happy, g_tot and g_site; Use(i) swaps a site in, At is a guard that puts the previous one back, and Rest
//   selects the one the HUD and the test values show (the settlement the player is in, else Wolfhorn; ws_daily_site
//   picks another). Each settlement updates on its own timer, staggered as F4's: index i at 12 h x i / N after the
//   day boundary, ascending, one at a time (ws_daily_map.h PassPlan; Wolfhorn, index 0, at the boundary as before).
//   Each update runs through supply_math.h's Day: the linked population, the transfer from linked workbenches and the
//   population repair's heal. A settlement with no workbench container (HasContainer: Wolfhorn and every claimed
//   settlement whose workbench stands have one; an unclaimed one, or one whose bench isn't placed yet, has none;
//   BENCHES.md D7) stops after the attract roll, as F4's ws 485-490: no production, income, repair or attack.
//   F4's current workshop is one sticky index (g_current), set by an arrival at any settlement (owned or
//   not, wp 673-680) or workshop mode there.
// - The day boundary: ws_settlers.inc's DayWatch (GameDaysPassed's whole part went up, up to 7 a time) calls
//   PortDayWatch, which runs each due settlement's RunDay: DailyUpdate(bRealUpdate = true) on it as Recalculate sums it.
//   It covers the beacon's attract roll (with F4's cap: 10 + the player's Charisma), production and consumption,
//   happiness and the happiness modifier, the target, missing food, water, beds and safety, surplus food and water into
//   the workbench's stores, scrap, damage repair, and the attack chance. A recruit is placed by settlers::Recruit and
//   then auto-assigned as F4's CreateActor does (TryToAutoAssignActor, with the 20% guard preference roll).
// - The menu's target: TargetOf is now PortTarget, the refresh F4 runs on workshop close, on a copy.
// - Workshop mode closing (build::g_mode goes off): as settlement_math.h's header says: ActionExitWorkshopMode (food,
//   safety, then beds), then the ratings again (Recalculate), then RefreshAfterWorkshopMode (missing beds).
// - Assigning a work piece (crops, guard posts): ActionAssign, so a crop also pulls in the unworked crops under F4's
//   6-food cap (WorkshopRatings maxProductionPerNPC) in list order. Beds: TryToAssignBeds (each bedless settler in
//   order takes the first free bed in list order), at the plugin's own moments (arrival, a bed placed, every 5 s).
// - The greeting values (settler_dialogue_vars.h, greeting_quest_PLAN.md section 4) on every settler after each of
//   those: Variable05 role, Variable06 happiness, Variable08 shortage, Variable09 event, and the rank in
//   NVWSSettlerFaction (the settlement id). Written by console command (SetAV, SetFactionRank), only when they change.
// - The values F4 keeps on the workbench that the plugin had nowhere to keep (Carry: modifier, days since the last
//   attack, damage, stores, missing counts) and each settler's arrival go in <save>.nvws ("daily") next to the save.
//   A save without it (or a version 1 one) starts them at F4's defaults (0) and its settlers as long arrived.
// - A settler's first day (Variable09 3) lasts until the first daily update after it arrived: arrivals are counted in
//   its home site's daily updates (UpdatesOf; g_updates at Wolfhorn), so a catch-up of several days in one tick, or an
//   update that runs a moment after the day boundary, still ends it.
// - Past kMaxAssignObjects (256) pieces the assignment can touch (NeedsAssign: happiness items and beacons don't
//   count), the port can't run: beds fall back to the old pass (each bedless settler takes the nearest free bed), a
//   work piece assigned from the menu is assigned alone, closing workshop mode assigns beds only, and a HUD line says
//   so once.
// - Dice: ws_settle_roll forces only the beacon's attract roll; the guard, brahmin and attack dice come from the
//   generator (ws_daily_dice, with the test bus, forces those; ws_daily_brahminroll the brahmin roll alone).
// - A recruit the plugin can't place (Recruit returns 0): the day is run again without it (attract roll 1e9), so that
//   day's consumption, stores and missing counts are for the settlers that are there.
// - Attacks (WorkshopParentScript TriggerAttack / ResolveAttack): when the daily update's attack roll hits, the strength
//   gets its RandomInt(-s/2, s/2) (wp 1631). With the player away (not in the settlement's exterior cell or one of its
//   8 neighbours, same worldspace), ResolveAttack runs at once on the settlement as it stands: defense, attack and
//   defense rolls, damage, the damage ratings, the cut to the ratings, DamageCurrent, theft from the stores, days
//   since the attack 0, and the greeting's attack event (won or lost, for 3 days). The cut is taken off the ratings in
//   every daily update until the player comes near; then SpreadDamageOnLoad puts the damage on the pieces that count,
//   in placement order (a piece counts rating - damage from then on, in Recalculate through PortDamageTotals), and
//   says how many settlers it wounds. A HUD line reports the attack then.
// - With the player near: a live attack (ws_attack.inc), as F4's attack quest; the fight decides, and a player who
//   leaves mid-fight gets ResolveAway at the full strength.
//
// Not covered (left as it was, or not in the plugin yet):
// - Attack strength: DailyUpdate's AttackStrength, then the attack quest's own roll (QuestStrength, was 116-123) with the
//   script's default randomAttackStrengthMin 0.7; a quest's own value is quest data, not read. The test verb
//   ws_daily_attack S takes S as the final strength (no roll), as before.
// - Attacks with the player near: a live fight, ws_attack.inc. Wounded settlers are a count only; in F4 too they work on:
//   WorkshopWoundedPackage 00038C0F asks for WorkshopActorWounded 1 and 0 at once, so it never runs. Damage has no look: a damaged piece looks as before.
// - Repair, as F4's Workshop::RequestRepairItem (ws_daily_map.h, RepairCost): in build mode, a damaged piece under the
//   crosshair shows "R) Repair" with its cost, 0.1 of its costs.txt recipe and at least 1 of each component, from the
//   workbench's crate. R pays and the piece is whole again (or a message lists what is short). A piece with no recipe
//   or an empty one repairs free (APPROX(no-recipe), B's review4 F2): F4 has no such piece (every workshop piece has a
//   COBJ), so its RequestRepairItem (0x1402139a0) never meets one; refusing would leave a generator dead for good once
//   the settlers' mending stalls (F3 in the same review). R is also clutter's scrap key:
//   a damaged piece under the build crosshair takes it (clutter::g_yield), so a plant behind the piece can't be
//   scrapped by mistake. A damaged generator gives its grid nothing until it is whole (power::MadeNow); its Power
//   rating stays the port's remainder.
// - Mending (RepairDamageToResource, ws 764-830): the spread's damage comes back as the damage ratings
//   (ws_daily_map.h Spread). Each daily update lowers them by max(1, ceil(settlers x 0.2 x 5 x productivity)) and, once
//   Wolfhorn is F4's current workshop (the player has been there or opened its workshop mode; sticky, in the sidecar),
//   the same amount mends the damaged pieces in placement order (Mend), the player there or away (ws 813). A piece is
//   whole when its damage reaches 0; a generator is whole, so its grid has its power again.
//   Every arrival runs ResetWorkshop's damage pass (Spread, wp 673-680, 1825-1948): damaged pieces are trimmed to the
//   ratings, then the ratings are zeroed and come back only through pieces made whole or destroyed. As in F4, an
//   arrival with the pieces and ratings in step stops the mending until an attack or a paid repair (B's review4 F3).
//   APPROX(mend-order): F4 mends before CheckForAttack (ws 503, 505); the port decides the attack inside the day, so
//   the attack sees the ratings from before the mend.
// - Brahmin (BRAHMIN.md): a site's living brahmin (ws_brahmin.inc; Site::brahmin, the sidecar's @brahmin lines) are
//   the port's brahmin (the recruit's 20% roll, the food bonus, fertilizer); brahminAdded places one beside the day's
//   recruit. Fertilizer stays a Carry count (no fertilizer item in New Vegas; the lanes' ruling, 10 Dec).
//   APPROX(brahmin-beds): no bed for a brahmin (ws_brahmin.inc). Robots and caravans: none, so they map to 0.
//   Vendor income is the port's (ws 733-748, with the linked population): vendorIncome is the settlement's stores'
//   rating (trade::StoreRating), and the caps go into the workbench through trade::Paid.
// - The stores are real food, water and scrap items in each site's crate (ws_stores.inc, since stores_real: In before
//   the day, Out after it, in F4's order); the Carry keeps the port's counts beside them. Without stores.txt the day
//   stays in the counts, written as owed (review11 F1).
// - Shelter: settlers::Sheltered, Fallout 4's CheckBed (19 Dec; it replaced APPROX(shelter)). APPROX(purifier-work): purifiers still take a worker (assigned the
//   old way; F4's port leaves them alone). APPROX(object-order): placement order stands for F4's object list order.
// - Caps: the workbench's real Caps001 are the only caps (the daily update's vendor income goes into it through
//   trade::Paid,
//   trade::StealCaps takes the theft from it; review7 V3, V4). The port's storedCaps ledger is held at 0 here, so its
//   own theft line takes nothing, and an attackers-win takes ceil(caps x damage / 100) of the bench's caps through
//   StealCaps (wp 1681-1689: every attackers-win, also with no new damage; damage is wp 1664's). The @carry field stays
//   for the format and is written as 0.
// - Food, water and scrap (STORES_REAL): the workbench crate holds them as items (ws_stores.inc). The port stays on
//   counts: stores::In reads the crate into the Carry before each port call, stores::Out applies the day's change in
//   F4's order (the linked transfer, consumption, production) and stores::Stolen an attack's theft after the income.
//   The sidecar writes no counts (version 7); a version 6 save's counts are owed to the crate, paid in once.
// - Bed and assignment timing: F4 assigns beds on arrival and when workshop mode closes; the plugin also does it when
//   a bed is placed and every 5 s (the choice is now F4's; the moments are the plugin's).
namespace trade  // ws_trade.inc (phase 3): a settlement's stores and income
{
float StoreRating(int site);
void Paid(int site, int caps, float rating, int pop, float linkedRaw, float productivity);
}  // namespace trade
namespace supply  // ws_supply.inc (phase 3): the network (index = settlement), and a heal from the daily repair
{
const ::nvws::supply::Network& Net();
UInt32 SlotSettler(int slot);
void Wound(UInt32 settler, bool wounded);
}  // namespace supply
namespace stores  // ws_stores.inc (STORES_REAL): the workbench crate's real food, water and scrap
{
void In(int site, nvws::daily::Carry& c);
void Out(int site, const nvws::daily::Carry& before, const nvws::daily::Carry& after,
         const nvws::settlement::DailyResult& o, const nvws::supply::TransferContext& moved);
void Stolen(int site, const nvws::settlement::AttackResult& o);
void PayOwed();
void Counts(int site, int& food, int& water, int& scrap);
bool Ready();
}  // namespace stores

namespace wsdaily
{
using nvws::settlement::AssignState;
using nvws::settlement::DailyResult;
using nvws::settlement::DailyRolls;
using nvws::settlement::SettlementState;

const UInt32 kSettlerFaction = 0xFE00F200;  // NVWSSettlerFaction (tools/settlers_esp.py FACT 0xF200)
const UInt8 kFormTypeFaction = 0x08;
const bool kFounder = true;  // plan section 4: the player founded or first claimed it (Wolfhorn Ranch is built by the
                             // player)

nvws::daily::Carry g_carry;
std::map<UInt32, float> g_arrive;  // settler ref -> its site's UpdatesOf when it arrived (daily updates run)
int g_updates = 0;                 // real daily updates run in this game (saved)
float g_forceDice = -1.f;          // tests: >= 0 replaces the non-beacon dice (ws_daily_dice)
int g_forceBrahminRoll = -1;       // tests: >= 0 replaces the brahmin roll alone (ws_daily_brahminroll)
int g_lastFoodActual = -1;         // tests: the last daily update's FoodActual (ws 552: with the brahmin bonus)
int g_changes = 0;                 // owners Apply changed (a bed or a work list)
bool g_overLimit = false;          // the HUD line about kMaxAssignObjects was shown
bool g_fillOld = false;            // after a load: settlers not in the record arrived long ago
bool g_wasMode = false;
int g_closes = 0;
struct Written
{
    int role, happiness, shortage, event, rank, attacker, since;
};
std::map<UInt32, Written> g_written;  // what was last put on each settler

struct Damage
{
    float d[4];  // food, water, safety, power the spread put on this piece
};
std::map<UInt32, Damage> g_damage;  // damaged pieces (form id); saved
int g_attacks = 0, g_stubs = 0, g_spreads = 0, g_lastStrength = -1, g_repairs = 0, g_repairRefused = 0;  // tests
int g_mends = 0, g_mended = 0;  // tests: daily updates that mended pieces, pieces made whole by mending
int g_destroyed = 0, g_revived = 0;  // tests: turrets destroyed (dead), resurrected when whole again
int g_arrivals = 0, g_repairFree = 0;  // tests: arrivals that ran ResetWorkshop's pass, free (no-recipe) repairs
nvws::daily::Visit g_visit;  // F4's current workshop (sticky, @current) and the arrival edge
bool g_reportOld = false;    // the owed report came from a version 3 sidecar: won or lost only (from lastAttack)
int g_dayStrength = -1;  // tests: the daily update's strength, before the quest's roll
UInt32 g_repairPrompted = 0;  // the damaged piece whose repair offer is up
bool g_report = false;                // an attack the player hasn't been told about (the HUD line on arrival)
nvws::settlement::AttackResult g_lastResult = nvws::settlement::AttackResult();

// ---------------------------------------------------------------------------------------------------
// Settlements: the selected site's state is in the globals above (MULTI_DAILY.md)

std::vector<nvws::daily::Site> g_sites;   // per settlement; the selected one's fields are stale (in the globals)
std::vector<settlers::Totals> g_siteTot;  // each site's totals as last summed
int g_at = 0;                             // the selected site
int g_current = -1;                       // F4's WorkshopCurrentWorkshopID (sticky); -1 none yet
int g_valueSite = -1;                     // tests: the site the values read (ws_daily_site; -1: Rest's)
int g_skips = 0;                          // tests: updates that stopped at ws 485-490 (no workbench container)

int NSites()  // RunDay's st[] holds kMaxSettlements (review9 N2)
{
    return std::min(nvws::supply::kMaxSettlements, std::max(1, (int)settle::All().size()));
}
void Ensure()
{
    size_t n = (size_t)NSites();
    if (g_sites.size() < n)
        g_sites.resize(n), g_siteTot.resize(n);
}
void Save()
{
    Ensure();
    nvws::daily::Site& s = g_sites[g_at];
    s.carry = g_carry, s.visit = g_visit, s.report = g_report, s.reportOld = g_reportOld, s.lastResult = g_lastResult;
    s.happy = settlers::g_happy;
    g_siteTot[g_at] = settlers::g_tot;
}
void LoadSelected()
{
    const nvws::daily::Site& s = g_sites[g_at];
    g_carry = s.carry, g_visit = s.visit, g_report = s.report, g_reportOld = s.reportOld, g_lastResult = s.lastResult;
    settlers::g_happy = s.happy;
    settlers::g_tot = g_siteTot[g_at];
    settlers::g_site = g_at;
}
void Use(int i)
{
    Ensure();
    if (i < 0 || i >= (int)g_sites.size())
        i = settlers::WolfSite();
    if (i == g_at && settlers::g_site == i)
        return;
    Save();
    g_at = i;
    LoadSelected();
}
struct At  // selects a site for a scope, and puts the one before back
{
    int prev;
    explicit At(int i) : prev(g_at) { Use(i); }
    ~At() { Use(prev); }
};
// F4's HandleActorDeath (wp 739-745): a settler's death takes 20 off its home's happiness modifier, clamped to -50..40
// (wp 2274-2282; lanes/port/supply_math.h Kill does the same for the supply network). Review B11, 20 Dec
void UnhappyDeath(int i, float change);  // ws_unhappy.inc
void UnhappyDay(int i, int before, int after);
void SettlerDied(int site)
{
    Ensure();
    if (site < 0 || site >= (int)g_sites.size())
        return;
    At sel(site);
    const int before = g_carry.happinessModifier;
    g_carry.happinessModifier = (int)std::max(nvws::settlement::kHappinessModifierMin,
                                              std::min(nvws::settlement::kHappinessModifierMax,
                                                       (float)g_carry.happinessModifier - 20.f));
    Save();
    Log("daily: a settler of %d died: happiness modifier %d -> %d", site, before, g_carry.happinessModifier);
    UnhappyDeath(site, (float)(g_carry.happinessModifier - before));
}
// site i's happiness (the settlements page, the linked population)
float HappyOf(int i)
{
    Save();
    return i >= 0 && i < (int)g_sites.size() ? g_sites[i].happy : settlers::kStartHappiness;
}
// site i's workbench values (the settlements page)
nvws::daily::Carry CarryOf(int i)
{
    Save();
    return i >= 0 && i < (int)g_sites.size() ? g_sites[i].carry : nvws::daily::Carry();
}
// site i's damaged pieces (the settlements page)
int DamagedPieces(int i)
{
    int n = 0;
    for (const auto& kv : g_damage)
        n += settlers::SiteOfRef(LookupForm(kv.first)) == i;
    return n;
}
// the settlement the player is in, else Wolfhorn (APPROX(no-area)): the HUD's, workshop mode's
int HereSite()
{
    int c = settle::Current();
    return c >= 0 && c < NSites() ? c : settlers::WolfSite();
}
void Rest() { Use(g_valueSite >= 0 ? g_valueSite : HereSite()); }

bool HasSettlers(int i)
{
    for (const settlers::Settler& s : settlers::g_settlers)
        if (settlers::SiteOf(s) == i)
            return true;
    return false;
}
// nobody lives there, no companion either (GetBaseValue of the population, wp 1205): who comes now sets the happiness
bool Empty(int i) { return !HasSettlers(i) && !(settlers::g_guests && settlers::g_guests(i)); }
// a site that gets daily updates: Wolfhorn (always, as before), an owned settlement, or one with settlers
bool Active(int i) { return i == settlers::WolfSite() || settle::Owned(i) || HasSettlers(i); }
// a workbench container (ws 717-722; F4's bench is its own container, ws 615-618): Wolfhorn's, the starting settlement
// (as before, with the tests' stand-in when its bench is deleted), or a claimed settlement whose workbench stands
// (BENCHES.md D7)
bool HasContainer(int i)
{
    return i == settlers::WolfSite() || (i >= 0 && settle::Owned(i) && menu::WorkbenchOf(i));
}
// site i's real daily updates (the first-day greeting's clock, review9 L3): Wolfhorn's are g_updates, as before
int& UpdatesOf(int i)
{
    Ensure();
    return i < 0 || i >= (int)g_sites.size() || i == settlers::WolfSite() ? g_updates : g_sites[i].updates;
}
const char* NameOf(int i)
{
    const settle::Settlement* s = settle::Get(i);
    return s ? s->name.c_str() : "Wolfhorn Ranch";
}
// F4's SetCurrentWorkshop (wp 2995-2997): one current workshop, sticky
void MakeCurrent(int i)
{
    Save();
    for (size_t j = 0; j < g_sites.size(); ++j)
        g_sites[j].visit.current = (int)j == i;
    g_visit.current = g_at == i;
    g_current = i;
}
// ---------------------------------------------------------------------------------------------------
// Where the player is: the settlement's cell or a neighbour (TESObjectCELL, through the game's own functions)

const int kNearCells = 1;                    // the settlement's exterior cell and the 8 round it
const float kCellSize = 4096.f;              // an exterior cell's width (units)
const UInt32 kWolfhornMarker = 0x0010C6C8;   // Wolfhorn's map marker (menu::kRanch is its position)

bool CellInterior(void* c) { return ((bool(__thiscall*)(void*))0x00425fd0)(c); }    // TESObjectCELL::IsCellInterior
void* CellWorld(void* c) { return ((void*(__thiscall*)(void*))0x0054ddd0)(c); }     // ::GetParentWorldSpace
int CellX(void* c) { return ((int(__thiscall*)(void*))0x00544c30)(c); }             // ::GetCellGridX
int CellY(void* c) { return ((int(__thiscall*)(void*))0x00544c60)(c); }             // ::GetCellGridY

// a site's map marker and the centre of its cell grid: Wolfhorn's as before (kWolfhornMarker, menu::kRanch), another's
// from clutter.txt (its @settlement marker, its @area centre)
UInt32 MarkerOf(int i)
{
    if (i == settlers::WolfSite())
        return kWolfhornMarker;
    const settle::Settlement* s = settle::Get(i);
    return s ? s->marker : 0;
}
bool CentreOf(int i, float out[2])
{
    if (i == settlers::WolfSite())
    {
        out[0] = menu::kRanch[0], out[1] = menu::kRanch[1];
        return true;
    }
    const settle::Settlement* s = settle::Get(i);
    if (!s)
        return false;
    out[0] = s->cx, out[1] = s->cy;
    return true;
}

// the player in the site's exterior cell or one of its 8 neighbours, same worldspace (-1: the selected site)
bool PlayerNear(int i = -1)
{
    if (i < 0)
        i = g_at;
    void* p = Player();
    void* cell = p ? ParentCell(p) : nullptr;
    float c[2];
    if (!cell || CellInterior(cell) || !CentreOf(i, c))
        return false;
    UInt32 mk = MarkerOf(i);
    void* marker = mk ? LookupForm(mk) : nullptr;
    void* mcell = marker ? ParentCell(marker) : nullptr;
    void* world = mcell ? CellWorld(mcell) : nullptr;
    static bool warned = false;
    if (!world && !warned)
        warned = true, Log("daily: no worldspace for the marker %08X: near = the cell grid alone", mk);
    if (world && CellWorld(cell) != world)
        return false;
    int gx = (int)floorf(c[0] / kCellSize), gy = (int)floorf(c[1] / kCellSize);
    return abs(CellX(cell) - gx) <= kNearCells && abs(CellY(cell) - gy) <= kNearCells;
}

// what a piece counts toward food, water, safety and power now, as Recalculate counts it (before damage)
bool RatingsOf(void* f, float out[4])
{
    out[0] = out[1] = out[2] = out[3] = 0.f;
    if (const power::Info* pi = power::InfoOf(f))
        out[3] = pi->made;
    if (const settlers::Rating* r = settlers::RateOf(f))
    {
        bool worked = !r->work || settlers::WorkerOf(FormID(f));
        bool on = !r->power || settlers::Powered(f);
        if (on)
        {
            out[1] = r->water;
            if (worked)
                out[0] = r->food, out[2] = r->safety;
        }
    }
    return out[0] > 0 || out[1] > 0 || out[2] > 0 || out[3] > 0;
}

// the player's Charisma (Actor's ActorValueOwner at +0xA4, GetActorValue is its vtable slot 2: ActorValueOwner.h;
// Charisma is actor value 8, as the switch in ActorValueOwner::GetActorValue 0x005f0fb0 has it)
int Charisma()
{
    void* p = Player();
    if (!p)
        return 0;
    void* avo = (char*)p + 0xA4;
    return ((int(__thiscall*)(void*, int))(*(void***)avo)[2])(avo, 8);
}

// a die in [0, 1) for everything but the beacon's attract roll: ws_settle_roll (settlers::g_forceRoll) leaves it alone
float Die()
{
    if (g_forceDice >= 0.f)
        return g_forceDice;
    float f = settlers::g_forceRoll;
    settlers::g_forceRoll = -1.f;
    float v = settlers::Rand01();
    settlers::g_forceRoll = f;
    return v;
}

// a site's living brahmin (a dead one's rating goes with UnassignActor, wp 742)
int LiveBrahmin(int site)
{
    if (site < 0 || site >= (int)g_sites.size())
        return 0;
    const std::vector<unsigned>& v = g_sites[site].brahmin;
    return (int)std::count_if(v.begin(), v.end(), [](unsigned r) { return brahmin::Alive(r); });
}

// the dead and the gone leave the lists (before a save writes them)
void PruneBrahmin()
{
    for (nvws::daily::Site& s : g_sites)
        for (size_t k = 0; k < s.brahmin.size();)
            if (brahmin::Alive(s.brahmin[k]))
                ++k;
            else
                brahmin::Released(s.brahmin[k]), s.brahmin.erase(s.brahmin.begin() + k);
}

// site -1: the selected one (its stores' rating, whether it has a workbench container)
nvws::daily::PluginTotals TotalsFrom(const settlers::Totals& t, int site = -1)
{
    if (site < 0)
        site = g_at;
    nvws::daily::PluginTotals o;
    o.vendorIncome = trade::StoreRating(site);
    o.noContainer = !HasContainer(site);
    o.food = t.food, o.water = t.water, o.safety = t.safety, o.power = t.powerMade;
    o.beds = t.beds, o.shelteredBeds = t.shelteredBeds;  // settlers::Sheltered: Fallout 4's CheckBed
    o.happy = t.happy, o.radio = t.radio;
    o.scavengeGeneral = t.scavenge;  // the worked scavenging stations (ws 728)
    o.pop = t.pop, o.unassigned = t.unassigned;
    o.brahmin = LiveBrahmin(site);  // F4's WorkshopRatingBrahmin (ws 469): its living brahmin
    return o;
}

// ---------------------------------------------------------------------------------------------------
// Assignment: the plugin's pieces and settlers through the port and back

struct Pass
{
    std::vector<UInt32> ids;  // piece index -> form id
    std::vector<nvws::daily::PluginPiece> pieces;
    std::vector<nvws::daily::PluginSettler> before, after;
    std::vector<size_t> who;  // actor index -> its index in settlers::g_settlers (the selected site's settlers)
};

int IndexOf(const std::vector<UInt32>& v, UInt32 id)
{
    auto it = std::find(v.begin(), v.end(), id);
    return it == v.end() ? -1 : (int)(it - v.begin());
}

nvws::daily::PluginPiece PieceOf(const settlers::Rating* r)
{
    nvws::daily::PluginPiece p;
    p.food = r->food, p.water = r->water, p.safety = r->safety, p.beds = r->beds;
    p.work = r->work, p.bed = r->bed;
    return p;
}

// the selected site's pieces and settlers (F4 assigns within one workshop)
void Collect(Pass& ps)
{
    build::ForEachPlaced([&](void* f) {
        if (settlers::SiteOfRef(f) != g_at)
            return;
        const settlers::Rating* r = settlers::RateOf(f);
        if (!r)
            return;
        nvws::daily::PluginPiece p = PieceOf(r);
        if (!nvws::daily::NeedsAssign(p))
            return;
        if (r->bed)
            if (void* o = settlers::OwnerOf(f))
            {
                bool ours = false;
                for (const settlers::Settler& s : settlers::g_settlers)
                    ours |= o == LookupForm(s.base);
                p.ownedElsewhere = !ours;
            }
        ps.ids.push_back(FormID(f));
        ps.pieces.push_back(p);
    });
    for (size_t k = 0; k < settlers::g_settlers.size(); ++k)
    {
        const settlers::Settler& s = settlers::g_settlers[k];
        if (settlers::SiteOf(s) != g_at)
            continue;
        ps.who.push_back(k);
        nvws::daily::PluginSettler q;
        q.bed = s.bed ? IndexOf(ps.ids, s.bed) : -1;
        for (UInt32 w : s.work)
        {
            int i = IndexOf(ps.ids, w);
            if (i >= 0)
                q.work.push_back(i);
        }
        ps.before.push_back(q);
    }
}

// the owners the port decided, put on the plugin's settlers (beds through TakeBed / ReleaseBed: the bed's ownership)
void Apply(Pass& ps)
{
    for (size_t i = 0; i < ps.who.size() && i < ps.after.size(); ++i)
    {
        settlers::Settler& s = settlers::g_settlers[ps.who[i]];
        const nvws::daily::PluginSettler& b = ps.before[i];
        const nvws::daily::PluginSettler& a = ps.after[i];
        std::vector<int> sb = b.work, sa = a.work;
        std::sort(sb.begin(), sb.end());
        std::sort(sa.begin(), sa.end());
        if (sb != sa)
        {
            std::vector<UInt32> work;
            for (int k : a.work)
                work.push_back(ps.ids[k]);
            // a work piece the port doesn't list (no rating any more) stays as it was
            for (UInt32 w : s.work)
                if (IndexOf(ps.ids, w) < 0)
                    work.push_back(w);
            if (work.empty() != s.work.empty() || (!work.empty() && work[0] != s.work[0]))
                s.aiTarget = 0;
            s.work = work;
            ++g_changes;
            Log("daily: %08X works %08X (+%u more)", s.ref, s.work.empty() ? 0u : s.work[0],
                s.work.empty() ? 0u : (unsigned)s.work.size() - 1);
        }
        if (a.bed != b.bed && (b.bed >= 0 || !s.bed))  // a bed the port doesn't list stays as it was
        {
            if (a.bed >= 0)
            {
                if (void* bed = LookupForm(ps.ids[a.bed]))
                {
                    settlers::TakeBed(s, bed);
                    ++g_changes;
                    Log("daily: %08X takes the bed %08X", s.ref, s.bed);
                }
            }
            else
                settlers::ReleaseBed(s), ++g_changes;
        }
    }
}

AssignState g_w;  // ~12 KB: static, not on the stack

template <class Fn>
bool AssignPass(const char* what, Fn fn)
{
    Pass ps;
    Collect(ps);
    if (!nvws::daily::BuildAssign(ps.pieces, ps.before, true, g_w))
    {
        Log("daily: %s: %u pieces or %u settlers is past the port's limits (%d, %d); the fallback runs", what,
            (unsigned)ps.pieces.size(), (unsigned)ps.before.size(), nvws::settlement::kMaxAssignObjects,
            nvws::settlement::kMaxAssignActors);
        if (!g_overLimit)
        {
            g_overLimit = true;
            settlers::Msg("Over %d settler pieces: beds go to the nearest free one, and work is assigned one piece at a "
                          "time.",
                          nvws::settlement::kMaxAssignObjects);
        }
        return false;
    }
    fn(g_w, ps);
    ps.after = ps.before;
    nvws::daily::ReadBack(g_w, ps.after);
    Apply(ps);
    return true;
}

// past the port's limits: the old bed pass (before the port), each bedless settler takes the nearest free bed
void NearestBeds()
{
    for (settlers::Settler& s : settlers::g_settlers)
    {
        void* a = LookupForm(s.ref);
        if (!a || s.bed || settlers::SiteOf(s) != g_at)
            continue;
        void* best = nullptr;
        float bd = 1e30f;
        build::ForEachPlaced([&](void* f) {
            if (settlers::SiteOfRef(f) != g_at)
                return;
            const settlers::Rating* r = settlers::RateOf(f);
            if (!r || !r->bed || settlers::OwnerOf(f))
                return;
            float d = settlers::Dist2(a, f);
            if (d < bd)
                bd = d, best = f;
        });
        if (best)
        {
            settlers::TakeBed(s, best);
            ++g_changes;
            Log("daily: %08X takes the bed %08X (nearest: past the port's limits)", s.ref, s.bed);
        }
    }
}

// ---------------------------------------------------------------------------------------------------
// The greeting values (settler_dialogue_vars.h; greeting_quest_PLAN.md section 4)

// the selected site's settlers; their rank in NVWSSettlerFaction is the site's index (Wolfhorn's 0, as plan 4)
void WriteVars()
{
    using namespace nvws::dialogue;
    std::vector<settlers::Settler> all;
    for (const settlers::Settler& q : settlers::g_settlers)
        if (settlers::SiteOf(q) == g_at)
            all.push_back(q);
    if (all.empty())
        return;
    SettlementState s;
    nvws::settlement::InitState(s);
    s.happiness = settlers::g_happy;
    s.missingFood = g_carry.missingFood, s.missingWater = g_carry.missingWater;
    s.daysSinceLastAttack = g_carry.daysSinceLastAttack;  // the attack event holds while this is under 3
    DailyResult d = DailyResult();
    d.hasHappinessTarget = g_carry.hasMissing;
    std::vector<SettlerFacts> f;
    for (const settlers::Settler& q : all)
    {
        SettlerFacts sf;
        const settlers::Rating* r = q.work.empty() ? nullptr : settlers::RateOf(LookupForm(q.work[0]));
        nvws::daily::PluginPiece p;
        if (r)
            p = PieceOf(r);
        sf.work = nvws::daily::WorkKindOf(r ? &p : nullptr);
        sf.vendorType = -1;
        sf.robot = false;
        sf.ownsBed = q.bed != 0;
        sf.founder = kFounder;
        auto it = g_arrive.find(q.ref);
        sf.daysSinceArrival = it == g_arrive.end() ? 1e9f : (float)UpdatesOf(g_at) - it->second;  // daily updates since
        f.push_back(sf);
    }
    std::vector<DialogueVars> out(all.size());
    ComputeDialogueVars(s, d, g_carry.lastAttack, g_at, f.data(), (int)f.size(), out.data());
    // F4's settlers talk about the last raid, by who came, while it is less than 14 days ago (HELO 0003377E: four lines, on
    // WorkshopRatingLastAttackDaysSince < 14 and the attackers' faction). Variable07 the attacker (am::AttackerCode, 0 not
    // known), Variable10 the days since (99: none yet, F4's start value, wp 546). Variable09's event stays 3 days: its
    // lines come before all others.
    const int since = g_carry.lastAttack == LastAttack::None ? 99 : std::max(0, std::min(99, g_carry.daysSinceLastAttack));
    const int attacker = since < 99 ? g_carry.attacker : 0;
    void* fac = LookupForm(kSettlerFaction);
    if (fac && FormType(fac) != kFormTypeFaction)
        fac = nullptr;
    static bool warned = false;
    if (!fac && !warned)
        warned = true, Log("daily: no NVWSSettlerFaction (%08X) in NVWorkshop.esp: settlers get no rank",
                           ModID(kSettlerFaction));
    for (size_t i = 0; i < all.size(); ++i)
    {
        void* a = LookupForm(all[i].ref);
        if (!a)
            continue;
        const DialogueVars& v = out[i];
        auto it = g_written.find(all[i].ref);
        const Written* w = it == g_written.end() ? nullptr : &it->second;
        if (!w || w->role != v.role)
            RunCmd(a, "SetAV Variable05 %d", v.role);
        if (!w || w->happiness != v.happiness)
            RunCmd(a, "SetAV Variable06 %d", v.happiness);
        if (!w || w->shortage != v.shortage)
            RunCmd(a, "SetAV Variable08 %d", v.shortage);
        if (!w || w->event != v.event)
            RunCmd(a, "SetAV Variable09 %d", v.event);
        if (!w || w->attacker != attacker)
            RunCmd(a, "SetAV Variable07 %d", attacker);
        if (!w || w->since != since)
            RunCmd(a, "SetAV Variable10 %d", since);
        if (fac && (!w || w->rank != v.rank))
            RunCmd(a, "SetFactionRank %08X %d", FormID(fac), v.rank);
        g_written[all[i].ref] = Written{v.role, v.happiness, v.shortage, v.event, v.rank, attacker, since};
    }
}

// every site's settlers (after a load)
void WriteVarsAll()
{
    for (int i = 0; i < (int)g_sites.size(); ++i)
        if (HasSettlers(i))
        {
            At at(i);
            WriteVars();
        }
}

// ---------------------------------------------------------------------------------------------------
// Moments

void AfterRecruit(UInt32 ref, bool guardPreference)
{
    g_arrive[ref] = (float)UpdatesOf(g_at);
    if (settlers::Settler* s = settlers::Find(ref))
        s->fresh = settlers::g_forceRoll < 0.f;  // CreateActor's bNewSettler (a test's roll draws one that doesn't ask)
    // wp 811-814 CreateActor: the bed is already taken (Recruit -> AssignBeds); then TryToAutoAssignActor
    AssignPass("recruit", [&](AssignState& w, Pass& ps) {
        for (int a = 0; a < w.actorCount && a < (int)ps.who.size(); ++a)
            if (settlers::g_settlers[ps.who[a]].ref == ref)
            {
                w.actors[a].guardPreference = guardPreference;
                nvws::settlement::TryToAutoAssignActor(w, a);
            }
    });
    const settlers::Settler* s = settlers::Find(ref);
    if (s && !s->work.empty())
        g_sites[g_at].idle = -1;  // wp 898: work found, so they are counted again
}

// ---------------------------------------------------------------------------------------------------
// Attacks

// An attack with the player near: F4 starts its attack quest and the fight decides (ws_attack.inc: spawn, fight, the
// end). g_stubs still counts these (ws_daily_stubs).
void AttackNearby(int strength)
{
    ++g_stubs;
    Log("daily: an attack of strength %d on %s with the player near: a live attack (ws_attack.inc)", strength,
        NameOf(g_at));
    wsattack::Begin(g_at, strength, "");
}

}  // namespace wsdaily
namespace trade { int StealCaps(int site, float damage); }  // ws_trade.inc (included after this file)
namespace wsdaily {

// the attack resolved off-screen (wp 1648-1691): rolls, ResolveAttack, the Carry it leaves
// attacker: who they are (am::AttackerCode); -1: picked now
void ResolveAway(int strength, int attacker = -1)
{
    g_carry.attacker = attacker >= 0 ? attacker : wsattack::AttackerAt(g_at, strength);
    settlers::Recalculate();
    float ua = Die(), ud = Die();  // wp 1658, 1660 RandomInt(0, 100)
    float u[5];
    for (int k = 0; k < 5; ++k)
        u[k] = Die();  // wp 1754 RandomFloat(-d/2, d/2), per food, water, safety, power, population
    nvws::settlement::AttackRolls r = nvws::daily::MakeAttackRolls(strength, ua, ud, u);
    const nvws::daily::Carry& c = g_carry;
    stores::In(g_at, g_carry);  // the theft's counts are the crate's
    g_carry.storedCaps = 0;  // no caps ledger: the port's theft line takes 0, StealCaps takes the real ones
    nvws::settlement::AttackResult o =
        nvws::daily::Attack(TotalsFrom(settlers::g_tot), settlers::g_happy, Charisma(), g_carry, r);
    // wp 1681-1689: the caps are taken from the workshop's own stock, ceil(caps x damage / 100), also when no new
    // damage. The port's storedCaps is 0 here (vendor income goes to the workbench), so the workbench's caps are the
    // count: trade::StealCaps takes them and says how many.
    if (o.attackersWin)
        o.stolenCaps = trade::StealCaps(g_at, o.damage);
    stores::Stolen(g_at, o);  // the food, water and scrap ResolveAttack took, from the crate (after the day's income)
    ++g_attacks;
    g_lastResult = o;
    g_report = true;
    Log("daily: an attack, strength %d, resolved off-screen: attack %d against defense %d (defense strength %d): %s; "
        "damage %.0f%s (food %d water %d safety %d power %d settlers %d), DamageCurrent %.1f; taken %d food %d water "
        "%d scrap %d caps",
        strength, o.attackRoll, o.defenseRoll, o.defenseStrength, o.attackersWin ? "the attackers win" : "the defenders hold",
        o.damage, o.newDamageApplied ? "" : " (no new damage: the old is higher)", o.damageRatings[0],
        o.damageRatings[1], o.damageRatings[2], o.damageRatings[3], o.damageRatings[4], c.damageCurrent, o.stolenFood,
        o.stolenWater, o.stolenScrap, o.stolenCaps);
}

// D4 (the creator, 20 Dec: raids while away as F4): the attack quest starts and waits (stage 10, 24 game hours); the
// player coming near starts it live, else it starts away (stage 20: the message), and 15 game hours later it is
// resolved off-screen (stage 1000: CheckResolveAttack). wsattack::AwayTick runs the stages.
int g_awayQueued = 0;  // tests
void QueueAway(int strength)
{
    Ensure();
    nvws::daily::Site& w = g_sites[g_at];
    if (w.awayStage)  // APPROX(one-live-attack): the settlement's attack quest is busy; this one resolves off-screen
    {
        Log("daily: an attack of strength %d on %s while one waits there: resolved off-screen", strength, NameOf(g_at));
        ResolveAway(strength);
        return;
    }
    w.awayStage = 10, w.awayStrength = strength, w.awayAt = settlers::DaysPassed();
    ++g_awayQueued;
    Log("daily: an attack of strength %d on %s with the player away: the attack waits (24 game hours, then 15)",
        strength, NameOf(g_at));
}

// the daily update's attack roll hit (ws 872-873); base: its strength before the offset roll
void OnAttack(int base)
{
    int strength = nvws::daily::AttackStrength(base, Die());  // wp 1631
    g_dayStrength = strength;
    strength = nvws::daily::QuestStrength(strength, base, Die());  // the attack quest's roll (was 116-123)
    g_lastStrength = strength;
    if (PlayerNear())
        AttackNearby(strength);
    else
        QueueAway(strength);
}

// the HUD report of an off-screen attack, once, when the player comes back (damaged -1: nothing was spread)
int g_reports = 0;  // tests
void Report(int damaged, int wounded)
{
    g_report = false;
    ++g_reports;
    const nvws::settlement::AttackResult& o = g_lastResult;
    settlers::Msg("%s was attacked while you were away. %s", NameOf(g_at),
                  o.attackersWin ? "The attackers won." : "The settlers held.");
    if (g_reportOld)  // a version 3 sidecar kept no theft: the damage alone
    {
        if (o.attackersWin && damaged >= 0)
            settlers::Msg("%d pieces damaged, %d settlers wounded.", damaged, wounded);
    }
    else if (o.attackersWin && damaged >= 0)
        settlers::Msg("%d pieces damaged, %d settlers wounded. Taken: %d food, %d water, %d scrap, %d caps.", damaged,
                      wounded, o.stolenFood, o.stolenWater, o.stolenScrap, o.stolenCaps);
    else if (o.attackersWin)  // no new damage (the old was higher): only the theft
        settlers::Msg("Taken: %d food, %d water, %d scrap, %d caps.", o.stolenFood, o.stolenWater, o.stolenScrap,
                      o.stolenCaps);
    g_reportOld = false;
    Log("daily: attack reported on arrival (%s)", o.attackersWin ? "attackers won" : "settlers held");
}

// the placed pieces that count toward a rating, with the damage they carry, in placement order (APPROX(object-order))
// ---------------------------------------------------------------------------------------------------
// Turrets (turrets_esp.py: creatures, CREA 0xD000..; F4's WorkshopObjectActorScript): a turret that dies is destroyed
// (HandleDeath -> WorkshopObjectScript.HandleDestruction): every rating it has is damage until it is whole again, by
// the settlers' mending or a repair (R), and whole again it is resurrected (HandleRepair, 22-31).

bool IsTurret(void* f) { return f && FormType(f) == kFormType_Creature; }

void Revive(UInt32 id)
{
    brk::Whole(id);  // broken by NV Destruction: made again
    health::Whole(id);
    void* f = LookupForm(id);
    if (!IsTurret(f) || !settlers::IsDead(f))
        return;
    RunCmd(f, "Resurrect");
    ++g_revived;
    Log("daily: turret %08X whole again: resurrected (HandleRepair)", id);
}

// destroyed while it had no ratings (no power): on the list, so it can be repaired, with nothing taken off
bool NoDamage(const Damage& d) { return d.d[0] <= 0.f && d.d[1] <= 0.f && d.d[2] <= 0.f && d.d[3] <= 0.f; }

void Pieces(std::vector<UInt32>& ids, std::vector<nvws::daily::RatedPiece>& pieces)
{
    build::ForEachPlaced([&](void* f) {
        if (settlers::SiteOfRef(f) != g_at)  // the selected site's
            return;
        nvws::daily::RatedPiece p;
        if (!RatingsOf(f, p.rating))
            return;
        auto it = g_damage.find(FormID(f));
        if (it != g_damage.end())
            for (int k = 0; k < 4; ++k)
                p.damage[k] = NoDamage(it->second) ? p.rating[k] : it->second.d[k];  // (destroyed without power)
        ids.push_back(FormID(f));
        pieces.push_back(p);
    });
}

// each second: a dead turret not yet damaged takes its whole ratings as damage (HandleDestruction's
// RecalculateResourceDamage, wo 333-347), in its own settlement's damage ratings. One whose ratings are nothing now (a
// powered one without power) is damaged all the same, with no rating lost until it counts again: F4's ItemNeedsRepair
// (0x1401fb730) asks a turret only whether its health is 0 or less, so it offers the repair (22 Dec: ours offered none,
// and such a turret stayed broken).
void TurretDeaths()
{
    std::vector<void*> dead;
    build::ForEachPlaced([&](void* f) {
        if (!IsTurret(f) || !settlers::IsDead(f))
            return;
        auto it = g_damage.find(FormID(f));
        if (it == g_damage.end() || NoDamage(it->second))
            dead.push_back(f);
    });
    for (void* f : dead)
    {
        At at(settlers::SiteOfRef(f));
        float r[4];
        const bool known = g_damage.count(FormID(f)) != 0;
        if (!RatingsOf(f, r) || (r[0] <= 0.f && r[1] <= 0.f && r[2] <= 0.f && r[3] <= 0.f))
        {
            if (!known)
            {
                g_damage[FormID(f)] = Damage();
                ++g_destroyed;
                Log("daily: turret %08X destroyed at site %d without power: damaged until it is repaired", FormID(f), g_at);
            }
            continue;
        }
        Damage d;
        bool touched[4];
        for (int k = 0; k < 4; ++k)
            d.d[k] = r[k], touched[k] = r[k] > 0.f;
        g_damage[FormID(f)] = d;
        std::vector<UInt32> ids;
        std::vector<nvws::daily::RatedPiece> pieces;
        Pieces(ids, pieces);
        nvws::daily::DamageRatingsFromPieces(pieces, touched, g_carry);
        g_destroyed += !known;
        settlers::Recalculate();
        Log("daily: turret %08X destroyed at site %d: safety %.1f power %.1f damaged until it is repaired", FormID(f),
            g_at, r[2], r[3]);
    }
}

// the player came into the settlement, or is near with an attack's damage waiting: ResetWorkshop's damage pass on the
// pieces (wp 1825-1973), then the HUD line if an attack is owed
void Spread()
{
    const bool owed = g_carry.pendingSpread;
    std::vector<UInt32> ids;
    std::vector<nvws::daily::RatedPiece> pieces;
    Pieces(ids, pieces);
    settlers::Recalculate();
    ++g_spreads;
    nvws::daily::Carry& c = g_carry;
    int damaged = 0;
    if (!nvws::daily::Spread(pieces, settlers::g_tot.pop, c))
    {
        Log("daily: more pieces for one rating than the port's %d: the attack's damage is dropped, nothing damaged",
            nvws::settlement::kMaxObjectsPerResource);
        for (int k = 0; k < 5; ++k)
            c.resourceDamage[k] = 0;
        for (int k = 0; k < 4; ++k)
            c.cut[k] = 0;
        c.pendingSpread = false;
    }
    else
        for (size_t i = 0; i < pieces.size(); ++i)
            if (!nvws::daily::Damaged(pieces[i]))
            {
                if (g_damage.erase(ids[i]))
                {
                    Log("daily: %08X whole again (ResetWorkshop's damaged pass)", ids[i]);
                    Revive(ids[i]);
                }
            }
            else if (g_damage.count(ids[i]))
                for (int k = 0; k < 4; ++k)
                    g_damage[ids[i]].d[k] = pieces[i].damage[k];  // trimmed to the rating
            else
            {
                Damage d;
                for (int k = 0; k < 4; ++k)
                    d.d[k] = pieces[i].damage[k];
                g_damage[ids[i]] = d;
                ++damaged;
                Log("daily: %08X damaged (food %.1f water %.1f safety %.1f power %.1f)", ids[i], d.d[0], d.d[1], d.d[2],
                    d.d[3]);
            }
    settlers::Recalculate();
    Log("daily: %s: %d pieces newly damaged, %d settlers wounded (a count only), %u damaged in all, ratings food %.1f "
        "water %.1f safety %.1f power %.1f",
        owed ? "the attack's damage spread" : "arrival (ResetWorkshop)", damaged, c.wounded,
        (unsigned)g_damage.size(), c.resourceDamage[0], c.resourceDamage[1], c.resourceDamage[2], c.resourceDamage[3]);
    if (g_report)
        Report(damaged, c.wounded);
}

// a daily update with Wolfhorn the current workshop: the day's repair, the amount RepairDamageToResource took off each
// damage rating (ws_daily_map.h RepairBudget), mends the damaged pieces (ws 813-826, ws_daily_map.h Mend)
void MendPieces(const nvws::daily::Carry& before, const DailyResult& o)
{
    float repaired[4];
    nvws::daily::RepairBudget(before.resourceDamage, o.hasRepair, o.repairPerResource, repaired);
    bool any = false;
    for (int k = 0; k < 4; ++k)
        any = any || repaired[k] > 0.f;
    if (!any || g_damage.empty())
        return;
    std::vector<UInt32> ids;
    std::vector<nvws::daily::RatedPiece> pieces;
    Pieces(ids, pieces);
    int whole = nvws::daily::Mend(pieces, repaired, g_carry);
    for (size_t i = 0; i < pieces.size(); ++i)
    {
        auto it = g_damage.find(ids[i]);
        if (it == g_damage.end())
            continue;
        if (!nvws::daily::Damaged(pieces[i]))
        {
            g_damage.erase(it);
            Log("daily: %08X mended whole", ids[i]);
            Revive(ids[i]);
        }
        else
            for (int k = 0; k < 4; ++k)
                it->second.d[k] = pieces[i].damage[k];
    }
    ++g_mends;
    g_mended += whole;
    settlers::Recalculate();
    Log("daily: the settlers mended food %.1f water %.1f safety %.1f power %.1f: %d pieces whole, %u still damaged",
        repaired[0], repaired[1], repaired[2], repaired[3], whole, (unsigned)g_damage.size());
}

// ---------------------------------------------------------------------------------------------------
// Repair (F4's Workshop::RequestRepairItem; the cost rule is ws_daily_map.h's RepairCost and CanRepair)

const int kRepairKey = 'R';  // F4 repairs from the workshop's activate; R is the plugin's workshop-mode action key

struct RepairQuote
{
    build::Items cost;   // what the repair takes
    std::vector<int> have;
    bool none = false;   // no recipe, or one with no components: free (APPROX(no-recipe); F4 has no such piece)
    bool ok = false;
};

RepairQuote QuoteBase(UInt32 base, int site)  // paid as a piece is (ws_stock.inc)
{
    RepairQuote q;
    const build::Items* recipe = base ? build::CostOf(base) : nullptr;
    if (!recipe || recipe->empty())
    {
        q.none = true;
        q.ok = true;
        return q;
    }
    q.cost = nvws::daily::RepairCost(*recipe);  // a tenth, as Fallout 4 (the creator, 24 Dec)
    for (const auto& it : q.cost)
        q.have.push_back(stock::Have(it.first, site));
    q.ok = nvws::daily::CanRepair(q.cost, q.have);
    return q;
}

RepairQuote Quote(void* piece, int site) { return QuoteBase(BaseForm(piece) ? FormID(BaseForm(piece)) : 0, site); }

std::string QuoteText(const RepairQuote& q, bool shortOnly)
{
    if (q.none)
        return "free: it has no recipe";
    std::string s;
    for (size_t i = 0; i < q.cost.size(); ++i)
    {
        if (shortOnly && q.have[i] >= q.cost[i].second)
            continue;
        char b[160];
        if (shortOnly)
            snprintf(b, sizeof b, "%s%s %d/%d", s.empty() ? "" : ", ", build::ItemName(q.cost[i].first).c_str(), q.have[i],
                     q.cost[i].second);
        else
            snprintf(b, sizeof b, "%s%d %s", s.empty() ? "" : ", ", q.cost[i].second,
                     build::ItemName(q.cost[i].first).c_str());
        s += b;
    }
    return s.empty() ? "nothing" : s;
}

// R on a damaged piece: pay and repair it, or say what is short (F4: the yes/no box with the cost, or the OK box
// listing each component have/need)
bool Repair(void* piece)
{
    UInt32 id = piece ? FormID(piece) : 0;
    if (!g_damage.count(id))
        return false;
    At at(settlers::SiteOfRef(piece));  // the piece's settlement's damage ratings
    const int site = settlers::SiteOfRef(piece);
    RepairQuote q = Quote(piece, site);
    if (!q.ok || !stock::Take(q.cost, site))
    {
        ++g_repairRefused;
        build::Msg("Can't repair it: %s.", QuoteText(q, true).c_str());
        return false;
    }
    if (q.none)
        ++g_repairFree;
    // whole again: its destruction stage back to 0, RecalculateResourceDamage (wo 357-359) sets the ratings it has a
    // value in to what the other pieces still carry
    nvws::daily::RatedPiece was;
    RatingsOf(piece, was.rating);
    for (int k = 0; k < 4; ++k)
        was.damage[k] = g_damage[id].d[k];
    bool touched[4] = {false, false, false, false};
    nvws::daily::Touch(was, touched);
    g_damage.erase(id);
    Revive(id);
    {
        std::vector<UInt32> ids;
        std::vector<nvws::daily::RatedPiece> pieces;
        Pieces(ids, pieces);
        nvws::daily::DamageRatingsFromPieces(pieces, touched, g_carry);
    }
    ++g_repairs;
    settlers::Recalculate();
    build::Msg("Repaired (%s).", QuoteText(q, false).c_str());
    Log("daily: %08X repaired for %s", id, QuoteText(q, false).c_str());
    g_repairPrompted = 0;
    return true;
}

// OnWorkshopMode(True) (ws 288-315): no assignment pass, but the same DailyUpdate(False) as at the close, after the
// ratings
void OnWorkshopOpen()
{
    At at(HereSite());
    settlers::Recalculate();
    nvws::daily::Refresh(TotalsFrom(settlers::g_tot), settlers::g_happy, Charisma(), g_carry);
    WriteVars();
}

// A new piece starts a 3 s timer over (OnWorkshopObjectPlaced, ws 565; a moved one doesn't, OnWorkshopObjectMoved); when it
// runs out, the work and the beds are given out as at the close (OnTimer -> TryToAssignResourceObjects, ws 439): a farmer
// takes a new crop up to 6 food, a guard a new post; one without work stays without, as in F4 (wp 1549). In build mode
// too, and with the next piece in hand: the script's timer doesn't ask. So the bar's food and defense follow.
DWORD g_assignAt = 0;  // 0: no timer
int g_assignSite = -1, g_timerPasses = 0;
void Built(void* ref) { g_assignSite = settlers::SiteOfRef(ref), g_assignAt = GetTickCount() + 3000; }
void AssignTimer()
{
    if (!g_assignAt || (int)(GetTickCount() - g_assignAt) < 0)
        return;
    g_assignAt = 0;
    ++g_timerPasses;
    At at(g_assignSite);
    if (!AssignPass("a piece placed", [](AssignState& w, Pass&) { nvws::settlement::ActionExitWorkshopMode(w); }))
        NearestBeds();
    settlers::Recalculate();
    WriteVars();
}

void OnWorkshopClose()
{
    At at(HereSite());  // workshop mode was the settlement the player is in
    ++g_closes;
    g_repairPrompted = 0;
    if (!AssignPass("workshop close", [](AssignState& w, Pass&) { nvws::settlement::ActionExitWorkshopMode(w); }))
        NearestBeds();
    settlers::Recalculate();  // the ratings again (ws 314)
    nvws::daily::Refresh(TotalsFrom(settlers::g_tot), settlers::g_happy, Charisma(), g_carry);  // ws 315
    WriteVars();
    Log("daily: workshop closed: %d settlers, target %.1f, missing beds %d", settlers::g_tot.pop,
        settlers::g_tot.target, g_carry.missingBeds);
}

// ---------------------------------------------------------------------------------------------------
// The save's section "daily": "@carry" with the Carry values, then "@arrive ref day" per settler

void Reset()
{
    g_carry = nvws::daily::Carry();
    g_arrive.clear();
    g_updates = 0;
    g_written.clear();
    g_damage.clear();
    brk::Loaded(std::map<unsigned, nvws::daily::DamageRec>());
    health::Loaded(std::map<unsigned, float>());
    g_report = false;
    g_lastResult = nvws::settlement::AttackResult();
    g_wasMode = false;
    g_assignAt = 0;
    g_visit = nvws::daily::Visit();
    g_reportOld = false;
    g_sites.assign((size_t)NSites(), nvws::daily::Site());
    g_siteTot.assign((size_t)NSites(), settlers::Totals());
    g_lastFoodActual = -1;
    g_at = settlers::WolfSite();
    settlers::g_site = g_at;
    g_current = -1;
    g_valueSite = -1;
}

// the sidecar's id for a site: "" for Wolfhorn (its lines are written plain, as version 5), else clutter.txt's id
std::string IdOf(int i)
{
    if (i == settlers::WolfSite())
        return "";
    const settle::Settlement* s = settle::Get(i);
    return s ? s->id : "";
}

void Write()
{
    Save();
    PruneBrahmin();  // only the living are written (a dead one's body may go with a cell reset)
    std::vector<std::pair<std::string, const nvws::daily::Site*>> sites;
    const bool counts = !stores::Ready();  // no stores.txt: the stores are counts, written as owed (review11 F1)
    std::vector<nvws::daily::Site> kept;
    kept.reserve(g_sites.size());
    for (int i = 0; i < (int)g_sites.size(); ++i)
        if (i == settlers::WolfSite() || (Active(i) && !IdOf(i).empty()))
        {
            if (counts)
                kept.push_back(nvws::stores::CountsKept(g_sites[i]));
            sites.push_back({IdOf(i), counts ? &kept.back() : &g_sites[i]});
        }
    std::map<unsigned, nvws::daily::DamageRec> damage;
    for (const auto& kv : g_damage)
        for (int k = 0; k < 4; ++k)
            damage[kv.first].d[k] = kv.second.d[k];
    std::map<unsigned, float> arrive(g_arrive.begin(), g_arrive.end());
    std::string cur = g_current < 0 ? "-" : IdOf(g_current);
    *savefile::Begin("daily").s = nvws::daily::WriteSidecar(sites, cur, g_updates, damage, arrive, brk::ToSave(), health::ToSave());
}

void Read()
{
    Reset();
    g_fillOld = true;
    auto f = savefile::Get("daily");
    if (!f)
    {
        Log("daily: no record (a save from before the port): F4's starting values");
        for (nvws::daily::Site& s : g_sites)
            s.beacon = -1;
        return;
    }
    char line[512];
    nvws::daily::Sidecar sc;
    while (f.Line(line, sizeof line))
        nvws::daily::ReadSidecarLine(line, sc);
    const std::string cur = nvws::daily::FinishSidecar(sc);
    const int wolf = settlers::WolfSite();
    for (const auto& kv : sc.sites)
    {
        int i = kv.first.empty() ? wolf : settle::Find(kv.first);
        if (i < 0 || i >= (int)g_sites.size())
        {
            Log("daily: no settlement \"%s\" in clutter.txt: its daily state is dropped", kv.first.c_str());
            continue;
        }
        g_sites[i] = kv.second;
        g_sites[i].visit = nvws::daily::Visit();
        if (i == wolf)  // Wolfhorn's happiness is the settlers record's (@state; Rebuild sets it again)
            g_sites[i].happy = settlers::g_loadedHappy;
    }
    g_current = cur == "-" ? -1 : cur.empty() ? wolf : settle::Find(cur);
    if (g_current >= 0 && g_current < (int)g_sites.size())
        g_sites[g_current].visit.current = true;
    g_updates = sc.updates;
    for (const auto& kv : sc.damage)
        for (int k = 0; k < 4; ++k)
            g_damage[(UInt32)kv.first].d[k] = kv.second.d[k];
    brk::Loaded(sc.broken);
    health::Loaded(sc.left);
    for (const auto& kv : sc.arrive)
        g_arrive[(UInt32)kv.first] = kv.second;
    LoadSelected();  // Wolfhorn, selected by Reset
    Log("daily: read (version %d, %u sites, current %d; Wolfhorn: modifier %d, owed to the crate %d food %d water %d "
        "scrap, %u arrivals, %u damaged pieces%s)",
        sc.version, (unsigned)sc.sites.size(), g_current, g_carry.happinessModifier, g_sites[wolf].owed[0],
        g_sites[wolf].owed[1], g_sites[wolf].owed[2], (unsigned)g_arrive.size(), (unsigned)g_damage.size(),
        g_carry.pendingSpread ? ", damage waiting" : "");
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
    case kMessage_ExitToMainMenu:
    case kMessage_NewGame:
        Reset();
        g_fillOld = false;
        break;
    }
}

// a moved turret made again at its spot (build::RemadeHere): its damage record goes with it (a dead one isn't remade)
void Remade(UInt32 was, UInt32 made)
{
    auto it = g_damage.find(was);
    if (it == g_damage.end())
        return;
    g_damage[made] = it->second;
    g_damage.erase(was);
    Log("daily: damage of %08X moved to %08X (made again where it was moved)", was, made);
}

// a deleted ref's damage record goes (build::DeleteRef): its form id comes back on the next ref made. 12 Dec: a turret
// destroyed in turret_test and deleted by ws_build_clear left its record, and power_audit's next turret, on the same
// id, offered "R) Repair" when it was whole. In play: a destroyed turret scrapped, a new piece built.
void Deleted(UInt32 id)
{
    if (g_damage.erase(id))
        Log("daily: %08X deleted: its damage record dropped (its form id is free again)", id);
}

bool g_remadeHooked = false;

void FirstCall(int i, bool here);  // ws_firstcall.inc
void FirstCame(int i);
void UnhappyTick(int i);  // ws_unhappy.inc
void CropsOnArrival(int i);  // ws_use.inc

void Tick()
{
    if (!g_remadeHooked)
        g_remadeHooked = true, build::AddRemadeHook(Remade), build::AddDeletedHook(Deleted), build::AddBuiltHook(Built);
    bool mode = build::g_mode;
    if (g_wasMode && !mode)
        OnWorkshopClose();
    else if (!g_wasMode && mode)
        OnWorkshopOpen();
    g_wasMode = mode;
    if (settlers::g_rebuild)  // a load: wait until ws_settlers has its settlers back
        return;
    AssignTimer();
    brahmin::Tick(g_sites);  // the loaded brahmin: their trough or workbench again when it changed
    DWORD now = GetTickCount();
    static DWORD last = 0;
    if (now - last < 1000)
        return;
    last = now;
    TurretDeaths();
    std::map<UInt32, float> keep;
    std::map<UInt32, Written> written;
    for (const settlers::Settler& s : settlers::g_settlers)
    {
        auto it = g_arrive.find(s.ref);
        keep[s.ref] = it != g_arrive.end() ? it->second : g_fillOld ? -1e9f : (float)UpdatesOf(settlers::SiteOf(s));
        auto w = g_written.find(s.ref);
        if (w != g_written.end())
            written[s.ref] = w->second;
    }
    g_arrive.swap(keep);  // the dead and dismissed drop out
    g_written.swap(written);
    Ensure();
    stores::PayOwed();  // an old save's stores, into the crate once it exists
    const int here0 = HereSite();
    for (int i = 0; i < (int)g_sites.size(); ++i)
    {
        // every site: F4's OnLocationChange makes any workshop location current, owned or not (wp 673-680, 1828;
        // review9 M1); the spread and the report below stay with the active sites
        Use(i);
        const bool here = PlayerNear();
        // workshop mode at this settlement (OnWorkshopMode, ws 393-396); build mode needs an owned one (CanBuild)
        const bool arrived = nvws::daily::Arrive(g_visit, here, mode && here0 == i);
        // two settlements' cell grids can overlap: the one whose area the player is in wins, and the current one stays
        // while the player is still near it (no switching back and forth every tick)
        if (g_visit.current && g_current != i && (here0 == i || g_current < 0 || !PlayerNear(g_current)))
        {
            MakeCurrent(i);
            Log("daily: %s is the current workshop from now on (its settlers mend pieces every day)", NameOf(i));
        }
        if (!Active(i))
            continue;
        FirstCall(i, here);
        UnhappyTick(i);
        if (here)
        {
            int idle = 0;
            for (const settlers::Settler& s : settlers::g_settlers)
                idle += settlers::SiteOf(s) == i && s.work.empty();
            nvws::daily::IdleNow(true, idle, g_sites[i].idle);
        }
        if (here && (arrived || g_carry.pendingSpread))
        {
            if (arrived)
                ++g_arrivals, CropsOnArrival(i);
            Spread();  // ResetWorkshop on entering the settlement (wp 673-680), or an attack's damage owed after a load
        }
        else if (g_report && here)
            Report(-1, 0);  // an attack with nothing to spread (the settlers held, or no new damage): the line alone
    }
    Rest();
    if (g_fillOld)
    {
        g_fillOld = false;
        WriteVarsAll();  // once after a load: the values as this save has them
    }
}

#ifdef NVWS_TESTBUS
// the values are the selected site's (Rest: the settlement the player is in, else Wolfhorn; ws_daily_site picks one)
bool Value(void* a, const std::string& prop, float& v)
{
    if (prop.compare(0, 9, "ws_daily_") != 0)
        return false;
    Rest();
    nvws::daily::Carry c = g_carry;
    stores::In(g_at, c);  // the stores are the crate's
    if (prop == "ws_daily_modifier") v = (float)c.happinessModifier;
    else if (prop == "ws_daily_storedfood") v = (float)c.storedFood;
    else if (prop == "ws_daily_storedwater") v = (float)c.storedWater;
    else if (prop == "ws_daily_storedscrap") v = (float)c.storedScavenge;
    else if (prop == "ws_daily_missingfood") v = (float)c.missingFood;
    else if (prop == "ws_daily_missingwater") v = (float)c.missingWater;
    else if (prop == "ws_daily_missingbeds") v = (float)c.missingBeds;
    else if (prop == "ws_daily_sinceattack") v = (float)c.daysSinceLastAttack;
    else if (prop == "ws_daily_charisma") v = (float)Charisma();
    else if (prop == "ws_daily_closes") v = (float)g_closes;
    else if (prop == "ws_daily_timerpasses") v = (float)g_timerPasses;
    else if (prop == "ws_daily_updates") v = (float)g_updates;
    else if (prop == "ws_daily_overlimit") v = g_overLimit ? 1.f : 0.f;
    else if (prop == "ws_daily_storedcaps") v = (float)c.storedCaps;
    else if (prop == "ws_daily_near") v = PlayerNear() ? 1.f : 0.f;
    else if (prop == "ws_daily_attacks") v = (float)g_attacks;  // resolved off-screen
    else if (prop == "ws_daily_stubs") v = (float)g_stubs;      // with the player near (live attacks, ws_attack.inc)
    else if (prop == "ws_daily_spreads") v = (float)g_spreads;
    else if (prop == "ws_daily_strength") v = (float)g_lastStrength;
    else if (prop == "ws_daily_lastattack") v = (float)(int)c.lastAttack;  // 0 none, 1 won, 2 lost
    else if (prop == "ws_daily_attackerswin") v = g_lastResult.attackersWin ? 1.f : 0.f;
    else if (prop == "ws_daily_damage") v = g_lastResult.damage;
    else if (prop == "ws_daily_brahmin") v = (float)LiveBrahmin(g_at);       // the selected site's living brahmin
    else if (prop == "ws_daily_brahminrefs") v = (float)g_sites[g_at].brahmin.size();  // its list, dead ones included
    else if (prop == "ws_daily_brahminfirst")  // its first brahmin's ref, low 24 bits (FF + 6 hex digits)
        v = g_sites[g_at].brahmin.empty() ? 0.f : (float)(g_sites[g_at].brahmin[0] & 0xFFFFFFu);
    else if (prop == "ws_daily_fertilizer") v = (float)c.storedFertilizer;   // a Carry count (no item)
    else if (prop == "ws_daily_foodactual") v = (float)g_lastFoodActual;     // the last update's, any site
    else if (prop == "ws_daily_defense") v = (float)g_lastResult.defenseStrength;
    else if (prop == "ws_daily_stolencaps") v = (float)g_lastResult.stolenCaps;  // trade::StealCaps, from the workbench
    else if (prop == "ws_daily_damagecurrent") v = c.damageCurrent;
    else if (prop == "ws_daily_pending") v = c.pendingSpread ? 1.f : 0.f;
    else if (prop == "ws_daily_damaged") v = (float)g_damage.size();
    else if (prop == "ws_daily_wounded") v = (float)c.wounded;
    else if (prop == "ws_daily_cutfood") v = c.cut[0];
    else if (prop == "ws_daily_cutwater") v = c.cut[1];
    else if (prop == "ws_daily_cutsafety") v = c.cut[2];
    else if (prop == "ws_daily_cutpower") v = c.cut[3];
    else if (prop == "ws_daily_repairs") v = (float)g_repairs;
    else if (prop == "ws_daily_daystrength") v = (float)g_dayStrength;
    else if (prop == "ws_daily_reports") v = (float)g_reports;
    else if (prop == "ws_daily_repairrefused") v = (float)g_repairRefused;
    else if (prop == "ws_daily_mends") v = (float)g_mends;
    else if (prop == "ws_daily_mended") v = (float)g_mended;
    else if (prop == "ws_daily_destroyed") v = (float)g_destroyed;
    else if (prop == "ws_daily_revived") v = (float)g_revived;
    else if (prop == "ws_daily_current") v = g_current == g_at ? 1.f : 0.f;  // this site is F4's current workshop
    else if (prop == "ws_daily_site") v = (float)g_at;                        // the selected site (settle:: index)
    else if (prop == "ws_daily_currentsite") v = (float)g_current;            // F4's current workshop (-1 none)
    else if (prop == "ws_daily_lastday") v = (float)g_sites[g_at].lastDay;     // the site's own day count
    else if (prop == "ws_daily_container") v = HasContainer(g_at) ? 1.f : 0.f;
    else if (prop == "ws_daily_active") v = Active(g_at) ? 1.f : 0.f;
    else if (prop == "ws_daily_skips") v = (float)g_skips;                    // updates stopped at ws 485-490
    else if (prop == "ws_daily_happiness") v = settlers::g_happy;
    else if (prop == "ws_daily_stagger")  // the site's timer after the day boundary, in game hours
        v = (float)(nvws::daily::StaggerDays(g_at, NSites()) * 24.0);
    else if (prop == "ws_daily_arrivals") v = (float)g_arrivals;
    else if (prop == "ws_daily_repairfree") v = (float)g_repairFree;
    else if (prop == "ws_daily_dmgfood") v = c.resourceDamage[0];  // the damage ratings (what the daily repair lowers)
    else if (prop == "ws_daily_dmgwater") v = c.resourceDamage[1];
    else if (prop == "ws_daily_dmgsafety") v = c.resourceDamage[2];
    else if (prop == "ws_daily_dmgpower") v = c.resourceDamage[3];
    else if (prop == "ws_daily_repaircost")  // on a piece ref: the repair's total component count (-1: no recipe)
    {
        RepairQuote q = a ? Quote(a, settlers::SiteOfRef(a)) : RepairQuote();
        v = q.none ? -1.f : 0.f;
        for (const auto& it : q.cost)
            v += (float)it.second;
    }
    else if (prop == "ws_daily_piecedamage")  // on a piece ref: its damage, all ratings
    {
        auto it = a ? g_damage.find(FormID(a)) : g_damage.end();
        v = it == g_damage.end() ? 0.f : it->second.d[0] + it->second.d[1] + it->second.d[2] + it->second.d[3];
    }
    else if (prop.compare(0, 13, "ws_daily_var_") == 0)  // ws_daily_var_role|happiness|shortage|event|attacker|since|rank, on a ref
    {
        auto it = a ? g_written.find(FormID(a)) : g_written.end();
        if (it == g_written.end())
            v = -1.f;
        else
        {
            const std::string k = prop.substr(13);
            const Written& w = it->second;
            v = (float)(k == "role" ? w.role : k == "happiness" ? w.happiness : k == "shortage" ? w.shortage
                        : k == "event" ? w.event : k == "attacker" ? w.attacker : k == "since" ? w.since : w.rank);
        }
    }
    else
        return false;
    return true;
}

// ws_daily_attack S [away]: an attack of strength S now (no offset roll), as the daily roll would start it; "away"
// resolves it off-screen even with the player near (the lab stands at the ranch). ws_daily_spread: the next load's
// spread now, wherever the player is.
int FirstCallVerb(const std::vector<std::string>& t);  // ws_firstcall.inc
int UnhappyVerb(const std::vector<std::string>& t);     // ws_unhappy.inc
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)
{
    const std::string& c = t[0];
    if (c == "ws_daily_site")  // ws_daily_site ID|-: the site the values and verbs act on (-: the player's, else Wolfhorn)
    {
        g_valueSite = t.size() >= 2 && t[1] != "-" ? settle::Find(t[1]) : -1;
        Rest();
        modlab::Out("ws_daily_site: %d (%s), active %d, container %d, current %d, lastday %d", g_at, NameOf(g_at),
                    Active(g_at) ? 1 : 0, HasContainer(g_at) ? 1 : 0, g_current, g_sites[g_at].lastDay);
        modlab::Value("ws_daily_site", (float)g_at);
        return 1;
    }
    if (c.compare(0, 9, "ws_daily_") == 0)
        Rest();
    if (c == "ws_daily_attack" && t.size() >= 2)
    {
        int s = atoi(t[1].c_str());
        g_lastStrength = s;
        bool away = t.size() >= 3 && t[2] == "away";
        if (away || !PlayerNear())
            ResolveAway(s);
        else
            AttackNearby(s);
        settlers::Recalculate();
        WriteVars();
        modlab::Out("ws_daily_attack: strength %d, %s: attacks %d stubs %d, lastattack %d, damage %.0f, pending %d", s,
                    away ? "away (forced)" : PlayerNear() ? "near" : "away", g_attacks, g_stubs,
                    (int)g_carry.lastAttack, g_lastResult.damage, g_carry.pendingSpread ? 1 : 0);
        return 1;
    }
    if (c == "ws_daily_brahminroll" && t.size() >= 2)  // the brahmin roll fixed at N (0..100), or -1 random again
    {
        g_forceBrahminRoll = atoi(t[1].c_str());
        modlab::Out("ws_daily_brahminroll: %d", g_forceBrahminRoll);
        return 1;
    }
    if (c == "ws_daily_dice" && t.size() >= 2)  // the non-beacon dice fixed at X (0..1), or -1 random again
    {
        g_forceDice = (float)atof(t[1].c_str());
        modlab::Out("ws_daily_dice: %.3f", g_forceDice);
        return 1;
    }
    if (c == "ws_daily_repair" && t.size() >= 2)  // REF: R on that piece, as if under the crosshair in build mode
    {
        void* r = LookupForm(modlab::Hex(t[1]));
        bool ok = Repair(r);
        modlab::Out("ws_daily_repair: %08X %s: repairs %d refused %d, damaged pieces %u", r ? FormID(r) : 0,
                    ok ? "repaired" : "not repaired", g_repairs, g_repairRefused, (unsigned)g_damage.size());
        return 1;
    }
    if (c == "ws_daily_unhappy")
        return UnhappyVerb(t);
    if (c == "ws_daily_firstcall")
        return FirstCallVerb(t);
    if (c == "ws_daily_spread")
    {
        Spread();
        modlab::Out("ws_daily_spread: %u damaged pieces, %d wounded", (unsigned)g_damage.size(), g_carry.wounded);
        return 1;
    }
    return 0;
}
#endif
}  // namespace wsdaily

// ---------------------------------------------------------------------------------------------------
// ws_settlers.inc's hooks (declared there, before TargetOf)

float settlers::PortTarget(const Totals& t)
{
    nvws::daily::Carry c = wsdaily::g_carry;
    stores::In(wsdaily::g_at, c);  // the stores the consumption counts are the crate's
    float v = nvws::daily::Target(wsdaily::TotalsFrom(t), g_happy, wsdaily::Charisma(), c);
    return v < 0.f ? 0.f : v;  // no settlers: 0, as before
}

namespace wsdaily
{
// One real daily update of the selected site (F4's WorkshopScript.DailyUpdate(True), ws 453-514), inside the supply
// network: supply_math.h's Day through ws_daily_map.h's DayAt, with every linked site as it stands now.
void RunDay()
{
    using namespace settlers;
    const int i = g_at;
    if (i == WolfSite())
        ++settlers::g_updates;  // ws_settle_updates: Wolfhorn's, as before (review9 L3)
    ++UpdatesOf(i);  // a settler's first day ends at its own site's next update
    // the linked sites as they stand (their totals summed now), for the linked population and the transfer
    static nvws::supply::Network net;
    static nvws::settlement::SettlementState st[nvws::supply::kMaxSettlements];
    net = supply::Net();
    int reach[nvws::supply::kMaxSettlements];
    const int m = nvws::supply::Valid(net, i) ? nvws::supply::Reachable(net, i, reach) : 0;
    for (int k = 0; k < m; ++k)
    {
        At at(reach[k]);
        Recalculate();
    }
    Save();
    for (int k = 0; k < m; ++k)
    {
        const int j = reach[k];
        stores::In(j, g_sites[j].carry);  // what each linked crate holds (the transfer takes from it)
        const nvws::daily::Site& sj = g_sites[j];
        nvws::daily::ToState(TotalsFrom(g_siteTot[j], j), sj.happy, Charisma(), sj.carry, st[j]);
    }
    Recalculate();
    nvws::settlement::DailyRolls r;
    r.attract = Rand01();                                              // ws 524 RandomFloat(0, 1); ws_settle_roll
    r.guardRoll = 1 + std::min(99, (int)(Die() * 100.f));              // wp 796 RandomInt(1, 100)
    r.brahminRoll = std::min(100, (int)(Die() * 101.f));               // ws 530 RandomInt(0, 100)
    if (g_forceBrahminRoll >= 0)
        r.brahminRoll = g_forceBrahminRoll;  // ws_daily_brahminroll
    r.attack = Die();                                                  // ws 872 RandomFloat(0, 1)
    r.attackStrengthOffset = 0;  // wp 1631's roll comes after, in OnAttack (AttackStrength)
    float before = g_happy;
    stores::In(i, g_carry);  // the crate is the truth: its counts before the day
    const nvws::daily::Carry carry0 = g_carry;
    std::vector<std::pair<int, int>> stores0;  // the linked sites' stores, for a day run again
    for (int k = 0; k < m; ++k)
        stores0.push_back({st[reach[k]].storedFood, st[reach[k]].storedWater});
    g_carry.storedCaps = 0;  // no caps ledger (attack_theft_phase3): the income goes into the bench below
    nvws::daily::PluginTotals pt = TotalsFrom(g_tot, i);
    pt.unassigned = nvws::daily::IdleNow(PlayerNear(i), pt.unassigned, g_sites[i].idle);
    int healed = -1;
    nvws::settlement::SettlementState so;
    nvws::supply::TransferContext moved = {};
    nvws::settlement::DailyResult o =
        nvws::daily::DayAt(pt, g_happy, Charisma(), g_carry, r, net, st, i, g_current, &healed, &so, &moved);
    UInt32 recruit = 0;
    if (o.recruited && !(recruit = Recruit()))
    {
        // F4 counts the recruit from ws 527 on; one the plugin couldn't place isn't there: the day again without it
        Log("settlers: the beacon drew a settler, but none could be placed: the day runs again without the recruit");
        g_happy = before;
        g_carry = carry0;
        g_carry.storedCaps = 0;
        for (int k = 0; k < m; ++k)
            st[reach[k]].storedFood = stores0[k].first, st[reach[k]].storedWater = stores0[k].second;
        net = supply::Net();
        healed = -1;
        nvws::settlement::DailyRolls r2 = r;
        r2.attract = 1e9f;
        o = nvws::daily::DayAt(pt, g_happy, Charisma(), g_carry, r2, net, st, i, g_current, &healed, &so, &moved);
    }
    g_lastFoodActual = so.foodActual;  // ws 552 (tests: the brahmin bonus)
    for (int k = 0; k < m; ++k)  // what the transfer took from the linked workbenches (wp 1805-1810)
    {
        nvws::daily::Carry& cj = g_sites[reach[k]].carry;
        cj.storedFood = st[reach[k]].storedFood, cj.storedWater = st[reach[k]].storedWater;
    }
    const int caps = o.vendorIncomeAdded;
    g_carry.storedCaps = 0;
    // ws_settle_roll / ws_settle_chance: Wolfhorn's, as ws_settle_updates (20 Dec: a second site's update a moment
    // later set them back to -1 and the test read that)
    if (i == WolfSite())
        g_lastRoll = g_lastChance = -1.f;
    if (o.hasAttractChance)
    {
        if (i == WolfSite())
            g_lastRoll = r.attract, g_lastChance = o.attractChance;
        Log("settlers: %s: beacon roll %.3f against %.3f", NameOf(i), r.attract, o.attractChance);
    }
    if (o.recruited && recruit)
    {
        ++g_attracted;
        AfterRecruit(recruit, o.recruitIsGuard);
    }
    // ws 532 CreateActor(Self, True): beside the recruit (its spawn marker). Part of the attract step (ws 483), which F4
    // runs before the container check (ws 485-494): a site with no workbench container gets its brahmin too (review12 R1)
    if (o.brahminAdded && recruit)
    {
        if (UInt32 b = brahmin::Add(i, recruit))
            g_sites[i].brahmin.push_back(b);
        else
            Log("settlers: %s: the recruit's brahmin couldn't be placed (F4's CreateActor doesn't fail)", NameOf(i));
    }
    // the day's vendor income lands in the workbench now, inside the update (ws 733-748, DailyUpdateSurplusResources),
    // before CheckForAttack (ws 852): an attack today steals from it too (review8 F1). The port's population is ws 467's
    // start-of-day count plus this update's own recruit (ws 527), and the productivity is the start-of-day happiness's.
    if (!pt.noContainer)
        trade::Paid(i, caps, pt.vendorIncome, pt.pop + (o.recruited && recruit ? 1 : 0), so.linkedPopulation,
                    o.productivity);
    if (!pt.noContainer)  // the day's items, F4's order: transfer, consumption, production (before an attack's theft)
        stores::Out(i, carry0, g_carry, o, moved);
    if (pt.noContainer)
    {
        ++g_skips;
        Log("daily: %s has no workbench container: F4's update stops after the attract roll (ws 485-490): no "
            "production, consumption, income, repair or attack today (unclaimed, or its workbench isn't placed yet)",
            NameOf(i));
        Recalculate();
        WriteVars();
        return;
    }
    if (healed >= 0)  // the population repair healed a provisioner of this site (ws 785-790, supply_math.h HealOnRepair)
        supply::Wound(supply::SlotSettler(healed), false);
    if (g_current == i)  // RepairDamage at the current workshop (ws 813): the day's repair mends pieces
        MendPieces(carry0, o);
    if (o.attack)  // after the recruit (ws 852-853 re-reads Safety after CreateActor's auto-assign)
    {
        Log("settlers: %s: an attack (chance %.3f, strength %d before its roll)", NameOf(i), o.attackChance,
            o.attackStrength);
        OnAttack(o.attackStrength);
    }
    Recalculate();
    const nvws::daily::Carry& c = g_carry;
    Log("settlers: %s: daily update: happiness %.0f -> %.0f (target %.1f, modifier %d, %d settlers, %.1f linked); missing "
        "food %d water %d beds %d; stores %d food %d water %d scrap (+%d +%d +%d), %d caps",
        NameOf(i), before, g_happy, o.hasHappinessTarget ? so.happinessTarget : -1.f, c.happinessModifier, g_tot.pop,
        so.linkedPopulation, c.missingFood, c.missingWater, c.missingBeds, c.storedFood, c.storedWater, c.storedScavenge,
        o.foodAddedToWorkbench, o.waterAddedToWorkbench, o.scavengeAdded, caps);
    WriteVars();
    if (o.hasHappinessTarget)  // ws 661-671
        UnhappyDay(i, carry0.happinessModifier, g_carry.happinessModifier);
}
}  // namespace wsdaily

// the staggered daily updates (ws_daily_map.h PassPlan): every active site on its own timer, ascending, one at a time.
// prevDay: the game day before this one (-1: a first look or an older save: every site syncs, no update)
void settlers::PortDayWatch(int prevDay)
{
    using namespace wsdaily;
    Ensure();
    Save();
    const int n = (int)g_sites.size(), wolf = WolfSite();
    std::vector<int> last(n);
    std::vector<bool> act(n);
    for (int i = 0; i < n; ++i)
        last[i] = prevDay < 0 ? -1 : g_sites[i].lastDay, act[i] = Active(i);
    if (prevDay >= 0 && last[wolf] < 0)
        last[wolf] = prevDay;  // a sidecar from before the stagger: Wolfhorn's day is the game's, as before
    std::vector<int> order = nvws::daily::PassPlan(last, act, (double)DaysPassed(), n, kMaxCatchUpDays);
    for (int i = 0; i < n; ++i)
        g_sites[i].lastDay = last[i];
    if (order.empty())
        return;
    for (int i : order)
    {
        Use(i);
        RunDay();
    }
    Rest();
}

void settlers::PortSetWolfHappy(float h)
{
    using namespace wsdaily;
    Ensure();
    const int w = WolfSite();
    if (g_at == w)
        g_happy = h;
    else
        g_sites[w].happy = h;
}

float settlers::PortWolfHappy()
{
    using namespace wsdaily;
    Ensure();
    const int w = WolfSite();
    return g_at == w ? g_happy : g_sites[w].happy;
}

bool settlers::PortAssignWork(Settler& s, void* piece)
{
    UInt32 id = FormID(piece);
    const int site = SiteOfRef(piece);
    if (SiteOf(s) != site && supply::HomeOf(s.ref) < 0)
    {
        // F4: a settler assigned to another workshop's object moves there (AssignActorToObject calls
        // AddActorToWorkshop, wp 841-850)
        Log("settlers: %08X moves from settlement %d to %d (assigned to %08X)", s.ref, SiteOf(s), site, id);
        auto ar = wsdaily::g_arrive.find(s.ref);  // its first day keeps its length on the new site's clock (L3)
        if (ar != wsdaily::g_arrive.end())
            ar->second += (float)(wsdaily::UpdatesOf(site) - wsdaily::UpdatesOf(SiteOf(s)));
        const bool first = wsdaily::Empty(site);
        s.home = site;
        if (first)
            wsdaily::FirstCame(site);  // wp 1205-1213: an empty settlement's first settler
    }
    wsdaily::At at(site);
    int listed = -1, people = 0;
    bool done = wsdaily::AssignPass("assign", [&](nvws::settlement::AssignState& w, wsdaily::Pass& ps) {
        int obj = wsdaily::IndexOf(ps.ids, id);
        listed = obj, people = (int)ps.who.size();
        for (int a = 0; a < w.actorCount && obj >= 0 && a < (int)ps.who.size(); ++a)
            if (&g_settlers[ps.who[a]] == &s)
                nvws::settlement::ActionAssign(w, a, obj);
    });
    if (!done)  // past the port's limits: this piece alone, as a purifier is assigned
    {
        s.work.clear();
        Unassign(id);
        s.work.push_back(id);
        s.aiTarget = 0;
        Log("settlers: %08X works %08X (alone: past the port's limits)", s.ref, id);
    }
    else if (std::find(s.work.begin(), s.work.end(), id) == s.work.end())
    {
        Log("settlers: %08X isn't given %08X: settlement %d of %d, piece %d in its list, %d people, gone %d", s.ref, id, SiteOf(s), site,
            listed, people, build::IsGone(piece));
        return false;
    }
    wsdaily::WriteVars();
    return true;
}

void settlers::PortAssignBeds()
{
    wsdaily::Ensure();
    for (int i = 0; i < (int)wsdaily::g_sites.size(); ++i)
    {
        if (!wsdaily::HasSettlers(i))
            continue;
        wsdaily::At at(i);
        int before = wsdaily::g_changes;
        if (!wsdaily::AssignPass("beds", [](nvws::settlement::AssignState& w, wsdaily::Pass&) {
                nvws::settlement::TryToAssignBeds(w);
            }))
            wsdaily::NearestBeds();
        if (wsdaily::g_changes != before)
            wsdaily::WriteVars();  // the shortage value on a bed assigned or freed (settler_dialogue_vars.h:22)
    }
}

// the totals line's food and water markers count the stores, as F4's Workshop::RecalculateResources (ws_hud_map.h)
void settlers::PortStores(int& food, int& water)
{
    int scrap = 0;
    if (!stores::Ready())  // no stores.txt: the counts (review11 F1)
        food = wsdaily::g_carry.storedFood, water = wsdaily::g_carry.storedWater;
    else
        stores::Counts(wsdaily::g_at, food, water, scrap);  // the crate's
}

// a damaged piece counts its rating less its damage (the next load's spread), until it is repaired (R in build mode)
void settlers::PortDamageTotals(Totals& t)
{
    if (wsdaily::g_damage.empty())
        return;
    std::map<UInt32, wsdaily::Damage> keep;  // a scrapped or stored piece drops out
    build::ForEachPlaced([&](void* f) {
        auto it = wsdaily::g_damage.find(FormID(f));
        if (it == wsdaily::g_damage.end())
            return;
        keep[it->first] = it->second;
        if (SiteOfRef(f) != g_site)  // the selected settlement's totals
            return;
        float r[4];
        wsdaily::RatingsOf(f, r);
        const float* d = it->second.d;
        t.food -= std::min(d[0], r[0]);
        t.water -= std::min(d[1], r[1]);
        t.safety -= std::min(d[2], r[2]);
        t.powerMade -= std::min(d[3], r[3]);
    });
    wsdaily::g_damage.swap(keep);
}

// F4's IsDestroyed or IsDead (Workshop::CanStoreRef): on the damage list, or a turret just killed that isn't on it yet
bool build::NeedsRepair(void* piece)
{
    return piece && (wsdaily::g_damage.count(FormID(piece)) ||
                     (IsActorRef(piece) && settle::CondExec(settle::kGetDeadExec, piece) != 0));
}

// build mode, every frame (ws_build.inc's keys): the repair offer on a damaged piece under the crosshair, and R
void build::RepairKeys(void* t)
{
    bool key = KeyPressed(wsdaily::kRepairKey) && !menu::KeysElsewhere();  // every frame, so the edge stays right
    UInt32 id = t && wsdaily::g_damage.count(FormID(t)) ? FormID(t) : 0;
    clutter::g_yield = id != 0;  // clutter (its Tick runs after build's) drops its target and leaves R to the repair
    if (id != wsdaily::g_repairPrompted)
    {
        if (wsdaily::g_repairPrompted && !id)
            clutter::HudDropPrompt();
        wsdaily::g_repairPrompted = id;
        if (id)
        {
            wsdaily::RepairQuote q = wsdaily::Quote(t, settlers::SiteOfRef(t));
            char buf[256];
            if (q.ok)
                snprintf(buf, sizeof buf, "R) Repair (%s)", wsdaily::QuoteText(q, false).c_str());
            else
                snprintf(buf, sizeof buf, "Damaged. Repair needs %s", wsdaily::QuoteText(q, true).c_str());
            clutter::HudMessage(buf, true);
        }
    }
    else if (id)
        clutter::HudKeepPrompt();
    if (id && key)  // R is clutter's scrap key too: with a damaged piece under the crosshair, clutter has yielded
        wsdaily::Repair(t);
}

// power::PowerWarning: the repair offer comes first on a damaged piece
bool power::RepairPromptUp() { return wsdaily::g_repairPrompted != 0; }

// power::Pass: what a piece gives its grid (a damaged generator nothing, until repaired)
float power::MadeNow(UInt32 piece, float made)
{
    return nvws::daily::PowerMadeNow(made, wsdaily::g_damage.count(piece) != 0);
}
