#!/usr/bin/env python3
"""greeting_esp.py GAME_DATA: adds the settlers' greeting quest to NVWorkshop.esp.

PHASE2, from opus-b's plan (nvws-data/greeting_quest_PLAN.md) and its 80 rows (greeting_quest_info_rows.jsonl), built in
the pattern of settlers_esp.py (opus-a, 10 Dec):

  QUST NVWSSettlerDialogue "Settler Dialogue"  0xF300: Start Game Enabled (DATA flags 0x15, as vDialogueMojaveCivilian),
        priority 60, no script, stages or objectives. Quest condition GetInFaction NVWSSettlerFaction == 1 (subject).
  DIAL GREETING 000000C8 and HELLO 000000D2: overrides. FalloutNV.esm's record unchanged, plus QSTI NVWSSettlerDialogue
        at the end of its QSTI/INFC/INFX block (right before FULL: a QSTI can be followed by INFC/INFX pairs of its own,
        so never between those). DeadMoney.esm adds its GREETING quest in the same place.
  INFO x 80  0xF301..0xF350, pinned per row key in INFO_IDS, in each topic's Topic Children group: 70 under GREETING
        in the plan's tier order, then 10 under HELLO (the idles). Each: DATA QSTI PNAM TRDT NAM1 NAM2 NAM3 CTDA... SCHR
        NEXT SCHR (DeadMoney's order).
        PNAM = the NVWS INFO above it in the same topic, 0 for the first. TRDT Neutral 50, response 1, no sound, emotion
        animation on. Script blocks empty (flags 0x0001, as the GECK writes them).
  CTDA  28 bytes: operator << 5 | 0x01 OR, 3 pad, float value, function, param1, param2, run on (0 subject, 1 target),
        reference. Run on target lives only in that field (FalloutNV.esm sets no type bit for it).
  INFO x 33  0xF351..0xF371: the {settlement} lines of every settlement but Wolfhorn (plan section 5; 19_greetings);
        see NAMED LINES below.
  INFO x 13  0xF372..0xF37E: the last raid, a line for each kind of attacker (24 Dec).

NAMED LINES (plan section 5): New Vegas has no runtime text replacement, so a line that names its settlement is one
INFO per settlement, with the name written in and GetFactionRank NVWSSettlerFaction == the settlement's index. ROWS
holds Wolfhorn Ranch's (the _S00 rows). For every other @settlement line of the game's NVWorkshop/clutter.txt, read as
the plugin reads it (ws_settlements.inc Load: index = the line's place among the @settlement lines, name = the rest of
the line), TEMPLATES gives one INFO per line: key <source key>_<settlement id>, the _S00 row's flags less Random End,
its conditions with that index. They go just before the _S00 row in its random group, which keeps the group's Random
End where it was. Founder_02 stays Wolfhorn's only ("wouldn't exist without you": the lead's ruling, 10 Dec). Their
form ids are pinned in INFO_IDS by key like the others, so they don't move if clutter.txt's order changes; only the
rank does, on the next run. Without clutter.txt the 80 INFOs are written as before (said on stdout).

NVWSSettlerFaction is FACT 0xF200 (settlers_esp.py); referenced here by id only. Form IDs to be confirmed by the starting
session; our range is 0xF300..0xF3FF.

THE TOPIC CHILDREN GROUP: a DIAL's INFOs live in a GRUP (type 7, label = the DIAL's form id) right after the DIAL record.
records() returns each DIAL as ("DIAL", DIAL record + its children group), so esp.plugin, which concatenates each type's
entries into one top-level group, writes the right layout. A reader that takes every entry of a top-level group as a
plain record (components_esp.read_plugin, settlers_esp.read_plugin) cuts that group apart and writes a corrupt file: they
need the three-line fix in NOTES.md (read_plugin below has it) before any of them runs on an esp that holds these records.

The lines are the plan's (written for the mod, not game-derived) and are embedded below; the DIAL overrides are copied
from the player's own FalloutNV.esm at run time. Idempotent: our old QUST and INFO records (0xF300..0xF3FF) and our
GREETING/HELLO overrides are replaced, everything else is kept.

  python3 greeting_esp.py GAME/Data          (MOD_INDEX as for components_esp.py)
"""
import os
import re
import struct
import sys
from pathlib import Path

for p in (os.environ.get("NVWS_F4CONV"), str(Path(__file__).resolve().parents[2] / "f4conv")):
    if p and p not in sys.path:
        sys.path.insert(0, p)
try:
    sys.path.append(str(Path(__file__).resolve().parents[2] / "tools"))
    import nv_own
    import esp  # the shared converter's plugin writer
except ImportError:
    esp = None

BASE = 0xF300             # NVWSSettlerDialogue; INFO ids are pinned in INFO_IDS (0xF301 up)
RANGE = (0xF300, 0xF400)  # ours: replaced on every run
FACTION = 0xF200          # NVWSSettlerFaction (settlers_esp.py)
QUEST_EDID = "NVWSSettlerDialogue"
QUEST_NAME = "Settler Dialogue"
QUEST_FLAGS = 0x15        # Start Game Enabled | 0x04 | 0x10, as vDialogueMojaveCivilian
QUEST_PRIORITY = 60
# name, DIAL form id, INFO DATA type. HELLO (000000D2, type 1) isn't written since 23 Dec: our ten passing lines have no
# voice files and outranked the game's voiced ones, so settlers were silent in passing (the creator's play). They now say
# the Mojave civilians' own lines ("Howdy."; what the player did in the story): settlers_esp.py's DIALOGUE factions
TOPICS = (("GREETING", 0x000000C8, 0),)
WOLFHORN = "wolfhorn"     # clutter.txt's id for the _S00 rows' settlement
TEMPLATES = {             # the {settlement} lines (nv_settler_lines.jsonl) made for every settlement; not Founder_02
    'NVWS_Greet_Farmer_H3_01': "Best harvest I've seen in years. {settlement} won't go hungry.",
    'NVWS_Greet_Guard_H3_01': "Let them come. {settlement} can defend itself now.",
    'NVWS_Greet_Any_H3_01': "Feels like {settlement} is finally coming together.",
}
OPS = {"==": 0, "!=": 1, ">": 2, ">=": 3, "<": 4, "<=": 5}
RUN_ON = {"subject": 0, "target": 1}
TRDT = struct.pack("<iiIB3xIB3x", 0, 50, 0, 1, 0, 1)  # Neutral, 50, response 1, no sound, emotion animation on
EMPTY_SCHR = b"\0" * 18 + b"\x01\x00"

# The plan's 80 INFOs, in topic and tier order; their form ids are pinned in INFO_IDS below (generated from
# greeting_quest_info_rows.jsonl; greeting_parse_back.py checks them against the rows and nv_settler_lines.jsonl).
# (topic, key, DATA flags, NAM1,
# conditions: (function, param1, operator, value, run on, OR)); param1 is an actor value index (66 Variable05 role,
# 67 Variable06 happiness, 69 Variable08 shortage, 70 Variable09 event), "FACTION" for NVWSSettlerFaction, or 0.
# DATA flags: 0x01 Goodbye, 0x02 Random, 0x20 Random End (the last INFO of each random group).
ROWS = [
    ('GREETING', 'NVWS_Greet_AttackLost_01', 0x03, "They took what they wanted and left us the mess.",
     ((14, 70, '==', 2, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_AttackLost_02', 0x03, "We couldn't hold them. I'm sorry.",
     ((14, 70, '==', 2, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_AttackLost_03', 0x23, "They got into our stores. We need better defenses.",
     ((14, 70, '==', 2, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_AttackWon_01', 0x03, "Did you see them run? We held the line.",
     ((14, 70, '==', 1, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_AttackWon_02', 0x03, "We drove them off, and nobody got killed. Good work out there.",
     ((14, 70, '==', 1, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_AttackWon_03', 0x23, "Patch the fence and count the ammo. They might try again.",
     ((14, 70, '==', 1, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_NoWater_01', 0x03, "Throat's so dry I can barely talk. We need clean water.",
     ((14, 69, '==', 1, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_NoWater_02', 0x03, "Can't drink what's in the barrel. We need a pump or a purifier.",
     ((14, 69, '==', 1, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_NoWater_03', 0x23, "Every drop's rationed. Folks are getting desperate.",
     ((14, 69, '==', 1, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_NoFood_01', 0x03, "My stomach's been growling since yesterday. We need food.",
     ((14, 69, '==', 2, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_NoFood_02', 0x03, "Ate the last of the jerky this morning. Nothing left for supper.",
     ((14, 69, '==', 2, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_NoFood_03', 0x23, "We need more crops planted, or we're going to start going hungry.",
     ((14, 69, '==', 2, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_NoBed_01', 0x03, "Slept on the dirt again. A bed would be nice.",
     ((14, 69, '==', 3, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_NoBed_02', 0x03, "Somebody took the last cot. I'm on the floor tonight.",
     ((14, 69, '==', 3, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_NoBed_03', 0x23, "Can't keep sleeping in the open like this. We need more beds.",
     ((14, 69, '==', 3, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_Night_01', 0x03, "It's late. Whatever it is, can it wait till morning?",
     ((18, 0, '>=', 22, 'subject', True), (18, 0, '<', 5, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Night_02', 0x03, "I'm turning in soon. Keep it short.",
     ((18, 0, '>=', 22, 'subject', True), (18, 0, '<', 5, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Night_03', 0x23, "Can barely keep my eyes open. Goodnight.",
     ((18, 0, '>=', 22, 'subject', True), (18, 0, '<', 5, 'subject', False))),
    # the last raid, by who came, for 14 days (F4: HELO 0003377E, WorkshopRatingLastAttackDaysSince < 14 and the
    # faction): 68 Variable07 = nvws::attack::AttackerCode, 71 Variable10 = days since (ws_daily.inc WriteVars). Each
    # row is its own group, and only one talk in three, so the job and mood lines below are still heard
    ('GREETING', 'NVWS_Greet_Raid_Gang_01', 0x23, "It was Vipers or Jackals that hit us. Hard to tell them apart when they're shooting.",
     ((14, 68, '==', 1, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_Fiends_01', 0x23, "Fiends came at us. Chems and lasers, bad mix.",
     ((14, 68, '==', 2, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_Mutants_01', 0x23, "Super mutants, right here. I still hear those footsteps.",
     ((14, 68, '==', 3, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_Ghouls_01', 0x23, "Ferals came in out of the dark. I check every corner now.",
     ((14, 68, '==', 4, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_Deathclaws_01', 0x23, "A deathclaw got in among us. I'd like walls twice as high, please.",
     ((14, 68, '==', 5, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_Coyotes_01', 0x23, "That coyote pack came right up to the houses. They were hungry.",
     ((14, 68, '==', 6, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_Geckos_01', 0x23, "Geckos all over the place the other day. I'm sick of the sight of them.",
     ((14, 68, '==', 7, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_Rats_01', 0x23, "Giant rats in the camp. You could hear them before you saw them.",
     ((14, 68, '==', 8, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_MoleRats_01', 0x23, "Mole rats came up on us. Watch where you put your feet.",
     ((14, 68, '==', 9, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_Mantises_01', 0x23, "Mantises got at us. I don't walk through the tall grass anymore.",
     ((14, 68, '==', 10, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_Scorpions_01', 0x23, "Bark scorpions. I shake my boots out every morning now.",
     ((14, 68, '==', 11, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_Nightstalkers_01', 0x23, "Nightstalkers were on us before anyone saw them. Keep the lights on.",
     ((14, 68, '==', 12, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Raid_Cazadors_01', 0x23, "Cazadors. If you hear wings, get inside.",
     ((14, 68, '==', 13, 'subject', False), (14, 71, '<', 14, 'subject', False), (77, 0, '<', 35, 'subject', False))),
    ('GREETING', 'NVWS_Greet_FirstDay_01', 0x03, "Just got here. Still figuring out where everything is.",
     ((14, 70, '==', 3, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_FirstDay_02', 0x03, "Heard there was work and a bed here. Hope that's true.",
     ((14, 70, '==', 3, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_FirstDay_03', 0x23, "New face, I know. I'll pull my weight, I promise.",
     ((14, 70, '==', 3, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_Founder_01', 0x03, "You're the one who started all this. Thank you.",
     ((14, 70, '==', 4, 'subject', False), (77, 0, '<', 25, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Founder_02_S00', 0x03, "Folks say Wolfhorn Ranch wouldn't exist without you. They're right.",
     ((14, 70, '==', 4, 'subject', False), (77, 0, '<', 25, 'subject', False), (73, 'FACTION', '==', 0, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Founder_03', 0x23, "Boss. Good to see you around.",
     ((14, 70, '==', 4, 'subject', False), (77, 0, '<', 25, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Farmer_H0_01', 0x23, "I keep planting and nothing comes up worth eating. Why do I bother?",
     ((14, 66, '==', 1, 'subject', False), (14, 67, '<', 20, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Farmer_H1_01', 0x03, "Soil's thin and water's short. We'll get a harvest, maybe.",
     ((14, 66, '==', 1, 'subject', False), (14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Farmer_H1_02', 0x23, "Back's sore from weeding. Need something, or just looking?",
     ((14, 66, '==', 1, 'subject', False), (14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Farmer_H2_01', 0x03, "Corn's coming in fine this year. Agave too, if the bugs leave it alone.",
     ((14, 66, '==', 1, 'subject', False), (14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Farmer_H2_02', 0x23, "Maize is up and the pump's still running. We'll eat this season.",
     ((14, 66, '==', 1, 'subject', False), (14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Farmer_H3_01_S00', 0x23, "Best harvest I've seen in years. Wolfhorn Ranch won't go hungry.",
     ((14, 66, '==', 1, 'subject', False), (14, 67, '>=', 80, 'subject', False), (73, 'FACTION', '==', 0, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Guard_H0_01', 0x23, "Nobody pays me, nobody thanks me. One day I'll just walk off this post.",
     ((14, 66, '==', 2, 'subject', False), (14, 67, '<', 20, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Guard_H1_01', 0x03, "Quiet so far. Tracks by the fence, though. Nightstalker, I'd guess.",
     ((14, 66, '==', 2, 'subject', False), (14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Guard_H1_02', 0x23, "Keep your eyes open past the fence. I can't watch every direction.",
     ((14, 66, '==', 2, 'subject', False), (14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Guard_H2_01', 0x03, "Saw coyotes on the ridge this morning. Nothing we couldn't handle.",
     ((14, 66, '==', 2, 'subject', False), (14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Guard_H2_02', 0x23, "Post's covered. Go on in.",
     ((14, 66, '==', 2, 'subject', False), (14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Guard_H3_01_S00', 0x23, "Let them come. Wolfhorn Ranch can defend itself now.",
     ((14, 66, '==', 2, 'subject', False), (14, 67, '>=', 80, 'subject', False), (73, 'FACTION', '==', 0, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Merchant_H0_01', 0x23, "Business is dead. Folks here can't spare a cap.",
     ((14, 66, '==', 3, 'subject', False), (14, 67, '<', 20, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Merchant_H1_01', 0x03, "I've got a little stock. Don't expect miracles.",
     ((14, 66, '==', 3, 'subject', False), (14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Merchant_H1_02', 0x23, "Caravans skip us more often than not. Take what you can find.",
     ((14, 66, '==', 3, 'subject', False), (14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Merchant_H2_01', 0x03, "Got some fresh stock in. Have a look.",
     ((14, 66, '==', 3, 'subject', False), (14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Merchant_H2_02', 0x23, "Caps are moving again. That's a good sign for a place like this.",
     ((14, 66, '==', 3, 'subject', False), (14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Merchant_H3_01', 0x23, "Trade's never been better. Tell your friends where to find us.",
     ((14, 66, '==', 3, 'subject', False), (14, 67, '>=', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Doctor_H0_01', 0x23, "Too many sick and not enough supplies. I'm doing what I can.",
     ((14, 66, '==', 4, 'subject', False), (14, 67, '<', 20, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Doctor_H1_01', 0x03, "If you're bleeding, sit down. If you're not, let me work.",
     ((14, 66, '==', 4, 'subject', False), (14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Doctor_H1_02', 0x23, "Running low on stimpaks again. Bring any you can spare.",
     ((14, 66, '==', 4, 'subject', False), (14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Doctor_H2_01', 0x03, "Folks here are healthier than they've been in a while.",
     ((14, 66, '==', 4, 'subject', False), (14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Doctor_H2_02', 0x23, "Need patching up? I've got time today.",
     ((14, 66, '==', 4, 'subject', False), (14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Doctor_H3_01', 0x23, "Haven't lost a patient in weeks. Clean water makes all the difference.",
     ((14, 66, '==', 4, 'subject', False), (14, 67, '>=', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Worker_H0_01', 0x23, "Work all day and nothing stays fixed. What's the point?",
     ((14, 66, '==', 5, 'subject', False), (14, 67, '<', 20, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Worker_H1_01', 0x03, "Plenty to fix around here. Never enough hands.",
     ((14, 66, '==', 5, 'subject', False), (14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Worker_H1_02', 0x23, "Found some scrap out past the road. Not much, but it's something.",
     ((14, 66, '==', 5, 'subject', False), (14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Worker_H2_01', 0x03, "Walls are holding. Took long enough, but they're holding.",
     ((14, 66, '==', 5, 'subject', False), (14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Worker_H2_02', 0x23, "Got the roof patched before the dust storm. Good to see it hold.",
     ((14, 66, '==', 5, 'subject', False), (14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Worker_H3_01', 0x23, "Got my own bed and steady work. I'm staying put this time.",
     ((14, 66, '==', 5, 'subject', False), (14, 67, '>=', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Any_H0_01', 0x03, "This place is falling apart, and nobody seems to care.",
     ((14, 67, '<', 20, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_Any_H0_02', 0x03, "I'm thinking about leaving. Can't say anyone would notice.",
     ((14, 67, '<', 20, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_Any_H0_03', 0x03, "Don't ask me how things are. You won't like the answer.",
     ((14, 67, '<', 20, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_Any_H0_04', 0x23, "We need help. Real help, not promises.",
     ((14, 67, '<', 20, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_Any_H1_01', 0x03, "Getting by. Food's thin, but nobody's starving.",
     ((14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Any_H1_02', 0x03, "Same as yesterday. Work, eat, sleep.",
     ((14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Any_H1_03', 0x03, "Make it quick. I've got chores waiting.",
     ((14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Any_H1_04', 0x23, "Things are holding together. Barely.",
     ((14, 67, '>=', 20, 'subject', False), (14, 67, '<', 50, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Any_H2_01', 0x03, "Things are looking up around here, thanks to you.",
     ((14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Any_H2_02', 0x03, "Not a bad day. Water's clean and nobody's shooting at us.",
     ((14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Any_H2_03', 0x03, "We're doing all right. Better than most places, anyway.",
     ((14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Any_H2_04', 0x23, "Hey there. Anything I can help with?",
     ((14, 67, '>=', 50, 'subject', False), (14, 67, '<', 80, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Any_H3_01_S00', 0x03, "Feels like Wolfhorn Ranch is finally coming together.",
     ((14, 67, '>=', 80, 'subject', False), (73, 'FACTION', '==', 0, 'subject', False))),
    ('GREETING', 'NVWS_Greet_Any_H3_02', 0x03, "People are laughing at supper again. It's good to hear.",
     ((14, 67, '>=', 80, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_Any_H3_03', 0x03, "Whatever you're doing for us, keep doing it.",
     ((14, 67, '>=', 80, 'subject', False),)),
    ('GREETING', 'NVWS_Greet_Any_H3_04', 0x23, "Slept a full night, ate a full meal. Can't complain about a thing.",
     ((14, 67, '>=', 80, 'subject', False),)),
    ('HELLO', 'NVWS_Idle_01', 0x02, "You hear anything from the caravans lately?",
     ((71, 'FACTION', '==', 1, 'target', False),)),
    ('HELLO', 'NVWS_Idle_02', 0x02, "Pass me that wrench when you're done with it.",
     ((14, 66, '==', 5, 'subject', False), (71, 'FACTION', '==', 1, 'target', False))),
    ('HELLO', 'NVWS_Idle_03', 0x02, "Crops look dry. You water the maize today?",
     ((14, 66, '==', 1, 'subject', False), (71, 'FACTION', '==', 1, 'target', False))),
    ('HELLO', 'NVWS_Idle_04', 0x02, "Who left the gate open last night?",
     ((14, 66, '==', 2, 'subject', False), (71, 'FACTION', '==', 1, 'target', False))),
    ('HELLO', 'NVWS_Idle_05', 0x02, "My turn on watch tonight. Wake me if I'm late.",
     ((14, 66, '==', 2, 'subject', False), (71, 'FACTION', '==', 1, 'target', False))),
    ('HELLO', 'NVWS_Idle_06', 0x02, "Corn again for dinner. Third night running.",
     ((71, 'FACTION', '==', 1, 'target', False),)),
    ('HELLO', 'NVWS_Idle_07', 0x02, "Coyotes were at the trash again. Keep your rifle handy.",
     ((71, 'FACTION', '==', 1, 'target', False),)),
    ('HELLO', 'NVWS_Idle_08', 0x02, "You get that generator running yet?",
     ((14, 66, '==', 5, 'subject', False), (71, 'FACTION', '==', 1, 'target', False))),
    ('HELLO', 'NVWS_Idle_09', 0x02, "Don't drink from the old barrel. Use the pump.",
     ((71, 'FACTION', '==', 1, 'target', False),)),
    ('HELLO', 'NVWS_Idle_10', 0x22, "Long day. You eat yet?",
     ((71, 'FACTION', '==', 1, 'target', False),)),
]

# Pinned INFO form ids, low bits (append-only). The engine and voice files know an INFO only by its form id: the plan's
# silent placeholder .ogg files are named after it, and a save refers to it. So an id never moves once given: a new
# row (another settlement's _Sxx variant, a new line) is added here with the next free id, wherever the row sits in
# ROWS, and a row that is removed keeps its entry, so its id is never handed out again. info_ids() gives an unpinned
# row a provisional id after the highest pinned one and says so on stderr; copy that line in here.
INFO_IDS = {
    'NVWS_Greet_AttackLost_01': 0xF301,
    'NVWS_Greet_AttackLost_02': 0xF302,
    'NVWS_Greet_AttackLost_03': 0xF303,
    'NVWS_Greet_AttackWon_01': 0xF304,
    'NVWS_Greet_AttackWon_02': 0xF305,
    'NVWS_Greet_AttackWon_03': 0xF306,
    'NVWS_Greet_NoWater_01': 0xF307,
    'NVWS_Greet_NoWater_02': 0xF308,
    'NVWS_Greet_NoWater_03': 0xF309,
    'NVWS_Greet_NoFood_01': 0xF30A,
    'NVWS_Greet_NoFood_02': 0xF30B,
    'NVWS_Greet_NoFood_03': 0xF30C,
    'NVWS_Greet_NoBed_01': 0xF30D,
    'NVWS_Greet_NoBed_02': 0xF30E,
    'NVWS_Greet_NoBed_03': 0xF30F,
    'NVWS_Greet_Night_01': 0xF310,
    'NVWS_Greet_Night_02': 0xF311,
    'NVWS_Greet_Night_03': 0xF312,
    'NVWS_Greet_FirstDay_01': 0xF313,
    'NVWS_Greet_FirstDay_02': 0xF314,
    'NVWS_Greet_FirstDay_03': 0xF315,
    'NVWS_Greet_Founder_01': 0xF316,
    'NVWS_Greet_Founder_02_S00': 0xF317,
    'NVWS_Greet_Founder_03': 0xF318,
    'NVWS_Greet_Farmer_H0_01': 0xF319,
    'NVWS_Greet_Farmer_H1_01': 0xF31A,
    'NVWS_Greet_Farmer_H1_02': 0xF31B,
    'NVWS_Greet_Farmer_H2_01': 0xF31C,
    'NVWS_Greet_Farmer_H2_02': 0xF31D,
    'NVWS_Greet_Farmer_H3_01_S00': 0xF31E,
    'NVWS_Greet_Guard_H0_01': 0xF31F,
    'NVWS_Greet_Guard_H1_01': 0xF320,
    'NVWS_Greet_Guard_H1_02': 0xF321,
    'NVWS_Greet_Guard_H2_01': 0xF322,
    'NVWS_Greet_Guard_H2_02': 0xF323,
    'NVWS_Greet_Guard_H3_01_S00': 0xF324,
    'NVWS_Greet_Merchant_H0_01': 0xF325,
    'NVWS_Greet_Merchant_H1_01': 0xF326,
    'NVWS_Greet_Merchant_H1_02': 0xF327,
    'NVWS_Greet_Merchant_H2_01': 0xF328,
    'NVWS_Greet_Merchant_H2_02': 0xF329,
    'NVWS_Greet_Merchant_H3_01': 0xF32A,
    'NVWS_Greet_Doctor_H0_01': 0xF32B,
    'NVWS_Greet_Doctor_H1_01': 0xF32C,
    'NVWS_Greet_Doctor_H1_02': 0xF32D,
    'NVWS_Greet_Doctor_H2_01': 0xF32E,
    'NVWS_Greet_Doctor_H2_02': 0xF32F,
    'NVWS_Greet_Doctor_H3_01': 0xF330,
    'NVWS_Greet_Worker_H0_01': 0xF331,
    'NVWS_Greet_Worker_H1_01': 0xF332,
    'NVWS_Greet_Worker_H1_02': 0xF333,
    'NVWS_Greet_Worker_H2_01': 0xF334,
    'NVWS_Greet_Worker_H2_02': 0xF335,
    'NVWS_Greet_Worker_H3_01': 0xF336,
    'NVWS_Greet_Any_H0_01': 0xF337,
    'NVWS_Greet_Any_H0_02': 0xF338,
    'NVWS_Greet_Any_H0_03': 0xF339,
    'NVWS_Greet_Any_H0_04': 0xF33A,
    'NVWS_Greet_Any_H1_01': 0xF33B,
    'NVWS_Greet_Any_H1_02': 0xF33C,
    'NVWS_Greet_Any_H1_03': 0xF33D,
    'NVWS_Greet_Any_H1_04': 0xF33E,
    'NVWS_Greet_Any_H2_01': 0xF33F,
    'NVWS_Greet_Any_H2_02': 0xF340,
    'NVWS_Greet_Any_H2_03': 0xF341,
    'NVWS_Greet_Any_H2_04': 0xF342,
    'NVWS_Greet_Any_H3_01_S00': 0xF343,
    'NVWS_Greet_Any_H3_02': 0xF344,
    'NVWS_Greet_Any_H3_03': 0xF345,
    'NVWS_Greet_Any_H3_04': 0xF346,
    'NVWS_Idle_01': 0xF347,
    'NVWS_Idle_02': 0xF348,
    'NVWS_Idle_03': 0xF349,
    'NVWS_Idle_04': 0xF34A,
    'NVWS_Idle_05': 0xF34B,
    'NVWS_Idle_06': 0xF34C,
    'NVWS_Idle_07': 0xF34D,
    'NVWS_Idle_08': 0xF34E,
    'NVWS_Idle_09': 0xF34F,
    'NVWS_Idle_10': 0xF350,
    # 19_greetings: the named lines of the other settlements, in clutter.txt's order when they were pinned
    'NVWS_Greet_Farmer_H3_01_drivein': 0xF351,
    'NVWS_Greet_Guard_H3_01_drivein': 0xF352,
    'NVWS_Greet_Any_H3_01_drivein': 0xF353,
    'NVWS_Greet_Farmer_H3_01_campground': 0xF354,
    'NVWS_Greet_Guard_H3_01_campground': 0xF355,
    'NVWS_Greet_Any_H3_01_campground': 0xF356,
    'NVWS_Greet_Farmer_H3_01_farmstead': 0xF357,
    'NVWS_Greet_Guard_H3_01_farmstead': 0xF358,
    'NVWS_Greet_Any_H3_01_farmstead': 0xF359,
    'NVWS_Greet_Farmer_H3_01_horowitz': 0xF35A,
    'NVWS_Greet_Guard_H3_01_horowitz': 0xF35B,
    'NVWS_Greet_Any_H3_01_horowitz': 0xF35C,
    'NVWS_Greet_Farmer_H3_01_poseidon': 0xF35D,
    'NVWS_Greet_Guard_H3_01_poseidon': 0xF35E,
    'NVWS_Greet_Any_H3_01_poseidon': 0xF35F,
    'NVWS_Greet_Farmer_H3_01_moleratranch': 0xF360,
    'NVWS_Greet_Guard_H3_01_moleratranch': 0xF361,
    'NVWS_Greet_Any_H3_01_moleratranch': 0xF362,
    'NVWS_Greet_Farmer_H3_01_junction15': 0xF363,
    'NVWS_Greet_Guard_H3_01_junction15': 0xF364,
    'NVWS_Greet_Any_H3_01_junction15': 0xF365,
    'NVWS_Greet_Farmer_H3_01_mojavedrivein': 0xF366,
    'NVWS_Greet_Guard_H3_01_mojavedrivein': 0xF367,
    'NVWS_Greet_Any_H3_01_mojavedrivein': 0xF368,
    'NVWS_Greet_Farmer_H3_01_railyard': 0xF369,
    'NVWS_Greet_Guard_H3_01_railyard': 0xF36A,
    'NVWS_Greet_Any_H3_01_railyard': 0xF36B,
    'NVWS_Greet_Farmer_H3_01_springmt': 0xF36C,
    'NVWS_Greet_Guard_H3_01_springmt': 0xF36D,
    'NVWS_Greet_Any_H3_01_springmt': 0xF36E,
    'NVWS_Greet_Farmer_H3_01_eastpump': 0xF36F,
    'NVWS_Greet_Guard_H3_01_eastpump': 0xF370,
    'NVWS_Greet_Any_H3_01_eastpump': 0xF371,
    # 24 Dec: the last raid by who came
    'NVWS_Greet_Raid_Gang_01': 0xF372,
    'NVWS_Greet_Raid_Fiends_01': 0xF373,
    'NVWS_Greet_Raid_Mutants_01': 0xF374,
    'NVWS_Greet_Raid_Ghouls_01': 0xF375,
    'NVWS_Greet_Raid_Deathclaws_01': 0xF376,
    'NVWS_Greet_Raid_Coyotes_01': 0xF377,
    'NVWS_Greet_Raid_Geckos_01': 0xF378,
    'NVWS_Greet_Raid_Rats_01': 0xF379,
    'NVWS_Greet_Raid_MoleRats_01': 0xF37A,
    'NVWS_Greet_Raid_Mantises_01': 0xF37B,
    'NVWS_Greet_Raid_Scorpions_01': 0xF37C,
    'NVWS_Greet_Raid_Nightstalkers_01': 0xF37D,
    'NVWS_Greet_Raid_Cazadors_01': 0xF37E,
}


def ctda(fn, param, op, value, run_on="subject", orf=False, mod_index=1):
    if param == "FACTION":
        param = (mod_index << 24) | FACTION
    ty = (OPS[op] << 5) | (0x01 if orf else 0)
    return struct.pack("<B3xfIIIII", ty, float(value), fn, param, 0, RUN_ON[run_on], 0)


def record(rtype, form_id, body, flags=0, vc=0):
    return rtype.encode() + struct.pack("<IIIIHH", len(body), flags, form_id, vc, 15, 0) + body  # form version 15


def quest_record(mod_index):
    body = esp.pack_subs([("EDID", esp.zstr(QUEST_EDID)), ("FULL", esp.zstr(QUEST_NAME)),
                          ("DATA", struct.pack("<BB2xf", QUEST_FLAGS, QUEST_PRIORITY, 0.0)),
                          ("CTDA", ctda(71, "FACTION", "==", 1, mod_index=mod_index))])
    return record("QUST", (mod_index << 24) | BASE, body)


def info_record(row, data_type, form_id, prev_id, mod_index):
    _, _, flags, text, conds = row
    subs = [("DATA", bytes([data_type, 0, flags, 0])),
            ("QSTI", struct.pack("<I", (mod_index << 24) | BASE)),
            ("PNAM", struct.pack("<I", prev_id)),
            ("TRDT", TRDT), ("NAM1", esp.zstr(text)), ("NAM2", b"\0"), ("NAM3", b"\0")]
    subs += [("CTDA", ctda(*c, mod_index=mod_index)) for c in conds]
    subs += [("SCHR", EMPTY_SCHR), ("NEXT", b""), ("SCHR", EMPTY_SCHR)]
    return record("INFO", form_id, esp.pack_subs(subs))


def dial_override(esm, form_id, quest):
    """FalloutNV.esm's DIAL with our quest added at the end of its QSTI/INFC/INFX block."""
    h, d = esp.find_record(esm, "DIAL", form_id)
    subs = esp.subrecords(d)
    if subs[0][0] != "EDID":
        raise ValueError("DIAL %08X does not start with EDID" % form_id)
    end = 1
    while end < len(subs) and subs[end][0] in ("QSTI", "INFC", "INFX"):
        end += 1
    if struct.pack("<I", quest) not in [v for t, v in subs if t == "QSTI"]:
        subs.insert(end, ("QSTI", struct.pack("<I", quest)))
    flags, _, vc = struct.unpack_from("<III", h, 8)
    return record("DIAL", form_id, esp.pack_subs(subs), flags & ~esp.COMPRESSED, vc)


def children_group(dial_id, recs):
    g = b"".join(recs)
    return b"GRUP" + struct.pack("<IIiHHHH", 24 + len(g), dial_id, 7, 0, 0, 0, 0) + g


def info_ids(rows=None, pinned=None, warn=True):
    """{key: form id low bits} for every row: its INFO_IDS entry, or, for a row not in the table yet, the next id after
    the highest pinned one (so a pinned id whose row is gone stays reserved), with a line on stderr to pin it."""
    rows = ROWS if rows is None else rows
    pinned = INFO_IDS if pinned is None else pinned
    if len(set(pinned.values())) != len(pinned):
        raise ValueError("INFO_IDS gives one id to two keys")
    if any(not BASE < v < RANGE[1] for v in pinned.values()):
        raise ValueError("an INFO_IDS id outside %04X..%04X" % (BASE + 1, RANGE[1] - 1))
    keys = [row[1] for row in rows]
    if len(set(keys)) != len(keys):
        raise ValueError("two rows with one key")
    ids, nxt = {}, max(pinned.values(), default=BASE) + 1
    for k in keys:
        if k in pinned:
            ids[k] = pinned[k]
        else:
            ids[k] = nxt
            if warn:
                print("greeting_esp: %s has no pinned id; add    %r: 0x%04X,    to INFO_IDS" % (k, k, nxt),
                      file=sys.stderr)
            nxt += 1
    if max(ids.values(), default=BASE) >= RANGE[1]:
        raise ValueError("INFO ids run past %04X" % (RANGE[1] - 1))
    return ids


# ws_settlements.inc Load's sscanf(line, "@settlement %63s %x %n") >= 2: an id, then a hex marker (sign and 0x allowed,
# read up to the first non-hex character); the name is whatever follows, possibly nothing (the line still counts:
# review19 N1). Ids are short (the plugin reads 63 characters).
SETTLEMENT_LINE = re.compile(r"@settlement\s*(\S+)\s+[+-]?(?:0[xX])?[0-9A-Fa-f]+\s*")


def settlements(data):
    """[(index, id, name)] of Data\\NVWorkshop\\clutter.txt's @settlement lines, as ws_settlements.inc Load reads them
    (index = place among the @settlement lines the plugin counts; name = the rest of the line, may be empty); None
    without the file."""
    p = Path(data) / "NVWorkshop" / "clutter.txt"
    if not p.exists():
        return None
    out = []
    for line in p.read_text(encoding="cp1252", errors="surrogateescape").splitlines():
        m = SETTLEMENT_LINE.match(line)
        if m:
            out.append((len(out), m.group(1), line[m.end():].rstrip(" \r\n")))
    return out


def rows_for(sites):
    """ROWS with the named lines of every settlement in sites but Wolfhorn, each just before its _S00 row; the _S00
    rows' rank is Wolfhorn's index (0 when the table has no Wolfhorn, as the plugin's WolfSite). A settlement with no
    name gets no named lines (it keeps its index, so the later ones keep theirs: review19 N1)."""
    sites = sites or []
    wolf = next((i for i, sid, _ in sites if sid == WOLFHORN), 0)

    def ranked(conds, rank):
        return tuple((fn, p1, op, rank, ro, orf) if (fn, p1) == (73, "FACTION") else (fn, p1, op, v, ro, orf)
                     for fn, p1, op, v, ro, orf in conds)

    out = []
    for topic, key, flags, text, conds in ROWS:
        src = key[:-4] if key.endswith("_S00") else None
        if src in TEMPLATES:
            for i, sid, name in sites:
                if sid != WOLFHORN and name:
                    out.append((topic, "%s_%s" % (src, sid), flags & ~0x20,
                                TEMPLATES[src].replace("{settlement}", name), ranked(conds, i)))
        out.append((topic, key, flags, text, ranked(conds, wolf) if src else conds))
    return out


def records(esm, mod_index=1, sites=None):
    """[(type, bytes)] for esp.plugin: the QUST, then each DIAL override with its Topic Children group attached. sites:
    settlements(DATA), for the named lines."""
    quest = (mod_index << 24) | BASE
    out = [("QUST", quest_record(mod_index))]
    rows = rows_for(sites)
    ids = info_ids(rows)
    for name, dial_id, data_type in TOPICS:
        recs, prev = [], 0
        for row in rows:
            if row[0] != name:
                continue
            fid = (mod_index << 24) | ids[row[1]]
            recs.append(info_record(row, data_type, fid, prev, mod_index))
            prev = fid
        out.append(("DIAL", dial_override(esm, dial_id, quest) + children_group(dial_id, recs)))
    return out


def read_plugin(b):
    """(type, bytes) of every entry of the plugin's top-level groups. A GRUP inside one (a DIAL's Topic Children) stays
    attached to the record before it, so esp.plugin writes it back in place."""
    (n,) = struct.unpack_from("<I", b, 4)
    o, out = 24 + n, []
    while o < len(b):
        size = struct.unpack_from("<I", b, o + 4)[0]
        t = b[o + 8:o + 12].decode("latin1")
        r, end = o + 24, o + size
        while r < end:
            rs = struct.unpack_from("<I", b, r + 4)[0]
            if b[r:r + 4] == b"GRUP" and r == o + 24:  # a CELL block group (devices_esp.py): an entry of its own
                out.append((t, b[r:r + rs]))
                r += rs
                continue
            if b[r:r + 4] == b"GRUP":
                if not out:
                    raise ValueError("a group with no record before it")
                out[-1] = (out[-1][0], out[-1][1] + b[r:r + rs])
                r += rs
                continue
            out.append((t, b[r:r + 24 + rs]))
            r += 24 + rs
        o += size
    return out


def ours(r):
    """Our QUST/INFO range, or our override of GREETING/HELLO (with its children group)."""
    fid = struct.unpack_from("<I", r, 12)[0]
    if r[:4] == b"DIAL":
        return fid in [d for _, d, _ in TOPICS]
    return RANGE[0] <= (fid & 0xFFFFFF) < RANGE[1]


def main():
    data = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    p = data / "NVWorkshop.esp"
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    recs = read_plugin(p.read_bytes()) if p.exists() else []
    mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)
    kept = [(t, r) for t, r in recs if not ours(r)]
    sites = settlements(data)
    if sites is None:
        print("greeting_esp: no %s: Wolfhorn's lines only" % (data / "NVWorkshop" / "clutter.txt"))
    new = records(esm, mod_index, sites)
    p.write_bytes(esp.plugin(kept + new, author="NV Workshop"))
    rows = rows_for(sites)
    ids = info_ids(rows, warn=False).values()
    others = sum(1 for _, sid, _ in sites or [] if sid != WOLFHORN)
    print("greeting_esp: %s: %d records kept, %d of ours (%s QUST %06X, GREETING and HELLO overrides, %d INFOs "
          "%06X..%06X, %d named for %d other settlements)" % (p, len(kept), len(new), QUEST_EDID, BASE, len(ids),
                                                              min(ids), max(ids), len(rows) - len(ROWS), others))


if __name__ == "__main__":
    main()
