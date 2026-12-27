// ws_pack_map.h: the provisioner's pack brahmin (patch 13, SUMMARY_13.md; ws_supply.inc PackCheck, PackFind,
// PackKeepUp, PackPlace) without the game. Pure: states in, one decision out. lanes/port/pack_test.cpp checks it.
// - PlanPack is F4's CaravanActorBrahminCheck(provisioner, should) (WorkshopParentScript wp 1661-1685): a pack brahmin
//   that is dead or deleted is dropped first; then a provisioner that should have one, isn't wounded and is alive gets
//   one if it has none, and otherwise one it has leaves (is deleted).
// - FindPacks is the after-load pass: each live pack brahmin linked to a line's provisioner becomes that line's, the
//   first one in form-id order; one linked to nobody on a line, or a second one for a line, is deleted; a dead one only
//   loses its persistence (its body goes with a cell reset, as any creature's).
// - KeepUp: a loaded provisioner's brahmin further than kFar from it (left behind by an unloaded leg) is moved behind it.
// - Behind and Spots: kBehind behind the actor by its heading (Bethesda's forward is (sin z, cos z)), then to its right
//   and left, the three places PackPlace tries in order (nvws::daily::PickSpot picks among them).
// - ChooseSpot (28): PackPlace's choice among the Spots, shared with KeepUp's move (review21's other teleports).
//   KeepUpMoves (31): KeepUp moves only to a spot beside it, never onto the provisioner's own.
#pragma once
#include "ws_daily_map.h"  // daily::SpotRay, PickSpot (28)
#include <cmath>
#include <vector>

namespace nvws {
namespace pack {

const float kBehind = 150.f;
const float kFar = 2000.f;

enum PackAct { kPackNone, kPackPlace, kPackLeave };
struct PackPlan
{
    bool dropGone = false;  // the line's brahmin is dead or deleted: forget it (and unpersist a dead body)
    PackAct act = kPackNone;
};
inline PackPlan PlanPack(bool hasPack, bool packAlive, bool should, bool wounded, bool settlerAlive)
{
    PackPlan p;
    p.dropGone = hasPack && !packAlive;
    const bool has = hasPack && !p.dropGone;
    if (should && !wounded && settlerAlive)
        p.act = has ? kPackNone : kPackPlace;
    else
        p.act = has ? kPackLeave : kPackNone;
    return p;
}

enum FindAct { kFindUnpersist, kFindAdopt, kFindDelete };
struct PackRef
{
    bool dead = false;
    int line = -1;  // the line whose provisioner it's linked to (-1: none, or no such line)
};
// refs in form-id order; packed[i]: line i already has its brahmin (updated as they're adopted)
inline std::vector<FindAct> FindPacks(const std::vector<PackRef>& refs, std::vector<bool>& packed)
{
    std::vector<FindAct> out;
    for (const PackRef& r : refs)
    {
        if (r.dead)
            out.push_back(kFindUnpersist);
        else if (r.line >= 0 && r.line < (int)packed.size() && !packed[r.line])
            packed[r.line] = true, out.push_back(kFindAdopt);
        else
            out.push_back(kFindDelete);
    }
    return out;
}

inline bool KeepUp(bool packAlive, float dist) { return packAlive && dist > kFar; }
// 31 (review25 R4): KeepUp's move only to a spot ChooseSpot found beside the provisioner (k 0-2). k -1 (walls all
// round) is its own spot: PackPlace (13) accepts it for a new brahmin by a still provisioner, but KeepUp's provisioner
// is walking, and a brahmin stacked onto it pushes or blocks it. No move; the next tick tries again once it walked on.
inline bool KeepUpMoves(int k) { return k >= 0; }

inline void Behind(float yaw, float* dx, float* dy)
{
    *dx = -sinf(yaw) * kBehind, *dy = -cosf(yaw) * kBehind;
}

struct XY
{
    float x, y;
};
// behind the actor at (px, py) facing yaw, then its right and its left (square to its facing, kBehind out), in
// PackPlace's order
inline void Spots(float px, float py, float yaw, XY out[3])
{
    float dx, dy;
    Behind(yaw, &dx, &dy);
    out[0] = {px + dx, py + dy};
    out[1] = {px - dy, py + dx};
    out[2] = {px + dy, py - dx};
}

// 28: the brahmin's spot beside the provisioner at (px, py, pz), for PackPlace and now PackKeepUp. rays: the Spots'
// ground rays in order, stopping at the first ground; groundZ: that ray's height. As daily::PickSpot with `unloaded`
// 0: the first spot with ground, at the ground's height (k 0-2); else, when no ray hit (the cells aren't loaded),
// behind it at its height (k 0, KeepUp's move before 28); else, when every ray hit a wall or roof, its own spot at its
// height (k -1). The caller places the brahmin 10 over the z.
struct Spot
{
    float x, y, z;
    int k;
    bool ground;
};
inline Spot ChooseSpot(float px, float py, float pz, const XY spots[3], const std::vector<daily::SpotRay>& rays,
                       float groundZ)
{
    const int k = daily::PickSpot(rays, 0);
    Spot s{px, py, pz, k, false};
    if (k >= 0)
        s.x = spots[k].x, s.y = spots[k].y, s.ground = rays[k] == daily::SpotRay::kGround,
        s.z = s.ground ? groundZ : pz;
    return s;
}

}  // namespace pack
}  // namespace nvws
