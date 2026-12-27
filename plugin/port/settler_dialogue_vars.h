// settler_dialogue_vars.h - the per-settler values the greeting quest's conditions read.
//
// For lanes/port/ (opus-a, 10 Dec 2026). Header-only C++17, like settlement_math.h, which it includes.
// No engine types, no allocation.
//
// Each value is an actor value on the settler *reference*, written with the engine's actor-value setter
// (plan section 4):
//   AV 66 Variable05  role      0 unassigned, 1 farmer, 2 guard, 3 merchant, 4 doctor, 5 worker
//   AV 67 Variable06  happiness the settlement's happiness after DailyUpdate, as an int 0..100
//   AV 69 Variable08  shortage  0 none, 1 no water, 2 no food, 3 no bed
//   AV 70 Variable09  event     0 none, 1 attack won, 2 attack lost, 3 first day, 4 founder
// Plus GetFactionRank NVWSSettlerFaction = the settlement id (0 = Wolfhorn Ranch).
//
// Sources, cited per constant below:
//   "plan" = nvws-data/greeting_quest_PLAN.md (section numbers);
//   "row"  = a row key in lanes/tools/greeting_esp.py's embedded ROWS, i.e. the INFO whose CTDA reads the value.
// settler_dialogue_vars_test.cpp prints every constant, and check_dialogue_vars.py checks each one against the CTDA
// values in ROWS. So the header and the conditions can't drift apart unnoticed.
//
// WHEN TO WRITE (plan section 4):
//   - role: on every assign or unassign, and in the daily pass;
//   - happiness and shortage: in the daily pass (shortage also on bed assign or unassign);
//   - event: after ResolveAttack, on recruit, and in the daily pass;
//   - rank: when the settler joins a settlement.
// ComputeDialogueVars gives all five at once; the plugin may write any subset at those moments.
//
// HOW LONG EACH EVENT LASTS, AND WHICH WINS (plan section 4: "write the highest that applies"):
//   1/2 attack won/lost: from ResolveAttack until 3 game days after it.
//     ResolveAttack sets daysSinceLastAttack to 0 (wp 1656), and each real DailyUpdate adds 1 (ws 841).
//     So the event holds while daysSinceLastAttack < 3: the attack day and the two days after.
//     Won or lost is the last attack's AttackResult.attackersWin (attackers win = lost).
//   3 first day: while the settler arrived less than 1 game day ago.
//   4 founder: from then on, if the player founded or first claimed the settlement. Lowest; no end.
//   Attack beats first day beats founder. Only one attack is remembered: a newer one replaces the older.
//   Night needs no value: the night lines read GetCurrentTime.
//
// ROLE FROM THE WORK OBJECT: the plan gives the codes but not which work object makes which role. This mapping is
// opus-a's, to be confirmed by the starting session:
//   crop -> farmer 1; guard post -> guard 2; vendor stall -> merchant 3, or doctor 4 if its VendorType is F4's clinic
//   (WorkshopTypeClinic = 4, wp 166); every other work kind -> worker 5; no work object -> 0.
//   Beds don't count as work. The work kinds are nv_work_idles_final.jsonl's.
#pragma once
#include "settlement_math.h"

namespace nvws {
namespace dialogue {

using settlement::AttackResult;
using settlement::DailyResult;
using settlement::SettlementState;

// ------------------------------------------------------------------ actor values (plan section 4)
constexpr int kAVRole      = 66;   // Variable05. row NVWS_Greet_Farmer_H0_01: GetActorValue 66 == 1
constexpr int kAVHappiness = 67;   // Variable06. row NVWS_Greet_Any_H0_01: GetActorValue 67 < 20
constexpr int kAVShortage  = 69;   // Variable08. row NVWS_Greet_NoWater_01: GetActorValue 69 == 1
constexpr int kAVEvent     = 70;   // Variable09. row NVWS_Greet_AttackLost_01: GetActorValue 70 == 2

// ------------------------------------------------------------------ role codes (plans 3 and 4)
constexpr int kRoleNone     = 0;   // plan 3 "0 means unassigned"; no row reads it (tier 10 rows omit V05)
constexpr int kRoleFarmer   = 1;   // row NVWS_Greet_Farmer_H0_01  (V05 == 1); idle NVWS_Idle_03
constexpr int kRoleGuard    = 2;   // row NVWS_Greet_Guard_H0_01   (V05 == 2); idles NVWS_Idle_04, _05
constexpr int kRoleMerchant = 3;   // row NVWS_Greet_Merchant_H0_01 (V05 == 3)
constexpr int kRoleDoctor   = 4;   // row NVWS_Greet_Doctor_H0_01  (V05 == 4)
constexpr int kRoleWorker   = 5;   // row NVWS_Greet_Worker_H0_01  (V05 == 5); idles NVWS_Idle_02, _08

// ------------------------------------------------------------------ happiness bands (plan 3)
// H0 < 20; H1 >= 20 and < 50; H2 >= 50 and < 80; H3 >= 80 (100 included). Every value 0..100 is in exactly one.
constexpr int kBandH1 = 20;   // rows NVWS_Greet_Any_H0_01 (V06 < 20), NVWS_Greet_Any_H1_01 (V06 >= 20)
constexpr int kBandH2 = 50;   // rows NVWS_Greet_Any_H1_01 (V06 < 50), NVWS_Greet_Any_H2_01 (V06 >= 50)
constexpr int kBandH3 = 80;   // rows NVWS_Greet_Any_H2_01 (V06 < 80), NVWS_Greet_Any_H3_02 (V06 >= 80)
constexpr int kHappinessMax = 100;   // plan 4 "an int, 0-100"

// ------------------------------------------------------------------ shortage codes (plans 3 and 4)
constexpr int kShortNone  = 0;   // plan 4
constexpr int kShortWater = 1;   // row NVWS_Greet_NoWater_01 (V08 == 1), tier 3
constexpr int kShortFood  = 2;   // row NVWS_Greet_NoFood_01  (V08 == 2), tier 4
constexpr int kShortBed   = 3;   // row NVWS_Greet_NoBed_01   (V08 == 3), tier 5
// plan 4: when several apply, write water, then food, then bed (the tier order).

// ------------------------------------------------------------------ event codes (plans 3 and 4)
constexpr int kEventNone       = 0;   // plan 4
constexpr int kEventAttackWon  = 1;   // row NVWS_Greet_AttackWon_01  (V09 == 1), tier 2
constexpr int kEventAttackLost = 2;   // row NVWS_Greet_AttackLost_01 (V09 == 2), tier 1
constexpr int kEventFirstDay   = 3;   // row NVWS_Greet_FirstDay_01   (V09 == 3), tier 7
constexpr int kEventFounder    = 4;   // row NVWS_Greet_Founder_01    (V09 == 4), tier 8
constexpr int   kAttackEventDays = 3;     // ours: these lines come before all others. F4: 14 days, by
                                          // attacker (HELO 0003377E): Variable07 and 10, ws_daily.inc WriteVars
constexpr float kFirstDayDays    = 1.0f;  // plan 4 "arrived less than 1 game day ago"

// ------------------------------------------------------------------ settlement ids (plan 4)
constexpr int kSettlementWolfhornRanch = 0;   // plan 4 and 5; rows *_S00 (GetFactionRank == 0)

// ------------------------------------------------------------------ inputs
enum class WorkKind {             // nv_work_idles_final.jsonl's kinds; None = no work object
    None, Crop, WaterPump, WaterPurifier, GuardPost, VendorStall, WeaponsWorkbench, ArmorWorkbench,
    ChemistryStation, CookingStation, Generator, Generic
};
constexpr int kVendorTypeClinic = 4;   // WorkshopTypeClinic (wp 166)

enum class LastAttack { None, Won, Lost };   // the settlement's most recent away attack

struct SettlerFacts {             // one settler, in GetWorkshopActors order
    WorkKind work;                // assigned work object's kind (None if unassigned)
    int   vendorType;             // the work object's VendorType, -1 if none (only read for VendorStall)
    bool  robot;                  // robots get no food, water or bed shortage (the F4 loop skips them, ws 586)
    bool  ownsBed;                // owns a bed object (plan 4: bed is exact per actor)
    bool  founder;                // the plan's "player founded or first claimed the settlement" (same for all its settlers)
    float daysSinceArrival;       // game days since the settler joined
};

struct DialogueVars { int role, happiness, shortage, event, rank; };

// ------------------------------------------------------------------ the rules
inline LastAttack OutcomeOf(const AttackResult& r) { return r.attackersWin ? LastAttack::Lost : LastAttack::Won; }

inline int RoleFor(WorkKind k, int vendorType) {
    switch (k) {
        case WorkKind::None:        return kRoleNone;
        case WorkKind::Crop:        return kRoleFarmer;
        case WorkKind::GuardPost:   return kRoleGuard;
        case WorkKind::VendorStall: return vendorType == kVendorTypeClinic ? kRoleDoctor : kRoleMerchant;
        default:                    return kRoleWorker;
    }
}

// plan 4: "the settlement's happiness after DailyUpdate (an int, 0-100)". Papyrus "as Int" truncates;
// DailyUpdate already keeps happiness >= 0 (ws 656), and the clamp guards the top.
inline int HappinessValue(const SettlementState& s) {
    int h = static_cast<int>(s.happiness);
    return h < 0 ? 0 : (h > kHappinessMax ? kHappinessMax : h);
}

inline int HappinessBand(int h) {   // 0..3, the band the conditions put h in (for tests and logs)
    return h < kBandH1 ? 0 : (h < kBandH2 ? 1 : (h < kBandH3 ? 2 : 3));
}

inline int EventFor(const SettlementState& s, LastAttack last, const SettlerFacts& f) {
    if (last != LastAttack::None && s.daysSinceLastAttack < kAttackEventDays)
        return last == LastAttack::Won ? kEventAttackWon : kEventAttackLost;
    if (f.daysSinceArrival < kFirstDayDays) return kEventFirstDay;
    if (f.founder) return kEventFounder;
    return kEventNone;
}

// plan 4: F4 counts missing food and water per settlement, feeding settlers in GetWorkshopActors order (ws 586-634).
// So the LAST missingWater non-robot settlers lack water, and the last missingFood lack food. Bed: owns no bed.
// When pop was 0, DailyUpdate wrote no missing counts (ws 572-574): use 0 then (d.hasHappinessTarget false).
// Settler i of the n in f; water, then food, then bed (plan 4).
inline int ShortageFor(const SettlementState& s, const DailyResult& d, const SettlerFacts* f, int n, int i) {
    if (f[i].robot) return kShortNone;
    int after = 0;                              // non-robots after i, in order
    for (int k = i + 1; k < n; ++k) if (!f[k].robot) ++after;
    const int fromEnd = after + 1;              // 1 for the last non-robot
    if (d.hasHappinessTarget && fromEnd <= s.missingWater) return kShortWater;
    if (d.hasHappinessTarget && fromEnd <= s.missingFood)  return kShortFood;
    if (!f[i].ownsBed) return kShortBed;
    return kShortNone;
}

// All five values for the n settlers of one settlement (facts in GetWorkshopActors order).
// s and d are the settlement and the result after DailyUpdate (and ResolveAttack, if one ran today).
inline void ComputeDialogueVars(const SettlementState& s, const DailyResult& d, LastAttack last, int settlementId,
                                const SettlerFacts* f, int n, DialogueVars* out) {
    const int h = HappinessValue(s);
    for (int i = 0; i < n; ++i) {
        out[i].role = RoleFor(f[i].work, f[i].vendorType);
        out[i].happiness = h;
        out[i].shortage = ShortageFor(s, d, f, n, i);
        out[i].event = EventFor(s, last, f[i]);
        out[i].rank = settlementId;
    }
}

}  // namespace dialogue
}  // namespace nvws
