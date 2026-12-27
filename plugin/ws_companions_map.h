// ws_companions_map.h: who New Vegas's companions are and when one may live at a settlement, no engine types, so
// lanes/port/companions_test.cpp tests it on the host. The ids and variable numbers are FalloutNV.esm's (names of forms and
// variables, no game text); the package lists were read as the DLCs and YUP leave them (24 Dec).
#pragma once
#include <cstdint>

namespace nvws
{
namespace companions
{
const std::uint32_t kFollowersQuest = 0x000B16D0;  // VNPCFollowers
struct Companion
{
    const char* who;
    std::uint32_t ref;
    int hired, fired, l38;    // VNPCFollowers' variables, by number
    std::uint32_t quitQuest;  // left for good: that quest's variable is not 0 (0: no such variable)
    int quit;
    bool counts;  // one of the settlement's people
    // the packages of its own list that mean "sent home": the first of its list whose conditions hold must be one of them,
    // or a quest has a claim on it
    std::uint32_t home[5];
};
const Companion kAll[] = {
    {"Boone", 0x00096BCE, 6, 7, 49, 0x000B16D0, 44, true, {0x16895B, 0x0CD216, 0x0CB118, 0x0CB136, 0x0CAFC7}},
    {"Arcade", 0x0010D8EB, 12, 14, 56, 0x0016117F, 5, true, {0x173230, 0x11C213, 0, 0, 0}},
    {"Lily", 0x0013D830, 33, 34, 53, 0, 0, true, {0x1674CF, 0x13EF94, 0x13D842, 0, 0}},
    {"Veronica", 0x000E32A9, 27, 28, 52, 0x000B16D0, 45, true, {0x16895C, 0x12943C, 0, 0, 0}},
    {"Cass", 0x00135F19, 21, 22, 50, 0, 0, true, {0x171C42, 0x1745E1, 0x13408D, 0x1745E0, 0}},  // (gone for good: a package)
    {"Raul", 0x000E6105, 9, 11, 55, 0, 0, true, {0x1674CE, 0x0E6CBC, 0, 0, 0}},
    // APPROX(companion-count): Fallout 4 counts robots as people without food, water or a bed; the plugin has no robots, so
    // ED-E isn't counted. Nor is Rex (its WorkshopNPCScript has bCountsForPopulation for such actors).
    {"Rex", 0x0010D8DF, 15, 17, 57, 0, 0, false, {0x1176BB, 0x174081, 0, 0, 0}},
    {"ED-E", 0x001732D1, 30, 31, 54, 0, 0, false, {0x168970, 0x1734F4, 0, 0, 0}},
    {"ED-E", 0x001732D0, 30, 31, 54, 0, 0, false, {0x168970, 0x1734F4, 0, 0, 0}},
    {"ED-E", 0x001732CF, 30, 31, 54, 0, 0, false, {0x168970, 0x1734F4, 0, 0, 0}},
};
const int kCount = (int)(sizeof kAll / sizeof *kAll);

inline bool IsHome(const Companion& c, std::uint32_t package)
{
    for (std::uint32_t h : c.home)
        if (h && h == package)
            return true;
    return false;
}

// what the game says of one now
struct State
{
    bool here = true, dead = false, disabled = false, mate = false;
    int hired = 0, fired = 0, l38 = 0, quit = 0;
    std::uint32_t own = 0;  // the first package of its own list whose conditions hold
};
struct Snap
{
    int hired = 0, fired = 0, l38 = 0, quit = 0;
};
inline Snap SnapOf(const State& s) { return {s.hired, s.fired, s.l38, s.quit}; }

// Just dismissed: may it be asked? nullptr: yes, else why not.
inline const char* NoOffer(const Companion& c, const State& s)
{
    return !s.here || s.dead || s.disabled ? "gone"
           : s.mate || s.hired             ? "still a companion"
           : !s.fired                      ? "not sent home"
           : s.quit                        ? "left for good"
           : !IsHome(c, s.own)             ? "a quest has a claim on it"
                                           : nullptr;
}

// One that lives at a settlement: why it must be let go now, or nullptr. Anything not expected is a reason.
inline const char* MustGo(const Companion& c, const State& s, const Snap& was)
{
    return !s.here       ? "it is gone"
           : s.dead      ? "it is dead"
           : s.disabled  ? "a script took it away"
           : s.mate      ? "it follows the player again"
           : s.hired != was.hired || s.fired != was.fired || s.l38 != was.l38 || s.quit != was.quit
               ? "its quest variables changed"
           : !IsHome(c, s.own) ? "a quest has a claim on it"
                               : nullptr;
}

// Moved by someone else: from one look to the next it went further than it can walk, and not home; or it is indoors now
// (every settlement is outdoors, and it was out).
const float kJump = 4000.f, kNearHome = 3000.f;
inline bool MovedAway(float moved, float toHome, bool wasInside, bool inside, bool sameSpace)
{
    if (inside)
        return !wasInside;
    return !wasInside && (!sameSpace || (moved > kJump && toHome > kNearHome));
}
}  // namespace companions
}  // namespace nvws
