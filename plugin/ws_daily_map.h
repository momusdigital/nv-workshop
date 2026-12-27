// ws_daily_map.h: the plugin's settlement, mapped onto the exact Fallout 4 port (lanes/port/settlement_math.h) and back.
// No engine types: ws_daily.inc fills these structs from the game, and lanes/port/daily_adapter_test.cpp fills them from
// the daily test cases, so the same mapping runs in both.
//
// What maps where:
// - PluginTotals: settlers::Totals (ws_settlers.inc Recalculate) -> SettlementState's ratings. population = live settlers,
//   unassigned = settlers with no work, food/water/safety = the worked and powered pieces' ratings, power = power made,
//   beds = the beds' rating, bonusHappiness = the worked happiness items (as the old TargetOf added them), radio =
//   a powered beacon, scavengeGeneral = the worked scavenging stations (ws 728: a station's worker is not unassigned,
//   so without it the station lowered the day's scrap). The plugin has no robots: robots 0, brahmin = the site's
//   living brahmin (ws_brahmin.inc, BRAHMIN.md), and shelteredBeds is the caller's (ws_daily.inc passes the beds that
//   pass F4's CheckBed, settlers::Sheltered, since 20 Dec; before, every bed). vendorIncome is the settlement's stores' rating
//   (ws_trade.inc), so F4's vendor income (ws 733-748) runs inside the daily update. noContainer: a settlement with
//   no workbench container (ws 485-490).
// - Carry: the workbench values F4 keeps that the plugin had no place for (happiness modifier, days since the last
//   attack, damage, the workbench's stored food, water, scrap, fertilizer and caps, the last missing counts). ws_daily.inc
//   keeps them in <save>.nvws ("daily"). Happiness stays settlers::g_happy.
// - Assignment: the placed pieces that have a rating, in build::ForEachPlaced order, become AssignObjects (APPROX(object-
//   order): F4's GetWorkshopResourceObjects order is not known for New Vegas; placement order stands in); the settlers,
//   in g_settlers order (GetWorkshopActors order), become AssignActors.
// - Away attacks: ResolveAttack on the same state. F4 cuts the workbench's ratings and keeps them cut until the player
//   next loads the location; the plugin sums its ratings from the pieces every time, so Carry keeps the cut per
//   resource and ToState takes it off. When the player comes near, Spread runs SpreadDamageOnLoad on the pieces that
//   count (RatedPiece, placement order: APPROX(object-order)) and the damage moves onto the pieces themselves.
#pragma once
#include "port/settlement_math.h"
#include "port/settler_dialogue_vars.h"
#include "port/supply_math.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace nvws {
namespace daily {

using namespace nvws::settlement;

struct PluginTotals
{
    float food = 0, water = 0, safety = 0, power = 0, beds = 0, shelteredBeds = 0, happy = 0, radio = 0;
    float scavengeGeneral = 0;  // the worked scavenging stations' rating (ratings.txt "scavenge")
    int pop = 0, unassigned = 0;
    int brahmin = 0;           // the site's living brahmin (F4's WorkshopRatingBrahmin base value, ws 469)
    float vendorIncome = 0;    // the settlement's stores' VendorIncome rating (ws_trade.inc StoreRating), before x2
    bool noContainer = false;  // the settlement has no workbench container (ws 485-490: the update stops after attract)
};

struct Carry
{
    int happinessModifier = 0;
    int daysSinceLastAttack = 0;  // F4's int starts at 0 (WorkshopScript DaysSinceLastAttack)
    float damageCurrent = 0, damageMax = 0;
    float resourceDamage[5] = {0, 0, 0, 0, 0};
    int storedFood = 0, storedWater = 0, storedScavenge = 0, storedFertilizer = 0, storedCaps = 0;
    int missingFood = 0, missingWater = 0, missingBeds = 0;
    float happinessTarget = kStartingHappinessTarget;  // F4's stored HappinessTarget (what the first settler starts at)
    bool hasMissing = false;  // a real daily update with settlers has written missingFood and missingWater
    // away attacks
    dialogue::LastAttack lastAttack = dialogue::LastAttack::None;  // the most recent one (the greeting's event)
    int attacker = 0;  // and who came (ws_attack_map.h AttackerCode; 0 not known)
    float cut[4] = {0, 0, 0, 0};  // food, water, safety, power the attack took off the ratings until the next load
    bool pendingSpread = false;   // damage waits for SpreadDamageOnLoad (the player's next visit)
    int wounded = 0;              // settlers wounded by the last spread (a count only: the plugin has no wounded state)
};

// a rating with an away attack's cut taken off (ResolveAttack's wp 1761-1762, clamped at 0 as wp 2057)
inline float Cut(float rating, float cut) { return cut > 0 ? FMax(F(rating - cut), 0.0f) : rating; }

inline void ToState(const PluginTotals& t, float happiness, int charisma, const Carry& c, SettlementState& s)
{
    InitState(s);
    s.population = t.pop;
    s.robots = 0;
    s.brahmin = t.brahmin;
    s.unassigned = t.unassigned;
    s.beds = static_cast<int>(t.beds);
    s.shelteredBeds = static_cast<int>(t.shelteredBeds);
    s.food = Cut(t.food, c.cut[kFood]);
    s.water = Cut(t.water, c.cut[kWater]);
    s.safety = Cut(t.safety, c.cut[kSafety]);
    s.power = Cut(t.power, c.cut[kPower]);
    s.happiness = happiness;
    s.happinessModifier = c.happinessModifier;
    s.happinessTarget = c.happinessTarget;
    s.bonusHappiness = static_cast<int>(t.happy);
    s.daysSinceLastAttack = c.daysSinceLastAttack;
    s.damageCurrent = c.damageCurrent;
    s.damageMax = c.damageMax;
    s.vendorIncome = t.vendorIncome;
    s.scavengeGeneral = t.scavengeGeneral;
    s.noContainer = t.noContainer;
    for (int k = 0; k < 5; ++k)
        s.resourceDamage[k] = c.resourceDamage[k];
    s.missingFood = c.missingFood;
    s.missingWater = c.missingWater;
    s.missingBeds = c.missingBeds;
    s.storedFood = c.storedFood;
    s.storedWater = c.storedWater;
    s.storedScavenge = c.storedScavenge;
    s.storedFertilizer = c.storedFertilizer;
    s.storedCaps = c.storedCaps;
    s.charisma = charisma;
    s.radio = t.radio > 0;
}

inline void FromState(const SettlementState& s, Carry& c, float& happiness)
{
    happiness = s.happiness;
    c.happinessModifier = s.happinessModifier;
    c.happinessTarget = s.happinessTarget;
    c.daysSinceLastAttack = s.daysSinceLastAttack;
    c.damageCurrent = s.damageCurrent;
    c.damageMax = s.damageMax;
    for (int k = 0; k < 5; ++k)
        c.resourceDamage[k] = s.resourceDamage[k];
    c.storedFood = s.storedFood;
    c.storedWater = s.storedWater;
    c.storedScavenge = s.storedScavenge;
    c.storedFertilizer = s.storedFertilizer;
    c.storedCaps = s.storedCaps;
    c.missingFood = s.missingFood;
    c.missingWater = s.missingWater;
    c.missingBeds = s.missingBeds;
}

// The day boundary: DailyUpdate(bRealUpdate = true) on the plugin's settlement. happiness and c are updated; s_out (if
// given) gets the state after the update (the test reads it).
inline DailyResult Day(const PluginTotals& t, float& happiness, int charisma, Carry& c, const DailyRolls& r,
                       SettlementState* s_out = nullptr)
{
    SettlementState s;
    ToState(t, happiness, charisma, c, s);
    DailyResult o = DailyUpdate(s, r, true);
    FromState(s, c, happiness);
    // F6 (kept, script-literal): with no settlers DailyUpdate writes no missing counts (ws 572-574), so the last ones
    // stay, as on F4's workbench. A newcomer after everyone left reads them until the next daily update with settlers.
    if (o.hasHappinessTarget)
        c.hasMissing = true;
    if (s_out)
        *s_out = s;
    return o;
}

// The target happiness is heading for now (the menu's line): the refresh F4 runs when workshop mode closes, on a copy.
// -1 with no settlers (F4 leaves HappinessTarget alone then).
inline float Target(const PluginTotals& t, float happiness, int charisma, const Carry& c)
{
    SettlementState s;
    ToState(t, happiness, charisma, c, s);
    DailyResult o = RefreshAfterWorkshopMode(s);
    return o.hasHappinessTarget ? s.happinessTarget : -1.f;
}

// Workshop mode closed (after the assignment pass and Recalculate): the refresh writes MissingBeds (ws 636).
inline void Refresh(const PluginTotals& t, float happiness, int charisma, Carry& c)
{
    SettlementState s;
    ToState(t, happiness, charisma, c, s);
    RefreshAfterWorkshopMode(s);
    c.missingBeds = s.missingBeds;
    c.happinessTarget = s.happinessTarget;  // ws 644
}

// The first settler of an empty settlement came outside a daily update (a job here, the beacon's first call): t has it
// in already. ResetHappiness runs DailyUpdate(False) first (wp 1247), so the settlement starts at the target it earns,
// 20 at least.
inline void FirstSettlerCame(const PluginTotals& t, float& happiness, int charisma, Carry& c)
{
    SettlementState s;
    c.happinessModifier = 0;
    ToState(t, happiness, charisma, c, s);
    RefreshAfterWorkshopMode(s);
    settlement::FirstSettler(s, s.happinessTarget);
    c.missingBeds = s.missingBeds;
    c.happinessModifier = s.happinessModifier, c.daysSinceLastAttack = s.daysSinceLastAttack;
    c.happinessTarget = s.happinessTarget, happiness = s.happiness;
}

// ------------------------------------------------------------------ away attacks
// Papyrus RandomInt(lo, hi) (both ends included) from a die u in [0, 1)
inline int RandomInt(int lo, int hi, float u)
{
    int n = lo + static_cast<int>(u * static_cast<float>(hi - lo + 1));
    return n > hi ? hi : n < lo ? lo : n;
}

// CalculateAttackStrength (wp 1627-1632) with its RandomInt(-s/2, s/2): DailyUpdate gives the strength with no offset
// (DailyRolls.attackStrengthOffset 0, so s itself), and this adds the roll.
inline int AttackStrength(int base, float u)
{
    return IMin(base + RandomInt(-(base / 2), base / 2, u), kMaxAttackStrength);
}

// The attack quest's own roll (WorkshopAttackScript.OnStoryScript, was 116-123), before anything else reads the strength:
// the story event's value s (DailyUpdate's AttackStrength) gets s += RandomInt((int)(s * randomAttackStrengthMin), s),
// with no cap (maxAttackStrength caps CalculateAttackStrength only). randomAttackStrengthMin is the script's default
// 0.699999988 (was 28); a quest's own value would override it (quest data, not read). An s of 0 is computed again
// (was 118-120): the script calls CalculateAttackStrength on GetTotalFoodRating and GetTotalWaterRating alone, and
// this calls AttackStrength on the daily update's base, which also counts the stores. There is no difference in
// behaviour: s is 0 only when that base is 0, and then both give 0 (RandomInt(0, 0) = 0). CheckResolveAttack passes this
// strength to ResolveAttack (was 106-110), so the off-screen attack uses it, and so would the spawn count (was 125-130).
const float kRandomAttackStrengthMin = 0.699999988f;

inline int QuestStrength(int s, int base, float u)
{
    if (s == 0)
        return AttackStrength(base, u);
    if (!(kRandomAttackStrengthMin < 1.0f))
        return s;
    const int lo = static_cast<int>(F(F(static_cast<float>(s)) * kRandomAttackStrengthMin));  // Papyrus "as Int"
    return s + RandomInt(lo, s, u);
}

// ResolveAttack's rolls from dice in [0, 1): attack and defense RandomInt(0, 100) (wp 1658, 1660), damage u as is
inline AttackRolls MakeAttackRolls(int strength, float uAttack, float uDefense, const float uDamage[5])
{
    AttackRolls r = AttackRolls();
    r.attackStrength = strength;
    r.attackRoll = RandomInt(0, 100, uAttack);
    r.defenseRoll = RandomInt(0, 100, uDefense);
    for (int k = 0; k < 5; ++k)
        r.damageRoll[k] = uDamage[k];
    return r;
}

// An attack while the player is away (WorkshopParentScript.ResolveAttack). t is the plugin's totals as the pieces give
// them (no cut). c gets the days since the attack (0), the damage, the stores after the theft, the cut and the outcome.
inline AttackResult Attack(const PluginTotals& t, float happiness, int charisma, Carry& c, const AttackRolls& r,
                           SettlementState* s_out = nullptr)
{
    SettlementState s;
    ToState(t, happiness, charisma, c, s);
    AttackResult o;
    ResolveAttack(s, r, o);
    float h;
    FromState(s, c, h);
    const float before[4] = {t.food, t.water, t.safety, t.power};
    const float after[4] = {s.food, s.water, s.safety, s.power};
    for (int k = 0; k < 4; ++k)
        c.cut[k] = F(before[k] - after[k]);
    c.lastAttack = dialogue::OutcomeOf(o);
    if (o.newDamageApplied)
        c.pendingSpread = true;
    if (s_out)
        *s_out = s;
    return o;
}

// A placed piece as the next load's spread sees it: what it counts toward each rating now (Recalculate's rules: worked
// and powered), and the damage it already carries (a damaged piece is skipped: the spread takes undamaged ones).
struct RatedPiece
{
    float rating[4] = {0, 0, 0, 0};  // food, water, safety, power
    float damage[4] = {0, 0, 0, 0};
};

inline bool Damaged(const RatedPiece& p)
{
    return p.damage[0] > 0 || p.damage[1] > 0 || p.damage[2] > 0 || p.damage[3] > 0;
}

// RecalculateResourceDamageForResource (wp 1464-1467, GetWorkshopResourceDamage): each damage rating in touched[] is set
// to the total damage the pieces carry in that resource. F4 runs it from RecalculateResourceDamage (wo 333-347) for
// every resource the object has a value in, when an object is destroyed (HandleDestruction, wo 318-331) and when one is
// whole again (its destruction stage back to 0, wo 357-359).
inline void DamageRatingsFromPieces(const std::vector<RatedPiece>& pieces, const bool touched[4], Carry& c)
{
    for (int k = 0; k < 4; ++k)
        if (touched[k])
        {
            float sum = 0.0f;
            for (const RatedPiece& p : pieces)
                sum = F(sum + p.damage[k]);
            c.resourceDamage[k] = sum;
        }
}

// The resources a piece has a value in (GetBaseValue > 0, wo 342-343): what it counts toward, or carries damage in.
inline void Touch(const RatedPiece& p, bool touched[4])
{
    for (int k = 0; k < 4; ++k)
        if (p.rating[k] > 0 || p.damage[k] > 0)
            touched[k] = true;
}

// The player is near again: ResetWorkshop's damage pass (wp 1825-1948), what the port's SpreadDamageOnLoad does plus
// the damaged objects' loop it leaves out:
// - Each resource's rating is rounded up: ceil(damage rating) (wp 1852-1855).
// - The pieces already damaged come first (wp 1909-1925, UpdateResourceDamage wp 2008-2018). Each takes its own damage
//   off what is to be spread. Once that goes below 0, the piece is mended by the difference (ModifyResourceDamage(-x)).
//   A piece at 0 is whole (wo 444, 452).
// - The rest goes on the pieces undamaged at the start that count, in order (wp 1928-1942, ApplyResourceDamage
//   wp 1996-2005). Each takes min(its rating, what is left), and it counts rating - damage from then on.
// - The cut goes, and the damage ratings are zeroed (wp 1945-1948, 1908). c.wounded is the number of settlers it wounds
//   (wp 1856-1857).
// - Then each piece destroyed or made whole here runs its destruction-stage event after ResetWorkshop returns
//   (HandleDestruction wo 318-331, or stage 0 wo 357-359). Its damage ratings come back as the pieces' total
//   (DamageRatingsFromPieces).
// F4 runs this on every arrival (wp 673-680), not only after an away attack. When no piece is made whole or destroyed
// there, nothing brings the zeroed ratings back, so the settlers' mending stops until an attack or a paid repair: the
// scripts as written (B's review4 F3). Events are taken to land after the zeroing (APPROX(event-order)); that is the
// reading under which ws 813 mends at all after a spread.
// Those ratings are what RepairDamage works off day by day (ws 772). DailyUpdate takes them off production as well
// (ws 545-546, 553), while the pieces' own ratings already count the damage. So F4 counts the damage twice until it is
// repaired, and so does this (script literal, B's review2 F2). With no earlier damage this is the port's
// SpreadDamageOnLoad exactly (the damage cases check it).
// Returns false when a resource has more pieces than the port holds (kMaxObjectsPerResource, as before); nothing is
// spread then.
inline bool Spread(std::vector<RatedPiece>& pieces, int population, Carry& c)
{
    for (int k = 0; k < 4; ++k)
    {
        int n = 0;
        for (const RatedPiece& p : pieces)
            n += p.rating[k] > 0 && !Damaged(p);
        if (n > kMaxObjectsPerResource)
            return false;
    }
    std::vector<bool> wasDamaged(pieces.size());
    for (size_t i = 0; i < pieces.size(); ++i)
        wasDamaged[i] = Damaged(pieces[i]);
    bool touched[4] = {false, false, false, false};
    float left[4];
    for (int k = 0; k < 4; ++k)
        left[k] = static_cast<float>(PapCeil(c.resourceDamage[k]));  // wp 1852-1855
    for (size_t i = 0; i < pieces.size(); ++i)  // wp 1909-1925
    {
        if (!wasDamaged[i])
            continue;
        RatedPiece& p = pieces[i];
        for (int k = 0; k < 4; ++k)
        {
            const float d = p.damage[k];  // wp 2009
            if (!(d > 0.0f))
                continue;
            left[k] = F(left[k] - d);  // wp 2011
            if (left[k] < 0.0f)        // wp 2012-2014: mended by the difference
            {
                p.damage[k] = F(d + left[k]);
                left[k] = 0.0f;
                if (!(p.damage[k] > 0.0f))
                {
                    Touch(p, touched);
                    for (int kk = 0; kk < 4; ++kk)
                        p.damage[kk] = 0.0f;
                }
            }
        }
    }
    for (int k = 0; k < 4; ++k)  // wp 1928-1942
        for (size_t i = 0; i < pieces.size(); ++i)
        {
            RatedPiece& p = pieces[i];
            if (wasDamaged[i] || !(p.rating[k] > 0.0f))
                continue;
            const float take = left[k] > 0.0f ? FMin(p.rating[k], left[k]) : 0.0f;  // wp 1998
            if (take > 0.0f)
            {
                left[k] = F(left[k] - take);  // wp 2000-2001
                p.damage[k] = take;
                Touch(p, touched);  // destroyed (wo 444-449)
            }
        }
    c.wounded = IMin(PapCeil(c.resourceDamage[kPopulation]), population);  // wp 1856-1857, 1861-1907
    for (int k = 0; k < 5; ++k)
        c.resourceDamage[k] = 0.0f;  // wp 1908, 1945-1948
    for (int k = 0; k < 4; ++k)
        c.cut[k] = 0;
    c.pendingSpread = false;
    DamageRatingsFromPieces(pieces, touched, c);
    return true;
}

// RepairDamageToResource with the player at the settlement (WorkshopID == WorkshopCurrentWorkshopID, ws 774, 813).
// The day's repair first lowers the damage rating (ws 811-812: the port's RepairDamage). Then the damaged objects of
// that resource, GetWorkshopResourceObjects(resource, 1) (ws 815), in placement order (APPROX(object-order)), each mend
// min(what is left, their damage) (ws 816-826: ModifyResourceDamage(-x) restores the value, wo 429-432, as
// bAllowAutoRepair is true, wo 56). An object whose damage in that resource reaches 0 is repaired (wo 444, 452). Its
// destruction stage goes back to 0, so RecalculateResourceDamage clears all its damage and sets the ratings it has a
// value in to the pieces' total (wo 357-359). repaired[k] is how far the rating dropped today, for food, water, safety
// and power in RepairDamage's order (ws 753-756). Returns the number of pieces made whole.
// Not modelled: F4's events run when the script yields. So a piece made whole in one resource could still be mended in
// a later resource that same day before its event clears it. Here it is cleared at once. Pieces carry one resource in
// practice. Spread does the same (wp 1917-1920 clears the other resources only at the stage event, B's review4 F8).
inline int Mend(std::vector<RatedPiece>& pieces, const float repaired[4], Carry& c)
{
    int whole = 0;
    bool touched[4] = {false, false, false, false};
    for (int k = 0; k < 4; ++k)
    {
        float left = repaired[k];
        for (size_t i = 0; i < pieces.size() && left > 0.0f; ++i)  // ws 816
        {
            RatedPiece& p = pieces[i];
            const float d = p.damage[k];  // ws 818
            if (!(d > 0.0f))              // ws 819
                continue;
            const float x = FMin(left, d);  // ws 820
            p.damage[k] = F(d - x);
            left = F(left - x);  // ws 822
            if (!(p.damage[k] > 0.0f))
            {
                Touch(p, touched);
                for (int kk = 0; kk < 4; ++kk)
                    p.damage[kk] = 0.0f;
                ++whole;
            }
        }
    }
    DamageRatingsFromPieces(pieces, touched, c);
    return whole;
}

// The day's repair budget per resource, as RepairDamageToResource takes it (ws 779-780, 811): max(1, ceil(...)) for
// each damaged rating, capped at that rating's damage. The same amount comes off the rating (ws 812) and mends pieces
// (ws 820-826). F4's amount is a float (the cap keeps a crop's half), so this takes it from the port's result, not
// from the ratings' float difference (B's review4 F6).
inline void RepairBudget(const float before[5], bool hasRepair, float perResource, float out[4])
{
    for (int k = 0; k < 4; ++k)
        out[k] = hasRepair && before[k] > 0.0f ? FMin(perResource, before[k]) : 0.0f;
}

// F4's current workshop (WorkshopParent.currentWorkshopID): set by SetCurrentWorkshop (wp 1819-1822) from ResetWorkshop
// on entering the settlement (wp 673-680, 1828) or on opening its workshop mode (ws 291-296), and never cleared (the
// old location's branch, wp 682-688, only zeroes DaysSinceLastVisit). With one settlement it stays Wolfhorn from the
// first visit, so the settlers mend pieces in every daily update after that, the player there or away (ws 813, B's
// review4 F1). Arrive is ResetWorkshop's moment: the player comes into the settlement. A load doesn't fire F4's
// OnLocationChange, so the first look after a load only primes (an arrival needs the player away first).
struct Visit
{
    bool current = false;  // saved in the sidecar (@current)
    bool wasNear = false, primed = false;
};
// returns true on an arrival
inline bool Arrive(Visit& v, bool here, bool workshopMode = false)  // here: the player near (not "near": windows.h)
{
    const bool arrived = v.primed && here && !v.wasNear;
    v.primed = true;
    v.wasNear = here;
    if (here || workshopMode)
        v.current = true;
    return arrived;
}

// The off-screen attack's result in <save>.nvws ("daily") (B's review2 F1). The arrival report and the test values read it
// after a cold load. Won or lost, the damage, and what was taken.
inline std::string ReportLine(const AttackResult& o)
{
    char b[160];
    std::snprintf(b, sizeof b, "@report %d %.9g %d %d %d %d\n", o.attackersWin ? 1 : 0, (double)o.damage, o.stolenFood,
                  o.stolenWater, o.stolenScrap, o.stolenCaps);
    return b;
}
inline bool ReadReport(const char* line, AttackResult& o)
{
    int win = 0, st[4] = {0, 0, 0, 0};
    float dmg = 0;
    if (std::sscanf(line, "@report %d %f %d %d %d %d", &win, &dmg, &st[0], &st[1], &st[2], &st[3]) != 6)
        return false;
    o.attackersWin = win != 0;
    o.damage = dmg;
    o.stolenFood = st[0], o.stolenWater = st[1], o.stolenScrap = st[2], o.stolenCaps = st[3];
    return true;
}

// ------------------------------------------------------------------ repair (F4: Workshop::RequestRepairItem)
// The scripts don't price a repair: the engine does, in Workshop::RequestRepairItem (PC_PDB_2019 0x1402139a0). It finds
// the piece's recipe (GetRecipe on its base) and charges each component the recipe lists max(1, count *
// fWorkshopRepairComponentMult), truncated to an int (the cost lambda, and the check lambda at 0x1401ffdb0). The setting
// is registered with 0.1 (InitGameSetting_fWorkshopRepairComponentMult) and Fallout4.esm has no GMST record for it, so
// 0.1 stands. The components come from the workshop's shared container. The repair goes ahead only if every component
// is there and at least one was counted (the check's build limit starts at 0xFFFFFFFF: a recipe with no components
// can't be repaired). The scripts take it from there: OnWorkshopObjectRepaired, then RecalculateResourceDamage with
// all damage cleared (wo 333-349, 359): the piece is whole again.
const float kWorkshopRepairComponentMult = 0.1f;

inline int RepairCount(int count)  // one component's repair count (count > 0)
{
    const float scaled = F(F(static_cast<float>(count)) * kWorkshopRepairComponentMult);
    return static_cast<int>(scaled >= 1.0f ? scaled : 1.0f);
}

// the repair cost of a recipe: (item, count) pairs, as the plugin's costs.txt has them
template <class Items>
inline Items RepairCost(const Items& recipe)
{
    Items out;
    for (const auto& it : recipe)
        if (it.second > 0)
            out.push_back({it.first, RepairCount(it.second)});
    return out;
}

// F4's check (0x1401ffdb0) on a repair cost: have[i] is the count on hand of cost[i]
template <class Items>
inline bool CanRepair(const Items& cost, const std::vector<int>& have)
{
    bool enough = true;
    unsigned limit = 0xFFFFFFFFu;
    for (size_t i = 0; i < cost.size(); ++i)
    {
        const int need = cost[i].second;
        if (need <= 0)
            continue;
        const int h = i < have.size() ? have[i] : 0;
        if (h < need)
        {
            enough = false;
            break;
        }
        const unsigned afford = static_cast<unsigned>(std::floor(F(static_cast<float>(h) / static_cast<float>(need))));
        if (afford < limit)
            limit = afford;
    }
    return enough && limit != 0 && limit != 0xFFFFFFFFu;
}

// A damaged generator: any damage makes F4's object destroyed (ModifyResourceDamage, wo 444-449: SetDestroyed,
// DamageObject 9999, its markers disabled) until the repair restores it in full. Destroyed workshop objects don't work,
// so the grid gets nothing from it (the grid code itself is engine-side). Its Power rating stays the port's remainder
// (rating - damage), which only the settlement math reads.
inline float PowerMadeNow(float made, bool damaged) { return damaged ? 0.0f : made; }

// ------------------------------------------------------------------ assignment
struct PluginPiece  // a placed piece with a rating (settlers::Rating)
{
    float food = 0, water = 0, safety = 0, beds = 0;
    bool work = false;  // F4's WorkshopWorkObject (ratings.txt "work")
    bool bed = false;
    bool ownedElsewhere = false;  // a bed whose owner is no settler of ours: counts as taken (as a faction-owned bed)
    bool removed = false;
};

struct PluginSettler  // one settler, g_settlers order
{
    int bed = -1;               // piece index, or -1
    std::vector<int> work;      // piece indices; the first is where it stands
    bool guardPreference = false;
};

// A piece the assignment can touch: a work object, a bed, or a food, water or safety rating. Happiness items, beacons
// and other rated pieces are left out of the port's object list (they don't count toward kMaxAssignObjects).
inline bool NeedsAssign(const PluginPiece& p)
{
    return p.work || p.bed || p.food > 0 || p.water > 0 || p.safety > 0;
}

// F4's GetMultiResourceValue (wo 117-137): crops are a food multi-resource, guard posts a safety one
inline int MultiResourceOf(const PluginPiece& p)
{
    if (!p.work)
        return kARNone;
    if (p.food > 0)
        return kARFood;
    if (p.safety > 0)
        return kARSafety;
    return kARNone;
}

// Fills w from the plugin's pieces and settlers. Returns false (w unusable) past the port's fixed limits.
inline bool BuildAssign(const std::vector<PluginPiece>& pieces, const std::vector<PluginSettler>& settlers,
                        bool playerAtWorkshop, AssignState& w)
{
    if ((int)pieces.size() > kMaxAssignObjects || (int)settlers.size() > kMaxAssignActors)
        return false;
    InitAssignState(w);
    w.playerAtWorkshop = playerAtWorkshop;
    w.objectCount = (int)pieces.size();
    for (int i = 0; i < w.objectCount; ++i)
    {
        const PluginPiece& p = pieces[i];
        AssignObject& o = w.objects[i];
        o = AssignObject();
        o.rating[kARFood] = p.food;
        o.rating[kARWater] = p.water;
        o.rating[kARSafety] = p.safety;
        o.rating[kARPower] = 0;
        o.rating[kARBeds] = p.bed ? (p.beds > 0 ? p.beds : 1.f) : 0.f;
        o.workObject = p.work;
        o.multiResource = MultiResourceOf(p);
        o.owner = -1;
        o.factionOwned = p.bed && p.ownedElsewhere;
        o.removed = p.removed;
    }
    w.actorCount = (int)settlers.size();
    for (int a = 0; a < w.actorCount; ++a)
    {
        const PluginSettler& s = settlers[a];
        AssignActor& act = w.actors[a];
        act = AssignActor();
        act.kind = kKindHuman;
        act.guardPreference = s.guardPreference;
        act.multiResource = kARNone;
        act.multiProduction = 0;
        if (s.bed >= 0 && s.bed < w.objectCount)
            w.objects[s.bed].owner = a;
        for (int i : s.work)
            if (i >= 0 && i < w.objectCount)
            {
                w.objects[i].owner = a;
                act.worker = true;
                int mr = w.objects[i].multiResource;
                if (mr != kARNone && (act.multiResource == kARNone || act.multiResource == mr))
                {
                    act.multiResource = mr;
                    act.multiProduction = F(act.multiProduction + w.objects[i].rating[mr]);
                }
            }
        act.guard = act.multiResource == kARSafety;
    }
    return true;
}

// Reads the owners back: each settler's bed and work (a work piece it already stood at stays first).
inline void ReadBack(const AssignState& w, std::vector<PluginSettler>& settlers)
{
    for (int a = 0; a < (int)settlers.size() && a < w.actorCount; ++a)
    {
        PluginSettler& s = settlers[a];
        int oldFirst = s.work.empty() ? -1 : s.work[0];
        s.bed = -1;
        s.work.clear();
        for (int i = 0; i < w.objectCount; ++i)
        {
            const AssignObject& o = w.objects[i];
            if (o.removed || o.owner != a)
                continue;
            if (IsBed(o))
            {
                if (s.bed < 0)
                    s.bed = i;
            }
            else if (i == oldFirst)
                s.work.insert(s.work.begin(), i);
            else
                s.work.push_back(i);
        }
    }
}

// ------------------------------------------------------------------ the greeting values (settler_dialogue_vars.h)
// The work kind of a settler's first work piece (nv_work_idles_final.jsonl's kinds; the plugin has no stalls yet)
inline dialogue::WorkKind WorkKindOf(const PluginPiece* p)
{
    using dialogue::WorkKind;
    if (!p)
        return WorkKind::None;
    if (p->work && p->food > 0)
        return WorkKind::Crop;
    if (p->work && p->safety > 0)
        return WorkKind::GuardPost;
    return WorkKind::Generic;
}

// ------------------------------------------------------------------ several settlements (MULTI_DAILY.md)
// One Site per settlement. Its index is the plugin's settlement index (ws_settlements.inc, clutter.txt order), which
// plays F4's WorkshopID; the files key it by the settlement's id string.
struct Site
{
    Carry carry;
    float happy = 50.0f;  // settlers::kStartHappiness
    int lastDay = -1;     // the site's own day count (SiteDay) at its last update; -1: not looked at yet
    Visit visit;          // the arrival edge; visit.current: this site is F4's current workshop
    bool report = false, reportOld = false;  // an attack the player hasn't been told about (version 3: won or lost only)
    AttackResult lastResult = AttackResult();
    int updates = 0;      // the site's real daily updates (Wolfhorn's are the global @updates): the first-day greeting
    // food, water, scrap owed to the site's crate (STORES_REAL): an old save's counts (version 6 or older), paid into
    // the crate once when it exists (ws_stores.inc PayOwed). The crate is the truth: carry's stores are its counts.
    int owed[3] = {0, 0, 0};
    // its living brahmin (BRAHMIN.md: ws_brahmin.inc places them, the count is PluginTotals::brahmin), @brahmin REF
    std::vector<unsigned> brahmin;
    // D4 (the creator, 20 Dec: as F4): an attack rolled with the player away waits as F4's attack quest does
    // (WorkshopAttackScript and the QF_Workshop*Attack stage fragments; ws_attack.inc AwayTick). @away STAGE S DAYS
    int awayStage = 0;     // 0 none; 10 the quest started, waiting (24 game hours); 20 the attack on, the player told
    int awayStrength = 0;  // the attack quest's strength (after its roll)
    double awayAt = 0;     // game days: when stage 10 or 20 began
    // F4's RadioBeaconFirstRecruit (ws 132): 1 the settlement's first working beacon was answered, 0 not yet, -1 a save
    // from before it was kept (ws_firstcall.inc). beaconAt: game days, when its settlers come (0: none called)
    int beacon = 0;
    double beaconAt = 0;
    bool warned = false;  // F4's HappinessWarning (ws_unhappy_map.h)
    int idle = -1;        // its unassigned settlers as last counted (IdleNow); -1: count them
};

// WorkshopRatingPopulationUnassigned as the daily update reads it (ws 470: the beacon stops at 5, ws 519; they scavenge,
// ws 727). F4 counts it with the workshop loaded (RecalculateResources), or when a settler gets work (wp 898). One who
// comes with the player away and finds no work only adds to the population (wp 1238-1240), so the beacon goes on up to
// the settlement's cap, and the newcomers don't scavenge until the player has been there. idle: Site::idle
inline int IdleNow(bool there, int actual, int& idle)
{
    if (there || idle < 0 || actual < idle)
        idle = actual;
    return idle;
}

// WorkshopRadioBeaconRecruitScript: RandomFloat(0.2, 0.5) game hours after the first beacon works, and how many come for
// its RandomInt(1, 100). (Its third case, a roll over 80 for 3 settlers, comes after the one over 60, so it never runs.)
inline float FirstCallHours(float u) { return F(0.2f + F(u * F(0.5f - 0.2f))); }
inline int FirstCallCount(int roll) { return roll > 60 ? 2 : 1; }

// F4's spread of the daily updates: WorkshopParentScript DailyWorkshopUpdate (psc 1605-1612) sets dailyUpdateIncrement
// = dailyUpdateSpreadHours (12, psc 25) / Workshops.Length, and each workshop's WorkshopDailyUpdate handler starts its
// timer at dailyUpdateIncrement x WorkshopID game hours (ws 622-626). In game days:
const float kDailyUpdateSpreadHours = 12.0f;
inline double StaggerDays(int i, int n)
{
    return n > 0 && i > 0 ? (double)F(F(kDailyUpdateSpreadHours / static_cast<float>(n)) * static_cast<float>(i)) / 24.0
                          : 0.0;
}
// the site's day count: the whole days since its own boundary (site 0's is midnight, as before)
inline int SiteDay(double daysPassed, int i, int n) { return (int)std::floor(daysPassed - StaggerDays(i, n)); }

// The updates due now, in F4's order: by the time of each due boundary (site i's day D at D + StaggerDays(i)), so
// day by day and within a day ascending index (each timer comes increment hours after the one before, and the parent's
// lock runs one update at a time, ws 444-449, 684-685), also when sites owe different counts (review9 L2). A site never
// looked at (lastDay < 0), or one whose day went back (an older save), is synced without an update; an inactive site is
// reset to -1, so it starts without a backlog when it becomes active. lastDay moves to today. Returns the site of each
// update.
inline std::vector<int> PassPlan(std::vector<int>& lastDay, const std::vector<bool>& active, double daysPassed, int n,
                                 int maxCatchUp)
{
    std::vector<int> order;
    std::vector<std::pair<int, int>> at;  // (the boundary's day, site): stagger < 1 day, ascending with the index
    for (size_t i = 0; i < lastDay.size(); ++i)
    {
        if (i >= active.size() || !active[i])
        {
            lastDay[i] = -1;
            continue;
        }
        const int d = SiteDay(daysPassed, (int)i, n);
        if (lastDay[i] < 0 || d < lastDay[i])
        {
            lastDay[i] = d;
            continue;
        }
        for (int day = d - std::min(d - lastDay[i], maxCatchUp) + 1; day <= d; ++day)
            at.push_back({day, (int)i});
        lastDay[i] = d;
    }
    std::sort(at.begin(), at.end());
    for (const auto& a : at)
        order.push_back(a.second);
    return order;
}

// One site's real daily update inside the network: supply_math.h's Day (the linked population at ws 735 and 738, the
// transfer from linked workbenches when short, the population repair's heal) on st[], which holds every linked site as
// it stands now (the caller fills them). st[i] comes from t, happiness and c; after the update c and happiness take
// st[i] back. The linked sites' stores in st[] are what the transfer left them (the caller writes them back). moved:
// what came in, and from which site (ws_stores.inc moves those items).
inline DailyResult DayAt(const PluginTotals& t, float& happiness, int charisma, Carry& c, const DailyRolls& r,
                         supply::Network& n, SettlementState st[], int i, int current, int* healed = nullptr,
                         SettlementState* s_out = nullptr, supply::TransferContext* moved = nullptr)
{
    ToState(t, happiness, charisma, c, st[i]);
    DailyResult o = supply::Day(n, st, i, r, true, moved, current, healed);
    FromState(st[i], c, happiness);
    if (o.hasHappinessTarget)  // as Day (F6)
        c.hasMissing = true;
    if (s_out)
        *s_out = st[i];
    return o;
}

// <save>.nvws ("daily"), version 7. A version 5 reader still reads it as Wolfhorn's: Wolfhorn's lines are written plain, as
// version 5 had them, and every other site's lines are "@at ID <line>", which no version 5 line pattern matches.
//   @version 7
//   @current 0|1                Wolfhorn is the current workshop (what version 5 reads)
//   @currentid ID|-             F4's current workshop (version 6)
//   @updates N                  Wolfhorn's real daily updates
//   @day D                      Wolfhorn's lastDay (version 6)
//   @carry ...  @attack ...  @report ...      Wolfhorn's
//   @damage REF f w s p         every site's damaged pieces (by piece)
//   @broken REF f w s p         of those, the pieces NV Destruction broke, and the damage each had before (ws_break.inc: a
//                               load makes them whole; a reader without it skips the line)
//   @health REF left            a piece that was hit: its health left, 0 destroyed (ws_health.inc; likewise)
//   @arrive REF updates         every site's settlers (the count of their home site's updates at the arrival)
//   @at ID @happy H | @updates N | @day D | @carry ... | @attack ... | @report ...   another site's
//   [@at ID ]@beacon A D        the first beacon answered (0, 1, -1 not known), and the day its settlers come (0 none)
//   [@at ID ]@target T          F4's stored HappinessTarget (both: a reader without them skips the lines)
//   [@at ID ]@attacker N        who came in the last attack (ws_attack_map.h AttackerCode)
//   [@at ID ]@idle N            its unassigned settlers as last counted (IdleNow)
//   [@at ID ]@warned            its people's warning was given (ws_unhappy_map.h)
//   [@at ID ]@stores F W S      what a site's crate is still owed (version 7, only when owed)
//   [@at ID ]@brahmin REF       one of a site's living brahmin (version 7: a reader without it skips the line, and
//                               no file before it has brahmin, so no version bump; BRAHMIN.md)
// Version 1-5 files are Wolfhorn's alone. Stores (version 7, STORES_REAL): the crate holds them, so @carry's food, water
// and scrap are written 0; a version 6 or older file's counts become the site's owed counts (FinishSidecar).
// Caps: the bench's Caps001 are the only caps (attack_theft_phase3): storedCaps is read as 0, whatever the file says.
struct DamageRec
{
    float d[4] = {0, 0, 0, 0};
};
struct Sidecar
{
    int version = 1;
    int updates = 0;
    int current = -1;           // @current as read (-1: no line)
    std::string currentId;      // @currentid as read ("": no line, "-": none)
    std::map<std::string, Site> sites;      // "" = the plain lines: Wolfhorn's
    std::map<std::string, bool> sawReport;  // a site with an @report line
    std::map<std::string, bool> sawBeacon;  // a site with an @beacon line
    std::map<std::string, bool> sawUpdates; // a site with an @at ID @updates line
    std::map<unsigned, DamageRec> damage;
    std::map<unsigned, DamageRec> broken;
    std::map<unsigned, float> left;
    std::map<unsigned, float> arrive;
};

// one site's line (plain, or the rest of an @at line); false: not a site line
inline bool ReadSiteLine(const char* line, Sidecar& f, const std::string& id)
{
    Carry c;
    int has = 0, last = 0, pend = 0, report = 0, day = 0;
    float h = 0;
    if (std::sscanf(line, "@carry %d %d %f %f %f %f %f %f %f %d %d %d %d %d %d %d %d %d", &c.happinessModifier,
                    &c.daysSinceLastAttack, &c.damageCurrent, &c.damageMax, &c.resourceDamage[0], &c.resourceDamage[1],
                    &c.resourceDamage[2], &c.resourceDamage[3], &c.resourceDamage[4], &c.storedFood, &c.storedWater,
                    &c.storedScavenge, &c.storedFertilizer, &c.storedCaps, &c.missingFood, &c.missingWater,
                    &c.missingBeds, &has) == 18)
    {
        Carry& g = f.sites[id].carry;  // field by field: version 2's @attack line (after @carry) keeps its values
        g.happinessModifier = c.happinessModifier, g.daysSinceLastAttack = c.daysSinceLastAttack;
        g.damageCurrent = c.damageCurrent, g.damageMax = c.damageMax;
        for (int k = 0; k < 5; ++k)
            g.resourceDamage[k] = c.resourceDamage[k];
        g.storedFood = c.storedFood, g.storedWater = c.storedWater, g.storedScavenge = c.storedScavenge;
        g.storedFertilizer = c.storedFertilizer, g.storedCaps = 0;  // no caps ledger (the bench's are real)
        g.missingFood = c.missingFood, g.missingWater = c.missingWater, g.missingBeds = c.missingBeds;
        g.hasMissing = has != 0;
        return true;
    }
    if (std::sscanf(line, "@attack %d %d %f %f %f %f %d %d", &last, &pend, &c.cut[0], &c.cut[1], &c.cut[2], &c.cut[3],
                    &c.wounded, &report) == 8)
    {
        Site& s = f.sites[id];
        s.carry.lastAttack = last == 1 ? dialogue::LastAttack::Won
                             : last == 2 ? dialogue::LastAttack::Lost
                                         : dialogue::LastAttack::None;
        s.carry.pendingSpread = pend != 0;
        for (int k = 0; k < 4; ++k)
            s.carry.cut[k] = c.cut[k];
        s.carry.wounded = c.wounded;
        s.report = report != 0;
        return true;
    }
    AttackResult o;
    if (ReadReport(line, o))
    {
        f.sites[id].lastResult = o;
        f.sawReport[id] = true;
        return true;
    }
    if (std::sscanf(line, "@happy %f", &h) == 1)
    {
        f.sites[id].happy = h;
        return true;
    }
    if (std::sscanf(line, "@day %d", &day) == 1)
    {
        f.sites[id].lastDay = day;
        return true;
    }
    unsigned ref = 0;
    if (std::sscanf(line, "@brahmin %x", &ref) == 1)
    {
        std::vector<unsigned>& v = f.sites[id].brahmin;
        if (ref && std::find(v.begin(), v.end(), ref) == v.end())
            v.push_back(ref);
        return true;
    }
    int ast = 0, asg = 0;
    double aat = 0;
    if (std::sscanf(line, "@away %d %d %lf", &ast, &asg, &aat) == 3)
    {
        Site& s = f.sites[id];
        s.awayStage = ast == 10 || ast == 20 ? ast : 0, s.awayStrength = asg, s.awayAt = aat;
        return true;
    }
    int bc = 0;
    float tg = 0;
    if (std::sscanf(line, "@beacon %d %lf", &bc, &aat) == 2)
    {
        f.sites[id].beacon = bc != 0, f.sites[id].beaconAt = aat > 0 ? aat : 0;
        f.sawBeacon[id] = true;
        return true;
    }
    if (std::sscanf(line, "@target %f", &tg) == 1)
    {
        f.sites[id].carry.happinessTarget = tg;
        return true;
    }
    int who = 0;
    if (std::sscanf(line, "@attacker %d", &who) == 1)
    {
        f.sites[id].carry.attacker = who;
        return true;
    }
    if (std::sscanf(line, "@idle %d", &who) == 1)
    {
        f.sites[id].idle = who;
        return true;
    }
    if (!std::strncmp(line, "@warned", 7))
    {
        f.sites[id].warned = true;
        return true;
    }
    int ow[3] = {0, 0, 0};
    if (std::sscanf(line, "@stores %d %d %d", &ow[0], &ow[1], &ow[2]) == 3)
    {
        for (int k = 0; k < 3; ++k)
            f.sites[id].owed[k] = ow[k] > 0 ? ow[k] : 0;
        return true;
    }
    return false;
}

inline void ReadSidecarLine(const char* line, Sidecar& f)
{
    unsigned ref = 0;
    float a[4], day = 0;
    char id[64] = {};
    int n = 0;
    if (std::strncmp(line, "@at ", 4) == 0 && std::sscanf(line + 4, "%63s %n", id, &n) == 1 && n > 0)
    {
        if (std::sscanf(line + 4 + n, "@updates %d", &f.sites[id].updates) == 1)
            f.sawUpdates[id] = true;
        else
            ReadSiteLine(line + 4 + n, f, id);
    }
    else if (ReadSiteLine(line, f, ""))
        ;
    else if (std::sscanf(line, "@version %d", &f.version) == 1)
        ;
    else if (std::sscanf(line, "@updates %d", &f.updates) == 1)
        ;
    else if (std::sscanf(line, "@currentid %63s", id) == 1)
        f.currentId = id;
    else if (std::sscanf(line, "@current %d", &f.current) == 1)
        ;
    else if (std::sscanf(line, "@damage %x %f %f %f %f", &ref, &a[0], &a[1], &a[2], &a[3]) == 5 ||
             std::sscanf(line, "@broken %x %f %f %f %f", &ref, &a[0], &a[1], &a[2], &a[3]) == 5)
    {
        DamageRec d;
        for (int k = 0; k < 4; ++k)
            d.d[k] = a[k];
        (line[1] == 'b' ? f.broken : f.damage)[ref] = d;
    }
    else if (std::sscanf(line, "@health %x %f", &ref, &day) == 2)
        f.left[ref] = day;
    else if (std::sscanf(line, "@arrive %x %f", &ref, &day) == 2 && f.version >= 2)
        f.arrive[ref] = day;  // version 1 kept days: its settlers count as long arrived
}

// after the last line: the current workshop as an id ("" Wolfhorn, "-" none), version 3's reports and version 6's
// stores (owed to the crate, once; LANES ruling: owed counts only migrate an old save's stores)
inline std::string FinishSidecar(Sidecar& f)
{
    for (auto& kv : f.sites)
    {
        Carry& c = kv.second.carry;
        if (f.version <= 6)
        {
            kv.second.owed[0] += c.storedFood > 0 ? c.storedFood : 0;
            kv.second.owed[1] += c.storedWater > 0 ? c.storedWater : 0;
            kv.second.owed[2] += c.storedScavenge > 0 ? c.storedScavenge : 0;
        }
        c.storedFood = c.storedWater = c.storedScavenge = 0;  // the crate's counts, read before every use (In)
    }
    for (auto& kv : f.sites)
        if (!f.sawBeacon[kv.first])
            kv.second.beacon = -1;
    for (auto& kv : f.sites)
        if (!f.sawReport[kv.first] && kv.second.report)  // version 3: the result from the greeting's event
        {
            kv.second.lastResult.attackersWin = kv.second.carry.lastAttack == dialogue::LastAttack::Lost;
            kv.second.reportOld = true;
        }
    for (auto& kv : f.sites)  // before review9 L3 every site's arrivals counted Wolfhorn's updates: keep that clock
        kv.second.updates = kv.first.empty() ? f.updates : f.sawUpdates[kv.first] ? kv.second.updates : f.updates;
    if (!f.currentId.empty())
        return f.currentId;
    if (f.current >= 0)
        return f.current != 0 ? "" : "-";
    // before version 5: Wolfhorn was the current workshop if the player had settlers or damaged pieces there
    return !f.arrive.empty() || !f.damage.empty() ? "" : "-";
}

inline std::string SiteLines(const Site& s, const std::string& prefix)
{
    const Carry& c = s.carry;
    char b[512];
    std::string out;
    std::snprintf(b, sizeof b, "%s@carry %d %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %d %d %d %d %d %d %d %d %d\n",
                  prefix.c_str(), c.happinessModifier, c.daysSinceLastAttack, (double)c.damageCurrent,
                  (double)c.damageMax, (double)c.resourceDamage[0], (double)c.resourceDamage[1],
                  (double)c.resourceDamage[2], (double)c.resourceDamage[3], (double)c.resourceDamage[4], 0, 0, 0,
                  c.storedFertilizer, 0, c.missingFood, c.missingWater, c.missingBeds, c.hasMissing ? 1 : 0);
    out += b;
    if (s.owed[0] > 0 || s.owed[1] > 0 || s.owed[2] > 0)
    {
        std::snprintf(b, sizeof b, "%s@stores %d %d %d\n", prefix.c_str(), s.owed[0], s.owed[1], s.owed[2]);
        out += b;
    }
    std::snprintf(b, sizeof b, "%s@attack %d %d %.9g %.9g %.9g %.9g %d %d\n", prefix.c_str(), (int)c.lastAttack,
                  c.pendingSpread ? 1 : 0, (double)c.cut[0], (double)c.cut[1], (double)c.cut[2], (double)c.cut[3],
                  c.wounded, s.report ? 1 : 0);
    out += b;
    out += prefix + ReportLine(s.lastResult);
    std::snprintf(b, sizeof b, "%s@day %d\n", prefix.c_str(), s.lastDay);
    out += b;
    std::snprintf(b, sizeof b, "%s@beacon %d %.6f\n%s@target %.9g\n", prefix.c_str(), s.beacon, s.beaconAt,
                  prefix.c_str(), (double)c.happinessTarget);
    out += b;
    if (c.attacker)
    {
        std::snprintf(b, sizeof b, "%s@attacker %d\n", prefix.c_str(), c.attacker);
        out += b;
    }
    if (s.idle >= 0)
    {
        std::snprintf(b, sizeof b, "%s@idle %d\n", prefix.c_str(), s.idle);
        out += b;
    }
    if (s.warned)
        out += prefix + "@warned\n";
    if (s.awayStage)
    {
        std::snprintf(b, sizeof b, "%s@away %d %d %.6f\n", prefix.c_str(), s.awayStage, s.awayStrength, s.awayAt);
        out += b;
    }
    for (unsigned ref : s.brahmin)
    {
        std::snprintf(b, sizeof b, "%s@brahmin %08X\n", prefix.c_str(), ref);
        out += b;
    }
    return out;
}

// sites: id -> site, "" first (Wolfhorn); currentId: "" Wolfhorn, "-" none, else a site id
inline std::string WriteSidecar(const std::vector<std::pair<std::string, const Site*>>& sites, const std::string& currentId,
                                int updates, const std::map<unsigned, DamageRec>& damage,
                                const std::map<unsigned, float>& arrive,
                                const std::map<unsigned, DamageRec>& broken = std::map<unsigned, DamageRec>(),
                                const std::map<unsigned, float>& left = std::map<unsigned, float>())
{
    char b[160];
    std::string out = "@version 7\n";
    std::snprintf(b, sizeof b, "@current %d\n@currentid %s\n@updates %d\n", currentId.empty() ? 1 : 0,
                  currentId.empty() ? "wolfhorn" : currentId.c_str(), updates);
    out += b;
    for (const auto& kv : sites)
        if (kv.first.empty())
            out += SiteLines(*kv.second, "");
    for (const auto* list : {&damage, &broken})
        for (const auto& kv : *list)
        {
            std::snprintf(b, sizeof b, "@%s %08X %.9g %.9g %.9g %.9g\n", list == &damage ? "damage" : "broken", kv.first,
                          (double)kv.second.d[0], (double)kv.second.d[1], (double)kv.second.d[2], (double)kv.second.d[3]);
            out += b;
        }
    for (const auto& kv : left)
    {
        std::snprintf(b, sizeof b, "@health %08X %.6g\n", kv.first, (double)kv.second);
        out += b;
    }
    for (const auto& kv : arrive)
    {
        std::snprintf(b, sizeof b, "@arrive %08X %.6f\n", kv.first, (double)kv.second);
        out += b;
    }
    for (const auto& kv : sites)
        if (!kv.first.empty())
        {
            std::snprintf(b, sizeof b, "@at %s @happy %.9g\n", kv.first.c_str(), (double)kv.second->happy);
            out += b;
            std::snprintf(b, sizeof b, "@at %s @updates %d\n", kv.first.c_str(), kv.second->updates);
            out += b;
            out += SiteLines(*kv.second, "@at " + kv.first + " ");
        }
    return out;
}

// The brahmin's spot (ws_brahmin.inc Add; review14 B1). Each candidate's ground ray, in order: kRayMiss (the Havok ray
// hit nothing: in a cell that isn't loaded every ray misses, and the daily update usually runs with the player away),
// kRayFar (it hit, more than kSpotRise from the candidate's reference height: a wall, fence or roof top), kRayGround.
// The first candidate with ground wins. If no ray hit anything, the cell isn't loaded and nothing is known about any
// spot: `unloaded` is used, at its reference height (the spot beside the recruit, 150 units toward the workbench, as
// before review12's search). -1 (the recruit's own spot) only when rays hit and none found ground: the cell is loaded
// and every spot around is a wall or roof; a miss in a loaded cell is no ground at all, so it isn't used either.
enum class SpotRay { kMiss, kFar, kGround };
inline int PickSpot(const std::vector<SpotRay>& rays, int unloaded)
{
    bool hit = false;
    for (size_t i = 0; i < rays.size(); ++i)
    {
        if (rays[i] == SpotRay::kGround)
            return (int)i;
        hit = hit || rays[i] == SpotRay::kFar;
    }
    return hit || unloaded < 0 || unloaded >= (int)rays.size() ? -1 : unloaded;
}

// 31 (review25 nit): the Havok layers the ground rays read, spelled once here (GroundAt, GroundThroughActors,
// LandAt): the land (the heightfield and, in New Vegas, many rock meshes standing over it) and the bodies a ray must
// pass (biped, dead biped, character controller).
const int kLayerLand = 17;
const int kLayerBiped = 8, kLayerDeadBip = 29, kLayerCharController = 30;
inline bool IsBodyLayer(int layer)
{
    return layer == kLayerBiped || layer == kLayerDeadBip || layer == kLayerCharController;
}
// 31 (review25 R2): whether a hit is the land itself. TES's land height at the hit (0x004572e0; gotLand: the call
// was made and answered) within kLandMatch of the hit's z. A layer-17 hit alone doesn't say it: New Vegas's hillsides
// are mostly rock meshes on layer 17 standing over the heightfield (9898eedce37), and a rock formation's top far over
// a leg's line isn't the ground under it. SnapToLand is GroundAt's snap since before 28, unchanged: a land hit just
// over the land height goes down onto it.
const float kLandMatch = 16.f;
inline bool OnLand(int layer, bool gotLand, float hitZ, float landZ)
{
    return layer == kLayerLand && gotLand && std::fabs(hitZ - landZ) < kLandMatch;
}
inline bool SnapToLand(int layer, bool gotLand, float hitZ, float landZ)
{
    return layer == kLayerLand && gotLand && landZ < hitZ && hitZ - landZ < kLandMatch;
}

// 28 (review21's other teleports): where the supply MoveToward and the settlers' stair foot land. The ground ray at
// the spot hit at gz on `layer`, or missed. A hit on the land (31, review25 R2: onLand, the land height's match; a
// ray made without the land height passes false) is the ground at any height: a hillside under the stair's foot. A
// hit on a body is never ground. Any other hit, a layer-17 rock mesh included, is the ground only within `band` of
// the expected height; further off, it's a roof, a tree top or a rock face (the ray takes the topmost collision,
// review21 F5). The ground lands kLandLift over it. Anything else, a miss included (the cells aren't loaded), lands
// at `fallback`, the height each move used before 28.
const float kLandLift = 10.f;
struct Landing
{
    float z;
    bool ground;
};
inline Landing LandAt(bool hit, float gz, int layer, bool onLand, float expectZ, float band, float fallback)
{
    if (hit && !IsBodyLayer(layer) && (onLand || std::fabs(gz - expectZ) <= band))
        return {gz + kLandLift, true};
    return {fallback, false};
}
// The supply MoveToward's band around the leg's height (28; ws_supply.inc). In a leg's middle the straight line
// between two markers can be well over or under a hillside: 400. 31 (review25 R3): at the leg's end (u >= 1: the
// stall rescue, or a step onto the marker) the height is the marker's own, so a porch roof or an awning 150-400 over
// it isn't taken as the ground: 100, the brahmin spots' kSpotRise.
const float kLegBand = 400.f, kEndBand = 100.f;
inline float LegBand(float u) { return u >= 1.f ? kEndBand : kLegBand; }
// 29: the ray at a spot is only cast when the player stands in an exterior of the spot's worldspace. The Havok world
// is the player's, so from an interior or another worldspace (Freeside, the Strip, a DLC world) a ray at the spot's x
// and y hits whatever stands at those coordinates there. playerWorld, spotWorld: the cells' worldspaces
// (settle::CellOf); unknown (null) is never the same.
inline bool SameWorld(bool playerExterior, const void* playerWorld, const void* spotWorld)
{
    return playerExterior && spotWorld && playerWorld == spotWorld;
}

}  // namespace daily
}  // namespace nvws
