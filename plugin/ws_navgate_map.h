// ws_navgate_map.h: when a navmesh of ours may be swapped in (ws_navbuild.inc), and when settlers get a new package.
// Pure: lanes/port/navgate_test.cpp.
//
// The engine's obstacle work on a navmesh runs through stages (decomp navmeshobstaclemanager.cpp,
// navmeshobstacletask.cpp; offsets in NavMeshObstacleManager):
//   build::g_loaded (ours: pieces whose 3D loaded, registered next frame) -> +0x2C refs to add, +0x34 form ids to
//   remove -> +0x12C pending task per NavMeshInfo (ObstacleTaskData::AddOperation, 0x006c7a30; each operation holds
//   the navmesh it resolved then) -> +0x13C started (QueueObstacleTasks, 0x006c4ec0) -> +0x14C processed -> the swap
//   (0x006c85e0), state +0x190.
// A task in any stage copied the navmesh as it was and would swap that over ours, so every stage must be empty, and stay
// empty for kSettleMs (after a cell reload the pieces register over several frames), before the pause is asked for; and
// again when the paused frame comes.
// +0x2C counts as busy only while its contents change (34). It is the engine's retry list, not a queue that drains:
// AddRefObstacles (0x006c0c30) puts a ref there when its 3D comes, ProcessAddedRefs (0x006c45e0, every manager update)
// takes out only the refs it can build obstacles for, and the rest stay until their 3D goes (0x006c0c80 takes them out).
// Its head is an inline BSSimpleList ({item, next}; empty when both are null, 0x008256d0). A ref it does build leaves the
// list (a change, which restarts the 1.5 s) and its task shows in +0x12C.
#pragma once

namespace nvws {
namespace navgate {

const unsigned kSettleMs = 1500;  // a reload's pieces register within a few frames of each other

struct Obs
{
    unsigned ourLoads = 0;     // build::g_loaded
    bool addedRefs = false;    // +0x2C changed since the last look (34: AddedChanged; Observe leaves it false)
    unsigned added = 0;        // +0x2C's refs now
    unsigned addedSig = 0;     // and a hash of them, in order (34)
    bool removedIDs = false;   // +0x34 not empty
    unsigned pending = 0;      // +0x12C's count (NiTPointerMap +0xC)
    unsigned started = 0;      // +0x13C
    unsigned processed = 0;    // +0x14C
    int state = 0;             // +0x190 (1: waiting on a pathing pause to swap)
};

inline bool Quiet(const Obs& o)
{
    return !o.ourLoads && !o.addedRefs && !o.removedIDs && !o.pending && !o.started && !o.processed && !o.state;
}

// When the stages went quiet, if they still are
struct Gate
{
    bool quiet = false;
    unsigned since = 0;
    bool addedSeen = false;    // 34: +0x2C as last seen
    unsigned added = 0, addedSig = 0;
};

// 34: has +0x2C changed since the last look (its count or its refs)? The first look counts as a change, so the wait
// is kSettleMs from there. Updates the gate's copy.
inline bool AddedChanged(unsigned added, unsigned sig, Gate& g)
{
    const bool changed = !g.addedSeen || added != g.added || sig != g.addedSig;
    g.addedSeen = true, g.added = added, g.addedSig = sig;
    return changed;
}
// 34: the hash AddedChanged compares, over the list's refs in order
inline unsigned AddedSig(unsigned sig, unsigned ref) { return sig * 31u + ref + 1u; }

// True once the stages have stayed quiet kSettleMs. now is GetTickCount (wraps: unsigned difference).
inline bool Settled(bool quiet, unsigned now, Gate& g)
{
    if (!quiet)
    {
        g.quiet = false;
        return false;
    }
    if (!g.quiet)
        g.quiet = true, g.since = now;
    return now - g.since >= kSettleMs;
}

// Is the player away from a place: in an interior, or in another worldspace's exterior? interior, exterior: the player's
// cell (neither: between cells, not away); world, frameWorld: the worldspaces of the player's cell and of the place's
// (frameWorld null when unknown: only an interior counts).
inline bool PlayerAway(bool interior, bool exterior, const void* world, const void* frameWorld)
{
    return interior || (exterior && frameWorld && world != frameWorld);
}

// 44e (B's finding on round 49's third exit, r44_180735102.log): a settler packaged while the player's cells attach
// (0.73 s after a moveto back from an interior, before the cell load's stall) was the plugin's last act before the
// game went down, and the navmesh it pathed on logged "Bad triangle index while trying to reconnect portals". The two
// games that lived through the same trip packaged after the load (0.98 and 1.55 s). So settlers get no new package
// (UpdateAI, the stray rule's re-package, the player-link removal) while the player is away from the settlement's
// worldspace (PlayerAway: an interior, or another world's exterior; the settlers' cells are detached, and a distance
// to the player there compares two worlds), or for kCellSettleMs after the player's cell last changed (a null cell
// counts as changing). Links still move before a delete (links::BeforeGone, the second line): those aren't held.
enum AIHold { kAIGo, kAIHoldAway, kAIHoldCell };
const unsigned kCellSettleMs = 2000;
inline AIHold HoldAI(bool away, unsigned msSinceCellChange)
{
    if (away)
        return kAIHoldAway;
    return msSinceCellChange < kCellSettleMs ? kAIHoldCell : kAIGo;
}

// 44f (review41 R2, N7): one clock for the player's cell changes (settle::CellClock, read by the settlers' holds,
// ws_navbuild.inc, supply and the brahmin). It restarts when the player has no cell (a moveto or a coc under way), when
// it moves into another interior or between an interior and an exterior or another worldspace (key: the interior cell,
// else the worldspace), and when it moves more than kCellJump in one frame (a moveto or a fast travel within the
// worldspace, which loads a new grid). Not when it walks over an exterior cell border (44e restarted 2 s there: the
// cells loaded then are at the grid's edge, far from the settlement the player stands in).
const float kCellJump = 2048.f;
inline bool CellRestart(bool hadCell, bool hasCell, const void* lastKey, const void* key, float jump)
{
    return !hasCell || !hadCell || key != lastKey || jump > kCellJump;
}

// 51e (round 51, settlers_test run 1, "by day it works at the crops 528 from the mutfruit"): the stray rule puts a
// settler's package back when it stands farther than this from the package's target 5 s after the last package. It
// was 600 for every package, but the work and bedside sandboxes reach 256: the farmer stopped 528 from its crops,
// inside 600, so after the one put-back at 631 it was never sent again (85 s, nothing in the log). A 256 sandbox now
// strays past kStrayNear: every passing farmer in rounds 26 to 51 stood 127 to 349 from its crops, so a farmer at
// work isn't sent again. The idle sandbox (512), sleep and travel packages keep kStrayFar.
// 51h (review47 E1, the lead's call): kStrayNear is settlers_test's own "at work" line, 350, not 450: between 350
// and 450 the check failed after 90 s with nothing re-sent, round 51's fail moved down (the 127 to 349 above are
// passing runs, bounded by that check). 350 leaves about 90 over the 256 sandbox, as 600 does over idle's 512.
const float kStrayFar = 600.f, kStrayNear = 350.f;
inline float StrayDist(bool sandbox256) { return sandbox256 ? kStrayNear : kStrayFar; }

}  // namespace navgate
}  // namespace nvws
