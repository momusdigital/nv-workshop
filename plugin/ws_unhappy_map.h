// ws_unhappy_map.h: Fallout 4's rule for losing a settlement whose people are unhappy, game-free (tests:
// lanes/port/unhappy_test.cpp).
//
// F4 (ws 661-671): after a daily update's happiness, `If OwnedByPlayer && AllowUnownedFromLowHappiness`: at 15 or less the
// warning, once; at 10 or less, when the warning was given on an earlier update, SetOwnedByPlayer(False); above 20 the
// warning can come again. Both are inside that `If`: a settlement that can't be lost gets no warning either.
// ModifyHappinessModifier (wp 2285): also at once, when the modifier's change takes the stored target to 0 or less. The daily update
// calls it only while the modifier isn't 0 yet (WorkshopScript's daily update, 219 to 259 in tools/pexdump.py's listing).
// AllowUnownedFromLowHappiness is false by default (ws 21); Fallout4.esm sets it on 12 of its 30 workshops.
#pragma once

namespace nvws { namespace unhappy {

const float kWarn = 15.f;       // minHappinessWarningThreshold
const float kLose = 10.f;       // minHappinessThreshold
const float kClearWarn = 20.f;  // minHappinessClearWarningThreshold

enum What { kNothing, kWarning, kLost };

// ws 661-671. happiness: after the update. warned: HappinessWarning, kept with the settlement
inline What AfterUpdate(bool canLose, bool owned, float happiness, bool& warned)
{
    What w = kNothing;
    if (!owned || !canLose)
        return w;
    if (happiness <= kWarn && !warned)
        warned = true, w = kWarning;
    else if (happiness <= kLose)
        w = kLost;
    if (happiness > kClearWarn && warned)
        warned = false;
    return w;
}

// wp 2285: target as stored, change: the modifier's, clamped; people without robots
inline bool LostByModifier(bool canLose, bool owned, float target, float change, int people)
{
    return owned && canLose && people > 0 && target + change <= 0.f;
}

// the same at the end of a daily update, which moves the modifier towards 0
inline bool LostByDay(bool canLose, bool owned, float target, int before, int after, int people)
{
    return before != 0 && LostByModifier(canLose, owned, target, (float)(after - before), people);
}

// SetOwnedByPlayer(True) on one that was lost (ws 356-361): 20 more happiness, and target, if either is under 20
inline void TakenBack(float& happiness, float& target)
{
    if (happiness < kClearWarn || target < kClearWarn)
        happiness += kClearWarn, target += kClearWarn;
}
}}  // namespace nvws::unhappy
