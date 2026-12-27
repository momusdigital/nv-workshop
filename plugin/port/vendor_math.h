// vendor_math.h - Fallout 4 settlement stores (traders) for NVWorkshop: which store gives which
// inventory tier, the daily vendor income with linked population, the "top vendor" check,
// assigning and unassigning a vendor, and the two restock rules (F4's, New Vegas's).
// Ported from F4's WorkshopScript / WorkshopParentScript / WorkshopObjectScript and the F4 exe.
//
// Header-only C++17, on top of settlement_math.h (same F() float32 rule, same cites):
//   ws = workshopscript.psc, wp = workshopparentscript.psc, wo = workshopobjectscript.psc,
//   npc = workshopnpcscript.psc, wd = workshopdatascript.psc (file lines).
// F4 exe addresses are Fallout4.exe 1.10.163 (f4decomp on a build machine); NV addresses are FalloutNV.exe.
// Store numbers (income, happiness, top-vendor population, chest caps) are read from
// Fallout4.esm; the per-record table is in nvws-data (f4_vendor_tables.txt), not here.
// No form ids, no script text.
#pragma once
#include "settlement_math.h"

namespace nvws {
namespace vendor {

using settlement::F;
using settlement::FMax;
using settlement::FMin;
using settlement::PapCeil;

// ------------------------------------------------------------------ store table
// WorkshopObjectScript VendorType (wo 20-26; index into wp WorkshopVendorTypes) and VendorLevel 0-2.
enum VendorType { kNoVendor = -1, kMisc = 0, kArmor = 1, kWeapons = 2, kBar = 3, kClinic = 4, kClothing = 5 };
const int kVendorTypeCount = 6;
const int kVendorTopLevel = 2;           // wp 171 VendorTopLevel
const int kVendorLevels = kVendorTopLevel + 1;

struct StoreInfo {
    int vendorIncome;      // PRPS VendorIncome (the store's VendorIncome rating, before x2 at ws 471)
    int happinessBonus;    // PRPS bonus happiness rating (0 = none)
};
// Fallout4.esm WorkshopStore<Type>0N / WorkshopBar0N and their Counters (stall = counter).
const StoreInfo kStore[kVendorTypeCount][kVendorLevels] = {
    {{2, 10}, {3, 10}, {4, 15}},   // misc
    {{2, 0},  {3, 0},  {6, 0}},    // armor
    {{2, 0},  {3, 0},  {6, 0}},    // weapons (one pre-placed level-2 variant has no income: not ours)
    {{1, 15}, {2, 20}, {3, 40}},   // bar (not converted for NV yet: PHASE3 1.1)
    {{1, 10}, {1, 20}, {1, 30}},   // clinic
    {{1, 8},  {2, 10}, {3, 10}},   // clothing
};
// WorkshopVendorType.minPopulationForTopVendor (wd 36-45 struct; values from WorkshopParent's
// WorkshopVendorTypes array in Fallout4.esm).
const int kMinPopulationForTopVendor[kVendorTypeCount] = {10, 10, 30, 20, 20, 40};

inline bool ValidStore(int type, int level) {
    return type >= 0 && type < kVendorTypeCount && level >= 0 && level <= kVendorTopLevel;
}
inline StoreInfo Store(int type, int level) {
    return ValidStore(type, level) ? kStore[type][level] : StoreInfo{0, 0};
}

// ------------------------------------------------------------------ inventory tiers
// SetVendorData (wp 947-953): the vendor is linked to the type's chests 0..vendorLevel, one per
// level, so a level-L store sells tiers 0..L together (cumulative). The barter container is built
// from all of them (TESDataHandler::CreateBarterContainer 0x140119fe0 walks the keyword list and
// copies every linked chest in).
inline int ChestsLinked(int level) { return (level < 0) ? 0 : (level > kVendorTopLevel ? kVendorTopLevel : level) + 1; }
inline bool TierSold(int storeLevel, int tier) { return tier >= 0 && tier < ChestsLinked(storeLevel); }

// Caps in each F4 chest per (type, tier): {min, max} after the leveled change lists
// (level-0 chests: a base list plus 2 x 0-9 change; misc, armor, clothing and clinic add 10 x 0-9
// more; level-1 and level-2 chests: +50 flat).
struct CapsRange { int min, max; };
const CapsRange kF4ChestCaps[kVendorTypeCount][kVendorLevels] = {
    {{200, 308}, {50, 50}, {50, 50}},   // misc
    {{200, 308}, {50, 50}, {50, 50}},   // armor
    {{200, 218}, {50, 50}, {50, 50}},   // weapons
    {{100, 118}, {50, 50}, {50, 50}},   // bar
    {{200, 308}, {50, 50}, {50, 50}},   // clinic
    {{200, 308}, {50, 50}, {50, 50}},   // clothing
};
// A vendor's barter caps at a store level: the sum of its linked chests (a fresh restock).
inline CapsRange F4VendorCaps(int type, int level) {
    CapsRange r{0, 0};
    if (!ValidStore(type, level)) return r;
    for (int t = 0; t < ChestsLinked(level); ++t) { r.min += kF4ChestCaps[type][t].min; r.max += kF4ChestCaps[type][t].max; }
    return r;
}

// ------------------------------------------------------------------ linked population
// GetLinkedPopulation (wp 1770-1789). One entry per caravan-linked location.
struct LinkedSettlement {
    int   workshopID;        // index in WorkshopLocations (wp 1776 find)
    float basePopulation;    // linkedWorkshop.GetBaseValue(Population)
    float productivity;      // linkedWorkshop.GetProductivityMultiplier
    float populationDamage = 0.0f;  // linkedWorkshop's own population damage (read only with ownLinkedDamage)
};
// Fixes: off is F4 as written, on is the fix (Recommended). The same flag as supply_math.h's
// supply::Fixes::ownLinkedDamage, so the two agree when both are on.
struct Fixes {
    bool ownLinkedDamage = false;   // wp 1779 subtracts the asking settlement's damage from every link
    static Fixes Literal() { return Fixes(); }
    static Fixes Recommended() { Fixes f; f.ownLinkedDamage = true; return f; }
};
// sourcePopulationDamage: the population damage of the settlement asking (F4 quirk, wp 1779:
// GetPopulationDamage(workshopRef) is the source's, not the linked one's). With ownLinkedDamage, each
// link's own populationDamage is subtracted instead (sourcePopulationDamage unused): a damaged
// settlement no longer erases its partners (A's vendor case 11: linked population 4, 14 caps).
// skipWorkshopID0: F4 skips workshop ID 0 (wp 1777 `> 0`, find returns -1 for "not found" and 0 for
// the first workshop). PHASE3 1.2 recommends dropping this one.
inline float LinkedPopulation(const LinkedSettlement* links, int count, float sourcePopulationDamage,
                              bool includeProductivity, bool skipWorkshopID0 = true, bool ownLinkedDamage = false) {
    float total = 0.0f;                                                       // wp 1772
    for (int i = 0; i < count; ++i) {                                         // wp 1775
        const LinkedSettlement& l = links[i];
        if (skipWorkshopID0 ? !(l.workshopID > 0) : (l.workshopID < 0)) continue;   // wp 1777
        const float dmg = ownLinkedDamage ? l.populationDamage : sourcePopulationDamage;
        float pop = FMax(F(l.basePopulation - dmg), 0.0f);                     // wp 1779
        if (includeProductivity) pop = F(pop * l.productivity);                // wp 1780-1783
        total = F(total + pop);                                                // wp 1784
    }
    return total;                                                             // wp 1788
}
inline float LinkedPopulation(const LinkedSettlement* links, int count, float sourcePopulationDamage,
                              bool includeProductivity, const Fixes& fx, bool skipWorkshopID0 = true) {
    return LinkedPopulation(links, count, sourcePopulationDamage, includeProductivity, skipWorkshopID0,
                            fx.ownLinkedDamage);
}

// ------------------------------------------------------------------ daily income
// The VendorIncome rating: the sum of the stores' VendorIncome. F4 sums workshop ratings natively
// over the settlement's resource objects; a work object (WorkshopResourceObject, wo 241-262)
// adds its ratings only while it has an owner (CONFIRM in the lab: an unworked store adds 0).
struct StoreRef { int type, level; bool worked; };
inline float VendorIncomeRating(const StoreRef* stores, int count) {
    float sum = 0.0f;
    for (int i = 0; i < count; ++i)
        if (stores[i].worked && ValidStore(stores[i].type, stores[i].level))
            sum = F(sum + static_cast<float>(kStore[stores[i].type][stores[i].level].vendorIncome));
    return sum;
}

// DailyUpdateProduceResources vendor block (ws 733-748; DEBUG_LINE_NO 1219-1252). vendorIncomeRating is the rating (before the x2 of ws 471). totalPopulation is the
// day's population after any recruit (ws 527). linkedPopRaw = LinkedPopulation(..., false),
// linkedPopWeighted = LinkedPopulation(..., true). Returns the caps to add to the workbench
// (0 if none). With both linked numbers 0 this is settlement_math.h lines 303-313 exactly.
inline int DailyVendorIncome(float vendorIncomeRating, int totalPopulation, float productivity,
                             float linkedPopRaw, float linkedPopWeighted) {
    float income = F(F(vendorIncomeRating) * settlement::kVendorIncomeBaseMult);           // ws 471
    if (!(income > 0.0f)) return 0;                                                        // ws 733
    const float vendorPop = F(linkedPopRaw + static_cast<float>(totalPopulation));         // ws 735-736
    if (!(vendorPop >= static_cast<float>(settlement::kMinVendorIncomePopulation))) return 0;  // ws 737
    const float vpop = F(F(static_cast<float>(totalPopulation) * productivity) + linkedPopWeighted);  // ws 739
    const float bonus = F(F(income * settlement::kVendorIncomePopulationMult) * vpop);     // ws 740
    income = F(income + bonus);                                                            // ws 741
    int fin = PapCeil(income);                                                             // ws 742
    fin = static_cast<int>(FMin(static_cast<float>(fin), settlement::kMaxVendorIncome));   // ws 743
    return static_cast<float>(fin) >= 1.0f ? fin : 0;                                      // ws 744-745
}

// ------------------------------------------------------------------ top vendor
// UpdateVendorFlags (wp 1484-1506): a store at VendorTopLevel counts as a top vendor when
// int(linked raw) + int(population) >= minPopulationForTopVendor and the player owns the
// workshop. F4 bumps a per-type global by +1/-1 on the transition (bVendorTopLevelValid);
// nothing reads it in New Vegas (PHASE3 1.3), so this only answers the check.
inline bool IsTopVendor(int type, int level, float linkedPopRaw, int totalPopulation, bool ownedByPlayer) {
    if (!ValidStore(type, level) || level < kVendorTopLevel) return false;                 // wp 1486-1489
    const int vendorPop = static_cast<int>(linkedPopRaw) + totalPopulation;                // wp 1490-1492
    return vendorPop >= kMinPopulationForTopVendor[type] && ownedByPlayer;                  // wp 1494
}
// Returns the change to apply to the type's top-vendor count (+1, -1 or 0) and updates the flag.
inline int UpdateTopVendorFlag(bool& topLevelValid, bool shouldBeSet) {
    if (shouldBeSet && !topLevelValid) { topLevelValid = true; return 1; }                  // wp 1498-1501
    if (!shouldBeSet && topLevelValid) { topLevelValid = false; return -1; }                // wp 1503-1505
    return 0;
}

// ------------------------------------------------------------------ New Vegas barter services
// TESAIForm services bits that IsFilteredFromBarter (NV 0x0072e6c0) tests: an item whose bit is
// clear is hidden from the menu. Form types: weapon 40 / ammo 41 -> 0x1, armor 24 -> 0x2,
// book 25 -> 0x8, misc 31 and types 50 / 103 -> 0x400, note 49 -> 0x400 when it has a value,
// key 46 -> always hidden, ALCH by equip type: 10 chems -> 0x20, 11 stimpack -> 0x40,
// 12 food -> 0x10, 13 alcohol -> 0x4. (Bit names follow the equip types the decomp tests.)
const unsigned kSvcWeapons = 0x1, kSvcArmor = 0x2, kSvcAlcohol = 0x4, kSvcBooks = 0x8, kSvcFood = 0x10,
               kSvcChems = 0x20, kSvcStimpacks = 0x40, kSvcMisc = 0x400;
const unsigned kSvcBarterMask = kSvcWeapons | kSvcArmor | kSvcAlcohol | kSvcBooks | kSvcFood | kSvcChems |
                                kSvcStimpacks | kSvcMisc;
// F4's workshop vendor factions buy and sell everything (VENV buySellEverythingNotInList 1, no
// buy/sell list), so matchF4 = true gives every vendor every bit. matchF4 = false is the per-type
// map PHASE3 1.3 proposed (it limits what the player can sell to each store).
inline unsigned ServicesFor(int type, bool matchF4 = true) {
    if (type < 0 || type >= kVendorTypeCount) return 0;
    if (matchF4) return kSvcBarterMask;
    switch (type) {
    case kMisc:     return kSvcMisc | kSvcFood | kSvcChems | kSvcBooks;
    case kArmor:    return kSvcArmor;
    case kWeapons:  return kSvcWeapons;
    case kBar:      return kSvcFood | kSvcAlcohol;
    case kClinic:   return kSvcChems | kSvcStimpacks;
    case kClothing: return kSvcArmor;      // clothes are ARMO in NV
    }
    return 0;
}

// ------------------------------------------------------------------ assigning a vendor
// F4: AssignActorToObject (wp 1372-1473) on a store: AssignActor (wo 241, ref owner), then
// `If VendorType > -1: SetVendorData(true)` (wp 892-893) = vendor faction + keyword (wp 937-939),
// chests 0..level linked (wp 947-953), special vendor container if the NPC has one (wp 958-976).
// Unassign (wp 1353-1354) = SetVendorData(false): faction, keyword and links removed; the chests
// stay (they belong to the settlement, ws 171-214).
// NV: one merchant container per vendor (ExtraMerchantContainer, extra 0x3C), so a level-L store
// uses one container whose base holds tiers 0..L (see NV_MAPPING.md). The container index is
// per settlement: type * 3 + level.
struct VendorLink {
    bool     active;
    int      type, level;
    int      containerIndex;   // settlement's container slot, type * kVendorLevels + level
    int      chestsLinked;     // F4 chests the vendor sees (1-3)
    unsigned services;         // NV services word for the vendor's base
};
inline int ContainerIndex(int type, int level) { return ValidStore(type, level) ? type * kVendorLevels + level : -1; }
inline VendorLink AssignVendor(int storeType, int storeLevel, bool matchF4Services = true) {
    VendorLink v = VendorLink();
    if (!ValidStore(storeType, storeLevel)) return v;     // not a store (VendorType -1): nothing to do (wp 892)
    v.active = true;
    v.type = storeType;
    v.level = storeLevel;
    v.containerIndex = ContainerIndex(storeType, storeLevel);
    v.chestsLinked = ChestsLinked(storeLevel);
    v.services = ServicesFor(storeType, matchF4Services);
    return v;
}
inline VendorLink UnassignVendor(const VendorLink&) { return VendorLink(); }   // wp 1353-1354

// ------------------------------------------------------------------ restock
// F4: TESFaction::TryResetVendorContainer (0x1405a5260), run when barter opens
// (CreateBarterContainer 0x140119fe0). One timer per vendor FACTION (all settlements' misc
// vendors share it). lastResetDay -1 = never (0xFFFFFFFF in the exe).
const int kF4DaysToRespawnVendor = 2;    // iDaysToRespawnVendor: Fallout4.esm 2 (exe default 1)
inline bool F4TryResetVendor(int& lastResetDay, int daysPassed, int daysToRespawn = kF4DaysToRespawnVendor) {
    if (lastResetDay != -1 && daysPassed - lastResetDay < daysToRespawn) return false;
    lastResetDay = daysPassed;
    return true;   // the chests' NoRespawn is cleared, so their leveled stock regenerates
}
// NV: Actor update (0x00886360), once per day change for a processed actor: when
// GameDaysPassed % 7 (Calendar 0x00867ef0) equals iMerchantRespawnDay1 (default 0) or
// iMerchantRespawnDay2 (default 3; neither is overridden in FalloutNV.esm), the actor's
// ExtraMerchantContainer ref is reset (its vtable +0x208, with !Respawns). Twice a week,
// independent of the 72-hour cell reset (iHoursToRespawnCell 72).
const int kNvMerchantRespawnDay1 = 0, kNvMerchantRespawnDay2 = 3;
inline bool NvMerchantRestockDay(int gameDaysPassed) {
    const int dow = gameDaysPassed % 7;
    return dow == kNvMerchantRespawnDay1 || dow == kNvMerchantRespawnDay2;
}

}  // namespace vendor
}  // namespace nvws
