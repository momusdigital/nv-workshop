// The player's motion from its own positions, frame by frame (test builds: ws_player_motion and the slide lines;
// settlers_test's drift, rounds 44 and 50). Pure: the plugin keeps the samples, this reads them.
// - A slide (rounds 44 and 50) moved the player at 12-25 units a second in one world direction while nothing in the
//   test moved it; a SetPos or MoveTo is a jump of hundreds of units in one frame. The speed is read only over the
//   samples after the last jump, so a teleport isn't a speed.
// - Heading: degrees clockwise from north (+Y), as the plugin's yaw and the tests' bearings.
#pragma once
#include <cmath>

namespace nvws
{
namespace motion
{
struct Sample
{
    unsigned ms;  // GetTickCount at the frame
    float x, y, z;
};

const float kJump = 100.f;      // across the ground in one frame: a SetPos, MoveTo or load, not motion
const float kSlideMin = 5.f;    // units a second: under it, standing (a settle after a teleport, the idle sway)
const float kSlideMax = 150.f;  // over it, not a slide (the player sprints at about 300 units a second)
const unsigned kSlideSpanMs = 400;

struct Motion
{
    bool known = false;   // two samples or more, after the last jump, within the window
    float speed = 0.f;    // across the ground, units a second (first to last sample)
    float heading = 0.f;  // 0-360, clockwise from north
    float dz = 0.f;       // last z minus first z
    unsigned spanMs = 0;
    int n = 0;
    bool jumped = false;  // a jump inside the window cut it short
};

// s: oldest first, n samples. The window ends at the newest sample.
inline Motion Over(const Sample* s, int n, unsigned windowMs)
{
    Motion m;
    if (n < 2)
        return m;
    const unsigned last = s[n - 1].ms;
    int first = n - 1;
    while (first > 0 && last - s[first - 1].ms <= windowMs)
    {
        const float dx = s[first].x - s[first - 1].x, dy = s[first].y - s[first - 1].y;
        if (std::sqrt(dx * dx + dy * dy) > kJump)
        {
            m.jumped = true;
            break;
        }
        --first;
    }
    m.n = n - first;
    m.spanMs = last - s[first].ms;
    if (m.n < 2 || !m.spanMs)
        return m;
    const float dx = s[n - 1].x - s[first].x, dy = s[n - 1].y - s[first].y;
    m.known = true;
    m.speed = std::sqrt(dx * dx + dy * dy) * 1000.f / (float)m.spanMs;
    float h = std::atan2(dx, dy) * 57.29578f;
    m.heading = h < 0.f ? h + 360.f : h;
    m.dz = s[n - 1].z - s[first].z;
    return m;
}

// a slide: steady motion over most of the window, between standing and running
inline bool Sliding(const Motion& m)
{
    return m.known && m.spanMs >= kSlideSpanMs && m.speed >= kSlideMin && m.speed <= kSlideMax;
}

}  // namespace motion
}  // namespace nvws
