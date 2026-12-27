// The placer (51m): a PlaceAtMe at a spot lends the player's place and facing for the call. From 51b to 51l it ran from
// an XMarkerHeading of the plugin's, moved to each spot by writing its position. PlaceAtMe makes that base persistent,
// and the engine files a persistent static by the cell of its position (the worldspace's map, +0x50: 0x00587d10) and
// takes it out by its position (0x00587e40): the writes left it filed where it no longer stood, and saves kept it. The
// saves with markers crashed on loading, the same saves without them did not (10 Dec's notes: LANES.md, the load crash).
// Pure: when an automatic placing waits, and which markers in a save are the old placer's (the test build takes those
// out: 51n).
#pragma once
#include <cmath>

namespace nvws
{
namespace placer
{
const unsigned kBase = 0x00000034;  // XMarkerHeading (FalloutNV.esm STAT)
const float kKeptNear = 1024.f;

// 51m: a created XMarkerHeading in a save is the old placer's, not another mod's: persistent (PlaceAtMe makes that base
// so) and made just before a ref of ours (the next FF id: the marker was made for a placing), or standing by one of
// our workbenches or crates. Its scale tag of 0.37 is no help: a save doesn't keep it.
inline bool Kept(unsigned baseId, bool persistent, bool nextOurs, float toBench)
{
    return baseId == kBase && persistent && (nextOurs || (toBench >= 0.f && toBench <= kKeptNear));
}

// the cell a key of the worldspace's map names (0x00587410: x in the high half), and a point in its middle
inline int KeyX(unsigned key) { return (short)(key >> 16); }
inline int KeyY(unsigned key) { return (short)(key & 0xFFFF); }
inline float KeyMid(int cell) { return cell * 4096.f + 2048.f; }
inline unsigned KeyAt(float x, float y)
{
    return ((unsigned)(unsigned short)((int)x >> 12) << 16) | (unsigned short)((int)y >> 12);
}

// 51d: when an automatic placing waits. Round 51's exit at Spring Mt came in the frame the goto's cells loaded: the old
// placer's marker made in the new cell, the bench placed from it, then CloseAllMenus and the game gone. That frame
// is no cell-clock restart (44f's clock restarts on a worldspace or a 2,048-unit jump; the goto's snap is a SetPos),
// so the placer holds through a goto under way, for kSettleMs after the goto's snap (its cells loaded), and inside
// the cell clock's window: the workbench's automatic placing and the border wait.
const unsigned kSettleMs = 2000;  // nvws::navgate::kCellSettleMs (placer_test checks they agree)
enum Hold
{
    kFree,        // an automatic placing may go
    kHoldGoto,    // a goto under way: its cells loading
    kHoldLanded,  // within kSettleMs of the goto's snap
    kHoldCell,    // within kSettleMs of the cell clock's restart
};
inline Hold HoldNow(bool gotoOn, unsigned msSinceLanded, unsigned msSinceCellChange)
{
    if (gotoOn)
        return kHoldGoto;
    if (msSinceLanded < kSettleMs)
        return kHoldLanded;
    if (msSinceCellChange < kSettleMs)
        return kHoldCell;
    return kFree;
}
inline const char* HoldName(Hold h)
{
    return h == kHoldGoto     ? "a goto under way"
           : h == kHoldLanded ? "the goto's cells just loaded"
           : h == kHoldCell   ? "the cell clock's window"
                              : "free";
}

// 51g: an automatic placing (the menu's workbench, 51d; the settlement border, 51g) waits while held
inline bool AutoWaits(Hold h) { return h != kFree; }
// 51j: after a load nothing of the save's is deleted, and nothing placed, until the cells have settled: the placer free
// (the loaded game's first frame restarts the cell clock) and kSettleMs past the load itself (no frame yet: no clock).
inline bool LoadWaits(Hold h, unsigned msSinceLoad) { return h != kFree || msSinceLoad < kSettleMs; }

}  // namespace placer
}  // namespace nvws
