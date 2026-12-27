// supply_math.h - Fallout 4's supply lines for NVWorkshop: the network of linked settlements, provisioners,
// the shared ratings and stores as DailyUpdate sees them, and the shared build components.
//
// Header-only C++17 on settlement_math.h (same conventions: no engine types, no allocation, every float operation
// through F()). Reference: lanes/tools/f4_supply_ref.py (same steps, same cites); research: SUPPLY_RESEARCH.md.
// Cites: ws = workshopscript.psc, wp = workshopparentscript.psc, npc = workshopnpcscript.psc (file lines);
// 0x14... = Fallout4.exe 1.10.163 functions in the F4 decomp.
//
// How F4 links settlements:
// - A link is an unordered pair of locations under WorkshopCaravanKeyword, held once
//   (BGSLocation::AddLocationLink 0x1403810b0 adds a pair it doesn't hold; RemoveLocationLink 0x140381330 takes it
//   out). So a second provisioner on the same pair adds nothing, and losing either one unlinks the pair.
// - "Linked" is everything reachable (CollectLinkedLocations, f4blk_140380000_1_f4.cpp): it grows a set from the
//   location until no pair adds a member, either end counting, and leaves the location itself out (0x1403851a0). A
//   chain A-B-C makes A and C linked too: for linked population, the food and water transfer and the components.
// - Script calls: AssignCaravanActorPUBLIC wp 983-1012 (link home-dest), TurnOnCaravanActor wp 1014-1026 (wounded:
//   unlink, healed: link, npc 103-108), UnassignActor's caravan part wp 1291-1306 (unlink), HandleActorDeath
//   wp 739-745 (unassign, removed from the workshop, -20 happiness modifier), ClearCaravansFromWorkshopPUBLIC
//   wp 1049-1062 (the player loses the settlement, ws 350).
// - A provisioner stays in its home settlement (its workshop ID doesn't change) and has no work object, so it
//   counts in the home's population and, as no worker, in its unassigned (SetUnassignedPopulationRating
//   wp 918-930): it scavenges there (ws 727). The caller counts it so (ProvisionersOf).
//
// Fixes: each flag off is F4 as written, on is the fix (Fixes::Recommended, PHASE3 2.1 and the research doc).
// APPROX(link-order): F4 reads the linked set out of a hash set; here it is in index (workshop ID) order. Only a
// fixed transfer's source order and float sums (by an ulp) depend on it. AddOtherContainers walks the engine's
// workshop list (DAT_1458e09b0), taken as index order too.
#pragma once
#include "settlement_math.h"

namespace nvws {
namespace supply {

using settlement::F;
using settlement::FMax;
using settlement::FMin;
using settlement::SettlementState;

const int kMaxSettlements = 32;
const int kMaxProvisioners = 64;
const float kActorDeathHappinessModifier = -20.0f;  // wp 22
const int kPlayer = -1;                              // ComponentSources: the player's inventory (0x1401f9090 end)

struct Fixes
{
    bool transferUntilMet = false;    // wp 1805-1810 ask every linked settlement for the whole need
    bool countWorkshopZero = false;   // wp 1777, 1801 `linkedWorkshopID > 0` skips workshop ID 0
    bool ownLinkedDamage = false;     // wp 1779 subtracts the asking settlement's population damage
    bool linkWhileAnyServes = false;  // a pair unlinks when any one of its provisioners goes
    static Fixes Literal() { return Fixes(); }
    static Fixes Recommended()
    {
        Fixes f;
        f.transferUntilMet = f.countWorkshopZero = f.ownLinkedDamage = f.linkWhileAnyServes = true;
        return f;
    }
};

struct Provisioner
{
    int home, dest;  // workshop IDs (home = its own workshop, wp 986)
    bool wounded;    // WorkshopActorWounded (npc 99-108)
    bool active;     // in CaravanActorAliases
};

struct Network
{
    int count;                               // settlements 0..count-1, index = workshop ID
    bool link[kMaxSettlements][kMaxSettlements];  // symmetric
    int provisioners;
    Provisioner p[kMaxProvisioners];
    Fixes fx;
};

inline void InitNetwork(Network& n, int count, const Fixes& fx = Fixes())
{
    n = Network();
    n.count = count < kMaxSettlements ? count : kMaxSettlements;
    n.fx = fx;
}

inline bool Valid(const Network& n, int i) { return i >= 0 && i < n.count; }
inline bool Linked(const Network& n, int a, int b) { return Valid(n, a) && Valid(n, b) && n.link[a][b]; }

inline bool Serves(const Network& n, int a, int b)  // an active, unwounded provisioner on the pair
{
    for (int k = 0; k < n.provisioners; ++k)
    {
        const Provisioner& q = n.p[k];
        if (q.active && !q.wounded && ((q.home == a && q.dest == b) || (q.home == b && q.dest == a)))
            return true;
    }
    return false;
}

inline void AddLink(Network& n, int a, int b)  // AddLocationLink 0x1403810b0: once per pair
{
    if (Valid(n, a) && Valid(n, b) && a != b)
        n.link[a][b] = n.link[b][a] = true;
}

inline void RemoveLink(Network& n, int a, int b)  // RemoveLocationLink 0x140381330
{
    if (!Valid(n, a) || !Valid(n, b))
        return;
    const bool keep = n.fx.linkWhileAnyServes && Serves(n, a, b);
    n.link[a][b] = n.link[b][a] = keep;
}

// CollectLinkedLocations: everything reachable from i, i left out, in index order (APPROX(link-order)).
inline int Reachable(const Network& n, int i, int out[kMaxSettlements])
{
    if (!Valid(n, i))
        return 0;
    bool seen[kMaxSettlements] = {};
    seen[i] = true;
    for (bool grew = true; grew;)  // the set grows until no pair adds a member
    {
        grew = false;
        for (int a = 0; a < n.count; ++a)
            for (int b = a + 1; b < n.count; ++b)
                if (n.link[a][b] && seen[a] != seen[b])
                    seen[a] = seen[b] = grew = true;
    }
    int m = 0;
    for (int j = 0; j < n.count; ++j)
        if (seen[j] && j != i)
            out[m++] = j;
    return m;
}

// wp 1777, 1801: WorkshopLocations.find(...) > 0
inline bool CountsAsLinked(const Network& n, int j) { return j > 0 || (n.fx.countWorkshopZero && j == 0); }

// ------------------------------------------------------------------ provisioners

// AssignCaravanActorPUBLIC (wp 983-1012). who < 0: a new provisioner from `home`. An existing one keeps its home
// (wp 986); UnassignActor (wp 987) drops its old pair first (wp 1297), so wp 994-996 never runs. Returns its index,
// or -1 when the table is full or an ID is out of range.
inline int Assign(Network& n, int who, int home, int dest)
{
    if (who < 0 || who >= n.provisioners)
    {
        if (n.provisioners >= kMaxProvisioners || !Valid(n, home) || !Valid(n, dest))
            return -1;
        who = n.provisioners++;
        n.p[who] = Provisioner();
        n.p[who].home = home;
    }
    else if (!Valid(n, dest))
        return -1;
    Provisioner& q = n.p[who];
    if (q.active)
    {
        const int old = q.dest;
        q.dest = dest;  // first, so linkWhileAnyServes doesn't count it on the old pair
        RemoveLink(n, q.home, old);
    }
    q.dest = dest;
    q.active = true;
    AddLink(n, q.home, dest);  // wp 1005
    return who;
}

// SetWounded (npc 103-108) -> TurnOnCaravanActor (wp 1014-1026). Wounded in a fight (OnEnterBleedout npc 307-313);
// healed when combat ends, on load (npc 287-291, 315-322), or by the daily update's population repair (HealOnRepair).
inline void SetWounded(Network& n, int who, bool wounded)
{
    if (who < 0 || who >= n.provisioners)
        return;
    Provisioner& q = n.p[who];
    q.wounded = wounded;
    if (!q.active)
        return;
    if (wounded)
        RemoveLink(n, q.home, q.dest);  // wp 1021
    else
        AddLink(n, q.home, q.dest);     // wp 1019
}

// WoundActor (wp 726-737): SetWounded, and a heal (wounded false) takes 1 off the home's population damage when it is
// above 0 (wp 733-734, ModifyResourceData clamps at 0, wp 2057). Wounding adds no damage (wp 732-734 test bWoundMe
// False). F4 calls it to heal only a wounded actor: combat over (npc 287-291), the 3D loading (npc 315-324,
// provwalk::OnLoaded), the repair (ws 789, HealOnRepair). st: all settlements, index = workshop ID (null: the network
// only; the caller applies the -1).
inline void WoundActor(Network& n, int who, bool wounded, SettlementState st[])
{
    if (who < 0 || who >= n.provisioners)
        return;
    SetWounded(n, who, wounded);
    if (!wounded && st && Valid(n, n.p[who].home))
    {
        float& d = st[n.p[who].home].resourceDamage[settlement::kPopulation];
        if (d > 0.0f)
            d = FMax(F(d - 1.0f), 0.0f);
    }
}

// UnassignActor's caravan part (wp 1291-1306): given a job, moved, or removed.
inline void Unassign(Network& n, int who)
{
    if (who < 0 || who >= n.provisioners || !n.p[who].active)
        return;
    n.p[who].active = false;
    RemoveLink(n, n.p[who].home, n.p[who].dest);  // wp 1297
}

// OnDeath (npc 300-305) -> HandleActorDeath (wp 739-745): unassigned and removed from its workshop (wp 1327-1335:
// population -1; it was counted unassigned), and the home's happiness modifier -20, clamped (wp 2274-2282).
// st: all settlements, index = workshop ID (null: the network only).
inline void Kill(Network& n, int who, SettlementState st[])
{
    if (who < 0 || who >= n.provisioners)
        return;
    Unassign(n, who);
    SettlementState* home = st && Valid(n, n.p[who].home) ? &st[n.p[who].home] : nullptr;
    if (home)  // any settler's death (wp 742-743: bCountsForPopulation)
    {
        home->population = home->population > 0 ? home->population - 1 : 0;
        home->unassigned = home->unassigned > 0 ? home->unassigned - 1 : 0;
        const float m = FMax(FMin(F(static_cast<float>(home->happinessModifier) + kActorDeathHappinessModifier),
                                  settlement::kHappinessModifierMax),
                             settlement::kHappinessModifierMin);
        home->happinessModifier = static_cast<int>(m);
    }
}

// ClearCaravansFromWorkshopPUBLIC (wp 1049-1062): every line from or to i goes (the player lost it, ws 350).
inline void ClearSettlement(Network& n, int i)
{
    for (int k = n.provisioners - 1; k >= 0; --k)  // wp 1051-1053 last first
        if (n.p[k].active && (n.p[k].home == i || n.p[k].dest == i))
            Unassign(n, k);
}

// Active provisioners whose home is i: the caller counts them in i's population and unassigned.
inline int ProvisionersOf(const Network& n, int i)
{
    int c = 0;
    for (int k = 0; k < n.provisioners; ++k)
        c += n.p[k].active && n.p[k].home == i;
    return c;
}

// ------------------------------------------------------------------ shared ratings and stores

// GetProductivityMultiplier (ws 904-907)
inline float Productivity(const SettlementState& s)
{
    return F(settlement::kMinProductivity +
             F(F(s.happiness / 100.0f) * F(1.0f - settlement::kMinProductivity)));
}

// GetLinkedPopulation (wp 1770-1789). The port keeps base = value, so GetPopulationDamage (wp 1695-1698) is
// resourceDamage[kPopulation]. As written it is the asking settlement's (wp 1779 passes workshopRef).
inline float LinkedPopulation(const Network& n, const SettlementState st[], int i, bool withProductivity)
{
    int r[kMaxSettlements];
    const int m = Reachable(n, i, r);
    float total = 0.0f;
    for (int k = 0; k < m; ++k)
    {
        const int j = r[k];
        if (!CountsAsLinked(n, j))  // wp 1777
            continue;
        const float dmg = st[n.fx.ownLinkedDamage ? j : i].resourceDamage[settlement::kPopulation];
        float pop = FMax(F(static_cast<float>(st[j].population) - dmg), 0.0f);  // wp 1779
        if (withProductivity)                                                   // wp 1780-1782
            pop = F(pop * Productivity(st[j]));
        total = F(total + pop);  // wp 1784
    }
    return total;
}

// TransferResourcesFromLinkedWorkshops (wp 1791-1817) for DailyUpdate's LinkedTransfer.
struct TransferContext
{
    const Network* n;
    SettlementState* st;  // all settlements, index = workshop ID
    int self;
    int movedFood, movedWater;  // into self, this update
    // what each linked workbench gave (STORES_REAL X1: ws_stores.inc moves those items from its crate), index = ID
    int fromFood[kMaxSettlements], fromWater[kMaxSettlements];
};

inline void TakeFromLinked(void* ctxp, int neededFood, int neededWater, int& storedFood, int& storedWater)
{
    TransferContext& c = *static_cast<TransferContext*>(ctxp);
    int r[kMaxSettlements];
    const int m = Reachable(*c.n, c.self, r);
    for (int k = 0; k < m; ++k)
    {
        const int j = r[k];
        if (!CountsAsLinked(*c.n, j))  // wp 1801
            continue;
        SettlementState& o = c.st[j];
        if (o.noContainer)  // wp 1799-1800 `If linkedContainer` (review9 N1)
            continue;
        if (neededFood > 0)  // wp 1805-1806 RemoveItem(food, neededFood): what it has, at most the need
        {
            const int x = settlement::IMin(neededFood, o.storedFood);
            o.storedFood -= x, storedFood += x, c.movedFood += x, c.fromFood[j] += x;
            if (c.n->fx.transferUntilMet)
                neededFood -= x;
        }
        if (neededWater > 0)  // wp 1809-1810
        {
            const int x = settlement::IMin(neededWater, o.storedWater);
            o.storedWater -= x, storedWater += x, c.movedWater += x, c.fromWater[j] += x;
            if (c.n->fx.transferUntilMet)
                neededWater -= x;
        }
    }
}

// RepairDamageToResource(Population) (ws 764-830), the provisioner part. With population damage (ws 775,
// GetPopulationDamage) and anything linked to i (ws 782-783, GetAllLinkedLocations: reachable, at repair time), the
// first wounded provisioner whose home is i, in CaravanActorAliases order (ws 785-787; index order here), is healed:
// WoundActor(False) (ws 789, wp 726-737) relinks its pair (SetWounded npc 103-108 -> wp 1019) and takes 1 off the
// population damage, and the function returns (ws 790). There is no current-workshop test on that branch, so it
// heals off-screen (B's blind case S08). Otherwise (ws 795-805), at the current workshop only, the first wounded
// workshop actor is healed; the port knows only provisioners as wounded, so it heals the first wounded active one of
// i (APPROX(wounded-settlers): a wounded settler ahead of it in GetWorkshopActors would be healed instead). Either
// way the damage drops by 1, clamped at 0, as the port's own repair already did (ws 811-812, wp 735-736), so only the
// relink is new here: so HealOnRepair heals through SetWounded, not WoundActor, whose -1 would be a second one (F4's
// heal path returns at ws 790, before the repair's own -1 at ws 810-812: one point either way). A provisioner alone on
// its pair, wounded, has nothing linked: away it stays wounded until its 3D loads (npc 315-324, provwalk::OnLoaded) or
// its combat ends (npc 287-291, provwalk::Wound); those heals go through WoundActor, with the -1.
// hurt: the population damage before the day (nothing changes it before the repair). Returns the healed index or -1.
inline int HealOnRepair(Network& n, int i, bool hurt, int currentWorkshop)
{
    if (!hurt || !Valid(n, i))
        return -1;
    int r[kMaxSettlements];
    if (Reachable(n, i, r) > 0)  // ws 782-783
        for (int w = 0; w < n.provisioners; ++w)  // ws 785-787
            if (n.p[w].active && n.p[w].home == i && n.p[w].wounded)
            {
                SetWounded(n, w, false);  // ws 789
                return w;                 // ws 790
            }
    if (i == currentWorkshop)  // ws 795-805
        for (int w = 0; w < n.provisioners; ++w)
            if (n.p[w].active && n.p[w].home == i && n.p[w].wounded)
            {
                SetWounded(n, w, false);
                return w;
            }
    return -1;
}

// One settlement's DailyUpdate inside the network (realUpdate false: the workshop-mode refresh): the linked population
// as GetLinkedPopulation gives it at ws 735 and 738 (nothing it reads changes earlier in the update), the transfer when
// short, and the population repair's heal (HealOnRepair). The others' updates run on their own timers; call this per
// settlement in any order. currentWorkshop: F4's WorkshopCurrentWorkshopID (-1: none of these). healed: the
// provisioner the repair healed, or -1.
inline settlement::DailyResult Day(Network& n, SettlementState st[], int i, const settlement::DailyRolls& r,
                                   bool realUpdate = true, TransferContext* moved = nullptr, int currentWorkshop = -1,
                                   int* healed = nullptr)
{
    st[i].linkedPopulation = LinkedPopulation(n, st, i, false);
    st[i].linkedPopulationProductive = LinkedPopulation(n, st, i, true);
    const bool hurt = st[i].resourceDamage[settlement::kPopulation] > 0.0f;  // ws 772, 775
    TransferContext c = {&n, st, i, 0, 0, {}, {}};
    settlement::LinkedTransfer t = {&c, &TakeFromLinked};
    settlement::DailyResult o = settlement::DailyUpdate(st[i], r, realUpdate, &t);
    // RepairDamage runs only in a real update (ws 501), after the transfer and vendor income, and not at a site with no
    // workbench container: its update returned at ws 485-490 (review9 L1)
    const int h = realUpdate && !st[i].noContainer ? HealOnRepair(n, i, hurt, currentWorkshop) : -1;
    if (moved)
        *moved = c;
    if (healed)
        *healed = h;
    return o;
}

// ------------------------------------------------------------------ build components

// CollectLinkedWorkshopContainers (0x140206e10): the current workbench's container, then every workshop whose
// location is linked (AddOtherContainers 0x1401f9090, the engine's workshop list order), then the player's inventory
// unless skipped. Building takes from them in that order (RemoveItemFromWorkshopContainers 0x140206fa0) and
// counts all of them (the shared container, RefillSharedWorkshopContainer 0x1401f5900). kPlayer marks the player.
inline int ComponentSources(const Network& n, int i, bool includePlayer, int out[kMaxSettlements + 2])
{
    int m = 0;
    if (!Valid(n, i))
        return 0;
    out[m++] = i;
    int r[kMaxSettlements];
    const int k = Reachable(n, i, r);
    for (int j = 0; j < k; ++j)
        out[m++] = r[j];
    if (includePlayer)
        out[m++] = kPlayer;
    return m;
}

// RemoveItemFromWorkshopContainers (0x140206fa0): from each source in order, min(what it has, what is left), until
// none is left. have[s] / took[s] are per source, in ComponentSources order. Returns what could not be taken.
inline int TakeComponents(const int have[], int sources, int need, int took[])
{
    for (int s = 0; s < sources; ++s)
    {
        took[s] = 0;
        if (need <= 0)
            continue;
        const int x = have[s] < need ? (have[s] > 0 ? have[s] : 0) : need;
        took[s] = x;
        need -= x;
    }
    return need > 0 ? need : 0;
}

inline int SharedCount(const int have[], int sources)
{
    int t = 0;
    for (int s = 0; s < sources; ++s)
        t += have[s] > 0 ? have[s] : 0;
    return t;
}

}  // namespace supply
}  // namespace nvws
