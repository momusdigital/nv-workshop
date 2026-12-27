// settlement_math.h - Fallout 4 settlement daily update, away-attack resolution and settler
// assignment (work objects, guard posts, beds), ported
// step for step from F4's WorkshopScript / WorkshopParentScript for NVWorkshop.
//
// Header-only C++17. No engine types, no allocation, no compiler-specific code.
// Reference: lanes/tools/f4_settlement_ref.py (same steps, same line cites).
// Line cites are file lines in the decompiled scripts:
//   ws = workshopscript.psc, wp = workshopparentscript.psc, wo = workshopobjectscript.psc
//
// FLOATS: Papyrus floats are IEEE float32 and every intermediate is rounded to float32.
// Every float operation here is wrapped in F(), which stores through a volatile float.
// That forces float32 rounding even under x87 (i686 mingw without -mfpmath=sse) or with
// FLT_EVAL_METHOD != 0. Without it, an 80-bit or double intermediate can move a ceil() by
// one: (80-50) * 0.2f = 6.0000000894 is 6 in float32 but ceils to 7 in wider precision,
// and 21 of the 30 daily test cases then fail.
//
// Fixed assumptions (not modelled): the player is away (location not loaded, not the current
// workshop), so RepairDamage fixes no objects and heals no actor in place, and
// RecalculateWorkshopResources does nothing. Supply lines: supply_math.h sets linkedPopulation and
// linkedPopulationProductive and passes a LinkedTransfer; with neither, nothing moves and linked population is 0.
// The workshop is owned by the player, AllowAttacks and AllowBrahminRecruitment are true,
// AllowUnownedFromLowHappiness is false (true on 12 of Fallout 4's 30; plugin/ws_unhappy_map.h does it), not a WorkshopType02 (vassal) workshop,
// scavengeGeneral 0. Each unit of water production adds 1 water item.
// Ratings: base value = current value. food, water, safety and power are the ratings as they
// stand; an away attack has already cut them (wp 1761-1762), and DailyUpdate subtracts the
// damage ratings again (ws 545-546, 553). That is the script as written. Wounded settlers are
// counted only in resourceDamage[kPopulation].
// Recruits: DailyUpdate counts the recruit as unassigned and leaves Safety alone. In the script
// CreateActor auto-assigns the recruit (wp 811-814), which can fill a free guard post and raise
// Safety before CheckForAttack re-reads it (ws 852-853). The caller should run ActionRecruit on
// the assignment state and correct unassigned and safety from it. Brahmin are assumed not to
// count toward population.
// Closing workshop mode: ActionExitWorkshopMode, then recompute ratings, then
// RefreshAfterWorkshopMode (ws 313-315).
#pragma once
#include <cmath>

namespace nvws {
namespace settlement {

// ------------------------------------------------------------------ float helpers
inline float F(float x) { volatile float v = x; return v; }   // round to float32
inline int   PapCeil(float x)  { return static_cast<int>(std::ceil(x)); }   // Math.Ceiling -> Int
inline int   PapFloor(float x) { return static_cast<int>(std::floor(x)); }  // Math.Floor -> Int
inline float FMin(float a, float b) { return a < b ? a : b; }
inline float FMax(float a, float b) { return a > b ? a : b; }
inline int   IMin(int a, int b) { return a < b ? a : b; }
inline int   IMax(int a, int b) { return a > b ? a : b; }

// ------------------------------------------------------------------ constants (ws)
const float kAttackChanceBase            = 0.02f;   // ws 31
const float kAttackChancePopulationMult  = 0.005f;  // ws 32
const float kAttackChanceResourceMult    = 0.001f;  // ws 33
const float kAttackChanceSafetyMult      = 0.01f;   // ws 34
const float kAttractNPCDailyChance       = 0.1f;    // ws 35 (prints as 0.100000001)
const float kAttractNPCHappinessMult     = 0.5f;    // ws 36
const float kBrahminProductionBoost      = 0.5f;    // ws 38
const float kHappinessBonusBed           = 10.0f;   // ws 43
const int   kHappinessBonusChangePerUpdate = 2;     // ws 44
const float kHappinessBonusFood          = 20.0f;   // ws 45
const float kHappinessBonusSafety        = 20.0f;   // ws 46
const float kHappinessBonusShelter       = 10.0f;   // ws 47
const float kHappinessBonusWater         = 20.0f;   // ws 48
const float kHappinessChangeMult         = 0.2f;    // ws 49 (prints as 0.200000003)
const int   kBaseMaxNPCs                 = 10;      // ws 50
const int   kMaxBonusAttractChancePopulation = 5;   // ws 51
const int   kMaxSurplusNPCs              = 5;       // ws 52
const int   kMaxBrahminFertilizerProduction = 3;    // ws 53
const float kMaxHappinessNoFood          = 30.0f;   // ws 55
const float kMaxHappinessNoShelter       = 60.0f;   // ws 56
const float kMaxHappinessNoWater         = 30.0f;   // ws 57
const int   kMaxProductionPerBrahmin     = 10;      // ws 58
const int   kMaxStoredFertilizerBase     = 10;      // ws 59
const int   kMaxStoredFoodBase           = 10;      // ws 60
const int   kMaxStoredFoodPerPopulation  = 1;       // ws 61
const int   kMaxStoredScavengeBase       = 100;     // ws 62
const int   kMaxStoredScavengePerPopulation = 5;    // ws 63
const int   kMaxStoredWaterBase          = 5;       // ws 64
const float kMaxStoredWaterPerPopulation = 0.25f;   // ws 65
const float kMinDaysSinceLastAttack      = 7.0f;    // ws 68
const int   kMinHappinessChangePerUpdate = 1;       // ws 69
const float kMinProductivity             = 0.25f;   // ws 73
const float kDamageDailyPopulationMult   = 0.2f;    // ws 41 (prints as 0.200000003)
const float kDamageDailyRepairBase       = 5.0f;    // ws 42
const float kMaxVendorIncome             = 50.0f;   // ws 66
const int   kMinVendorIncomePopulation   = 5;       // ws 74
const float kVendorIncomeBaseMult        = 2.0f;    // ws 77
const float kVendorIncomePopulationMult  = 0.03f;   // ws 78 (prints as 0.029999999)
// workshopparent properties (wp)
const float kStartingHappinessMin        = 20.0f;   // wp 34 startingHappinessMin (Const)
const float kStartingHappinessTarget     = 50.0f;   // wp 452 startingHappinessTarget (no override in Fallout4.esm)
const int   kFirstSettlerDaysSinceAttack = 99;      // wp 1213
const float kHappinessModifierMax        = 40.0f;   // wp 29
const float kHappinessModifierMin        = -50.0f;  // wp 30
const int   kRecruitmentGuardChance      = 20;      // wp 437
const int   kRecruitmentBrahminChance    = 20;      // wp 438
const int   kMaxAttackStrength           = 100;     // wp 457
const int   kMaxDefenseStrength          = 100;     // wp 458
const int   kResolveAttackMaxAttackRoll  = 150;     // wp 459
const float kResolveAttackAllowedDamageMin = 25.0f; // wp 460

// ------------------------------------------------------------------ state
enum Resource { kFood = 0, kWater = 1, kSafety = 2, kPower = 3, kPopulation = 4 };
const int kMaxObjectsPerResource = 128;

struct ObjectList {                       // one resource's workshop objects, GetResourceObjects order
    int   count;
    float rating[kMaxObjectsPerResource]; // each object's rating for this resource
    float damage[kMaxObjectsPerResource]; // damage taken (set by SpreadDamageOnLoad)
};

struct SettlementState {
    // workbench ratings (actor values on the workbench)
    int   population, robots, brahmin, unassigned;
    int   beds, shelteredBeds;                  // GetBaseValue(Beds), GetValue(Beds)
    float food, water, safety, power;           // ratings (can be fractional: crops are 0.5)
    float happiness;                            // current happiness
    int   happinessModifier, bonusHappiness;
    int   daysSinceLastAttack;
    float damageCurrent;                        // DamageCurrent rating, in percent (can exceed 100)
    float damageMax;                            // DamageMax rating, in percent (only rises)
    float vendorIncome;                         // VendorIncome rating (stores' rating, before x2)
    float scavengeGeneral;                      // ScavengeGeneral rating: the worked scavenging stations (2 each,
                                                // F4's WorkshopScavengingStation 0008674C); read as Int (ws 728)
    float resourceDamage[5];                    // damage ratings: food, water, safety, power, population
    // written by DailyUpdate
    float happinessTarget;                      // HappinessTarget (unchanged when population is 0)
    int   missingFood, missingWater, missingBeds, missingSafety, foodActual;
    // workbench container
    int   storedFood, storedWater, storedScavenge, storedFertilizer, storedCaps;
    // player and settlement flags
    int   charisma;                             // player's current Charisma
    bool  radio;                                // radio beacon rating > 0
    // objects and settlers (for ResolveAttack's next-load spread)
    ObjectList objects[4];                      // food, water, safety, power
    int   woundedSettlers;
    // supply lines (supply_math.h): GetLinkedPopulation(self, False) and (self, True), wp 1770-1789, read by
    // vendor income (ws 735, 738). 0 without links.
    float linkedPopulation, linkedPopulationProductive;
    // ws 485-490: the workshop has no workbench container (GetContainer() is None): the update stops after the
    // attract roll. False (the zero state) for every workshop that has one.
    bool  noContainer;
};

inline void InitState(SettlementState& s) {   // zero everything (no allocation)
    s = SettlementState();
    s.happinessTarget = kStartingHappinessTarget;             // ws 230 / wp 484
}

// AddActorToWorkshop's first settler (wp 1205-1213, 1241-1254), not in reset mode: the workshop had nobody, so its
// happiness modifier goes to 0, its days since the last attack to 99, and ResetHappiness sets its happiness and target
// to the target, 20 at least. target: HappinessTarget as ResetHappiness reads it (after its DailyUpdate(False); inside
// a daily update that call returns at once, ws 454-461, so the target stored before).
inline void FirstSettler(SettlementState& s, float target) {
    s.happinessModifier = 0;
    s.daysSinceLastAttack = kFirstSettlerDaysSinceAttack;
    s.happiness = s.happinessTarget = FMax(target, kStartingHappinessMin);
}

// ------------------------------------------------------------------ daily update
struct DailyRolls {
    float attract;              // ws 524 RandomFloat(0,1)
    int   guardRoll;            // wp 796 RandomInt(1,100)
    int   brahminRoll;          // ws 530 RandomInt(0,100)
    float attack;               // ws 872 RandomFloat(0,1)
    int   attackStrengthOffset; // wp 1631 RandomInt(-s/2, s/2)
};

struct DailyResult {
    bool  recruited, recruitIsGuard, brahminAdded;
    int   foodAddedToWorkbench, waterAddedToWorkbench, scavengeAdded, fertilizerAdded;
    float productivity;
    bool  hasHappinessTarget;   // false when population is 0 (ws 572-574)
    bool  hasAttractChance; float attractChance;
    bool  hasAttackChance;  float attackChance;
    bool  attack; int attackStrength;
    int   vendorIncomeAdded;    // caps put in the workbench (ws 745), also added to storedCaps
    bool  hasRepair; float repairPerResource;   // ws 779-780 max(1, CalculateRepairAmount), if any
                                                // food/water/safety/power damage was repaired
};

// TransferResourcesFromLinkedWorkshops (wp 1791-1817), called when the settlement is short (ws 562-565): take
// moves items from the linked workbenches into storedFood / storedWater. supply_math.h provides it.
struct LinkedTransfer {
    void* ctx;
    void (*take)(void* ctx, int neededFood, int neededWater, int& storedFood, int& storedWater);
};

// DailyUpdate(bRealUpdate) (ws 453-514). Changes s in place.
// realUpdate true: the daily timer's update. realUpdate false: the refresh the script runs when
// workshop mode closes (ws 315) or happiness is reset (wp 1247). The refresh skips the attract
// roll (ws 482), takes nothing from the workbench (ws 597-598, 609-610), writes MissingBeds and
// HappinessTarget but not MissingFood/MissingWater (ws 636-640), leaves happiness and the
// modifier alone (ws 645), and skips surplus, vendor income, repair and CheckForAttack (ws 501).
// It ignores r. The linked transfer runs on both (DailyUpdateProduceResources doesn't test bRealUpdate there).
inline DailyResult DailyUpdate(SettlementState& s, const DailyRolls& r, bool realUpdate = true,
                               const LinkedTransfer* link = nullptr) {
    DailyResult o = DailyResult();
    // --- state read (ws 467-480)
    int pop = s.population;                                   // ws 467 GetBaseValue(Population)
    const int robots = s.robots;                              // ws 468
    const int brahmin = s.brahmin;                            // ws 469
    const int unassigned = s.unassigned;                      // ws 470
    const float vendorStart = F(F(s.vendorIncome) * kVendorIncomeBaseMult);   // ws 471
    const float cur = F(s.happiness);                         // ws 472
    const float damageMult = F(1.0f - F(s.damageCurrent / 100.0f));         // ws 473 (negative above 100%)
    // ws 474 GetProductivityMultiplier, ws 906: min + h/100 * (1 - min)
    const float prod = F(kMinProductivity + F(F(cur / 100.0f) * F(1.0f - kMinProductivity)));
    o.productivity = prod;
    const int beds = s.beds;                                  // ws 475
    const int sbeds = s.shelteredBeds;                        // ws 476
    const int bonus = s.bonusHappiness;                       // ws 477
    const int mod = s.happinessModifier;                      // ws 478
    const int safety = static_cast<int>(s.safety);            // ws 479 GetValue(Safety) as Int
    const int safetyDamage = static_cast<int>(s.resourceDamage[kSafety]);    // ws 480 as Int
    int stFood = s.storedFood, stWater = s.storedWater;

    // --- DailyUpdateAttractNewSettlers (ws 516-538)
    const int maxNPCs = kBaseMaxNPCs + s.charisma;            // ws 448-450 10 + Charisma
    if (realUpdate && s.radio && unassigned < kMaxSurplusNPCs && pop < maxNPCs) {   // ws 482, 519
        float ch = F(kAttractNPCDailyChance + F(F(cur / 100.0f) * kAttractNPCHappinessMult)); // ws 520
        if (pop < kMaxBonusAttractChancePopulation)                           // ws 521
            ch = F(ch + F(static_cast<float>(kMaxBonusAttractChancePopulation - pop) * kAttractNPCDailyChance)); // ws 522
        o.hasAttractChance = true; o.attractChance = ch;
        if (F(r.attract) <= ch) {                             // ws 524-525
            o.recruited = true;
            if (pop == 0)                                     // ws 526 CreateActor -> AddActorToWorkshop
                FirstSettler(s, s.happinessTarget);
            pop += 1;                                         // ws 527 recruit counts from here on
            o.recruitIsGuard = r.guardRoll <= kRecruitmentGuardChance;        // wp 796
            if (!o.recruitIsGuard && brahmin == 0)            // ws 528-530
                o.brahminAdded = r.brahminRoll <= kRecruitmentBrahminChance;  // ws 531
        }
    }

    // ws 485-490 no workbench container: nothing more (no production, consumption, surplus, vendor income, repair or
    // attack check); the refresh stops here too, so HappinessTarget and the missing counts stay as they were
    if (s.noContainer) return o;

    // --- DailyUpdateProduceResources (ws 540-569)
    int food = static_cast<int>(s.food);                      // ws 541 as Int
    int water = static_cast<int>(s.water);                    // ws 542
    food = IMax(0, food - static_cast<int>(s.resourceDamage[kFood]));        // ws 545 damage as Int, floor 0
    water = IMax(0, water - static_cast<int>(s.resourceDamage[kWater]));     // ws 546
    if (brahmin > 0) {                                        // ws 547
        const int boost = IMin(brahmin * kMaxProductionPerBrahmin, food);            // ws 548
        food += PapCeil(F(static_cast<float>(boost) * kBrahminProductionBoost));     // ws 549-550
    }
    s.foodActual = food;                                      // ws 552
    s.missingSafety = IMax(0, pop - safety);                  // ws 543 (before the safety damage)
    const int safetyEff = IMax(safety - safetyDamage, 0);     // ws 553 only for safetyPerNPC
    int spn = 0;                                              // ws 554
    if (pop > 0) spn = PapCeil(static_cast<float>(safetyEff / pop));   // ws 556 Int/Int truncates first
    int availF = stFood + food;                               // ws 560
    int availW = stWater + water;                             // ws 561
    if (link && link->take) {                                 // ws 562-568 short: the linked workbenches
        const int needF = pop - robots - availF;              // ws 562 (the recruit counts)
        const int needW = pop - robots - availW;              // ws 563
        if (needF > 0 || needW > 0) {                         // ws 564
            link->take(link->ctx, needF, needW, stFood, stWater);   // ws 565, wp 1791-1817
            availF = stFood + food;                           // ws 567
            availW = stWater + water;                         // ws 568
        }
    }

    // --- DailyUpdateConsumeResources (ws 571-691)
    int foodLeft = food, waterLeft = water;
    if (pop > 0) {                                            // ws 572-574 zero population returns, so the
        float tot = 0.0f;                                     // missing ratings keep their old values
        int missF = 0, missW = 0, missB = 0;                  // ws 580-582
        int fp = food, wp = water, ab = beds, sb = sbeds;
        for (int i = 0; i < pop - robots; ++i) {              // ws 586
            float h = 0.0f; bool aF = false, aW = false, aS = false;
            if (availF > 0) {                                 // ws 592-601
                aF = true; --availF;
                if (fp > 0) --fp; else if (realUpdate) --stFood;   // production first, then workbench (ws 595-599)
                h = F(h + kHappinessBonusFood);
            } else ++missF;
            if (availW > 0) {                                 // ws 604-613
                aW = true; --availW;
                if (wp > 0) --wp; else if (realUpdate) --stWater;  // ws 607-611
                h = F(h + kHappinessBonusWater);
            } else ++missW;
            if (ab > 0) { --ab; h = F(h + kHappinessBonusBed); }      // ws 616-621
            else ++missB;
            if (sb > 0) { aS = true; --sb; h = F(h + kHappinessBonusShelter); }   // ws 623-626
            if (spn > 0) h = F(h + kHappinessBonusSafety);    // ws 628-629
            // ws 631 CheckActorHappiness (ws 891-902)
            if (!aW && h > kMaxHappinessNoWater) h = kMaxHappinessNoWater;
            if (!aF && h > kMaxHappinessNoFood) h = kMaxHappinessNoFood;
            if (!aS && h > kMaxHappinessNoShelter) h = kMaxHappinessNoShelter;
            tot = F(tot + h);                                 // ws 632
        }
        tot = F(tot + static_cast<float>(50 * robots));       // ws 635
        s.missingBeds = missB;                                // ws 636
        if (realUpdate) { s.missingFood = missF; s.missingWater = missW; }   // ws 637-640
        tot = F(tot + static_cast<float>(bonus));             // ws 641
        tot = FMax(F(F(tot / static_cast<float>(pop)) + static_cast<float>(mod)), 0.0f); // ws 642
        tot = FMin(tot, 100.0f);                              // ws 643
        s.happinessTarget = tot; o.hasHappinessTarget = true; // ws 644
        if (realUpdate) {                                     // ws 645
            const float d = F(F(tot - cur) * kHappinessChangeMult);           // ws 646
            int di = d < 0.0f ? PapFloor(d) : PapCeil(d);         // ws 648-651
            if (di != 0 && (di < 0 ? -di : di) < kMinHappinessChangePerUpdate) // ws 653-654
                di = kMinHappinessChangePerUpdate * (di > 0 ? 1 : -1);
            s.happiness = FMax(F(F(s.happiness) + static_cast<float>(di)), 0.0f); // ws 656 on the value now (wp 2057 clamp 0)
            if (mod != 0) {                                       // ws 672
                const float fmod_ = static_cast<float>(mod);
                const float sign = F(-1.0f * F(fmod_ / std::fabs(fmod_)));      // ws 673
                const float dmf = F(F(std::fabs(fmod_) * sign) * kHappinessChangeMult); // ws 675
                int dm = dmf > 0.0f ? PapFloor(dmf) : PapCeil(dmf);             // ws 676-680
                if ((dm < 0 ? -dm : dm) < kHappinessBonusChangePerUpdate)       // ws 681-682
                    dm = static_cast<int>(sign * static_cast<float>(kHappinessBonusChangePerUpdate));
                if (static_cast<float>(dm) > std::fabs(fmod_))    // ws 684 signed step vs |mod|: +1 -> -1
                    s.happinessModifier = 0;                      // ws 685
                else                                              // ws 687, clamp wp 2279-2280
                    s.happinessModifier = static_cast<int>(FMax(FMin(static_cast<float>(s.happinessModifier + dm), kHappinessModifierMax), kHappinessModifierMin));
            }
        }   // realUpdate (ws 645-690)
        foodLeft = fp; waterLeft = wp;
    }

    if (!realUpdate) {                                        // ws 501: no surplus, repair or attack check
        s.population = pop;
        s.storedFood = stFood; s.storedWater = stWater;       // only the linked transfer changes them here
        return o;
    }

    // --- DailyUpdateSurplusResources (ws 693-749)
    const int capF = kMaxStoredFoodBase + kMaxStoredFoodPerPopulation * pop;                    // ws 699
    const int capW = kMaxStoredWaterBase + PapFloor(F(kMaxStoredWaterPerPopulation * static_cast<float>(pop))); // ws 703
    if (foodLeft > 0 && !(stFood > capF))                     // ws 699-700, 714 (whole day blocked)
        o.foodAddedToWorkbench = PapFloor(F(static_cast<float>(foodLeft) * prod));  // ws 715
    if (waterLeft > 0 && !(stWater > capW))                   // ws 703-704, 720
        o.waterAddedToWorkbench = waterLeft;                  // ws 721 (no productivity on water)
    stFood += o.foodAddedToWorkbench;                         // ws 717 ProduceFood
    stWater += o.waterAddedToWorkbench;
    if (brahmin > 0 && !(s.storedFertilizer > kMaxStoredFertilizerBase))           // ws 711, 723
        o.fertilizerAdded = IMin(brahmin, kMaxBrahminFertilizerProduction);         // ws 724
    s.storedFertilizer += o.fertilizerAdded;
    // ws 727 scavengers = (unassigned - population damage) as Int; unassigned is the start-of-day
    // count (the recruit raises only totalPopulation, ws 527). The cast truncates toward 0.
    const int scavPop = static_cast<int>(F(static_cast<float>(unassigned) - F(s.resourceDamage[kPopulation])));
    // ws 728 scavengeProductionGeneral = GetValue(ScavengeGeneral) as Int (truncates; not scaled by damage)
    const int scavGeneral = static_cast<int>(s.scavengeGeneral);
    // ws 729 ceil(scavengers * prod * damageMult + scavengeGeneral * prod)
    const int scav = PapCeil(F(F(F(static_cast<float>(scavPop) * prod) * damageMult) +
                               F(static_cast<float>(scavGeneral) * prod)));
    if (scav > 0 && !(s.storedScavenge > kMaxStoredScavengeBase + kMaxStoredScavengePerPopulation * pop)) // ws 707, 730
        o.scavengeAdded = scav;
    s.storedScavenge += o.scavengeAdded;
    s.storedFood = stFood; s.storedWater = stWater;
    // ws 733-748 vendor income, with the linked population (0 without links). Damage does not scale it.
    if (vendorStart > 0.0f) {                                 // ws 733
        if (F(s.linkedPopulation + static_cast<float>(pop)) >= static_cast<float>(kMinVendorIncomePopulation)) { // ws 735-737
            const float vpop = F(F(static_cast<float>(pop) * prod) + s.linkedPopulationProductive);    // ws 738-739
            const float bonusV = F(F(vendorStart * kVendorIncomePopulationMult) * vpop); // ws 740
            int fin = PapCeil(F(vendorStart + bonusV));                                  // ws 741-742
            fin = static_cast<int>(FMin(static_cast<float>(fin), kMaxVendorIncome));     // ws 743
            if (static_cast<float>(fin) >= 1.0f) o.vendorIncomeAdded = fin;              // ws 744-745
        }
    }
    s.storedCaps += o.vendorIncomeAdded;

    // --- RepairDamage (ws 751-762), player away
    // CalculateRepairAmount (ws 832-836) reads Population and the happiness as it is now,
    // after today's change (GetProductivityMultiplier, ws 904-906).
    const float prodNow = F(kMinProductivity + F(F(s.happiness / 100.0f) * F(1.0f - kMinProductivity)));
    for (int k = kFood; k <= kPower; ++k) {                   // ws 753-756
        const float cd = F(s.resourceDamage[k]);              // ws 772
        if (cd > 0.0f) {                                      // ws 775
            const int calc = PapCeil(F(F(F(static_cast<float>(pop) * kDamageDailyPopulationMult)
                                         * kDamageDailyRepairBase) * prodNow));   // ws 835
            float amt = FMax(static_cast<float>(calc), 1.0f); // ws 780
            o.hasRepair = true; o.repairPerResource = amt;
            amt = FMin(amt, cd);                              // ws 811
            s.resourceDamage[k] = FMax(F(cd - amt), 0.0f);    // ws 812, clamp wp 2057
        }
    }
    {   // ws 757: population damage (GetPopulationDamage wp 1695-1698 = base - value (0) + damage)
        const float pd = F(s.resourceDamage[kPopulation]);
        if (pd > 0.0f)                                        // ws 775; repair 1 (ws 776), no actor healed while away
            s.resourceDamage[kPopulation] = FMax(F(pd - FMin(1.0f, pd)), 0.0f);  // ws 811-812
    }
    if (s.damageCurrent > 0.0f) {                             // ws 758-760, start-of-day value
        // UpdateCurrentDamage (wp 2074-2083): damage points / resource points * 100
        const float trp = F(F(F(F(static_cast<float>(pop) + s.food) + s.water) + s.safety) + s.power);   // wp 1701-1708
        const float* d = s.resourceDamage;
        const float tdp = F(F(F(F(d[kPopulation] + d[kFood]) + d[kWater]) + d[kSafety]) + d[kPower]);  // wp 1710-1717
        if (trp > 0.0f) {                                     // the script would divide by zero here
            s.damageCurrent = F(F(tdp / trp) * 100.0f);       // wp 2077
            if (s.damageCurrent > s.damageMax) s.damageMax = s.damageCurrent;   // wp 2079-2081
        }
    }

    // --- CheckForAttack (ws 839-877)
    s.daysSinceLastAttack += 1;                               // ws 841
    if (pop > 0 && !(kMinDaysSinceLastAttack > static_cast<float>(s.daysSinceLastAttack))) { // ws 855-863
        const int fr = static_cast<int>(s.food) + stFood;     // ws 866, 879-883
        const int wr = static_cast<int>(s.water) + stWater;   // ws 867, 885-889
        float ch = F(F(kAttackChanceBase + F(kAttackChanceResourceMult * static_cast<float>(fr + wr)))
                     - F(kAttackChanceSafetyMult * static_cast<float>(safety)));
        ch = F(ch - F(kAttackChancePopulationMult * static_cast<float>(pop)));   // ws 868
        if (ch < kAttackChanceBase) ch = kAttackChanceBase;   // ws 869-870
        o.hasAttackChance = true; o.attackChance = ch;
        if (F(r.attack) <= ch) {                              // ws 872-873
            o.attack = true;
            const int st = IMin(fr + wr, kMaxAttackStrength);                // wp 1628
            o.attackStrength = IMin(st + r.attackStrengthOffset, kMaxAttackStrength); // wp 1631
        }
    }
    s.population = pop;
    if (o.recruited) s.unassigned += 1;                       // the recruit arrives unassigned
    if (o.brahminAdded) s.brahmin += 1;                       // ws 532 CreateActor(Self, True): a brahmin
                                                              // (assumed not to count toward population)
    return o;
}

// Closing workshop mode: run ActionExitWorkshopMode on the assignment state first (ws 313,
// TryToAssignResourceObjectsPUBLIC), recompute the ratings from the objects, then call this (ws 315).
inline DailyResult RefreshAfterWorkshopMode(SettlementState& s, const LinkedTransfer* link = nullptr) {
    return DailyUpdate(s, DailyRolls(), false, link);
}

// ------------------------------------------------------------------ away attack
struct AttackRolls {
    int   attackStrength;     // input from CheckForAttack's CalculateAttackStrength (wp 1627-1632)
    int   attackRoll;         // wp 1658 RandomInt(0,100)
    int   defenseRoll;        // wp 1660 RandomInt(0,100)
    float damageRoll[5];      // u in [0,1] per food, water, safety, power, population:
                              // RandomFloat(-d/2, d/2) = -d/2 + u*d (wp 1754)
};

struct AttackResult {
    int   defenseStrength, attackRoll, defenseRoll;
    bool  attackersWin;
    float damage;             // 0 when the defenders win
    bool  newDamageApplied;
    int   damageRatings[5];   // SetRandomDamage results (0 when not applied)
    int   stolenFood, stolenWater, stolenScrap, stolenCaps;
    double damagePercentIfPreAttackPoints;   // note only (the port uses s.damageCurrent)
};

// WorkshopParentScript.ResolveAttack (wp 1648-1691). Changes s in place.
inline void ResolveAttack(SettlementState& s, const AttackRolls& r, AttackResult& o) {
    o = AttackResult();
    const int pop = s.population;                             // wp 1654
    const int safety = static_cast<int>(s.safety);            // wp 1655 GetValue(Safety) as Int
    s.daysSinceLastAttack = 0;                                // wp 1656 RecordAttack -> wp 1643
    o.defenseStrength = IMin(safety + pop, kMaxDefenseStrength);                   // wp 1657, 1636
    o.attackRoll = IMin(r.attackRoll + r.attackStrength, kResolveAttackMaxAttackRoll); // wp 1658-1659
    o.defenseRoll = r.defenseRoll + o.defenseStrength;        // wp 1660
    o.attackersWin = o.attackRoll > o.defenseRoll;            // wp 1661 strict: a tie holds
    if (!o.attackersWin) return;
    const float maxAllowed = FMax(kResolveAttackAllowedDamageMin, static_cast<float>(100 - o.defenseStrength)); // wp 1663
    const float damage = FMin(static_cast<float>(o.attackRoll - o.defenseRoll), maxAllowed);                   // wp 1664
    o.damage = damage;
    if (F(s.damageCurrent) < damage) {                        // wp 1665-1666
        o.newDamageApplied = true;
        float* ratings[4] = { &s.food, &s.water, &s.safety, &s.power };
        const float preTotal = static_cast<float>(pop) + s.food + s.water + s.safety + s.power;
        float tot = 0.0f;
        for (int k = 0; k < 5; ++k) {                         // wp 1668-1672 SetRandomDamage (wp 1752-1768)
            const float d = damage;
            const float lo = F(F(d / 2.0f) * -1.0f), hi = F(d / 2.0f);
            const float rf = F(lo + F(F(r.damageRoll[k]) * F(hi - lo)));          // RandomFloat
            float m = F(F(d + rf) / 100.0f);                  // wp 1754
            m = FMin(m, 1.0f); m = FMax(m, 0.0f);             // wp 1755-1756
            const float base = k == kPopulation ? static_cast<float>(pop) : *ratings[k];
            const int x = PapCeil(F(base * m));               // wp 1757
            o.damageRatings[k] = x;
            s.resourceDamage[k] = static_cast<float>(x);      // wp 1760 damage rating
            if (k != kPopulation)                             // wp 1761-1762 cut rating (clamp 0, wp 2057)
                *ratings[k] = FMax(F(*ratings[k] - static_cast<float>(x)), 0.0f);
            tot = F(tot + static_cast<float>(x));
        }
        // wp 1673 GetTotalResourcePoints (wp 1701-1708) reads base values already cut by
        // SetResourceData/SetValue (wp 2071), so the % can exceed 100. The port copies this.
        const float trp = F(F(F(F(static_cast<float>(pop) + s.food) + s.water) + s.safety) + s.power);
        s.damageCurrent = trp > 0.0f ? F(F(tot / trp) * 100.0f) : 0.0f;          // wp 1674-1679
        o.damagePercentIfPreAttackPoints = preTotal > 0.0f ? static_cast<double>(tot) / preTotal * 100.0 : 0.0;
    }
    // wp 1681-1689 theft (also when no new damage): ceil(count * damage / 100)
    int* stock[4] = { &s.storedFood, &s.storedWater, &s.storedScavenge, &s.storedCaps };
    int* stolen[4] = { &o.stolenFood, &o.stolenWater, &o.stolenScrap, &o.stolenCaps };
    for (int k = 0; k < 4; ++k) {
        int n = PapCeil(F(F(static_cast<float>(*stock[k]) * damage) / 100.0f));
        n = IMin(n, *stock[k]);                               // RemoveItem cannot take more than there is
        *stolen[k] = n; *stock[k] -= n;
    }
}

// What ResetWorkshop does to the damage when the player next loads the location
// (wp 1825-1973): ceil(damage rating) spread over undamaged objects in list order, each
// taking min(its rating, what is left), and destroyed if it takes any (wo 424-463, ModifyResourceDamage).
// Population damage wounds that many settlers. Ratings are then the undamaged remainder.
inline void SpreadDamageOnLoad(SettlementState& s) {
    float* ratings[4] = { &s.food, &s.water, &s.safety, &s.power };
    for (int k = 0; k < 4; ++k) {
        ObjectList& L = s.objects[k];
        float left = static_cast<float>(PapCeil(s.resourceDamage[k]));   // wp 1852-1855
        float remaining = 0.0f;
        for (int i = 0; i < L.count; ++i) {                   // wp 1930-1942
            const float take = left > 0.0f ? FMin(L.rating[i], left) : 0.0f;   // wp 1998
            if (take > 0.0f) left = F(left - take);           // wp 2000-2001
            L.damage[i] = take;
            remaining = F(remaining + F(L.rating[i] - take));
        }
        *ratings[k] = remaining;
        s.resourceDamage[k] = 0.0f;                           // wp 1945-1948
    }
    s.woundedSettlers = IMin(PapCeil(s.resourceDamage[kPopulation]), s.population); // wp 1856-1857, 1861-1907 (two wounding loops)
    s.resourceDamage[kPopulation] = 0.0f;                     // wp 1908
}

inline int DestroyedCount(const ObjectList& L) {
    int n = 0;
    for (int i = 0; i < L.count; ++i) if (L.damage[i] > 0.0f) ++n;
    return n;
}

// ================================================================== settler assignment
// Work objects, guard posts and beds: who works or sleeps where. Ported from
// WorkshopParentScript (wp), WorkshopObjectScript (wo), WorkshopNPCScript (npc) and
// WorkshopScript (ws). Fixed arrays, no allocation.
//
// Order matters everywhere. actors[] is GetWorkshopActors order and objects[] is the order
// GetWorkshopResourceObjects returns, both as the engine lists them. A recruit is appended.
// Removed objects are marked removed and skipped, so the order of the rest is kept.
//
// Fixed assumptions: the player has visited the workshop. The workshop is the current one
// (TryToAssignBeds, wp 1513, runs only then; set playerAtWorkshop false otherwise). Settlers
// are not members of a faction that owns a bed (wo 185-188). No caravans, vendors or
// damaged objects.
enum AssignResource { kARFood = 0, kARWater = 1, kARSafety = 2, kARPower = 3, kARBeds = 4, kARCount = 5, kARNone = -1 };
enum ActorKind { kKindHuman = 0, kKindRobot = 1, kKindBrahmin = 2 };
const int kMaxAssignActors = 64;
const int kMaxAssignObjects = 256;

struct AssignActor {
    ActorKind kind;
    bool  guardPreference;   // GetValue(WorkshopGuardPreference) > 0 (wp 823)
    bool  worker;            // bIsWorker
    bool  guard;             // bIsGuard (npc 141-145, 113-115)
    int   multiResource;     // assignedMultiResource: AssignResource, or kARNone
    float multiProduction;   // multiResourceProduction
};

struct AssignObject {
    float rating[kARCount];  // base resource values; a bed has rating[kARBeds] > 0 (wo 143-146)
    bool  workObject;        // has WorkshopWorkObject = RequiresActor (wo 139-141)
    int   multiResource;     // GetMultiResourceValue (wo 117-137): kARNone or the resource
    int   owner;             // actor index, or -1
    bool  factionOwned;      // bed owned by a faction: counts as assigned (wo 151-152)
    bool  removed;           // scrapped or stored
};

struct AssignState {
    float maxProductionPerNPC[kARCount];   // ESM WorkshopRatings: food 6, safety 6, others 0
    bool  playerAtWorkshop;                // workshop is currentWorkshopID (wp 1513)
    bool  noBedsForRobotsAndBrahmin;       // DEVIATION FLAG, default false = script-literal:
                                           // the script gives robots and brahmin beds
    int   actorCount;
    AssignActor actors[kMaxAssignActors];
    int   objectCount;
    AssignObject objects[kMaxAssignObjects];
};

inline void InitAssignState(AssignState& w) {
    w = AssignState();
    w.maxProductionPerNPC[kARFood] = 6.0f;     // Fallout4.esm WorkshopRatings index 0
    w.maxProductionPerNPC[kARSafety] = 6.0f;   // Fallout4.esm WorkshopRatings index 3
    w.playerAtWorkshop = true;
}

inline bool IsBed(const AssignObject& o) { return o.rating[kARBeds] > 0.0f; }                 // wo 143-146
inline bool IsActorAssigned(const AssignObject& o) {                                        // wo 148-154
    return o.owner >= 0 || (IsBed(o) && o.factionOwned);
}
inline bool OwnsAnything(const AssignState& w, int a, bool skipBeds) {
    for (int i = 0; i < w.objectCount; ++i) {
        const AssignObject& o = w.objects[i];
        if (!o.removed && o.owner == a && !(skipBeds && IsBed(o))) return true;
    }
    return false;
}
inline void SetMultiResource(AssignActor& a, int res) {                                     // npc 139-149
    a.multiResource = res;
    a.guard = res == kARSafety;
    if (res == kARNone) a.multiProduction = 0.0f;
}
inline void SetWorker(AssignActor& a, bool v) {                                             // npc 111-117
    a.worker = v;
    if (!v) a.guard = false;
}

// wp 2130-2141 ActorOwnsBed (faction-owned beds never match: settlers are not members)
inline bool ActorOwnsBed(const AssignState& w, int a) {
    for (int i = 0; i < w.objectCount; ++i) {
        const AssignObject& o = w.objects[i];
        if (!o.removed && IsBed(o) && o.owner == a) return true;
    }
    return false;
}

// wp 1524-1539 TryToAssignBedToActor: first bed in list order that nobody has
inline void TryToAssignBedToActor(AssignState& w, int a) {
    if (a < 0) return;
    if (w.noBedsForRobotsAndBrahmin && w.actors[a].kind != kKindHuman) return;   // deviation (off by default)
    if (ActorOwnsBed(w, a)) return;
    for (int i = 0; i < w.objectCount; ++i) {
        AssignObject& o = w.objects[i];
        if (!o.removed && IsBed(o) && !IsActorAssigned(o)) { o.owner = a; return; }
    }
}

// wp 1512-1522 TryToAssignBeds: every actor in order
inline void TryToAssignBeds(AssignState& w) {
    if (!w.playerAtWorkshop) return;                                            // wp 1513
    for (int a = 0; a < w.actorCount; ++a) TryToAssignBedToActor(w, a);
}

// wp 1339-1375 UnassignObject. Ratings are recalculated by the caller (wp 1372-1374).
inline void UnassignObject(AssignState& w, int obj) {
    AssignObject& o = w.objects[obj];
    const int a = o.owner;
    if (a < 0) return;
    o.owner = -1;                                                               // wp 1346
    if (!OwnsAnything(w, a, true)) {                                            // wp 1356-1365 any non-bed left?
        SetMultiResource(w.actors[a], kARNone);                                 // wp 1368
        SetWorker(w.actors[a], false);                                          // wp 1369
    }
    // NOTE: multiProduction is NOT lowered when other work objects remain (stale value, as the script)
}

// wp 1260-1280 UnassignActorFromObject
inline void UnassignActorFromObject(AssignState& w, int a, int obj) {
    if (w.objects[obj].owner != a) return;                                      // wp 1262
    UnassignObject(w, obj);                                                     // wp 1263
    if (!OwnsAnything(w, a, false)) {                                           // wp 1273-1274 (beds count here)
        SetMultiResource(w.actors[a], kARNone);                                 // wp 1275
        SetWorker(w.actors[a], false);                                          // wp 1276
    }
}

// wp 1288-1326 UnassignActor (bRemoveFromWorkshop false): drop work objects, keep beds
inline void UnassignActor(AssignState& w, int a) {
    for (int i = 0; i < w.objectCount; ++i) {                                   // wp 1309-1323
        const AssignObject& o = w.objects[i];
        if (!o.removed && o.owner == a && o.workObject) UnassignObject(w, i);   // wp 1313-1314 RequiresActor
    }
    SetMultiResource(w.actors[a], kARNone);                                     // wp 1324
    SetWorker(w.actors[a], false);                                              // wp 1325
}

// wp 1169-1244 AddActorToWorkshop (the parts that touch assignment)
inline void AddActorToWorkshop(AssignState& w, int a, bool bResetMode, bool isNew) {
    if (bResetMode) w.actors[a].multiProduction = 0.0f;                         // wp 1228-1230
    if (isNew) SetWorker(w.actors[a], false);                                   // wp 1231-1233 (player has visited)
    if (!bResetMode) TryToAssignBedToActor(w, a);                               // wp 1234-1236 (even if already here)
}

inline void TryToAssignResourceType(AssignState& w, int res);

// wp 841-916 AssignActorToObject
inline void AssignActorToObject(AssignState& w, int a, int obj, bool bResetMode, bool bAddActorCheck) {
    if (bAddActorCheck) AddActorToWorkshop(w, a, bResetMode, false);            // wp 849-851
    AssignObject& o = w.objects[obj];
    AssignActor& act = w.actors[a];
    const int prev = o.owner;                                                   // wp 852
    if (IsBed(o)) {                                                             // wp 853-863
        for (int i = 0; i < w.objectCount; ++i)
            if (!w.objects[i].removed && IsBed(w.objects[i]) && w.objects[i].owner == a) w.objects[i].owner = -1;
        o.owner = a;
        return;
    }
    if (!o.workObject) return;                                                  // wp 864
    const bool already = prev == a;                                             // wp 866
    const int mr = act.multiResource;                                           // wp 867
    bool unassign = true;                                                       // wp 868
    if (mr != kARNone && o.rating[mr] > 0.0f) {                                 // wp 869 HasResourceValue
        const float total = F(act.multiProduction + o.rating[mr]);              // wp 870
        if (total <= w.maxProductionPerNPC[mr]) unassign = false;               // wp 872-874
    } else if (already) {
        unassign = false;                                                       // wp 875-876
    }
    if (unassign) UnassignActor(w, a);                                          // wp 878-880
    if (prev >= 0 && prev != a) UnassignActorFromObject(w, prev, obj);          // wp 881-883
    o.owner = a;                                                                // wp 884
    SetWorker(act, true);                                                       // wp 885
    if (o.multiResource != kARNone) {                                           // wp 900
        SetMultiResource(act, o.multiResource);                                 // wp 901-902
        act.multiProduction = F(act.multiProduction + o.rating[o.multiResource]);   // wp 903
        if (!bResetMode) TryToAssignResourceType(w, o.multiResource);           // wp 904-906
    }
}

// wp 1549-1603 TryToAssignResourceType
inline void TryToAssignResourceType(AssignState& w, int res) {
    if (res == kARNone || w.actorCount == 0) return;                            // wp 1550-1556
    const float cap = w.maxProductionPerNPC[res];
    int workers[kMaxAssignActors];
    int maxWorker = -1;
    for (int a = 0; a < w.actorCount; ++a)                                      // wp 1561-1568 (< cap here)
        if (w.actors[a].multiResource == res && w.actors[a].multiProduction < cap) workers[++maxWorker] = a;
    if (maxWorker < 0) return;                                                  // wp 1569-1571
    int cur = 0;
    for (int i = 0; i < w.objectCount; ++i) {                                   // wp 1575-1576 GetResourceObjects(res, undamaged)
        AssignObject& o = w.objects[i];
        if (o.removed || !(o.rating[res] > 0.0f)) continue;
        if (!(o.workObject && !IsActorAssigned(o))) continue;                   // wp 1578
        const float r = o.rating[res];                                          // wp 1579
        bool assigned = false;
        const int start = cur;                                                  // wp 1581
        for (;;) {                                                              // wp 1583-1596 round-robin
            const int a = workers[cur];
            const float total = w.actors[a].multiProduction;                    // wp 1585
            if (F(total + r) <= cap) {                                          // wp 1586 (<= cap here)
                assigned = true;
                AssignActorToObject(w, a, i, true, false);                      // wp 1588
                w.actors[a].multiProduction = F(total + r);                     // wp 1589-1590
            }
            cur = cur < maxWorker ? cur + 1 : 0;                                // wp 1592, 1541-1547
            if (assigned || cur == start) break;                                // wp 1593-1595
        }
        if (!assigned && r == 1.0f) return;                                     // wp 1597-1598 stop the whole pass
    }
}

// wp 821-833 TryToAutoAssignActor
inline void TryToAutoAssignActor(AssignState& w, int a) {
    const int res = w.actors[a].guardPreference ? kARSafety : kARFood;          // wp 823-827
    SetMultiResource(w.actors[a], res);                                         // wp 828
    TryToAssignResourceType(w, res);                                            // wp 829 (all workers of that type)
    if (w.actors[a].multiProduction == 0.0f) SetMultiResource(w.actors[a], kARNone);   // wp 830-832
}

// ---------------------------------------------------------------- the four actions
// Recruit: wp 787-819 CreateActor. Returns the new actor's index, or -1 when full.
inline int ActionRecruit(AssignState& w, const AssignActor& newActor) {
    if (w.actorCount >= kMaxAssignActors) return -1;
    const int a = w.actorCount++;
    w.actors[a] = newActor;
    AddActorToWorkshop(w, a, false, true);                                      // wp 811 (bed here)
    if (newActor.kind != kKindBrahmin) TryToAutoAssignActor(w, a);              // wp 812-814
    return a;
}

// Player assigns a settler: wo 402-411 -> wp 835-839 AssignActorToObjectPUBLIC(bResetMode false)
inline void ActionAssign(AssignState& w, int a, int obj) {
    if (a < 0 || a >= w.actorCount || obj < 0 || obj >= w.objectCount || w.objects[obj].removed) return;
    const AssignObject& o = w.objects[obj];
    if (!(o.workObject || IsBed(o))) return;                // wo 407 RequiresActor() || IsBed(), else nothing
    AssignActorToObject(w, a, obj, false, true);            // wo 409
}

// Scrap or store: ws 416-418 OnWorkshopObjectDestroyed -> wp 762-779 -> UnassignObject(obj, True)
inline void ActionRemoveObject(AssignState& w, int obj) {
    if (obj < 0 || obj >= w.objectCount || w.objects[obj].removed) return;
    UnassignObject(w, obj);                                                     // wp 776
    w.objects[obj].removed = true;                                              // wp 777-778
}

// Leaving workshop mode: ws 308-314 -> wp 718-724: food, safety, then beds
inline void ActionExitWorkshopMode(AssignState& w) {
    TryToAssignResourceType(w, kARFood);                                        // wp 720
    TryToAssignResourceType(w, kARSafety);                                      // wp 721
    TryToAssignBeds(w);                                                         // wp 722
}

}  // namespace settlement
}  // namespace nvws
