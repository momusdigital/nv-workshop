// provisioner_walk.h - the walking part of supply lines for NVWorkshop: each provisioner's leg between its home and
// its destination, the flip by distance, wounds and death, the `@prov` save line, and the player arriving mid-leg.
//
// Header-only C++17 on supply_math.h (same conventions: no engine types, no allocation, every float operation through
// F()). Lanes-only design in code for the PHASE3 builder, from lanes/research/supply_walk_plan.md option A (the
// engine's own travel package walks the actor; this file decides where it points and when it turns). Nothing here
// calls the engine: the caller passes positions and the game hour in, and carries out the returned Step:
// - kPoint:    SetLinkedRef to `target`'s bench, AddScriptPackage (the travel package, kPkgPost), EvaluatePackage
//              (UpdateAI's path; it must also run on an unloaded actor, plan "the provisioner tick" 1);
// - kHold:     stand at `target`'s bench (the package removed, or a sandbox there); no flip until the wait ends;
// - kMoveTo:   MoveTo `target`'s bench (Fixes::stallRescue), then the next Step points it on;
// - VirtualStep (Fixes::virtualLeg, not a Step): an unloaded walker on its leg is moved by game time along the
//   straight line to its target (MoveTo the target's bench with the returned offset);
// - kDismiss:  the dead settler's normal corpse path (ws_settlers.inc Corpse / Dismiss);
// - kNone:     nothing this tick.
//
// The walker table runs parallel to supply::Network's provisioner slots: walker k is n.p[k]. supply_math.h keeps the
// network (links, wounds, deaths, the home's population); this file keeps the leg. Call order per tick, every ~2 s
// real time, loaded or not: Tick(k, ...) for each walker; OnLoaded(k, ...) once when a walker's 3D loads.
//
// Where a provisioner is (option A, review5 F2/F5/G3): with both cells out of the cell buffer (process level 3) the
// low process moves it onto its target in one jump at the hour; with its cell still buffered (level 2) it walks a
// virtual path at the real-time speed. So when the player arrives mid-leg it is on the route (a level-2 walk) or at
// a bench (a jump), and the engine's own package placement may have put it at its travel target as the cell loads
// (SetMobileObjectState 0x0090c3e0; when that runs is unread). OnLoaded handles all three (below).
//
// Fixes: each flag off is F4 as written (or the engine left alone), on is the change (Fixes::Recommended).
// APPROX(walk-speed): Config::walkPerHour is a stand-in for the travel package's speed in game units per game hour
// (NV walk speed about 77 units/s, 120 real s per game hour at timescale 30); used only by stallRescue's deadline.
#pragma once
#include "supply_math.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace nvws {
namespace provwalk {

using settlement::F;
using supply::kMaxProvisioners;
using supply::Network;

struct Fixes
{
    // F4's scripts flip a caravan actor's destination with no wait (wp 983-1012, npc); a wait inside its package is
    // ESM data, unread. On: hold the flip Config::waitHours at each end (the plan's "e.g. 1 hour").
    bool waitAtEnds = false;
    // F4: wounding only unlinks the pair (TurnOnCaravanActor wp 1014-1026); the actor keeps its package and leg.
    // On: a wounded provisioner turns for home and stands there until healed, then resumes its leg.
    // Why: it is in the walk plan's recommended set (Fixes::Recommended); no reason beyond that is recorded
    // (DEVIATIONS.md). New Vegas's settlers have no wound yet, so today only the test verb ws_supply_wound reaches it.
    bool woundedGoesHome = false;
    // F4 leaves the walk to the engine. On: an unloaded leg overdue by Config's deadline is finished by a MoveTo
    // (a package that failed on an unloaded target, plan option A's risks).
    bool stallRescue = false;
    // F4's unloaded caravans don't path; New Vegas's low process was to move an unloaded provisioner and in the
    // phase 3 lab it did not (10 Dec, ws_supply.inc APPROX(unloaded-walk)). On: VirtualStep moves an unloaded walker
    // on its leg Config::walkPerHour units per game hour along the straight line (the builder's virtual leg).
    bool virtualLeg = false;
    static Fixes Literal() { return Fixes(); }
    static Fixes Recommended()
    {
        Fixes f;
        f.waitAtEnds = f.woundedGoesHome = f.stallRescue = f.virtualLeg = true;
        return f;
    }
};

struct Config
{
    float flipDist = 300.0f;      // within this of the bench it walks to: arrived (plan, the tick's step 1)
    float waitHours = 1.0f;       // Fixes::waitAtEnds
    float walkPerHour = 9000.0f;  // APPROX(walk-speed)
    float stallFactor = 1.5f;     // stallRescue: overdue past expected * factor + slack
    float stallSlackHours = 2.0f; // covers the hourly level-3 update
};

enum Action
{
    kNone,
    kPoint,
    kHold,
    kMoveTo,
    kDismiss
};

struct Step
{
    Action act;
    int target;  // settlement index (workshop ID) whose bench the action is about; -1 none
};

struct Pos
{
    float x, y;
    bool ok;  // false: that settlement has no bench (yet): the walker holds
};

const int kLegOut = 0;   // walking to dest
const int kLegBack = 1;  // walking home
const int kSentHold = -2;

struct Walker
{
    std::uint32_t ref;  // the actor's form id (0xFF... created)
    int leg;            // kLegOut / kLegBack
    float legStart;     // game hours (days passed * 24) the current leg starts; later than now = waiting at an end
    int sent;           // the target last pointed at (-1 none, kSentHold holding)
    bool used, dead;
};

struct Walkers
{
    Walker w[kMaxProvisioners];
    Fixes fx;
    Config cfg;
};

inline void InitWalkers(Walkers& ws, const Fixes& fx = Fixes(), const Config& cfg = Config())
{
    ws = Walkers();
    ws.fx = fx;
    ws.cfg = cfg;
}

inline bool Live(const Walkers& ws, const Network& n, int k)
{
    return k >= 0 && k < n.provisioners && ws.w[k].used && !ws.w[k].dead && n.p[k].active;
}

inline float Dist2(Pos a, Pos b)
{
    const float dx = F(a.x - b.x), dy = F(a.y - b.y);
    return F(F(dx * dx) + F(dy * dy));
}

// The end the current leg starts from, and the one it walks to (a wounded walker under woundedGoesHome: home).
inline int Origin(const Walker& w, const supply::Provisioner& p) { return w.leg == kLegOut ? p.home : p.dest; }
inline int Target(const Walkers& ws, const Walker& w, const supply::Provisioner& p)
{
    if (ws.fx.woundedGoesHome && p.wounded)
        return p.home;
    return w.leg == kLegOut ? p.dest : p.home;
}

// A new provisioner (the menu's "Supply line to..."): supply::Assign, the first leg out to dest from now.
inline int Start(Walkers& ws, Network& n, std::uint32_t ref, int home, int dest, float now)
{
    if (home == dest)
        return -1;
    const int k = supply::Assign(n, -1, home, dest);
    if (k < 0)
        return -1;
    ws.w[k] = Walker();
    ws.w[k].ref = ref, ws.w[k].leg = kLegOut, ws.w[k].legStart = now, ws.w[k].sent = -1, ws.w[k].used = true;
    return k;
}

// Arrived at the end it walked to: the next leg, after the wait when Fixes::waitAtEnds.
inline Step Arrive(Walkers& ws, const Network& n, int k, int at, float now)
{
    Walker& w = ws.w[k];
    w.leg ^= 1;
    w.legStart = ws.fx.waitAtEnds ? F(now + ws.cfg.waitHours) : now;
    if (ws.fx.waitAtEnds && ws.cfg.waitHours > 0.0f)
    {
        w.sent = kSentHold;
        return Step{kHold, at};
    }
    const int t = Target(ws, w, n.p[k]);
    w.sent = t;
    return Step{kPoint, t};
}

// The leg's deadline for Fixes::stallRescue: bench to bench / walkPerHour, times stallFactor, plus slack.
inline bool Overdue(const Walkers& ws, const Network& n, int k, const Pos bench[], float now)
{
    const Walker& w = ws.w[k];
    const supply::Provisioner& p = n.p[k];
    const Pos a = bench[Origin(w, p)], b = bench[Target(ws, w, p)];
    if (!a.ok || !b.ok || ws.cfg.walkPerHour <= 0.0f)
        return false;
    const float hours = F(static_cast<float>(std::sqrt(Dist2(a, b))) / ws.cfg.walkPerHour);
    return F(now - w.legStart) > F(F(hours * ws.cfg.stallFactor) + ws.cfg.stallSlackHours);
}

// One tick for walker k. actor: its position (RefPos works on a persistent unloaded ref); bench: every
// settlement's bench position, index = workshop ID; loaded: its 3D is loaded.
inline Step Tick(Walkers& ws, Network& n, int k, Pos actor, const Pos bench[], float now, bool loaded)
{
    if (!Live(ws, n, k))
        return Step{kNone, -1};
    Walker& w = ws.w[k];
    const supply::Provisioner& p = n.p[k];
    const int t = Target(ws, w, p);
    if (now < w.legStart)  // waiting at the end it reached, which the next leg starts from
    {
        if (w.sent == kSentHold)
            return Step{kNone, -1};
        w.sent = kSentHold;
        return Step{kHold, Origin(w, p)};
    }
    if (!bench[t].ok)  // no bench to walk to: stand
    {
        if (w.sent == kSentHold)
            return Step{kNone, -1};
        w.sent = kSentHold;
        return Step{kHold, -1};
    }
    const float r = ws.cfg.flipDist;
    if (Dist2(actor, bench[t]) <= F(r * r))
    {
        if (ws.fx.woundedGoesHome && p.wounded)  // home, wounded: stands until healed, no flip
        {
            if (w.sent == kSentHold)
                return Step{kNone, -1};
            w.sent = kSentHold;
            return Step{kHold, t};
        }
        return Arrive(ws, n, k, t, now);
    }
    if (ws.fx.stallRescue && !loaded && !(ws.fx.woundedGoesHome && p.wounded) && Overdue(ws, n, k, bench, now))
    {
        Arrive(ws, n, k, t, now);
        if (w.sent != kSentHold)
            w.sent = -1;  // the next tick points it on from the bench it was moved to
        return Step{kMoveTo, t};
    }
    if (w.sent != t)
    {
        w.sent = t;
        return Step{kPoint, t};
    }
    return Step{kNone, -1};
}

// Fixes::virtualLeg: where an unloaded walker on its leg is after the game time from `last` (game hours of its
// previous step; the leg's start if later) to `now`. Returns false when it doesn't move: the flag off, not live,
// waiting at an end, no bench at either end, already within flipDist (the next Tick flips it), or under a unit to
// go. out: the new position, at most the target bench; u: how far along the line from the target's other end to the
// target it is (0..1), for the caller's height. Measured from the other end, not the leg's origin: a walker wounded on
// its way out (woundedGoesHome) has origin = target = home, and u from there was always 1 (B's review6 R1: placed at
// the home marker's height all the way home). Call it only for an unloaded walker, before Tick.
inline bool VirtualStep(const Walkers& ws, const Network& n, int k, Pos actor, const Pos bench[], float last, float now,
                        Pos& out, float& u)
{
    out = actor, u = 0.0f;
    if (!ws.fx.virtualLeg || !Live(ws, n, k))
        return false;
    const Walker& w = ws.w[k];
    const supply::Provisioner& p = n.p[k];
    if (now < w.legStart)
        return false;
    const int t = Target(ws, w, p), o = t == p.home ? p.dest : p.home;
    if (!bench[t].ok || !bench[o].ok)
        return false;
    if (Dist2(actor, bench[t]) <= F(ws.cfg.flipDist * ws.cfg.flipDist))
        return false;
    const float from = last > w.legStart ? last : w.legStart;
    const float step = F(F(now - from) * ws.cfg.walkPerHour);
    if (!(step > 1.0f))
        return false;
    const float ex = F(bench[t].x - actor.x), ey = F(bench[t].y - actor.y);
    const float d = F(static_cast<float>(std::sqrt(F(F(ex * ex) + F(ey * ey)))));
    const float f = d > step ? F(step / d) : 1.0f;
    out.x = F(actor.x + F(ex * f)), out.y = F(actor.y + F(ey * f)), out.ok = true;
    const float total = F(static_cast<float>(std::sqrt(Dist2(bench[o], bench[t]))));  // F(): x87 keeps sqrt wide
    const float left = F(static_cast<float>(std::sqrt(Dist2(out, bench[t]))));
    u = total > 1.0f ? F(1.0f - F(left / total)) : 1.0f;
    u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
    return true;
}

// The player arrives (the walker's 3D loads). It is wherever the low process left it (on the route, or at a bench
// after a level-3 jump), or at its travel target if the engine's package placement put it there. Whether a script
// package survives the low process is unread (review5 "Not covered"), so it is given again; a walker at its target
// flips as on any tick; a waiting one holds again. A wounded one is healed first (OnLoad, npc 315-324: not dead and
// wounded -> WoundActor(False): its pair relinks, the home's population damage -1 when st is given; B's P05).
inline Step OnLoaded(Walkers& ws, Network& n, int k, Pos actor, const Pos bench[], float now,
                     settlement::SettlementState st[] = nullptr)
{
    if (!Live(ws, n, k))
        return Step{kNone, -1};
    if (n.p[k].wounded)
        supply::WoundActor(n, k, false, st);
    ws.w[k].sent = -1;
    return Tick(ws, n, k, actor, bench, now, true);
}

// Wounded (bleedout, npc 307-313) or healed (combat over, npc 287-291): supply::WoundActor. A heal is for a wounded
// walker only (F4's events test IsWounded first) and takes 1 off the home's population damage when st is given
// (wp 733-734; B's P04). The next Tick points it home (woundedGoesHome) or back on its leg.
inline void Wound(Walkers& ws, Network& n, int k, bool wounded, settlement::SettlementState st[] = nullptr)
{
    if (!Live(ws, n, k) || (!wounded && !n.p[k].wounded))
        return;
    supply::WoundActor(n, k, wounded, st);
}

// The menu's "Supply line to..." on a provisioner (AssignCaravanActorPUBLIC wp 983-1012 on an existing one): the same
// slot and home (wp 986), the old pair dropped, the new one linked, a fresh leg out from now. The wound stays
// (UnassignActor doesn't clear it, wp 987 -> 1288-1306), and F4 links the new pair even while it is wounded
// (wp 1005, no wounded test; B's F2): kept literal. Returns k, or -1 (not live, dest invalid or its home).
inline int Reassign(Walkers& ws, Network& n, int k, int dest, float now)
{
    if (!Live(ws, n, k) || dest == n.p[k].home || !supply::Valid(n, dest))
        return -1;
    if (supply::Assign(n, k, n.p[k].home, dest) != k)
        return -1;
    Walker& w = ws.w[k];
    w.leg = kLegOut, w.legStart = now, w.sent = -1;
    return k;
}

// Death: supply::Kill (unlinked, home population -1, -20 modifier); the caller runs the corpse path.
inline Step Kill(Walkers& ws, Network& n, int k, settlement::SettlementState st[])
{
    if (k < 0 || k >= n.provisioners || !ws.w[k].used || ws.w[k].dead)
        return Step{kNone, -1};
    supply::Kill(n, k, st);
    ws.w[k].dead = true;
    return Step{kDismiss, -1};
}

// Given a job or moved: supply::Unassign; the walker goes, and the settler's own AI takes over.
inline void Unassign(Walkers& ws, Network& n, int k)
{
    if (k < 0 || k >= n.provisioners || !ws.w[k].used)
        return;
    supply::Unassign(n, k);
    ws.w[k].used = false;
}

// The player lost settlement i: supply::ClearSettlement; returns the walkers released (bit k), whose settlers go back
// to their own AI.
inline std::uint64_t ClearSettlement(Walkers& ws, Network& n, int i)
{
    supply::ClearSettlement(n, i);
    std::uint64_t out = 0;
    for (int k = 0; k < n.provisioners; ++k)
        if (ws.w[k].used && !ws.w[k].dead && !n.p[k].active)
            ws.w[k].used = false, out |= std::uint64_t(1) << k;
    return out;
}

// ------------------------------------------------------------------ the @prov line (plan W4, review5 G6)
// "@prov <ref> <home> <dest> <leg> <wounded> <legStart>": hex ref, home and dest (workshop IDs), leg 0/1, wounded 0/1,
// legStart in game hours. One per live walker, after the settler's own line in <save>.nvws ("settlers") (kRecordVersion 3).
// Older readers skip every '@' line; a downgrade that saves drops these lines (the settlers stay, the network goes).
// A line without legStart (5 fields) is read with the leg starting at the load.

struct ProvRecord
{
    std::uint32_t ref;
    int home, dest, leg;
    bool wounded;
    bool hasLegStart;
    float legStart;
};

inline int WriteProv(const Walkers& ws, const Network& n, int k, char* buf, int size)
{
    if (!Live(ws, n, k) || !buf || size <= 0)
        return 0;
    const Walker& w = ws.w[k];
    const supply::Provisioner& p = n.p[k];
    char line[400];  // the longest the format can print (a huge float), so the copy below decides, not snprintf
    const int len = std::snprintf(line, sizeof line, "@prov %08X %X %X %d %d %.2f", w.ref,
                                  static_cast<unsigned>(p.home), static_cast<unsigned>(p.dest), w.leg,
                                  p.wounded ? 1 : 0, static_cast<double>(w.legStart));
    if (len <= 0 || len >= size || len >= static_cast<int>(sizeof line))
        return 0;  // nothing partial
    std::memcpy(buf, line, static_cast<size_t>(len) + 1);
    return len;
}

inline bool ReadProv(const char* line, ProvRecord& r)
{
    r = ProvRecord();
    unsigned ref = 0, home = 0, dest = 0;
    int leg = -1, wounded = -1, used = 0;
    if (!line || std::sscanf(line, "@prov %x %x %x %d %d%n", &ref, &home, &dest, &leg, &wounded, &used) != 5)
        return false;
    if ((leg != kLegOut && leg != kLegBack) || (wounded != 0 && wounded != 1) || home == dest)
        return false;
    float ls = 0.0f;
    r.hasLegStart = std::sscanf(line + used, " %f", &ls) == 1;
    r.ref = ref, r.home = static_cast<int>(home), r.dest = static_cast<int>(dest), r.leg = leg;
    r.wounded = wounded == 1, r.legStart = r.hasLegStart ? ls : 0.0f;
    return true;
}

// At load: the walker and its network entry back from the line (Assign, then SetWounded), in record (slot) order.
// Under supply's literal flags that need not be the pair set the live game had: F4's links depend on the order of
// assigns and wounds, and the record keeps only the state (B's F1, nvws-data/prov_blind_opus-b/extra_f1.jsonl: two
// provisioners on 1-2, the first wounded while the second serves unlinks 1-2 live; the reload assigns the second
// after the wound and links it again). With supply::Fixes::linkWhileAnyServes (in Recommended) a pair stays linked
// while an active, unwounded provisioner serves it, a function of the saved state, so the rebuild matches, with one
// exception: Reassign links a wounded walker's new pair (F2, literal), and nothing else may serve it; the rebuild
// wounds it after the assign and leaves that pair unlinked until the walker heals (its 3D loading or combat ending).
// Returns the walker index, or -1 (a settlement out of range, the table full).
inline int Restore(Walkers& ws, Network& n, const ProvRecord& r, float now)
{
    const int k = Start(ws, n, r.ref, r.home, r.dest, now);
    if (k < 0)
        return -1;
    ws.w[k].leg = r.leg;
    ws.w[k].legStart = r.hasLegStart ? r.legStart : now;
    if (r.wounded)
        supply::SetWounded(n, k, true);
    return k;
}

}  // namespace provwalk
}  // namespace nvws
