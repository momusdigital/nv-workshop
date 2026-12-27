// ws_hours_map.h: what a settler does at an hour, as Fallout 4's workshop packages have it. Game-free;
// lanes/port/hours_test.cpp checks it against the packages' own schedules.
//
// WorkshopParent's alias WorkshopActorApply gives every settler this list, the first whose schedule and conditions hold
// wins (Fallout4.esm: PSDT hour + duration, CTDA):
//   000C8AEE WorkshopGuardSandbox           any hour          bIsGuard
//   0023830D WorkshopSandboxAtWorkAssigned  any hour          bIsWorker, WorkshopActorAssigned (120 s after an order)
//   00121CC4 WorkshopSandboxAtWork0x24      any hour          bIsWorker, bWork24Hours (no piece of ours sets it)
//   0005C2A5 WorkshopSandboxRelaxation20x4  20, 4 h           not a bar's keeper; a WorkshopRelaxationObject in the
//                                                             settlement (the three food and drink stalls carry it)
//   0008674E WorkshopScavengeSandbox7x14    7, 14 h           bIsScavenger (his work, as the next)
//   00038C10 WorkshopSandboxAtWork7x17      7, 17 h           bIsWorker
//   00020C3F WorkshopSleep0x8               0, 6 h            (its name says 8, its schedule 360 minutes)
//   00038C0E WorkshopSandboxDefault         any hour
#pragma once
namespace nvws { namespace hours {
enum Doing { kSandbox, kSleep, kWork, kBar };
struct Who
{
    bool worker = false, guard = false, barKeeper = false;
    bool ordered = false;   // under 120 s since the player gave it a job
    bool barHere = false;   // a food and drink stall stands in its settlement
};
const float kOrderedSeconds = 120.f;  // WorkshopNPCScript timerAssignedSeconds
inline bool In(float h, float from, float hours) { return h >= from && h < from + hours; }
inline Doing At(float h, const Who& w)
{
    if (w.guard || (w.worker && w.ordered))
        return kWork;
    if (In(h, 20, 4) && w.barHere && !w.barKeeper)
        return kBar;
    if (In(h, 7, 17) && w.worker)
        return kWork;
    if (In(h, 0, 6))
        return kSleep;
    return kSandbox;
}
// when a stall sells: the vendor factions' hours (Fallout4.esm VENV: WorkshopVendorFaction* 7 to 20, the bar's to 24)
inline bool ShopOpen(float h, bool bar) { return h >= 7.f && h < (bar ? 24.f : 20.f); }
}}  // namespace nvws::hours
