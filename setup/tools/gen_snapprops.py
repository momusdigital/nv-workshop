#!/usr/bin/env python3
"""gen_snapprops.py: the per-piece Fallout 4 values the snapping reads (12 Dec), from Fallout4.esm, into a lab's
Data/NVWorkshop/snapprops.txt (game data: never in git, as connect.txt).

From each converted piece's F4 base form (pieces.tsv's f4edid), its PRPS actor values:
  0x33E WorkshopSnapPointRadius   the snap search radius when > 0 (else fWorkshopItemConnectPointQueryRadius, 48):
                                  Workshop::PlacementItemData::Set 0x14024b8a0 (+0x8c)
  0x337 WorkshopItemOverlap       how far a snapped piece may go into others when non-zero (else
                                  fWorkshopSnapIntersectTolerance, 15): the same function (+0x88)
  0x249E73 WorkshopIgnoreNonRefOccupiedSnap   non-zero: a target point already taken still snaps (the point matcher
                                  0x1402142b0 reads the AV it looks up as WorkshopIgnoreNonRefOccupiedSnapPoint)
  0x339 WorkshopItemClampDirection  > 0: PlacementItemData::ClampUp (the hardcoded AV of index 0x7D, 0x2BC + 0x7D,
                                  registered at 0x14069e657; Fallout4.esm sets 1 on ceiling lights, chimes, strobes)
  WorkshopStacksWhenSnappedAV (the default object's AV) non-zero: PlacementItemData::StacksWhenSnapped (+0xBC; read at
                                  0x14024bb40 from 0x1458dfd58): with ForwardCast (+0xB6), CheckStackItem's force
  the placing rules of Workshop::GetPlacementRestrictions 0x140217150 and PlacementItemData::Set (25 Dec):
  <surface>     3 soil only (WorkshopPlacementRestrictToDirt 0x2233CC), 1 water only (RestrictToWater 0x2233CB),
                2 water allowed (AllowWater 0x2233CD), 0 dry only: asked in that order, as F4 does
  <must snap>   the keyword WorkshopMustBeSnapped 0x231EA0 (17 doors)
  <bxy> <bx0> <bx1> <by0> <by1> <bz0> <bz1>   the snap overlap test's bound overrides (0x249D41, 0x249E6B, 0x249E6A,
                0x249E6C, 0x249E6D, 0x249F01, 0x249F00)
  <any ground>  0x33F WorkshopAnythingIsGround;  <no simple>  0x34D WorkshopIgnoreSimpleIntersections
A line: <piece form id, low 24 bits hex> <radius> <overlap> <ignore occupied> <restricted> <unsupported> <clamp>
<stacks> <surface> <must snap> <bxy> <bx0> <bx1> <by0> <by1> <bz0> <bz1> <any ground> <no simple>, 0 where the piece
doesn't set it. <restricted> is Workshop::GetRestrictedBuildRadius's kind (0x140205540): 2 flora (an F4 FLOR
base), 3 a base with the keyword WorkshopUseMinimumBuildRadius (KYWD 0x249C6E); a turret (1) is an actor, read in game.
<unsupported> is what Workshop::HandleUnsupportedItem (0x14020e870, decompiled) does with the piece when what it stands
on goes, by the maps Workshop::InitItemRecipeMaps (0x1402126e0 and its lambdas 0x140212850 / 0x140212a90, from their
disassembly) builds from every recipe (COBJ) not deleted, its created object (or each entry of a created form list):
  1 scrap: a recipe with the filter keyword the default object WorkshopScrappableKeyword names (a scrap list)
  2 store into the workbench (DestroyItem): the actor value the default object WorkshopStacksWhenSnappedAV names is
    non-zero on the piece
  3 drop (QueueDropUnsupportedItem): any other recipe makes it (and isn't an inventory item)
  0 delete (DeleteWorkshopItem). (A MISC with scrap components drops too: none of our pieces is a MISC.)

  python3 gen_snapprops.py LAB [esm-dump.jsonl]

Without a dump, lanes/tools/esmdump.py reads ~/f4c/game/Data/Fallout4.esm (STAT, MSTT, FURN, ACTI, CONT, LIGH, DOOR,
TERM, FLOR).
"""
import json
import os
import subprocess
import sys
from pathlib import Path

AV_RADIUS, AV_OVERLAP, AV_IGNORE, AV_CLAMP = 0x33E, 0x337, 0x249E73, 0x339
KW_MIN_BUILD_RADIUS = "00249C6E"
AV_DIRT, AV_WATER, AV_WATER_OK, KW_MUST_SNAP = 0x2233CC, 0x2233CB, 0x2233CD, "00231EA0"
AV_BOUNDS = (0x249D41, 0x249E6B, 0x249E6A, 0x249E6C, 0x249E6D, 0x249F01, 0x249F00)
AV_ANY_GROUND, AV_NO_SIMPLE = 0x33F, 0x34D


def main():
    lab = sys.argv[1]
    # D9: a folder (the first-run builder's OUT, with the converter's pieces.tsv) instead of a lab's name
    data = Path(lab)
    if len(sys.argv) > 2:
        lines = Path(sys.argv[2]).read_text().splitlines()
    else:
        tool = Path(__file__).resolve().parents[1] / "lanes/tools/esmdump.py"
        esm = Path(os.environ.get("F4DATA", str(Path.home() / "f4c/game/Data"))) / "Fallout4.esm"
        lines = subprocess.run([sys.executable, str(tool), str(esm), "objects", "STAT,MSTT,FURN,ACTI,CONT,LIGH,DOOR,TERM,FLOR"],
                               capture_output=True, text=True, check=True).stdout.splitlines()
    recs = {}
    for l in lines:
        try:
            o = json.loads(l)
        except ValueError:
            continue
        if o.get("e"):
            recs[o["e"]] = o
    scrap, made, av_stacks = unsupported_maps()
    rows = [l.rstrip("\n").split("\t") for l in (data / "pieces.tsv").read_text().splitlines()[1:]]
    out, n, counts, n_stacks = [], 0, [0, 0, 0, 0], 0
    placing = dict.fromkeys(("soil", "water only", "water allowed", "must snap", "bound overrides", "any ground",
                             "no simple test"), 0)
    for r in rows:
        if len(r) < 3:
            continue
        o = recs.get(r[2])
        if not o:
            continue
        n += 1
        props = {int(p[0], 16): float(p[1]) for p in (o.get("props") or [])}
        kind = 2 if o.get("t") == "FLOR" else 3 if KW_MIN_BUILD_RADIUS in (o.get("kw") or []) else 0
        fid = o["id"]
        unsup = 1 if fid in scrap else 2 if av_stacks and props.get(av_stacks, 0.0) else 3 if fid in made else 0
        counts[unsup] += 1
        stacks = 1 if av_stacks and props.get(av_stacks, 0.0) else 0
        v = (props.get(AV_RADIUS, 0.0), props.get(AV_OVERLAP, 0.0), props.get(AV_IGNORE, 0.0), kind, unsup,
             props.get(AV_CLAMP, 0.0), stacks)
        surface = 3 if props.get(AV_DIRT) else 1 if props.get(AV_WATER) else 2 if props.get(AV_WATER_OK) else 0
        more = (surface, 1 if KW_MUST_SNAP in (o.get("kw") or []) else 0, *(props.get(a, 0.0) for a in AV_BOUNDS),
                1 if props.get(AV_ANY_GROUND) else 0, 1 if props.get(AV_NO_SIMPLE) else 0)
        placing["soil"] += surface == 3
        placing["water only"] += surface == 1
        placing["water allowed"] += surface == 2
        placing["must snap"] += more[1]
        placing["bound overrides"] += any(more[2:9])
        placing["any ground"] += more[9]
        placing["no simple test"] += more[10]
        n_stacks += stacks
        if any(v) or any(more):
            out.append(("%s %g %g %g %d %d %g %d" % (r[0], *v)) + "".join(" %g" % x for x in more))
    (data / "snapprops.txt").write_text("# piece radius overlap ignore-occupied restricted unsupported clamp stacks surface must-snap bxy bx0 bx1 by0 by1 bz0 bz1 any-ground no-simple (gen_snapprops.py; F4 PRPS, FLOR, KWDA, COBJ)\n" + "\n".join(out) + "\n")
    print("snapprops: %d of %d pieces found in the esm, %d set a value: %s" % (n, len(rows), len(out), data / "snapprops.txt"))
    print("  when unsupported: %d scrap, %d store, %d drop, %d delete; %d stack when snapped" % (
        counts[1], counts[2], counts[3], counts[0], n_stacks))
    print("  placing: " + ", ".join("%d %s" % (b, a) for a, b in placing.items()))


def esm(cmd, *args):
    tool = Path(__file__).resolve().parents[1] / "lanes/tools/esmdump.py"
    path = Path(os.environ.get("F4DATA", str(Path.home() / "f4c/game/Data"))) / "Fallout4.esm"
    out = subprocess.run([sys.executable, str(tool), str(path), cmd, *args], capture_output=True, text=True, check=True).stdout
    return [json.loads(l) for l in out.splitlines() if l.startswith("{")]


def unsupported_maps():
    """InitItemRecipeMaps' two maps (created object -> recipe) as sets of F4 form ids, and the AV's id."""
    dfob = {o["e"]: o.get("form") for o in esm("dfob")}
    kw_scrap, av = dfob.get("WorkshopScrappableKeyword"), dfob.get("WorkshopStacksWhenSnappedAV")
    lists = {o["id"]: o.get("forms", []) for o in esm("flst")}
    scrap, made = set(), set()
    for c in esm("cobj"):
        if not c.get("cnam"):
            continue
        forms = lists.get(c["cnam"], [c["cnam"]])
        (scrap if kw_scrap and kw_scrap in (c.get("kw") or []) else made).update(forms)
    return scrap, made, int(av, 16) if av else 0


if __name__ == "__main__":
    main()
