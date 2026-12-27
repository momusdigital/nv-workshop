// ws_racks_map.h: which place on a rack each thing takes. No engine types (lanes/port/racks_test.cpp).
//
// Fallout 4 (MagazineRackContainerScript DisplayPerkMags, BobbleheadStandContainerScript DisplayBobbleheads): the i-th item
// put in stands at node i, 20 at most; one too many is given back. Ours keeps a thing where it stands while others come
// and go, and a wide one (a snow globe) takes the room of its neighbours: the outer places first, so most fit.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace nvws
{
namespace racks
{
struct Place
{
    float x, y, z;
};
struct Thing
{
    float width;
    int at;  // its place, or -1
};
inline bool Fits(const std::vector<Place>& places, const std::vector<Thing>& on, int i, float width)
{
    for (const Thing& t : on)
        if (t.at == i)
            return false;
        else if (t.at >= 0 && std::max(width, t.width) > 14.f)  // (narrow ones may stand as close as F4 has them)
        {
            const Place &a = places[i], &b = places[t.at];
            if (std::fabs(a.z - b.z) < 12.f && std::hypot(a.x - b.x, a.y - b.y) < (width + t.width) / 2.f - 1.5f)
                return false;
        }
    return true;
}
// a place for one more, or -1 (full)
inline int Next(const std::vector<Place>& places, const std::vector<Thing>& on, float width)
{
    std::vector<int> order(places.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = (int)i;
    if (width > 12.f)  // row by row, each from its ends
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            const int ra = (int)(places[a].z / 12.f), rb = (int)(places[b].z / 12.f);
            return ra != rb ? ra < rb : std::fabs(places[a].x) > std::fabs(places[b].x) + 0.1f;
        });
    for (int i : order)
        if (Fits(places, on, i, width))
            return i;
    return -1;
}
// model -> world, the angles of Rx * Ry * Rz (radians) for a rack's yaw (clockwise from above) and a place's matrix
inline void Angles(const float m[9], float yaw, float out[3])
{
    const float c = std::cos(yaw), s = std::sin(yaw);
    float w[9];
    for (int k = 0; k < 3; ++k)
        w[k] = c * m[k] + s * m[3 + k], w[3 + k] = -s * m[k] + c * m[3 + k], w[6 + k] = m[6 + k];
    const float sb = std::max(-1.f, std::min(1.f, -w[2]));  // w[2] = -sin(y) (ws_power.inc WireAngles' layout)
    out[1] = std::asin(sb);
    if (std::fabs(sb) < 0.9999f)
        out[0] = std::atan2(w[5], w[8]), out[2] = std::atan2(w[1], w[0]);
    else
        out[0] = std::atan2(-w[7], w[4]), out[2] = 0.f;
}
}  // namespace racks
}  // namespace nvws
