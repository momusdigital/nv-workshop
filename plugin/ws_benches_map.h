// ws_benches_map.h: which settlement each workbench belongs to (BENCHES.md; ws_menu.inc ScanBenches), without the game.
// Pure: refs and spots in, one pick per settlement out. lanes/port/benches_test.cpp checks it.
// - A ref of our base (NVWS_Workbench) belongs to the nearest settlement with a spot, when within kOwnNear in x and y:
//   only the plugin places them, at the spot or (no ground there) at the site's anchor, its map marker (F4 measured
//   777 units median from bench to marker, BENCHES.md). kOwnNear is under half the closest pair of spots (14,095).
// - A WorkBench (the base before 12, and buildable) is a site's old bench only within kOldNear of its spot, where 12's
//   predecessors placed it (review15 S4); a WorkBench further off is the player's own.
// - With an NVWorkshop.esp from before 12 (own == old) the benches are WorkBench refs, matched by the old 1,500 rule.
// - Of several refs for one site, the last wins (as before); our base beats an old one.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace nvws {
namespace benches {

const float kOwnNear = 7000.f, kOldNear = 64.f, kLegacyNear = 1500.f;

struct BenchCand
{
    unsigned id = 0, base = 0;
    float x = 0.f, y = 0.f;
    bool deleted = false;  // deleted or disabled
};
struct SpotXY
{
    bool has = false;
    float x = 0.f, y = 0.f;
};
struct BenchPick
{
    unsigned id = 0;
    bool old = false;  // a WorkBench from before 12, to be swapped (ws_menu.inc AdoptOldBench)
};

inline bool Within(float ax, float ay, float bx, float by, float d)
{
    return std::fabs(ax - bx) < d && std::fabs(ay - by) < d;
}

// the settlement whose spot is nearest (x, y), -1: none has a spot
inline int NearestSpot(const std::vector<SpotXY>& spots, float x, float y)
{
    int best = -1;
    float bd = 0.f;
    for (size_t k = 0; k < spots.size(); ++k)
        if (spots[k].has)
        {
            float d = (x - spots[k].x) * (x - spots[k].x) + (y - spots[k].y) * (y - spots[k].y);
            if (best < 0 || d < bd)
                best = (int)k, bd = d;
        }
    return best;
}

inline std::vector<BenchPick> PickBenches(const std::vector<BenchCand>& refs, const std::vector<SpotXY>& spots,
                                          unsigned own, unsigned old)
{
    std::vector<BenchPick> mine(spots.size()), olds(spots.size());
    for (const BenchCand& r : refs)
    {
        if (r.deleted || (r.base != own && r.base != old))
            continue;
        int k = NearestSpot(spots, r.x, r.y);
        if (k < 0)
            continue;
        const SpotXY& s = spots[k];
        if (own == old)
        {
            if (Within(r.x, r.y, s.x, s.y, kLegacyNear))
                mine[k].id = r.id;
        }
        else if (r.base == own)
        {
            if (Within(r.x, r.y, s.x, s.y, kOwnNear))
                mine[k].id = r.id;
        }
        else if (Within(r.x, r.y, s.x, s.y, kOldNear))
            olds[k].id = r.id, olds[k].old = true;
    }
    for (size_t k = 0; k < spots.size(); ++k)
        if (!mine[k].id)
            mine[k] = olds[k];
    return mine;
}

// What build::BenchRef(site, create) does with a site's crate (BENCHES.md D3, D8; review15 S5), from what it found:
// - kUse: the crate found (ours; or an old save's CrateShippingEmpty when it may not migrate it now);
// - kMigrate: the old crate's items into a new crate of ours, the old one deleted (11's migration);
// - kPlace: a new crate under the bench;
// - kNone: no crate (no bench and not Wolfhorn; a bench but nothing found and no creating);
// - kStandIn / kStandInPlace: Wolfhorn without a bench: the tests' stand-in if one exists; ...Place: or a new one.
// Creating (and so migrating) only at Wolfhorn, the starting settlement, or a claimed site (S5). The stand-in is placed
// only while automatic bench placing is off (the tests' `ws_menu_bench del`): in a game a missing bench means no crate.
enum CrateAct { kNone, kUse, kMigrate, kPlace, kStandIn, kStandInPlace };
struct CrateCase
{
    bool wolf = false, owned = false;  // the site is Wolfhorn; it is claimed
    bool bench = false;                // its workbench stands (and where it is is known)
    bool create = false;               // the caller asks for one
    bool found = false, old = false;   // a crate under the bench was found (PickCrate), and it is an old save's
    bool autoBenchOff = false;         // menu::g.autoBench is off
};
inline CrateAct PlanCrate(const CrateCase& c)
{
    const bool create = c.create && (c.wolf || c.owned);
    if (c.bench)
    {
        if (c.found)
            return c.old && create ? kMigrate : kUse;
        return create ? kPlace : kNone;
    }
    if (!c.wolf)
        return kNone;
    return create && c.autoBenchOff ? kStandInPlace : kStandIn;
}

// Tick's step for the settlement the player is in (BENCHES.md D1): place its bench, swap an old save's, or nothing.
// Only in an exterior cell (review16 N1): settle::Current() is by position alone, and an interior whose coordinates
// fall inside a settlement's area would get the bench on its floor. Not with automatic placing off (the tests).
enum BenchAct { kBenchNone, kBenchPlace, kBenchAdopt };
inline BenchAct PlanBench(int site, bool exterior, bool autoBench, bool hasBench, bool old)
{
    if (site < 0 || !exterior || !autoBench)
        return kBenchNone;
    if (!hasBench)
        return kBenchPlace;
    return old ? kBenchAdopt : kBenchNone;
}

// Build mode ends when the player leaves the settlement whose bench opened it (review16 N3; the feeder's ruling: F4's
// workshop mode ends when the player leaves the build area), into another settlement or out of every one: costs and
// scrap would otherwise go on to that bench's crate. Not while a piece is held (its cost is the open site's; the leave
// comes after the drop), not for build mode opened without a bench (openSite -1: the test verb ws_menu_open), and not
// without a settlements table (Current is always -1 then: Wolfhorn alone, by its marker).
inline bool LeaveBuild(bool buildMode, bool holding, int openSite, int current, bool haveSites)
{
    return buildMode && !holding && openSite >= 0 && haveSites && current != openSite;
}

// The leave waits until the player has been away for kLeaveGraceMs without a break, so walking along an area's border
// (Current flickering in and out) doesn't end build mode. LeaveDue is called every frame with LeaveBuild's answer.
const unsigned kLeaveGraceMs = 1000;
struct LeaveGrace
{
    bool away = false;
    unsigned since = 0;
};
inline bool LeaveDue(LeaveGrace& g, bool away, unsigned now)
{
    if (!away)
    {
        g.away = false;
        return false;
    }
    if (!g.away)
    {
        g.away = true, g.since = now;
        return false;
    }
    return now - g.since >= kLeaveGraceMs;
}

// A held piece is placed only inside the settlement whose bench opened build mode (review17 M1; F4's piece turns red
// outside the workshop's build area and can't be placed), since its cost comes out of that bench's crate and the
// piece would count toward wherever it stands. pieceSite: settle::At of the piece's position (-1: outside every area).
// Not for build mode opened without a bench (openSite -1: the test verb ws_menu_open), and not without a settlements
// table (Wolfhorn alone, by its marker), as LeaveBuild.
inline bool OutsideOpenSite(int openSite, int pieceSite, bool haveSites)
{
    return haveSites && openSite >= 0 && pieceSite != openSite;
}

// a crate at (x, y) is under a settlement's bench or spot (review15 S4): the Wolfhorn stand-in never takes it
inline bool NearAny(float x, float y, const std::vector<SpotXY>& benchPos, const std::vector<SpotXY>& spots)
{
    for (const SpotXY& b : benchPos)
        if (b.has && Within(x, y, b.x, b.y, kOldNear))
            return true;
    for (const SpotXY& s : spots)
        if (s.has && Within(x, y, s.x, s.y, kOldNear))
            return true;
    return false;
}

// ws_settlement_goto's height (round 11, page_test section 7: the player died about 5 s after a goto from Wolfhorn to
// Raided Farmstead, left at Wolfhorn's height, about 1,800 over the Farmstead's ground). Two faults:
// - the ground ray ran from where the player was (z + 4000 down to z - 2000), so a settlement whose ground lies outside
//   that band (Drive-in's 4900-7300 from Wolfhorn's 10300) was missed even with its cells loaded;
// - it was cast in the frame of the SetPos X and Y, before the destination's cells load, so a far settlement gave no hit
//   and the player kept the old z.
// GotoRayRef: GroundAt's reference height (it casts refZ + 2000 down to refZ - 4000) for a ray from kGotoAbove over the
// area's band top down past its bottom, for any band up to 6000 - kGotoAbove tall. PlanGotoZ: on a hit, the ground +
// kGotoUp; with no hit, the player is held and the ground is looked for again each frame (StepGoto) until the cells
// load, for up to kGotoWaitMs. Without a bench or a marker the z stays, and the ground is still looked for.
// 26 (review21 of 21):
// - F1: the hold is the placed workbench's height + kGotoUp when there is one (persistent, known before its cell loads,
//   and it stands on the ground at the goto's spot), else the map marker's + kGotoHold. Markers sit up to about 1,100
//   over the spot's ground (East Pump: marker 5436, ground about 4320). And it is a hold: while waiting, a player more
//   than kGotoSlip under it is put back (kGotoHoldAgain), where 21 set it once and let gravity go on.
// - F2: from an interior, SetPos keeps the player in the interior cell, so the player is moved first (PlanGotoVia: a
//   MoveTo onto the marker, else the bench, with the offset to the spot and the hold); StepMove waits for an exterior
//   cell, then the goto goes on as from outside.
// - F6: kGotoWaitMs 25 s (a load stall of 6 s was seen in round 11; with a real hold, waiting costs nothing).
const float kGotoAbove = 500.f;
const float kGotoUp = 10.f;
const float kGotoHold = 64.f;
const float kGotoSlip = 32.f;   // under the hold by more than this while waiting: put back (F1)
const float kGotoNear = 200.f;  // the player moved off the goto's spot (walked, or another goto): the snap is dropped
const unsigned kGotoWaitMs = 25000;
const unsigned kGotoMoveMs = 60000;  // F2: an interior's MoveTo: its load screen, then the exterior cell
// 35 (round on 26): a goto from farther than this goes by MoveTo too, in the same worldspace. After a long console
// SetPos no ray found ground at the destination for the rest of the game (brahmin_test: 90 s, the workbench never
// placed, every slope unknown; GroundSlope's note: power_test, 10 Dec), while after a load or a MoveTo they did. One
// cell: the settlement's own short hops (a test's offset from the bench spot) stay SetPos.
const float kGotoFar = 4096.f;

inline float GotoRayRef(float z0, float z1)
{
    (void)z0;
    return z1 + kGotoAbove - 2000.f;
}
// 42b (the builder's goto_test on 49: Poseidon). 42's spot beside the bench (92 units off) is under the gas station's
// canopy. The ray from over the area's band hit the canopy's top first, and the player was snapped onto it: 4616, 373
// over the bench at 4243, where the forecourt under it reads about 4291. Near the bench (within kBesideReach), the
// ground at the spot is within a short rise of the bench's own, so the ray starts kBesideOver over the bench: above a
// 31-degree rise over that reach (HoldRise), under a roof or canopy over the spot (Poseidon's: 363 over the bench).
// Farther spots (a test's offset, wolfhorn 300 -600) and gotos with no bench keep the band's ray. GroundAt casts from
// refZ + 2000, so the reference is the start - 2000.
const float kBesideReach = 150.f;
const float kBesideOver = 200.f;
inline float GotoRayRefNear(float bandRef, bool bench, float benchZ, float benchDxy)
{
    return bench && benchDxy <= kBesideReach ? benchZ + kBesideOver - 2000.f : bandRef;
}
// 42c (the builder's round on df8a9a95e58: Poseidon on a first visit). With no bench yet, 42b's ray over the bench
// can't apply: the goto came by MoveTo (from far off), landed at the spot at z 4251 in the destination's worldspace,
// and the band's ray then hit the canopy at 4606 and lifted the player onto it. After a MoveTo has landed (GotoTick's
// kMoveArrived), the first ray starts kLandedOver over the landed z: under a roof or canopy over the spot, over a
// ground up to kLandedOver above the landing. When it finds nothing (landed deeper under the ground: a ray from under
// the land finds no land), the band's ray as before (GotoUseBand), so a player under the ground is still lifted.
// 42d (review42 C1): two landing rays. The landed z is the MoveTo's target (the bench's or marker's height), not a
// reading of the ground, so a roof, awning or branch under 200 over it still won the 200 ray. The first ray starts
// kLandedNear over the landing (the ground at or just under it: Poseidon's forecourt, 40 over its 4251, under 4315),
// the second kLandedOver over it (a landing up to 200 under a rise), then the band's.
const float kLandedNear = 64.f;
const float kLandedOver = 200.f;
inline float GotoRayRefLanded(float landedZ, float over = kLandedOver)
{
    return landedZ + over - 2000.f;
}
inline bool GotoUseBand(bool landed, bool landedHit)
{
    return !landed || !landedHit;
}

enum GotoFrom { kFromGround, kFromBench, kFromMarker, kFromKept };
struct GotoZ
{
    bool setZ = false;
    float z = 0.f;
    bool pending = false;
    bool hold = false;  // z is a height to hold the player at until the ground is found (F1)
    GotoFrom from = kFromKept;
};
// 42 (the builder's goto_test on 37): the hold is never under the ground at the goto's spot. The bench's height is the
// ground at the bench, not at the spot. Two cases put the player under the ground there until the cells loaded:
// - the spot on the bench itself (ws_settlement_goto with no offset): goto_test's ray there hit the bench's top, about
//   48 over its base, so the hold at the base + 10 read 38 under it (the Farmstead: 8372 held, 8410 the ray). The
//   engine pushed the player out within a second, but with a late snap that's "in the ground, jittering";
// - a spot up a slope from the bench (wolfhorn 300 -600: held 10308, the ground there 10332).
// HoldRise: over the bench, the hold clears a workbench's top (kGotoClear) and a rise of kGotoRise per unit of distance
// from the bench to the spot, at most kGotoRiseMax (a short drop if the hold is ever released). The snap then puts the
// player at the ground + kGotoUp as before.
// 43 (A's review33 G2): the marker's hold stays its z + kGotoHold, with no rise. A map marker already stands over the
// ground at the spot (East Pump about 1,100, Spring Mt. about 440), so a rise only raised the drop if the hold is
// released after the 25 s give-up: about 1,400 at East Pump and 741 at Spring Mt., over fJumpFallHeightMin (600).
const float kGotoClear = 60.f;
const float kGotoRise = 0.6f;  // about 31 degrees
const float kGotoRiseMax = 300.f;
inline float HoldRise(float dxy)
{
    const float r = dxy * kGotoRise;
    return r > kGotoRiseMax ? kGotoRiseMax : r < kGotoClear ? kGotoClear : r;
}
// benchDxy: from the bench to the goto's spot in x and y
inline GotoZ PlanGotoZ(bool hit, float groundZ, bool bench, float benchZ, bool marker, float markerZ,
                       float benchDxy = 0.f)
{
    GotoZ g;
    if (hit)
    {
        g.setZ = true, g.z = groundZ + kGotoUp, g.from = kFromGround;
        return g;
    }
    g.pending = true;
    if (bench)
        g.setZ = g.hold = true, g.z = benchZ + kGotoUp + HoldRise(benchDxy), g.from = kFromBench;
    else if (marker)
        g.setZ = g.hold = true, g.z = markerZ + kGotoHold, g.from = kFromMarker;  // 43: no rise
    return g;
}

// 42: ws_settlement_goto with no offset stands the player where ws_menu_goto does, 92 units south-west of the bench
// (clear of its footprint, in its activate reach), facing it (yaw 45), not on the bench itself
const float kGotoBeside = 65.f;
const float kGotoBesideYaw = 45.f;
inline void GotoBesideBench(float bx, float by, float out[2])
{
    out[0] = bx - kGotoBeside, out[1] = by - kGotoBeside;
}

// how the player gets to the goto's x and y: SetPos from the destination's worldspace; from elsewhere a MoveTo onto
// the marker (else the bench) with the offset, which loads the worldspace; refused with neither (F2)
enum GotoVia { kViaHere, kViaMarker, kViaBench, kViaNone };
// 35: far (GotoFar) also goes by the marker or the bench, and with neither SetPos as before (never refused: the
// player is in the destination's worldspace)
inline GotoVia PlanGotoVia(bool elsewhere, bool marker, bool bench, bool farOff = false)
{
    if (!elsewhere && !farOff)
        return kViaHere;
    if (marker || bench)
        return marker ? kViaMarker : kViaBench;
    return elsewhere ? kViaNone : kViaHere;
}
inline bool GotoFar(float dxy)
{
    return dxy > kGotoFar;
}

// 27 (review23 G1): elsewhere is any cell SetPos can't take to the spot. 26 looked for an interior only; an exterior of
// another worldspace (Freeside, the Strip, a DLC world) let the player be held over nothing for 25 s, then fall.
// kind: the player's cell (none, between cells: as before 26, SetPos); world, destWorld: the player's cell's and the
// marker's (or bench's) worldspace (GetParentWorldSpace), destWorld null when neither is known, then only an interior
// counts, as in 26.
enum CellKind { kCellNone, kCellInterior, kCellExterior };
inline bool GotoElsewhere(int kind, const void* world, const void* destWorld)
{
    if (kind == kCellNone)
        return false;
    if (!destWorld)
        return kind == kCellInterior;
    return !(kind == kCellExterior && world == destWorld);
}
// after the MoveTo: arrived once in an exterior of the destination's worldspace (any exterior when it's unknown)
// 35: and at the goto's spot (dxy within kGotoNear). A MoveTo in the same worldspace (far) leaves the player in an
// exterior of it from the first frame, before the move is done; GotoTick's first frame would then drop the goto.
inline bool GotoArrived(int kind, const void* world, const void* destWorld, float dxy = 0.f)
{
    return kind == kCellExterior && (!destWorld || world == destWorld) && dxy <= kGotoNear;
}

// each frame of a pending goto. z and holdZ only count when held.
enum GotoStep { kGotoWait, kGotoSnap, kGotoGiveUp, kGotoCancel, kGotoHoldAgain };
// 35 (round on 26): kGotoCancel is for a player who was at the spot and moved off (wasNear). In the round on 26 no goto
// logged a snap, a put-back or a give-up (six gotos): each was dropped silently. Those were real cancels (review30 R1):
// the test's own ws_build_look moved the player 273-274 off about 8 s after the goto. A player not yet seen at the spot
// (a MoveTo still under way) waits instead, and gives up after kGotoWaitMs like any wait.
inline GotoStep StepGoto(bool hit, unsigned elapsedMs, float dxy, bool held = false, float z = 0.f, float holdZ = 0.f,
                         bool wasNear = true)
{
    if (dxy > kGotoNear)
        return wasNear ? kGotoCancel : elapsedMs > kGotoWaitMs ? kGotoGiveUp : kGotoWait;
    if (hit)
        return kGotoSnap;
    if (elapsedMs > kGotoWaitMs)
        return kGotoGiveUp;
    return held && z < holdZ - kGotoSlip ? kGotoHoldAgain : kGotoWait;
}

// each frame after the MoveTo, before the goto goes on (F2; 27: arrived is GotoArrived)
enum GotoMove { kMoveWait, kMoveArrived, kMoveGiveUp };
inline GotoMove StepMove(bool arrived, unsigned elapsedMs)
{
    if (arrived)
        return kMoveArrived;
    return elapsedMs > kGotoMoveMs ? kMoveGiveUp : kMoveWait;
}

// 27 (review23 G2): does SetPos keep the fall's speed? From the snap line's put-backs and the wait's frames. From rest
// a 32-unit drop takes about 0.3 s, so with the speed reset the put-backs come about once in 18 frames; with it kept
// the fall speeds up between them until one a frame (about 2.8 s in, at the game's gravity, 686 units/s/s).
// 29 (review24 H1, H2): frames and liveMs count only while the game runs (no menu, no console: the player can't fall
// while it's paused). "Kept" is about frames: one put-back a frame or near it, K*4 >= N. "Reset" is about time, since
// a 32-unit drop from rest takes about 0.3 s at any frame rate: at most one put-back per 200 ms, K*200 <= liveMs (27
// tested K*10 <= N, which holds only at about 60 fps: at 30 fps a reset hold read "unclear").
// 31 (review25 addendum 29.1): one frame adds at most kLiveMsCap to liveMs. A long frame (a streaming hitch after a
// far SetPos, the first frame back from a window in the background) isn't fall time: the engine caps a frame's physics
// step, so the player falls far less than its ms; counted in full it pushed the reading toward "reset".
const unsigned kLiveMsCap = 100;
inline unsigned LiveMsStep(unsigned gapMs) { return gapMs < kLiveMsCap ? gapMs : kLiveMsCap; }
enum HoldReading { kHoldUnclear, kHoldSpeedKept, kHoldSpeedReset };
inline HoldReading ReadHold(int putBacks, int frames, unsigned liveMs)
{
    if (putBacks < 3 || frames < 60)
        return kHoldUnclear;
    if (putBacks * 4 >= frames)
        return kHoldSpeedKept;
    if ((unsigned)putBacks * 200u <= liveMs)
        return kHoldSpeedReset;
    return kHoldUnclear;
}
inline const char* HoldReadingName(HoldReading r)
{
    return r == kHoldSpeedKept ? "the fall's speed kept" : r == kHoldSpeedReset ? "the fall's speed reset" : "unclear";
}

// When a WorkbenchOf miss scans the FF refs again (ScanBenches: 65,536 lookups; RISKS_12_19.md R3, patch 23). A
// settlement without a bench misses every time it's asked (the day plan, the stores, an unclaimed settlement's tick),
// so before 23 the whole scan ran every 2 s while one was near. A bench ref only appears through PlaceBenchAt
// (MayHaveNew) or a load (a fresh gate); so a miss scans again only after one of those, at most every kScanMinMs,
// with a slow rescan every kScanStaleMs for anything else (a test's console PlaceAtMe).
const unsigned kScanMinMs = 2000;
const unsigned kScanStaleMs = 60000;
struct ScanGate
{
    bool scanned = false;  // since the last load
    unsigned last = 0;     // GetTickCount at the last scan
    unsigned gen = 0, scannedGen = 0;
};
inline void MayHaveNew(ScanGate& g) { ++g.gen; }
inline void Scanned(ScanGate& g, unsigned now) { g.scanned = true, g.last = now, g.scannedGen = g.gen; }
inline bool ShouldScan(const ScanGate& g, unsigned now)
{
    if (!g.scanned)
        return true;
    const unsigned since = now - g.last;  // GetTickCount wraps: the unsigned difference
    if (since < kScanMinMs)
        return false;
    return g.scannedGen != g.gen || since >= kScanStaleMs;
}

// The build hold's ground slope from its four corner rays (ws_build.inc GroundSlope): corners 0 (-,-) 1 (+,-) 2 (-,+)
// 3 (+,+), hx and hy the corners' half spans. A corner that found nothing is left out: one is put on the plane through
// the other three (h0 + h3 = h1 + h2); with two or more out the slope is unknown and reads 0, so it never blocks.
// 35 (round on 26, build_test "third wall placed and stored"): a corner whose ray lands on a placed piece is left out
// too (onPiece). The two walls for the save were held 40-60 units off the first wall's line, a corner (12 units outside
// the footprint, and at least kSlopePad from its middle) could land on that wall, and they read 35 and 40 degrees by
// ground that read 6 under the first wall; whether a corner landed there depends on where the hold put the first wall. A piece beside or under isn't the ground's slope, and F4 has no slope
// limit to keep pieces off each other: a wall held on a foundation finds all four on the piece and reads 0.
inline float SlopeFromCorners(const float hIn[4], const bool got[4], const bool onPiece[4], float hx, float hy,
                              bool* known)
{
    float h[4];
    bool in[4];
    int n = 0;
    for (int i = 0; i < 4; ++i)
        in[i] = got[i] && !(onPiece && onPiece[i]), h[i] = in[i] ? hIn[i] : 0.f, n += in[i];
    *known = n >= 3;
    if (n < 3)
        return 0.f;
    for (int i = 0; i < 4; ++i)
        if (!in[i])
            h[i] = h[i ^ 1] + h[i ^ 2] - h[i ^ 3];
    const float gx = ((h[1] + h[3]) - (h[0] + h[2])) / (4.f * hx), gy = ((h[2] + h[3]) - (h[0] + h[1])) / (4.f * hy);
    const float r = atanf(sqrtf(gx * gx + gy * gy)) * 57.29578f;
    return std::isfinite(r) ? r : 90.f;
}


// 44 (the builder's round on 40, page_test pt2): the game exited silently 2.9 s after `ws_menu_bench del` deleted Raided
// Farmstead's workbench, with a settler's idle package (000F37D2, DefaultSandboxLinkedMarker512) linked to it.
// build::DeleteRef's MarkForDelete queues the ref for the per-frame cleanup to free, so the actor's link pointed at freed
// memory. Latent until 37: in round 26 the bench was never placed there, so the settlers anchored to the marker.
// PickAnchor: where settlers (and the brahmin and attackers, through settlers::Anchor) gather. The workbench unless it is
// the ref being deleted now, else the map marker unless it is away from the settlement's scene (MarkerAway), else the
// fallback (the player near the settlement, else its first placed piece).
enum AnchorFrom { kAnchorBench, kAnchorMarker, kAnchorFallback };
inline AnchorFrom PickAnchor(bool bench, bool benchGoing, bool marker, bool markerAway)
{
    if (bench && !benchGoing)
        return kAnchorBench;
    if (marker && !markerAway)
        return kAnchorMarker;
    return kAnchorFallback;
}
// 44c (the builder's run of 44 on the lab, r44_170053109.log 220: "FF001437 was linked to FF00143F (deleted): now 00000000
// (no idle anchor)" at the ranch itself): through 44 Wolfhorn's marker was never an anchor (BENCHES.md: Anchor kept
// "site != WolfSite()"), because the lab's tests build Wolfhorn's pieces at the Goodsprings start, outside every area
// (APPROX(no-area)), 60,000 units from the ranch's marker 0010C6C8, where settlers sent to it would walk off. At the
// ranch the marker is right, as for every other settlement. So Wolfhorn's marker is away only when nothing of the scene
// is in its area: none of its placed pieces inside it, and the player not inside it either (the lab's Goodsprings
// pieces left from an earlier test don't make it away while the player is at the ranch).
inline bool MarkerAway(bool wolfhorn, bool pieceInArea, bool playerInArea)
{
    return wolfhorn && !pieceInArea && !playerInArea;
}
// The second line (settlers' Tick): a settler whose package target no longer resolves to the actor's link (freed after a
// delete that went around build::DeleteRef) is re-anchored. The link itself is never read, it may be freed memory: the
// pointer LookupForm gave for the target when the link was set (seen) is compared with what the id gives now. 44c
// (review35 R3): FF ids are reused, so an FF id that resolves to another ref, placed since in the freed one's slot, is
// lost too. Only FF ids: a plugin or esm ref's id is never reused, and a temporary one (a New Vegas bedroll) gets a new
// object, at a new address, each time its cell loads, which isn't a loss. seen null (no pointer kept) falls back to 44's
// resolves-or-not.
inline bool TargetLost(unsigned aiTarget, const void* seen, const void* now)
{
    if (aiTarget == 0)
        return false;
    if (!now)
        return true;
    return (aiTarget & 0xFF000000u) == 0xFF000000u && seen && now != seen;
}
// 44d (A's review38 S1): a settler whose recorded target (aiTarget, aiPtr) is the ref going, while its link is elsewhere
// (another feature drives it: supply links its provisioner to a map marker; a test holds it), keeps no record of it:
// aiTarget, aiPtr and aiPkg are cleared, so the second line never reads a freed or reused id once the feature lets go
// (a false link_lost or link_reused), and UpdateAI issues its own package then. Only the same object (seen == gone): a
// record already on another object with that id (an FF id reused earlier) is the second line's to report.
inline bool ForgetGoneTarget(unsigned aiTarget, const void* seen, unsigned goneID, const void* gone, bool linkIsGone)
{
    return !linkIsGone && aiTarget != 0 && aiTarget == goneID && seen == gone;
}
// 44d (review38 S2, N1): a link the save restored, read once at the load (WatchLoadedLinks). Watched as the settler's
// target only when it is a reference (REFR, ACHR, ACRE) whose id resolves back to it; otherwise (a non-reference form, or
// an id another ref holds now) the link is cleared and UpdateAI links the settler itself. Flagged deleted (menu's
// AdoptOldBench can delete an old save's workbench on the first frame in the world, before the settlers are rebuilt, so
// BeforeGone moved nobody): re-anchored at once, before the free a frame later.
enum LoadedLink { kLoadedWatch, kLoadedReanchor, kLoadedClear };
inline LoadedLink PlanLoadedLink(bool isRef, bool roundTrips, bool deleted)
{
    if (!isRef || !roundTrips)
        return kLoadedClear;
    return deleted ? kLoadedReanchor : kLoadedWatch;
}
// 44d (review38 N2): supply's "linked elsewhere since Issue" compares pointers: the link against the form its own id
// resolves to, never reading the link's id through the pointer (a dangling link would be read, as review35 took out
// of the test verbs). No link (unloaded, or none set): not theirs.
inline bool LinkedElsewhere(const void* link, const void* mine)
{
    return link && link != mine;
}
// 44b: settlers' own removals (Dismiss, a body freeing its base, ws_settle_clear's sweep) run links::BeforeGone first,
// as build::DeleteRef does, so a pack brahmin following a removed provisioner is unlinked before the free. The second
// line (supply's PackCheck): a live pack still linked while its provisioner's id no longer resolves loses its link.
inline bool PackLinkLost(bool packLive, bool linked, bool provisionerResolves)
{
    return packLive && linked && !provisionerResolves;
}
// 49: the held piece's own hits. RaycastSkip goes on past a hit that is the held piece's (skipRef): inside its
// snap.txt bounds grown by 6 (insideBounds), as before, or on a collidable whose ref is the piece itself (hitRef). The
// bounds alone missed the pump's collision top, about 6 over its drawn bounds: the hold's ground ray took it for the
// ground and stood the pump on itself, 143.97 a frame. No skipRef (the other rays): every hit counts.
// 49c (review42 R1, R2): identity first; the box only for a hit that maps to no ref (hitRef null) and isn't land
// (land: the hit's layer is 17, nvws::daily::kLayerLand). Land is never skipped, so the box can grow 6 under the
// piece again (InsideHeld): through 49b its bottom was 1 over the piece's, and an own bottom face that didn't map to
// the piece (RefFromCollidable) read as ground under a floating piece; ground rising inside the footprint was skipped
// as the piece's. Another ref's hit (a floor, a static) is never the held piece's, inside the box or not.
inline bool SkipOwnHit(const void* skipRef, bool insideBounds, const void* hitRef, bool land = false)
{
    return skipRef && (hitRef == skipRef || (!hitRef && !land && insideBounds));
}

// 49: a held piece in the air. Evaluate's `bottom` is the hold's own ground hit; the ground under the piece's origin
// read again (TopZ, the held piece skipped; got: a ray found something) is `under`. The same vertical line, so a
// right hold reads the same to the unit: 17 holds read twice 0.7 s apart at one x, y in rounds 26, 37 and 44 agree to
// 0.0, and one spot across rounds within 0.5. The wrong ones jumped 19.2 to 268.1 at one x, y (the pump 143.97 a step,
// a bed 35.3). kFloatMax sits between: 8 times the noise, under a quarter of the smallest jump. A snapped piece stands
// on its target, not the ground; something over the spot (a roof, a canopy) reads under >= bottom and never refuses.
const float kFloatMax = 4.f;
inline bool NotOnGround(bool snapped, bool got, float bottom, float under, float tol = kFloatMax)
{
    return !snapped && got && bottom - under > tol;
}

// 49b: the held piece's box for the rays (RaycastSkip), in the piece's own frame (l: the hit's x, y turned by the
// piece's yaw, and its height over the piece's origin). The sides and the top grow by pad (6), as before; the bottom
// doesn't: the ground the piece stands on is at its bottom, and the old box (6 under it too) took that ground for the
// piece. The hold's ground ray at the origin then found nothing (the ray went on from 4 under the ground) and the hold
// stood the piece at the crosshair's ground instead; when that was more than 6 over the origin's ground the next frame
// found the origin's ground again (now outside the box), so the hold went between the two every frame: the drop's check
// read 6 and 8 over (corn, guard post, round 44's settlers run 1) while the 100 ms state read 0, and landslope read no
// ground at the pump's own spot (probe_49). A hit more than kGroundGap over the bottom is still the piece's.
// 49c (review42 R1): the box grows 6 under the bottom again, as before 49b: SkipOwnHit never skips land, which was
// the ground 49b's gap was for. kGroundGap stays the jump's floor (HeldExit): the skip never jumps past the bottom.
const float kGroundGap = 1.f;
inline bool InsideHeld(const float l[3], const float B[6], float pad)
{
    return l[0] >= B[0] - pad && l[0] <= B[3] + pad && l[1] >= B[1] - pad && l[1] <= B[4] + pad &&
           l[2] >= B[2] - pad && l[2] <= B[5] + pad;
}

// 49b: how far along the ray (unit direction d, both in the piece's frame) from l the ray leaves the held piece's box
// (InsideHeld's sides and top; its bottom kGroundGap over the piece's, 49c), 0 if it doesn't pass through it from l
// on. After one of the piece's own hits RaycastSkip goes on
// from just past there (SkipStep), so a piece with many faces in the ray's way (leaves, a pump's pipes) can't use up
// its six tries: the ray reaches the ground under the piece in one step.
inline float HeldExit(const float l[3], const float d[3], const float B[6], float pad)
{
    const float lo[3] = {B[0] - pad, B[1] - pad, B[2] + kGroundGap}, hi[3] = {B[3] + pad, B[4] + pad, B[5] + pad};
    float t0 = 0.f, t1 = 1e30f;
    for (int k = 0; k < 3; ++k)
    {
        if (std::fabs(d[k]) < 1e-6f)
        {
            if (l[k] < lo[k] || l[k] > hi[k])
                return 0.f;
            continue;
        }
        float a = (lo[k] - l[k]) / d[k], b = (hi[k] - l[k]) / d[k];
        if (a > b)
        {
            const float t = a;
            a = b, b = t;
        }
        t0 = std::max(t0, a);
        t1 = std::min(t1, b);
    }
    return t0 <= t1 && t1 > 0.f ? t1 : 0.f;
}
// 49g (review49 K1): where a ray leaves InsideHeld's box (pad on every side, the bottom included) for good, as a
// distance from l along d (both in the piece's frame); -1 when the line doesn't cross the box ahead of l. After six
// skipped hits RaycastSkip casts one plain ray from just under there (CapRayStart).
inline float HeldLeave(const float l[3], const float d[3], const float B[6], float pad)
{
    const float lo[3] = {B[0] - pad, B[1] - pad, B[2] - pad}, hi[3] = {B[3] + pad, B[4] + pad, B[5] + pad};
    float t0 = -1e30f, t1 = 1e30f;
    for (int k = 0; k < 3; ++k)
    {
        if (std::fabs(d[k]) < 1e-6f)
        {
            if (l[k] < lo[k] || l[k] > hi[k])
                return -1.f;
            continue;
        }
        float a = (lo[k] - l[k]) / d[k], b = (hi[k] - l[k]) / d[k];
        if (a > b)
        {
            const float t = a;
            a = b, b = t;
        }
        t0 = std::max(t0, a);
        t1 = std::min(t1, b);
    }
    return t0 <= t1 && t1 > 0.f ? t1 : -1.f;
}
// 49g: the plain ray's start after six skipped hits: kCapUnder past where the ray leaves the box, or just past the
// last skipped hit (gone), whichever is further on (a sub-shape of the piece's under its box isn't met twice)
const float kCapUnder = 0.5f;
inline float CapRayStart(float gone, float leave)
{
    return std::max(gone, leave >= 0.f ? leave + kCapUnder : 0.f);
}
// 49g: the plain ray's hit is the ground unless it is the held piece's own by identity (49c: never its own ground,
// the pump stood on itself); none, or its own: no ground within reach (49f's cap)
inline bool CapGround(bool hit, bool ownByIdentity)
{
    return hit && !ownByIdentity;
}

// the next try's start, as a distance past the hit: just past the box's far side, or 4 (as before) when the ray
// doesn't cross the box (an own hit outside it, the ray going away)
inline float SkipStep(float exitDist)
{
    return exitDist > 0.f ? exitDist + 0.5f : 4.f;
}

// 49b: the drop's tolerance from the piece's own height (its snap.txt bounds; 0 without them: kFloatMax). A hold that
// stood the piece on its own collision put it at least one height up (the pump 143.97 a step, its collision top 6 over
// its 138), so half a height can't let one through; under it, uneven ground under one footprint (the crosshair's
// ground against the origin's) passes. Low pieces keep kFloatMax.
// 49c (review42 R3, R4): at most kFloatCap. With the box and land fixed, a right hold reads about 0 (falling ground:
// the origin's own; rising ground: under the origin's, so negative), and a positive reading is a wrong ground, which a
// wider tolerance only lets through (walls and stairs 250 to 300 tall had 125 to 150). 32 still passes round 44's 6
// and 8, and refuses the pump stood on itself (143.97). R4 (the drawn height, not the collision's, which is under half
// for crops, plants, signs) goes with the cap: such a piece on its own collision is refused once that is over 32.
const float kFloatCap = 32.f;
inline float FloatTolerance(float height)
{
    return std::min(std::max(kFloatMax, 0.5f * height), kFloatCap);
}

// 49e (the build session on the lead merge, decided by Claude): the hold's ground ray under the piece found nothing
// (the cells' collision not attached yet at arrival: 600 of 600 frames with both rays missing, "slope unknown (0 of 4
// corners)"). The hold kept the aim's z, or the player's, and NotOnGround leaves no ground to the other checks, so the
// piece stood at that height, flickered, and could be dropped there. Unsnapped with no ground: refused, "no ground
// here yet", until the ray finds some. A snapped piece stands on its target and needs none.
inline bool NoGroundYet(bool snapped, bool groundHit)
{
    return !snapped && !groundHit;
}

// 49f (review46 N3): which refusal. A ground ray that found nothing because the held piece's own hits used up its six
// steps (ownCap), or with ground found 4,000 to 20,000 under the player by a second ray (deepHit: a drop, a cliff's
// edge), isn't something to wait for: "no ground within reach". Nothing at all (the cells' collision not there yet)
// stays "no ground here yet". Snapped or a hit: none (0).
enum NoGround { kGroundFound = 0, kNoGroundYet = 1, kNoGroundReach = 2 };
inline int NoGroundKind(bool snapped, bool groundHit, bool ownCap, bool deepHit)
{
    if (!NoGroundYet(snapped, groundHit))
        return kGroundFound;
    return ownCap || deepHit ? kNoGroundReach : kNoGroundYet;
}
inline const char* NoGroundWhy(int kind)
{
    return kind == kNoGroundReach ? "no ground within reach" : kind == kNoGroundYet ? "no ground here yet" : "";
}

}  // namespace benches
}  // namespace nvws
