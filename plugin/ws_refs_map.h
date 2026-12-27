// ws_refs_map.h: which ref a console PlaceAtMe made (patch 20; RISKS_12_19.md R1). Pure: lanes/port/refs_test.cpp.
// The engine gives a freed FF id to the next new ref (nvworkshop.cpp Get3D: seen 10 Dec), so a new ref can take an id
// under the highest earlier one of its base. The old rule (the highest id of the base after the call, if it changed;
// or one above the highest before) then misses it, and the caller sees no new ref:
// - settlers::PlaceAt: nothing returned, so a pack brahmin is left unlinked and another is placed at the provisioner's
//   next load (also its other users: settlers, settlement brahmin, vendor boxes, beds);
// - build::PlaceUnder: no crate, so the next BenchRef(create) places another ahead of the player;
// - menu::PlaceBenchAt: "no workbench placed", the bench left unpersisted and unmoved until a scan finds it.
// With 12 and 13 there is a crate per settlement and a brahmin per provisioner, so a second ref of one base, and a
// freed id under it (any deleted ref), are ordinary.
#pragma once
#include <algorithm>
#include <vector>

namespace nvws {
namespace refs {

// before, after: the FF ids of the base just before and just after the PlaceAtMe. The new ref is the id after has and
// before hasn't (the highest, if several); 0: none was made.
// count (24, review20 N2): how many ids are new. More than one is never expected (one PlaceAtMe 1 runs inside the
// console call, between the two scans); the caller logs it, since the others are left as they are.
// NewRefs (27, review22 N4): every id after has and before hasn't, ascending and each once, for the log line.
inline std::vector<unsigned> NewRefs(std::vector<unsigned> before, std::vector<unsigned> after)
{
    std::sort(before.begin(), before.end());
    std::sort(after.begin(), after.end());
    after.erase(std::unique(after.begin(), after.end()), after.end());
    std::vector<unsigned> out;
    for (unsigned id : after)
        if (!std::binary_search(before.begin(), before.end(), id))
            out.push_back(id);
    return out;
}
inline unsigned NewRef(const std::vector<unsigned>& before, const std::vector<unsigned>& after, int* count = nullptr)
{
    const std::vector<unsigned> n = NewRefs(before, after);
    if (count)
        *count = (int)n.size();
    return n.empty() ? 0 : n.back();
}

// AddOnce (27, review22 N2): a ref id into a list that keeps each id once. Returns whether it was added.
inline bool AddOnce(std::vector<unsigned>& v, unsigned id)
{
    if (std::find(v.begin(), v.end(), id) != v.end())
        return false;
    v.push_back(id);
    return true;
}

// The form types that are references, REFR..PFLA (0x3A-0x40; the decomp's ENUM_FORM_ID_REFR_ID 58 to PFLA 64). Only
// these have a base form at +0x20 (24, review20 F1b). New Vegas's continuous beam projectile (PCBE, 105) is a reference
// too but is left out: none of the plugin's refs or bases is one.
inline bool IsRefType(unsigned type)
{
    return type >= 0x3A && type <= 0x40;
}

// CountsAsPlaced (47b; 47, review34 N3): whether an FF ref whose 3D was set becomes the `last` ref (ws_nav_pick after a
// placeat, the verbs given no ref). An object (REFR 0x3A) of any base, as before the merge
// (tests placeat vanilla bases too); a creature (ACRE 0x3C) only when its base is a workshop piece (the turrets); never
// an NPC (ACHR 0x3B) or an id outside FF. From the merge to 47 every FF creature counted, so a pack or settlement
// brahmin, an attacker or a test's nightstalker whose 3D loaded in a placeat's wait became `last`.
inline bool CountsAsPlaced(unsigned type, unsigned id, bool pieceBase)
{
    if ((id & 0xFF000000u) != 0xFF000000u)
        return false;
    return type == 0x3A || (type == 0x3C && pieceBase);
}

}  // namespace refs
}  // namespace nvws
