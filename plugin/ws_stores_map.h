// ws_stores_map.h: the workbench's real food, water and scrap (STORES_REAL.md, Opus A's design; Opus B's patch), the
// part with no engine types (lanes/port/stores_test.cpp and daily_adapter_test.cpp run it on the host).
//
// The crate is the truth: the port (settlement_math.h, supply_math.h) stays on counts, and ws_stores.inc reads the
// crate's counts into the Carry before each port call (In) and turns the port's change into item operations after it
// (Out, Stolen), in F4's order: the linked transfer (wp 1805-1810), consumption (DailyUpdateConsumeResources), then
// production (DailyUpdateSurplusResources: ProduceFood wp 2830-2872, water, scrap); an attack's theft after the day's
// income (wp 1681-1689). What is taken comes off in the container's own inventory order, as F4's RemoveItem(keyword)
// walks its container: here the crate's ExtraContainerChanges list, to which New Vegas appends a new kind of item at
// the tail (InventoryChanges 0x004c3380 AddTail), so the oldest kinds go first.
#pragma once
#include "ws_daily_map.h"
#include <cmath>
#include <utility>
#include <vector>

namespace nvws {
namespace stores {

using Items = std::vector<std::pair<unsigned, int>>;  // item, count, in the container's list order

enum Set { kFood = 0, kWater = 1, kScrap = 2, kSets = 3 };

inline int Count(const Items& have)
{
    int n = 0;
    for (const auto& x : have)
        n += x.second > 0 ? x.second : 0;
    return n;
}

// F4's RemoveItem(keyword, n): walk the container's list in order, take what each entry has, at most n in all
inline Items Take(const Items& have, int n)
{
    Items out;
    for (const auto& x : have)
    {
        if (n <= 0)
            break;
        const int k = x.second < n ? x.second : n;
        if (k > 0)
            out.push_back({x.first, k}), n -= k;
    }
    return out;
}

// a container model for the host tests (and the order the plugin expects): removing drops an entry that reaches 0,
// adding a kind not there appends it (0x004c3380's AddTail)
inline void Remove(Items& have, const Items& take)
{
    for (const auto& t : take)
        for (size_t i = 0; i < have.size(); ++i)
            if (have[i].first == t.first)
            {
                have[i].second -= t.second;
                if (have[i].second <= 0)
                    have.erase(have.begin() + i);
                break;
            }
}
inline void Add(Items& have, const Items& add)
{
    for (const auto& a : add)
    {
        bool found = false;
        for (auto& h : have)
            if (h.first == a.first)
            {
                h.second += a.second, found = true;
                break;
            }
        if (!found && a.second > 0)
            have.push_back(a);
    }
}
// several units of the same item, one entry each in pick order, folded into one entry per item (first pick's place)
inline Items Fold(const std::vector<unsigned>& units)
{
    Items out;
    for (unsigned u : units)
        Add(out, Items{{u, 1}});
    return out;
}

// F4's food types (WorkshopFoodTypes): one per kind of harvest among the worked crops, rating = the crops' food rating
struct FoodType
{
    unsigned item;
    float rating;
};

// ProduceFood's pick for one unit (wp 2838-2861): chance[k] = rating[k] / total (the day's production, not the ratings'
// sum: with a small day the first types take every unit), cumulative in type order; the first with roll <= it wins.
// -1: none (the fallback, wp 2870)
inline int PickFood(const std::vector<FoodType>& types, int total, float roll)
{
    if (total <= 0)
        return -1;
    float cur = 0.0f;
    for (size_t k = 0; k < types.size(); ++k)
    {
        cur = settlement::F(cur + settlement::F(types[k].rating / static_cast<float>(total)));  // wp 2840, 2855
        if (roll <= cur)                                                                         // wp 2857
            return static_cast<int>(k);
    }
    return -1;
}

// ProduceFood (wp 2830-2872): total units, one roll each; the fallback (LVLI 00026832's stand-in) by one more roll,
// uniform. dice() returns [0, 1].
template <class Dice>
inline Items ProduceFood(const std::vector<FoodType>& types, int total, const std::vector<unsigned>& fallback,
                         Dice& dice)
{
    std::vector<unsigned> units;
    for (int u = 0; u < total; ++u)  // wp 2848
    {
        const int k = PickFood(types, total, dice());
        if (k >= 0)
            units.push_back(types[k].item);  // wp 2866
        else if (!fallback.empty())          // wp 2870, APPROX(food-fallback)
        {
            int i = static_cast<int>(dice() * static_cast<float>(fallback.size()));
            units.push_back(fallback[i < 0 ? 0 : i >= (int)fallback.size() ? (int)fallback.size() - 1 : i]);
        }
    }
    return Fold(units);
}

// scavenging (LVLI 00026839 through the recipes' component table: tools/stores.py): n units, one item each, by weight
template <class Dice>
inline Items Scavenge(int n, const std::vector<std::pair<unsigned, int>>& table, Dice& dice)
{
    int total = 0;
    for (const auto& t : table)
        total += t.second;
    std::vector<unsigned> units;
    for (int u = 0; u < n && total > 0; ++u)
    {
        int r = static_cast<int>(dice() * static_cast<float>(total));
        if (r >= total)
            r = total - 1;
        for (const auto& t : table)
            if ((r -= t.second) < 0)
            {
                units.push_back(t.first);
                break;
            }
    }
    return Fold(units);
}

// One day's change in counts, from the port: what came in from linked workbenches, what the settlers took from the
// crate (after the day's production was used up), and what production added. consumed = before + in + added - after;
// scrap is never consumed. ok: no count went below 0 and the numbers add up.
struct Delta
{
    int in[2] = {0, 0};        // food, water from linked workbenches
    int consumed[2] = {0, 0};  // food, water taken from the crate
    int added[3] = {0, 0, 0};  // food, water, scrap produced
    bool ok = true;
};
inline Delta DayDelta(const daily::Carry& before, const daily::Carry& after, const settlement::DailyResult& o,
                      int movedFood, int movedWater)
{
    Delta d;
    d.in[0] = movedFood, d.in[1] = movedWater;
    d.added[0] = o.foodAddedToWorkbench, d.added[1] = o.waterAddedToWorkbench, d.added[2] = o.scavengeAdded;
    d.consumed[0] = before.storedFood + movedFood + d.added[0] - after.storedFood;
    d.consumed[1] = before.storedWater + movedWater + d.added[1] - after.storedWater;
    d.ok = d.consumed[0] >= 0 && d.consumed[1] >= 0 && after.storedFood >= 0 && after.storedWater >= 0 &&
           after.storedScavenge - before.storedScavenge == d.added[2];
    return d;
}

// The item operations of a day on one crate, in F4's order (the host tests replay them on a model; ws_stores.inc runs
// the same steps on the real crate). have: the crate's food, water and scrap, list order. fromLinked: what each linked
// crate gives (already taken from it). Returns false when the day asks for more than the crate has.
struct DayOps
{
    Items in[2];          // food, water in from linked crates
    Items consumed[2];    // food, water taken
    Items produced[3];    // food, water, scrap added
};
template <class Dice>
inline bool PlanDay(const Items have[kSets], const Delta& d, const Items fromLinked[2], const std::vector<FoodType>& types,
                    const std::vector<unsigned>& fallback, unsigned waterOut,
                    const std::vector<std::pair<unsigned, int>>& scavenge, Dice& dice, DayOps& ops)
{
    if (!d.ok)
        return false;
    Items cur[2] = {have[0], have[1]};
    for (int k = 0; k < 2; ++k)
    {
        ops.in[k] = fromLinked[k];
        Add(cur[k], fromLinked[k]);                     // wp 1805-1810: the linked items arrive first
        ops.consumed[k] = Take(cur[k], d.consumed[k]);  // then the settlers eat and drink
        if (Count(ops.consumed[k]) != d.consumed[k])
            return false;
    }
    ops.produced[0] = ProduceFood(types, d.added[0], fallback, dice);
    ops.produced[1] = d.added[1] > 0 ? Items{{waterOut, d.added[1]}} : Items();
    ops.produced[2] = Scavenge(d.added[2], scavenge, dice);
    return true;
}

// an old save's stores (sidecar version 6 or older: counts), paid into the crate once (LANES ruling: migration only)
struct Owed
{
    int n[kSets] = {0, 0, 0};
    bool Any() const { return n[0] > 0 || n[1] > 0 || n[2] > 0; }
};

// The crate is the truth only with the item sets (stores.txt) loaded.
// Without the sets no item is in any set: In would read 0 for everything, Out would add nothing, and PayOwed would
// "pay" an old save's stores as no items and forget them (review11 F1). So without them the stores stay counts (the
// port's, in the Carry) and owed stays owed until the file is there.
inline bool CrateIsTruth(bool setsLoaded) { return setsLoaded; }

// What a save writes for a site while the sets are missing: the counts the port kept this session go into the owed
// counts (@stores), since @carry writes the stores as 0 in version 7; with the file back, PayOwed pays them in. On a
// copy: the live Carry keeps its counts.
inline daily::Site CountsKept(const daily::Site& s)
{
    daily::Site w = s;
    const int c[kSets] = {s.carry.storedFood, s.carry.storedWater, s.carry.storedScavenge};
    for (int k = 0; k < kSets; ++k)
        w.owed[k] += c[k] > 0 ? c[k] : 0;
    w.carry.storedFood = w.carry.storedWater = w.carry.storedScavenge = 0;
    return w;
}

// The settlements page's Stores button (ws_stores.inc OpenCrate): whether a site's crate may be opened now, and if not
// why, first reason first. F4 opens a workshop's inventory at its bench, so only while the player is inside that
// settlement; the page says "go there" for kNotThere. No crate yet with a workbench standing: OpenCrate places it under
// the bench (as trade::Paid), so only a site whose crate can't be made is kNoCrate.
enum class OpenWhy
{
    kOpen,
    kNoSite,      // not a settlement
    kNoPlayer,    // no player, or dead
    kNotThere,    // the player is elsewhere: "go there"
    kNoContainer, // a site with no workbench container (F4: nothing to open)
    kMenu,        // menu mode: the player's Activate returns true and opens nothing (0x00573170)
    kNoCrate,     // no crate and none can be placed
};
struct OpenState
{
    bool site = true, player = true;
    int playerAt = -1;  // the settlement the player is in (-1: none)
    bool container = true, menu = false, crate = true;
};
inline OpenWhy CanOpen(int site, const OpenState& s)
{
    if (!s.site)
        return OpenWhy::kNoSite;
    if (!s.player)
        return OpenWhy::kNoPlayer;
    if (s.playerAt != site)
        return OpenWhy::kNotThere;
    if (!s.container)
        return OpenWhy::kNoContainer;
    if (s.menu)
        return OpenWhy::kMenu;
    if (!s.crate)
        return OpenWhy::kNoCrate;
    return OpenWhy::kOpen;
}
inline const char* OpenWhyText(OpenWhy w)
{
    switch (w)
    {
    case OpenWhy::kOpen: return "opened";
    case OpenWhy::kNoSite: return "no such settlement";
    case OpenWhy::kNoPlayer: return "no player";
    case OpenWhy::kNotThere: return "the player isn't there (go there)";
    case OpenWhy::kNoContainer: return "no workbench container";
    case OpenWhy::kMenu: return "a menu is open";
    case OpenWhy::kNoCrate: return "no crate (place the workbench)";
    }
    return "?";
}

// The workbench's storage crate (ws_build.inc BenchRef; review14 S1). The crate is hidden kUnder units under the
// menu's workbench. Its base is our own NVWS_StoreCrate (settlers_esp.py, CONT 0xF2E1), which the build menu doesn't
// offer, so a crate the player builds is never taken for it. Before 11 the crate was a CrateShippingEmpty, a base the
// player can build (costs.txt: nv 00124824): an old save's crate of that base is adopted only when it is the bench's
// own, where BenchRef put it (within kNear in x and y, and in z of kUnder below the bench), and then migrated once (its
// items into a new crate of our base, the old one deleted). Any other CrateShippingEmpty is the player's.
// With an older NVWorkshop.esp (no CONT 0xF2E1) `own` is the old base: then only the one under the bench counts.
const float kUnder = 300.f, kNear = 64.f, kNearZ = 100.f;
struct CrateRef
{
    unsigned id = 0, base = 0;
    float x = 0, y = 0, z = 0;
    bool deleted = false;
};
struct CratePick
{
    int at = -1;           // index into the refs, -1: none
    bool migrate = false;  // the old base's crate: move its items into a new one of `own`
};
inline bool UnderBench(const CrateRef& r, const float bench[3])
{
    return std::fabs(r.x - bench[0]) < kNear && std::fabs(r.y - bench[1]) < kNear &&
           std::fabs(r.z - (bench[2] - kUnder)) < kNearZ;
}
inline CratePick PickCrate(const std::vector<CrateRef>& refs, const float bench[3], unsigned own, unsigned old)
{
    CratePick p, o;
    for (size_t i = 0; i < refs.size(); ++i)
    {
        const CrateRef& r = refs[i];
        if (r.deleted)
            continue;
        if (r.base == own && own != old && std::fabs(r.x - bench[0]) < kNear && std::fabs(r.y - bench[1]) < kNear)
            p.at = (int)i;  // only storage crates have our base: x, y tell which bench's; the last wins
        else if (r.base == old && UnderBench(r, bench))
            o.at = (int)i, o.migrate = own != old;
    }
    return p.at >= 0 ? p : o;
}

}  // namespace stores
}  // namespace nvws
