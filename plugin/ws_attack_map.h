// ws_attack_map.h: the live attack's rules (player present), no engine types, so lanes/port/daily_adapter_test.cpp
// tests them on the host.
//
// F4 (WorkshopAttackScript, "was"; research: lanes/research/attack_player_present.md, Opus B):
// - the quest enables numAttackers of its aliases at once, no waves (was 125-130, 75-104);
// - won by fighting: stage 100 (every attacker killed), and then no ResolveAttack, no damage, no theft (was 106-114);
// - the player leaves (the workbench unloads, was 108 Is3DLoaded() == False) with attackers alive: CheckResolveAttack
//   disables them and resolves at the quest's full attackStrength, not cut for those already killed (was 106-110);
// - the next game-time timer after the start (attackDelayGameTime, 15 game hours, was 6, 37-45) only sets the quest to
//   stop once its aliases unload. Nothing else ends the fight: no win by fleeing, none by time. With attackers alive,
//   F4 waits for the player to leave (B's review3 F3: the plugin's two extra win paths are gone).
// - how many (24 Dec): 3 + floor((count - 3) x strength / 100), the count the quest's Attackers alias holds (ALMI in
//   Fallout4.esm: raiders 12, 10, 8; gunners 10, 6; ghouls 10; mirelurks 10; super mutants 8, 6; radscorpions 3; yao guai
//   2; deathclaws 2, 1). attacks.py says which of them each New Vegas attacker takes.
// The New Vegas side (B's section 2): spawn points on an arc beyond the
// settlement's area, away from the player.
#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace nvws
{
namespace attack
{
const float kAttackDelayHours = 15.0f;  // was 6 attackDelayGameTime: after the start, the time until clean-up
const int kStrongFrom = 50;             // T6: the weak list below strength 50, the strong one from 50
const float kSpawnBeyond = 1000.f;      // spawn points this far outside the area's radius (B 2.4)
const float kSpawnArcDeg = 60.f;        // the arc's half-width round the side away from the player
const int kLoadedHalf = 2;              // APPROX(grids): uGridsToLoad 5, the default; the player's cell +-2 is loaded
const float kMeshDz = 64.f;             // a spawn spot's ground within this height of its navmesh triangle
const float kForceCombatSecs = 20.f;    // inside the area this long and not in combat: StartCombat
const float kNightFrom = 22.f, kNightTo = 4.f;  // was 60-66: a night-only attack starts at gameHour > 22 or < 4

// CONFIRM(creator): settlers essential during an attack. F4's settlers go into bleedout and get up when combat ends
// (WorkshopNPCScript, wn 287-313), so true is F4's behaviour; false makes them mortal (harder New Vegas).
const bool kSettlersEssential = true;

// one attacker type for a settlement, a line of attacks.txt
struct Entry
{
    std::string type;
    bool strong = false;               // the strong band (strength >= kStrongFrom) or the weak one
    int most = 1;                      // the most that can come (F4: the Attackers alias's count)
    bool night = false;                // night-only
    std::vector<std::uint32_t> lists;  // leveled lists (LVLC/LVLN form ids), one picked per spawn
};

// Who attacked, for the settlers' talk (actor value Variable07; F4 keeps the attackers' faction on the workshop, wp 1644).
// 0: not known. The numbers are in the dialogue's conditions: only add at the end.
inline int AttackerCode(const std::string& type)
{
    static const char* const k[] = {"Vipers_or_Jackals", "Fiends", "super_mutant", "feral_ghoul", "deathclaw", "coyote",
                                    "gecko", "giant_rat", "mole_rat", "giant_mantis", "bark_scorpion", "nightstalker",
                                    "cazador"};
    for (int i = 0; i < (int)(sizeof k / sizeof *k); ++i)
        if (type == k[i])
            return i + 1;
    return 0;
}

// The spawn: one PlaceAtMe of a leveled list can place a whole pack, so the actors found can pass the size. F4 never
// enables more than its aliases hold: the ones past n go (the newest last).
inline size_t KeepAttackers(size_t spawned, int n) { return n < 0 ? 0 : spawned < (size_t)n ? spawned : (size_t)n; }

// was 127-130: minAttackers (3, or the count when that is smaller) + floor((count - minAttackers) x attackMult), with
// attackMult = strength / maxAttackStrength 100. The quest's roll can take the strength to 200 and the sum past the
// count; the loop that enables them runs over the aliases (was 87-102), so the count is the most.
const int kMinAttackers = 3;
inline int GroupSize(int most, int strength)
{
    most = most < 1 ? 1 : most;
    const int least = most < kMinAttackers ? most : kMinAttackers;
    const int n = least + (int)std::floor((float)(most - least) * ((float)strength / 100.f));
    return n > most ? most : n < least ? least : n;
}

// The entry for an attack: the entries in the strength's band that have lists, one by the die u in [0, 1); none in the
// band: the other band's (a settlement with only one band still gets attacked). -1: nothing to spawn.
inline int Pick(const std::vector<Entry>& es, int strength, float u)
{
    const bool strong = strength >= kStrongFrom;
    for (int pass = 0; pass < 2; ++pass)
    {
        std::vector<int> c;
        for (size_t i = 0; i < es.size(); ++i)
            if (es[i].strong == (pass == 0 ? strong : !strong) && !es[i].lists.empty())
                c.push_back((int)i);
        if (!c.empty())
        {
            size_t k = (size_t)(u * (float)c.size());
            return c[k < c.size() ? k : c.size() - 1];
        }
    }
    return -1;
}

inline bool NightHour(float hour) { return hour > kNightFrom || hour < kNightTo; }

// how many spawn points for n attackers: one for every two (B 2.4: one per 1-2 attackers)
inline int PointCount(int n) { return n < 1 ? 0 : (n + 1) / 2; }

// k spawn points on the arc at radius r + kSpawnBeyond round (cx, cy), centred on the side away from the player
// (px, py), spread evenly over +-kSpawnArcDeg (one point: straight across). xy gets 2k floats.
inline void SpawnPoints(int k, float cx, float cy, float r, float px, float py, std::vector<float>& xy)
{
    xy.clear();
    float dx = cx - px, dy = cy - py, d = std::sqrt(dx * dx + dy * dy);
    if (d < 1.f)
        dx = 0.f, dy = 1.f, d = 1.f;
    const float base = std::atan2(dy / d, dx / d), R = r + kSpawnBeyond, half = kSpawnArcDeg * 3.14159265f / 180.f;
    for (int i = 0; i < k; ++i)
    {
        float a = base + (k == 1 ? 0.f : -half + 2.f * half * (float)i / (float)(k - 1));
        xy.push_back(cx + R * std::cos(a));
        xy.push_back(cy + R * std::sin(a));
    }
}

// one attacker as the end check sees it
struct View
{
    bool dead = false;     // GetDead
    bool removed = false;  // deleted or disabled (flags 0x820), or its ref is gone (a load)
    bool inside = false;   // inside the settlement's area now
};

// Stage 100 counts the attackers killed (was 26); an alive one counts however far it ran
inline bool Gone(const View& v) { return v.dead || v.removed; }

enum class End { None, Won, PlayerLeft };

// The end check, once a second while fighting (was 106-114). workshopLoaded: WorkshopLoaded below.
inline End Decide(const std::vector<View>& vs, bool workshopLoaded)
{
    int alive = 0;
    for (const View& v : vs)
        alive += Gone(v) ? 0 : 1;
    if (alive == 0)
        return End::Won;
    if (!workshopLoaded)
        return End::PlayerLeft;
    return End::None;
}

// F4's Is3DLoaded on the workbench (was 108): its cell is in the player's loaded grid, the player's exterior cell
// +-kLoadedHalf in the same worldspace. An interior unloads it. B's review3 F1: the daily's 3x3 zone ended about 200
// units past the spawn arc south of Wolfhorn, so chasing the attackers there ended the fight.
inline bool WorkshopLoaded(bool interior, bool sameWorld, int px, int py, int gx, int gy, int half = kLoadedHalf)
{
    if (interior || !sameWorld)
        return false;
    const int dx = px > gx ? px - gx : gx - px, dy = py > gy ? py - gy : gy - py;
    return dx <= half && dy <= half;
}

// the 15 game hours since the start passed (was 37-45): F4 only marks the quest to stop when its aliases unload
inline bool TimerPassed(float hoursSinceStart) { return hoursSinceStart >= kAttackDelayHours; }

// A spawn spot on a navmesh triangle: the ray's ground within kMeshDz of the triangle's height (its centroid). The ray
// hits a rock's or roof's top first; a triangle under it doesn't make that walkable (B's review3 F4).
inline bool OnMesh(float groundZ, float triZ) { return std::fabs(groundZ - triZ) < kMeshDz; }

// Attacker bodies go once a whole day has passed since the fight that left the latest of them, with the player away
// (B's review3 F8: by calendar day a fight at 23:50 lost its bodies at midnight)
inline bool BodiesDue(float daysNow, float endedAt) { return endedAt >= 0.f && daysNow - endedAt >= 1.f; }

}  // namespace attack
}  // namespace nvws
