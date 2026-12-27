// ws_supply.inc: Supply lines and provisioners (phase 3, PHASE3.md section 2).
//
// Included into nvworkshop.cpp's anonymous namespace after ws_trade.inc (its dialogs, and the declarations of this
// file's functions it calls). One feature per file: this feature's code, state, verbs (prefix ws_supply) and values.
//
// How it works:
// - A supply line: a settler (F4's AssignCaravanActorPUBLIC, wp 983) leaves its work and its bed and walks between its
//   home settlement and another owned one, back and forth, for good (F4's caravan package). The two are linked while
//   the line has a living provisioner (F4's AddLinkedLocation with WorkshopCaravanKeyword).
// - Where it walks: from one settlement's map marker to the other's (the @settlement line's marker: New Vegas's own
//   persistent MapMarker refs, on the ground the player fast-travels to, so on New Vegas's own navmesh). The package is
//   New Vegas's DefaultTravelToLinkedPackage64 (0017BA1E) with the linked ref (JIP SetLinkedRef) at the marker it is
//   walking to; within kArrive of it the leg flips. Loaded, the high process paths on the cells' navmesh.
// - Unloaded (no 3D): New Vegas's low process was meant to move it (VirtualActorPathHandler, 0x009ea8a0, PHASE3.md
//   2.2), but in the lab it did not: a provisioner out of the loaded cells stood still for minutes (10 Dec). "No Low
//   Level Processing" (ACBS 0x200) is off on every settler since phase 2's walk_unload lane (settlers_esp.py, lane
//   13); this file leaves it as it is (it used to clear it per provisioner and set it back on stop, which undid the
//   lane). The lanes' review found why clearing it on a live actor did nothing: the low-process lists read the
//   actor's own byte at +0x87, copied from the base only at creation or a load. APPROX(unloaded-walk): this file moves it instead, along the
//   straight line to the marker, kUnloadedSpeed units per game second (a walk at the default timescale 30: about 100
//   units a real second, as measured loaded; a wait or a sleep moves it as far as the game time passed), by MoveTo the
//   marker with an offset (so its cell follows), at the height interpolated between the two markers plus kDropHeight
//   (it falls to the ground when its cell loads). No path: F4's unloaded caravans don't path either. The step itself
//   is provwalk::VirtualStep (Fixes::virtualLeg) at kWalk.walkPerHour = 100/30 units per game second; this file does
//   the MoveTo. provwalk's kMoveTo (stallRescue: an unloaded leg far overdue) is the same MoveTo onto the marker.
// - The settlers module's own AI (packages, the stray and below checks, the player-link undo) would pull a provisioner
//   home: settlers::g_aiOwnedBy (phase 2's hook) is OwnsAI, so UpdateAI returns at once and its Tick skips the
//   settler, for as long as it has a line, and after a load from PreLoadGame until the record's lines are back
//   (g_loaded; IsProvisioner, a line alone, let the settlers module re-package a restored provisioner in between).
//   Provisioners stay in settlers::g_settlers (their base, their record, counted in their home settlement's
//   population, as F4's) and keep their bed. Back the other way, settlers::g_aiRelease is ReleaseAI: a job given to a
//   provisioner (settlers::Assign, the dialog's "Work at a store") or a dismiss ends its line first, as F4's
//   AssignActorToObject -> UnassignActor (wp 879, 1291-1306); every hand-back clears the settlers module's last target
//   (settlers::Release), so its next UpdateAI sends a package.
// - The travel package is sent again when its linked ref isn't the marker this file linked (another feature
//   re-packaged it: counted in g_retakes, 0 expected), or when the provisioner has not moved kStuckMove units in kStuck
//   ms; stuck a second time running, it is first moved kNudge
//   units toward where it walks, on the ground. APPROX(unstick): one sent from inside Wolfhorn Ranch's fenced yard
//   stood against the fence for minutes (10 Dec).
// - The network and the legs come from the lanes' headers (supply wiring, 10 Dec): lanes/port/supply_math.h keeps
//   the links (a pair held once, linked = everything reachable, so a chain A-B-C links A and C), the provisioners and
//   the linked population, with supply::Fixes::Recommended() (workshop ID 0 counts, each linked settlement's own
//   population damage, a pair stays linked while any provisioner on it serves, the transfer asks until the need is
//   met); lanes/port/provisioner_walk.h keeps each provisioner's leg (where it walks, the flip within flipDist, the
//   wait at each end, wounded goes home, the overdue rescue, and the unloaded virtual leg below), with
//   provwalk::Fixes::Recommended(). Line k of g_lines is network slot k and walker k: both tables are rebuilt from
//   the lines (Rebuild) whenever a line starts or ends, so slots never run out; with linkWhileAnyServes on, a rebuilt
//   network holds exactly the links the old one did.
// - What a link shares: population for vendor income (F4's GetLinkedPopulation, wp 1770, transitive; the daily update
//   takes each linked site's own population damage, ownLinkedDamage, while the page's figure takes none), and food and
//   water: the daily update's transfer (TransferResourcesFromLinkedWorkshops, wp 1791-1810; supply_math.h
//   TakeFromLinked) moves real items from the linked crates into the asking site's (ws_stores.inc Out, since
//   stores_real); a site with no crate gives and takes nothing. Components
//   too (24 Dec): a build, a repair or a craft draws on every linked workbench (ws_stock.inc, ws_items.inc), Network(i)'s
//   settlements in supply_math.h's order, i first.
// - Lost: a dead or deleted provisioner ends its line (HUD message), as F4's caravan alias loses its actor.
// - A provisioner given a new destination keeps its slot, home and wound (provwalk::Reassign); one whose 3D loads
//   while wounded is healed first (provwalk::OnLoaded, F4's OnLoad). No population damage yet, so no -1 to apply.
// - Saving: <save>.nvws ("supply") next to the save: a line per provisioner (settler, from, to, leg, trips, its base's old
//   flags, then the leg's start in game hours and wounded 0/1). A build before the wiring reads the first six fields and
//   ignores the rest; this one reads a six-field line with the leg starting at the load. After a load each
//   provisioner's package is given again.
// - The pack brahmin (F4's CaravanActorBrahminCheck, wp 1661-1685): see PackCheck.
namespace supply
{
const DWORD kStuck = 30000;
const float kStuckMove = 150.f;
const float kNudge = 400.f;
const float kUnloadedSpeed = 100.f / 30.f;  // units per game second
const float kDropHeight = 150.f;
const float kArrive = 600.f;               // the package's own radius is 64; the marker can stand on a rock (flipDist)
const UInt32 kPkgTravel = 0x0017BA1E;      // DefaultTravelToLinkedPackage64
const UInt32 kFlagNoLowLevel = 0x200;      // ACBS "No Low Level Processing"
inline UInt32& BaseFlags(void* base) { return *(UInt32*)((char*)base + 0x34); }  // TESActorBaseData (+0x30) flags

// The ground at (x, y), from 2,000 over refZ down, through actors' bodies. The player's ray (Raycast) ignores only the
// player's own collision, so it stops on any other actor standing there: a settler on open ground at Goodsprings read
// "ground 6493 (z -129)" at z 6364, the top of its own body (in the lab, 10 Dec), and GroundAtSkip's bounds test can't skip it
// (an NPC_ base has no snapshot bounds). A hit on the biped, dead-biped or character-controller layer (8, 29, 30) is
// passed: the ray goes on from just under it (32 lower when it hit at its own start, i.e. inside a body). The ray still
// starts over the actor, so one under the terrain reads below the ground (the point of the check). As GroundAt: a ground
// hit (layer 17) within 16 over the land height takes the land height. skipped, skipLayer: the bodies passed and the
// last one's layer; groundLayer: what it stopped on (tests).
// snapLand (31): whether TES's land height may be asked, for the snap and for 30's fallback after passing bodies.
// False from callers whose spot can be at the loaded area's edge (review25 R1: the call faulted on cells away from the
// player, 9898eedce37), and never in an interior (review25 addendum 30.3: no land there, and ws_supply_who has no
// world check), so both land-height calls below are behind `land`.
// kGroundRays: each body costs about five rays (its top, then 32-unit steps from inside it), so 16 ran out among
// several settlers at Wolfhorn's guard post ("ground -", the builder's first lab round on the ten, 10 Dec); 64 passes
// a dozen.
const int kGroundRays = 64;
bool GroundThroughActors(float x, float y, float refZ, float* zOut, int* skipped = nullptr, int* skipLayer = nullptr,
                         int* groundLayer = nullptr, bool snapLand = true)
{
    void* pw = nullptr;
    const bool land = snapLand && settle::CellOf(Player(), &pw) == nvws::benches::kCellExterior;
    void* pl = Player();
    float from[3] = {x, y, refZ + 2000.f}, to[3] = {x, y, refZ - 4000.f}, hit[3] = {0.f, 0.f, 0.f};
    int n = 0;
    for (int i = 0; i < kGroundRays; ++i)
    {
        int layer = -1;
        if (!Raycast(pl, from, to, hit, &layer))
            break;
        if (nvws::daily::IsBodyLayer(layer))
        {
            ++n;
            if (skipLayer)
                *skipLayer = layer;
            from[2] = hit[2] > from[2] - 1.f ? from[2] - 32.f : hit[2] - 4.f;
            if (from[2] <= to[2])
                break;
            continue;
        }
        float z = hit[2], landZ = 0.f;
        void* tes = *(void**)0x011DEA10;
        const bool got = land && layer == nvws::daily::kLayerLand && tes &&
                         ((bool(__thiscall*)(void*, const float*, float*))0x004572e0)(tes, hit, &landZ);
        if (nvws::daily::SnapToLand(layer, got, z, landZ))
            z = landZ;
        *zOut = z;
        if (skipped)
            *skipped = n;
        if (groundLayer)
            *groundLayer = layer;
        return true;
    }
    // a miss after passing bodies: the last 32-unit step from inside a body went under the terrain (the heightfield isn't
    // hit from below: "- (6 bodies passed, layer 8)" at Wolfhorn's guard post, the lab 10 Dec). The land height at (x, y)
    // is then the ground, when it is above where the ray ended and below where it first started (31, review25 30.1:
    // the land is above the restart point the last step overshot, not below it).
    if (skipped)
        *skipped = n;
    float landZ = 0.f;
    void* tes = *(void**)0x011DEA10;
    float at[3] = {x, y, from[2]};
    if (n && land && tes && ((bool(__thiscall*)(void*, const float*, float*))0x004572e0)(tes, at, &landZ) &&
        landZ > to[2] && landZ < refZ + 2000.f)
    {
        *zOut = landZ;
        if (groundLayer)
            *groundLayer = 17;
        return true;
    }
    return false;
}

namespace net = ::nvws::supply;  // the lanes' network (supply_math.h)
namespace pw = ::nvws::provwalk;  // the lanes' legs (provisioner_walk.h)

pw::Config WalkConfig()
{
    pw::Config c;
    c.flipDist = kArrive;
    c.walkPerHour = kUnloadedSpeed * 3600.f;  // measured loaded (above), replacing the header's APPROX(walk-speed)
    return c;
}

struct Line  // line k is network slot k and walker k (Rebuild)
{
    UInt32 settler = 0;
    int from = -1, to = -1;
    int trips = 0;
    UInt32 oldFlags = 0;  // the record keeps it (its format); nothing reads it since LowProcessing went (review8 F2)
    // the walker's state, copied back after every provwalk call (SyncBack) so Rebuild and the record keep it
    int leg = 0;  // pw::kLegOut: walking to `to`, pw::kLegBack: back to `from`
    float legStart = 0.f;  // game hours; later than now: waiting at an end
    bool hasLegStart = false, wounded = false;
    int sent = -1;
    DWORD legAt = 0;
    UInt32 link = 0;  // the marker Issue linked it to (0: none yet, or a hold with no bench)
    int loggedLeg = -1;
    float lastX = 0, lastY = 0;
    DWORD movedAt = 0;
    int stuckN = 0;
    float lastHours = -1.f;  // game hours at the last unloaded step
    bool had3D = false;
    UInt32 pack = 0;  // its pack brahmin (PackCheck); 0: none. Not in the record: found again by its link (PackFind)
    bool packWalled = false;  // 31: KeepUp found walls all round last tick (logged once a stretch); not in the record
};
std::vector<Line> g_lines;
std::vector<Line> g_loaded;
bool g_afterLoad = false, g_packFindDue = false;
int g_lost = 0, g_nudges = 0, g_steps = 0, g_rescues = 0, g_retakes = 0, g_legGround = 0;
net::Network g_net;
pw::Walkers g_ws;

float NowHours() { return settlers::DaysPassed() * 24.f; }
int Count()
{
    int n = (int)settle::All().size();
    return n < net::kMaxSettlements ? n : net::kMaxSettlements;
}
// for ws_daily.inc's daily update (declared there): the network, and the settler in a network slot
const net::Network& Net() { return g_net; }
UInt32 SlotSettler(int slot) { return slot >= 0 && slot < (int)g_lines.size() ? g_lines[slot].settler : 0; }

void SyncBack(size_t k)
{
    if (k >= g_lines.size() || (int)k >= g_net.provisioners)
        return;
    Line& l = g_lines[k];
    const pw::Walker& w = g_ws.w[k];
    l.leg = w.leg, l.legStart = w.legStart, l.hasLegStart = true, l.sent = w.sent, l.wounded = g_net.p[k].wounded;
}

// ---------------------------------------------------------------------------------------------------
// The pack brahmin (F4's CaravanActorBrahminCheck, wp 1661-1685; pack_brahmin design, the lead's rulings 10 Dec)
//
// - F4: a provisioner on a line and not wounded gets a CaravanBrahmin when the check runs with "should" (PlaceAtMe at
//   the provisioner, SetActorRefOwner to it, linked to it with WorkshopLinkFollow); otherwise its brahmin is deleted.
//   A dead brahmin is dropped first, so the next check places a new one. It runs on the provisioner's OnLoad (npc 324),
//   on its wound and heal (npc 141 through TurnOnCaravanActor, wp 1651) and on its unassign (wp 2122: out of the
//   aliases first, so the check deletes). Assigning a line places none: the next OnLoad does.
// - Here: Start (true, at once: the lead's ruling; it looks the same), Wound (healed: true, wounded: false), provwalk's
//   OnLoaded step (true), Stop and a line Rebuild drops (false: deleted). An unassign and a death both go through Stop.
// - The base: NVWS_PackBrahmin (settlers_esp.py PACK_BRAHMIN, CREA 0xF2E3): CrBrahmin with the packs, one package,
//   DefaultFollowLinkedClose, so it follows the ref it's linked to (JIP SetLinkedRef: the provisioner; the link is
//   saved with the ref). Persistent from its PlaceAtMe on. APPROX(pack-owner): no owner; F4's SetActorRefOwner changes
//   nothing a New Vegas creature ref does here.
// - Not a settlement's brahmin: ws_brahmin.inc's lists hold NVWS_Brahmin refs only, so it adds no food or fertilizer
//   (F4: not a workshop actor, no rating). Not a settler: the settler sweeps match settler bases.
// - After a load: not in the record; PackFind gives each line the live NVWS_PackBrahmin ref linked to its provisioner,
//   and deletes one linked to nobody on a line.
// - New Vegas carries no follower but the player's across cells, and an unloaded provisioner is moved by MoveTo here
//   (APPROX(unloaded-walk)), which leaves its brahmin behind: while the provisioner is loaded and the brahmin more than
//   kPackFar from it, the brahmin is moved kPackBehind behind it (Tick, PackKeepUp).
const UInt32 kOwnPack = 0xFE00F2E3;  // NVWS_PackBrahmin (settlers_esp.py PACK_BRAHMIN)
const UInt8 kFormTypeCreatureBase = 0x2B;  // TESCreature (CREA); its refs are kFormType_Creature (ACRE, 0x3C)
const float kPackBehind = nvws::pack::kBehind;  // the decisions are ws_pack_map.h's (lanes/port/pack_test.cpp)
const float kPackFar = nvws::pack::kFar;
int g_packs = 0, g_packMoves = 0, g_packFailed = 0, g_packWalled = 0;  // tests (31: KeepUp's skips, walls all round)

inline UInt32 PackBase() { return ModID(kOwnPack); }
bool IsPack(void* r)  // ForEachPack's forms are any type: a creature ref first (20)
{
    return r && FormType(r) == kFormType_Creature && BaseForm(r) && FormID(BaseForm(r)) == PackBase();
}
bool PackAlive(void* b) { return IsPack(b) && !build::IsGone(b) && !settlers::IsDead(b); }

// the brahmin's spot beside provisioner a: each spot's ground ray (behind it, then its right and left), in order,
// stopping at the first ground; nvws::pack::ChooseSpot picks (PackPlace's rule since 13, PackKeepUp's since 28). The
// rays ask no land height (31): a rock mesh's top within kSpotRise is ground for the spot either way, and the snap
// moved z by under 16 before the 10-unit lift.
nvws::pack::Spot PackSpot(void* a)
{
    const float* p = RefPos(a);
    nvws::pack::XY spots[3];
    nvws::pack::Spots(p[0], p[1], RefRot(a)[2], spots);
    using nvws::daily::SpotRay;
    std::vector<SpotRay> rays;
    float gz = 0.f;
    for (const nvws::pack::XY& s : spots)
    {
        // 31 (review25 R1): no land height (snapLand false): KeepUp's provisioner can stand at the loaded area's edge
        const bool hit = GroundAt(Player(), s.x, s.y, p[2], &gz, nullptr, nullptr, false);
        rays.push_back(!hit                                      ? SpotRay::kMiss
                       : fabsf(gz - p[2]) <= brahmin::kSpotRise ? SpotRay::kGround
                                                                : SpotRay::kFar);
        if (rays.back() == SpotRay::kGround)
            break;
    }
    return nvws::pack::ChooseSpot(p[0], p[1], p[2], spots, rays, gz);
}

// placed beside provisioner a: behind it, else to either side, on the ground near its height (11's spot rule,
// nvws::daily::PickSpot: no ray hit, the cell isn't loaded, so behind it at its height; only far hits, its own spot)
UInt32 PackPlace(void* a)
{
    void* pb = LookupForm(PackBase());
    if (!pb || FormType(pb) != kFormTypeCreatureBase)  // an older esp's other record at 0xF2E3 too (23, R5)
    {
        ++g_packFailed;
        static bool s_told = false;
        if (!s_told)
            s_told = true, Log("supply: no pack brahmin: NVWorkshop.esp has no CREA 0xF2E3 (%s; tools/settlers_esp.py)",
                               pb ? "another record there" : "none");
        return 0;
    }
    const nvws::pack::Spot sp = PackSpot(a);
    void* b = settlers::PlaceAt(PackBase(), kFormType_Creature, sp.x, sp.y, sp.z + 10.f);
    if (!b)
    {
        ++g_packFailed;
        Log("supply: PlaceAtMe %08X made no pack brahmin", PackBase());
        return 0;
    }
    settlers::SetRefPersists(b, true);  // right after PlaceAtMe, as the settlers (persistence.md)
    RunCmd(b, "SetLinkedRef %08X", FormID(a));
    RunCmd(b, "EvaluatePackage");
    ++g_packs;
    return FormID(b);
}

// F4's CaravanActorBrahminCheck(l's provisioner, should)
void PackCheck(Line& l, bool should)
{
    void* b = RefByID(l.pack);  // a reference still (20)
    void* a = LookupForm(l.settler);
    // 44b, the second line: a live pack brahmin still linked while its provisioner's id no longer resolves (freed by a
    // removal that went around links::BeforeGone): the link is cleared before anything reads it. Only the link's
    // presence is tested, never what it points at.
    if (nvws::benches::PackLinkLost(IsPack(b) && !build::IsGone(b), b && settlers::LinkedRef(b) != nullptr, a != nullptr))
    {
        RunCmd(b, "SetLinkedRef");
        RunCmd(b, "EvaluatePackage");
        Log("supply: pack brahmin %08X's provisioner %08X no longer resolves: its link cleared", l.pack, l.settler);
    }
    const nvws::pack::PackPlan pl =
        nvws::pack::PlanPack(l.pack != 0, PackAlive(b), should, l.wounded, a && !settlers::IsDead(a));
    if (pl.dropGone)  // wp 1661-1664: a dead (or deleted) one is dropped
    {
        if (IsPack(b) && !build::IsGone(b))
            settlers::Persist(b, false);  // its body may go with a cell reset, as any creature's
        Log("supply: %08X's pack brahmin %08X is gone (dead or deleted)", l.settler, l.pack);
        b = nullptr, l.pack = 0;
    }
    if (pl.act == nvws::pack::kPackPlace)  // wp 1668-1674
    {
        if ((l.pack = PackPlace(a)) != 0)
            Log("supply: %08X gets pack brahmin %08X", l.settler, l.pack);
    }
    else if (pl.act == nvws::pack::kPackLeave)  // wp 1678-1685
    {
        Log("supply: %08X's pack brahmin %08X leaves", l.settler, l.pack);
        build::DeleteRef(b);
        l.pack = 0;
    }
}

// every live NVWS_PackBrahmin ref, by its form id (creature refs: not build::ForEachDynRef's kFormType_Reference)
template <class Fn>
void ForEachPack(Fn&& fn)
{
    refs::Walk(refs::kActor, [&](void* f) {
        if (IsPack(f) && !build::IsGone(f))
            fn(f);
    });
}

Line* LineOf(UInt32 settler);

// after a load (the record's lines back): each line's brahmin is the one linked to its provisioner; one linked to
// nobody on a line (its line wasn't restored, or a second one) is deleted; a dead one only loses its persistence
void PackFind()
{
    std::vector<void*> refs;
    std::vector<nvws::pack::PackRef> st;
    ForEachPack([&](void* f) {
        nvws::pack::PackRef r;
        r.dead = settlers::IsDead(f);
        void* lk = r.dead ? nullptr : settlers::LinkedRef(f);
        Line* l = lk ? LineOf(FormID(lk)) : nullptr;
        r.line = l ? (int)(l - &g_lines[0]) : -1;
        refs.push_back(f), st.push_back(r);
    });
    std::vector<bool> packed(g_lines.size());
    for (size_t k = 0; k < g_lines.size(); ++k)
        packed[k] = g_lines[k].pack != 0;
    const std::vector<nvws::pack::FindAct> act = nvws::pack::FindPacks(st, packed);
    int found = 0, dropped = 0;
    for (size_t i = 0; i < refs.size(); ++i)
    {
        if (act[i] == nvws::pack::kFindUnpersist)
            settlers::Persist(refs[i], false);
        else if (act[i] == nvws::pack::kFindAdopt)
            g_lines[st[i].line].pack = FormID(refs[i]), ++found;
        else
            build::DeleteRef(refs[i]), ++dropped;
    }
    Log("supply: after load %d pack brahmin found, %d without a provisioner deleted", found, dropped);
}

// a loaded provisioner's brahmin more than kPackFar from it (left behind by an unloaded leg): moved behind it
void PackKeepUp(Line& l, void* a)
{
    void* b = RefByID(l.pack);  // a reference still (20)
    if (!PackAlive(b) || !nvws::pack::KeepUp(true, settlers::Dist(a, b)))
        return;
    // 28 (review21's other teleports): PackPlace's spot rays, not a blind spot behind it at its height (on a slope that
    // put the brahmin over or inside the terrain). Its cells are loaded (it is), so the rays see the ground there.
    const float* p = RefPos(a);
    const nvws::pack::Spot sp = PackSpot(a);
    const float d = settlers::Dist(a, b);
    if (!nvws::pack::KeepUpMoves(sp.k))  // 31 (review25 R4): walls all round, not onto the walking provisioner
    {
        ++g_packWalled;
        if (!l.packWalled)
            Log("supply: %08X's pack brahmin %08X was %.0f away: no spot beside it (walls all round), tried again next "
                "tick", l.settler, l.pack, d);
        l.packWalled = true;
        return;
    }
    l.packWalled = false;
    RunCmd(b, "MoveTo %08X %.1f %.1f %.1f", FormID(a), sp.x - p[0], sp.y - p[1], sp.z + 10.f - p[2]);
    ++g_packMoves;
    static const char* const kWhere[] = {"its own spot (walls all round)", "behind it", "to its right", "to its left"};
    Log("supply: %08X's pack brahmin %08X was %.0f away: moved %s, z %.0f%s", l.settler, l.pack, d, kWhere[sp.k + 1],
        sp.z + 10.f, sp.ground ? "" : " (its height: no ground found)");
}


// both tables from the lines, in order. Line k is slot k in both: the lines' Start and the load check every index,
// so Restore shouldn't fail; if one does, that line is dropped and the rebuild starts over, so no later line takes
// its slot (B's review6 R2). Under Recommended the links come back as they were, but for one case: a wounded
// provisioner given a new destination (provwalk::Reassign links that pair, F4 wp 1005) comes back unlinked until it
// heals, as the restore wounds it after the assign (provisioner_walk.h, Restore).
void Rebuild()
{
    for (;;)
    {
        net::InitNetwork(g_net, Count(), net::Fixes::Recommended());
        pw::InitWalkers(g_ws, pw::Fixes::Recommended(), WalkConfig());
        float now = NowHours();
        size_t bad = g_lines.size();
        for (size_t k = 0; k < g_lines.size(); ++k)
        {
            Line& l = g_lines[k];
            pw::ProvRecord r = pw::ProvRecord();
            r.ref = l.settler, r.home = l.from, r.dest = l.to, r.leg = l.leg, r.wounded = l.wounded;
            r.hasLegStart = l.hasLegStart, r.legStart = l.legStart;
            int w = pw::Restore(g_ws, g_net, r, now);
            if (w != (int)k)
            {
                Log("supply: rebuild: line %u (%08X) not restored (%d): dropped", (unsigned)k, l.settler, w);
                bad = k;
                break;
            }
            g_ws.w[w].sent = l.sent;  // what it was pointed at stays, so a rebuild sends no package
            SyncBack(k);
        }
        if (bad == g_lines.size())
            return;
        UInt32 dropped = g_lines[bad].settler;
        PackCheck(g_lines[bad], false);
        g_lines.erase(g_lines.begin() + bad);
        if (settlers::Settler* s = settlers::Find(dropped))
            settlers::Release(*s);  // back to the settlers module, as Stop does (review10 F2)
    }
}

int IndexOf(UInt32 settler)
{
    for (size_t k = 0; k < g_lines.size(); ++k)
        if (g_lines[k].settler == settler)
            return (int)k;
    return -1;
}

Line* LineOf(UInt32 settler)
{
    for (Line& l : g_lines)
        if (l.settler == settler)
            return &l;
    return nullptr;
}
bool IsProvisioner(UInt32 settler) { return LineOf(settler) != nullptr; }
int HomeOf(UInt32 settler)
{
    Line* l = LineOf(settler);
    return l ? l->from : -1;
}

void* EndOf(int i)
{
    const settle::Settlement* s = settle::Get(i);
    return s && s->marker ? LookupForm(s->marker) : nullptr;
}
int TargetOf(size_t k)  // the settlement walker k walks to (home while wounded: woundedGoesHome)
{
    return (int)k < g_net.provisioners ? pw::Target(g_ws, g_ws.w[k], g_net.p[k]) : -1;
}
int OriginOf(size_t k) { return (int)k < g_net.provisioners ? pw::Origin(g_ws.w[k], g_net.p[k]) : -1; }
bool Waiting(size_t k) { return (int)k < g_net.provisioners && NowHours() < g_ws.w[k].legStart; }
const char* NameOf(int i)
{
    const settle::Settlement* s = settle::Get(i);
    return s ? s->name.c_str() : "?";
}

// the settlements linked to i: everything reachable from i (supply_math.h Reachable, F4's CollectLinkedLocations)
std::vector<int> LinkedTo(int i)
{
    int r[net::kMaxSettlements];
    int m = net::Reachable(g_net, i, r);
    return std::vector<int>(r, r + m);
}
// what a build at i would draw on: i, then everything linked (supply_math.h ComponentSources, no player)
std::vector<int> Network(int i)
{
    int r[net::kMaxSettlements + 2];
    int m = net::ComponentSources(g_net, i, false, r);
    if (m == 0 && i >= 0)
        return std::vector<int>{i};
    return std::vector<int>(r, r + m);
}

// F4's GetLinkedPopulation (wp 1770) through supply_math.h: each linked settlement's population (trade::PeopleOf: a
// provisioner counts at home, as ProvisionersOf asks of the caller), times its productivity when weighted.
// Each settlement's own happiness (wsdaily::HappyOf, MULTI_DAILY.md). The page's figure: the daily update itself takes
// the linked population inside supply_math.h's Day, with each site's population damage (ws_daily.inc RunDay).
float LinkedPopulation(int i, bool weighted)
{
    if (!net::Valid(g_net, i))
        return 0.f;
    static ::nvws::settlement::SettlementState st[net::kMaxSettlements];
    int r[net::kMaxSettlements];
    int m = net::Reachable(g_net, i, r);
    if (m == 0)
        return 0.f;
    st[i] = ::nvws::settlement::SettlementState();
    for (int k = 0; k < m; ++k)
    {
        int j = r[k];
        st[j] = ::nvws::settlement::SettlementState();
        st[j].population = trade::PeopleOf(j);
        st[j].happiness = wsdaily::HappyOf(j);
    }
    return net::LinkedPopulation(g_net, st, i, weighted);
}

// settlers::g_aiOwnedBy: a provisioner's packages are this file's; also one the record restores, from the load until
// its line is back, so the settlers module doesn't re-package it in between (the lines come back on the first tick
// after its rebuild)
bool OwnsAI(UInt32 settler)
{
    if (LineOf(settler))
        return true;
    for (const Line& l : g_loaded)
        if (l.settler == settler)
            return true;
    return false;
}

void Stop(UInt32 settler, const char* why, bool dead = false);

// settlers::g_aiRelease: the settlers module needs it back (settlers::Assign gives it a job, Dismiss): its line ends
// as F4's UnassignActor ends a caravan (wp 1291-1306; provwalk::Unassign, not Kill: no loss counted)
void ReleaseAI(UInt32 settler, const char* why)
{
    if (IndexOf(settler) >= 0)
        Stop(settler, why, false);
    g_loaded.erase(std::remove_if(g_loaded.begin(), g_loaded.end(), [&](const Line& l) { return l.settler == settler; }),
                   g_loaded.end());  // (between a load's PreLoadGame and its first tick)
}

// both hooks into the settlers module, set in code as the other features' (review10 N3): from OnMsg, which runs from
// the plugin's load on (kMessage_PostLoad), so before any game and before settlers::Tick's first frame (it runs before
// supply::Tick: with Tick alone the hooks would be empty on the frame a save loaded from the main menu restores the
// provisioners; 06's static g_ownsHooked covered that, and OnMsg covers it now), and again from Tick
void Hook()
{
    settlers::g_aiOwnedBy = OwnsAI;  // phase 2's hook: the settlers module leaves a provisioner to this file
    settlers::g_aiRelease = ReleaseAI;
}

// provwalk's kPoint (and kHold at a bench: the travel package to the marker it stands at, so it stays there)
void Issue(Line& l, int target, bool hold)
{
    void* a = LookupForm(l.settler);
    void* end = target >= 0 ? EndOf(target) : nullptr;
    if (!a)
        return;
    l.legAt = GetTickCount();
    if (!end)  // a hold with no bench: no package, it stands
    {
        RunCmd(a, "RemoveScriptPackage");
        RunCmd(a, "EvaluatePackage");
    }
    else
    {
        RunCmd(a, "SetLinkedRef %08X", FormID(end));
        RunCmd(a, "AddScriptPackage %08X", people::Pack(kPkgTravel));  // ours: provisioners say hello on the road too
        RunCmd(a, "EvaluatePackage");
    }
    l.link = end ? FormID(end) : 0;
    int key = l.leg + 2 * l.trips + (hold ? 1000 : 0);
    if (l.loggedLeg != key)
        Log("supply: %08X %s %s (%08X), leg %d", l.settler, hold ? "waits at" : "walks to", target >= 0 ? NameOf(target) : "-",
            end ? FormID(end) : 0, l.leg);
    l.loggedLeg = key;
}

// provwalk's kMoveTo (stallRescue) and the virtual leg's step: MoveTo the target's marker with an offset. 28
// (review21's other teleports): where the cells at (x, y) are loaded, onto the ground there (nvws::daily::LandAt);
// where they aren't, the ray misses and it lands as before, at the height interpolated between the markers plus
// kDropHeight. True when it found the ground; layerOut: the layer it landed on.
// 31: the ray asks no land height (review25 R1: an unloaded step's ray hits only where its spot is in the loaded
// area's outer ring, the cells furthest from the player, where that call has faulted), so every hit goes by the band
// (LandAt's onLand false), 100 at the leg's end and 400 in its middle (nvws::daily::LegBand, R3).
bool MoveToward(Line& l, void* a, int target, float x, float y, float u, int* layerOut = nullptr)
{
    void* to = EndOf(target);
    void* from = EndOf(target == l.to ? l.from : l.to);
    if (!a || !to || !from)
        return false;
    float* e = RefPos(to);
    float* f = RefPos(from);
    const float line = f[2] + (e[2] - f[2]) * u;
    float gz = 0.f;
    int layer = -1;
    // 29: only in the target's worldspace. The walker is unloaded, so the player can be anywhere: in an interior or
    // another worldspace the ray would hit that world's geometry at the same x and y (nvws::daily::SameWorld)
    void* pw = nullptr;
    void* tw = nullptr;
    const bool ext = settle::CellOf(Player(), &pw) == nvws::benches::kCellExterior;
    settle::CellOf(to, &tw);
    const bool hit =
        nvws::daily::SameWorld(ext, pw, tw) && GroundThroughActors(x, y, line, &gz, nullptr, nullptr, &layer, false);
    const nvws::daily::Landing g =
        nvws::daily::LandAt(hit, gz, layer, false, line, nvws::daily::LegBand(u), line + kDropHeight);
    if (layerOut)
        *layerOut = g.ground ? layer : -1;
    RunCmd(a, "MoveTo %08X %.1f %.1f %.1f", FormID(to), x - e[0], y - e[1], g.z - e[2]);
    if (g.ground)
        ++g_legGround;
    return g.ground;
}

void Carry(size_t k, pw::Step st, int legBefore)
{
    Line& l = g_lines[k];
    SyncBack(k);
    if (l.leg != legBefore)
    {
        ++l.trips;
        Log("supply: %08X arrived at %s (trip %d)", l.settler, NameOf(OriginOf(k)), l.trips);
    }
    void* a = LookupForm(l.settler);
    switch (st.act)
    {
    case pw::kPoint:
        Issue(l, st.target, false);
        break;
    case pw::kHold:
        Issue(l, st.target, true);
        break;
    case pw::kMoveTo:
        if (void* end = EndOf(st.target))
        {
            float* e = RefPos(end);
            int layer = -1;
            const bool ground = MoveToward(l, a, st.target, e[0], e[1], 1.f, &layer);
            ++g_rescues;
            char tail[64] = " (no ground found: over the marker)";
            if (ground)
                snprintf(tail, sizeof tail, " (its ground, layer %d)", layer);
            Log("supply: %08X overdue: moved onto %s%s", l.settler, NameOf(st.target), tail);
        }
        break;
    default:
        break;
    }
}

void Positions(pw::Pos bench[net::kMaxSettlements])
{
    for (int i = 0; i < net::kMaxSettlements; ++i)
    {
        void* e = i < Count() ? EndOf(i) : nullptr;
        float* p = e ? RefPos(e) : nullptr;
        bench[i] = p ? pw::Pos{p[0], p[1], true} : pw::Pos{0.f, 0.f, false};
    }
}


bool Start(UInt32 settler, int from, int to, std::string* why)
{
    settlers::Settler* s = settlers::Find(settler);
    void* a = LookupForm(settler);
    if (!s || !a || settlers::IsDead(a))
        return *why = "no such settler", false;
    if (from < 0 || to < 0 || from == to || !EndOf(from) || !EndOf(to))
        return *why = "needs two settlements with map markers", false;
    if (!settle::Owned(from) || !settle::Owned(to))
        return *why = "both settlements must be yours", false;
    if (from >= Count() || to >= Count())
        return *why = "the supply network holds 32 settlements", false;
    int old = IndexOf(settler);
    if (old < 0 && (int)g_lines.size() >= net::kMaxProvisioners)
        return *why = "too many provisioners", false;
    if (old >= 0 && g_lines[old].from == from)  // a new destination from its home: provwalk::Reassign (wp 983-1012)
    {
        // same slot and home, the old pair dropped, the new one linked (even while wounded: F4, wp 1005), the wound
        // kept, a fresh leg out from now
        Line& l = g_lines[old];
        if (pw::Reassign(g_ws, g_net, old, to, NowHours()) != old)
            return *why = "no such destination", false;
        l.to = to;
        SyncBack(old);
        Issue(l, TargetOf(old), false);
        g_ws.w[old].sent = TargetOf(old);
        SyncBack(old);
        PackCheck(l, true);
        trade::Sync();
        settlers::Msg("Supply line: %s to %s.", NameOf(from), NameOf(to));
        return true;
    }
    Line l;
    if (old >= 0)  // another home (the test verb only; the menu keeps the home): a new line from that home
    {
        l = g_lines[old];  // the wound stays (F4's UnassignActor doesn't clear it, wp 1288-1306; review6 R3)
        g_lines.erase(g_lines.begin() + old);
    }
    else
    {
        // F4: the settler leaves its job (UnassignActor)
        std::vector<UInt32> work = s->work;
        for (UInt32 w : work)
            settlers::Unassign(w);
        s->work.clear();
        l.settler = settler;
        l.oldFlags = BaseForm(a) ? BaseFlags(BaseForm(a)) : 0;  // the record's field; not set back (lane 13 owns it)
    }
    l.from = from, l.to = to, l.leg = pw::kLegOut, l.legStart = NowHours(), l.hasLegStart = true;
    l.sent = to;
    l.had3D = Get3D(a) != nullptr;  // loaded now: Start's own package, not a second one from OnLoaded next tick
    g_lines.push_back(l);
    Rebuild();
    int k = IndexOf(settler);  // Rebuild may have dropped it (then back() is another provisioner's line: review10 F2)
    if (k < 0)
    {
        trade::Sync();
        return *why = "the supply network didn't take it", false;  // Rebuild released it
    }
    Line& nl = g_lines[k];
    Issue(nl, to, false);
    PackCheck(nl, true);  // F4 at the next OnLoad; here at once (the lead's ruling, 10 Dec)
    trade::Sync();  // a vendor who leaves its store stops being one
    wsdaily::WriteVarsAll();  // its settlement is now the line's home: the greeting rank follows (19_greetings)
    settlers::Msg("Supply line: %s to %s.", NameOf(from), NameOf(to));
    return true;
}

// dead: provwalk::Kill (supply_math.h Kill: unlinked; the settlers module keeps the population and the corpse), else
// provwalk::Unassign; then the line goes and both tables are rebuilt
void Stop(UInt32 settler, const char* why, bool dead)
{
    int k = IndexOf(settler);
    if (k < 0)
        return;
    if (dead)
        pw::Kill(g_ws, g_net, k, nullptr);
    else
        pw::Unassign(g_ws, g_net, k);
    PackCheck(g_lines[k], false);  // wp 2122: off the line, so the check deletes it
    Line l = g_lines[k];
    g_lines.erase(g_lines.begin() + k);
    Rebuild();
    if (settlers::Settler* s = settlers::Find(settler))
        settlers::Release(*s);  // the settlers module picks its packages again
    wsdaily::WriteVarsAll();  // back to its own home, which may not be the line's: the greeting rank (19_greetings)
    Log("supply: line %s - %s ended (%s)", NameOf(l.from), NameOf(l.to), why);
}

// site is no longer the player's: the lines from it and to it end (wp 1049-1065)
int EndLinesOf(int site)
{
    int n = 0;
    for (size_t k = g_lines.size(); k-- > 0;)
        if (g_lines[k].from == site || g_lines[k].to == site)
            Stop(g_lines[k].settler, "its settlement was lost"), ++n;
    return n;
}

// tests (there is no wound in New Vegas's settlers yet): provwalk::Wound, supply_math.h SetWounded
void Wound(UInt32 settler, bool wounded)
{
    int k = IndexOf(settler);
    if (k < 0)
        return;
    pw::Wound(g_ws, g_net, k, wounded);
    SyncBack(k);
    PackCheck(g_lines[k], !wounded);  // npc 141: TurnOnCaravanActor(self, !wounded, true)
    Log("supply: %08X %s", settler, wounded ? "wounded: the pair unlinks, it turns for home" : "healed: the pair links");
}

std::string PageLine(int i)
{
    std::string out;
    for (size_t k = 0; k < g_lines.size(); ++k)
    {
        const Line& l = g_lines[k];
        if (l.from != i && l.to != i)
            continue;
        int other = l.from == i ? l.to : l.from;
        void* a = LookupForm(l.settler);
        void* end = EndOf(TargetOf(k));
        char b[160];
        snprintf(b, sizeof b, "%s%s (provisioner %s, %.0f units out)", out.empty() ? "Supply lines: " : ", ",
                 NameOf(other), Waiting(k) ? (OriginOf(k) == i ? "waiting here" : "waiting there")
                                           : TargetOf(k) == i ? "on the way here" : "on the way there",
                 a && end ? settlers::Dist(a, end) : -1.f);
        out += b;
    }
    return out;
}

// the settler dialog's buttons
void ShowDestinations(UInt32 settler, int offset = 0)
{
    void* a = LookupForm(settler);
    int home = a ? settle::At(RefPos(a)) : -1;
    for (const auto& s : settlers::g_settlers)  // its home, wherever it stands now (just sent there, say; the review)
        if (s.ref == settler && settlers::SiteOf(s) >= 0)
            home = settlers::SiteOf(s);
    if (Line* l = LineOf(settler))
        home = l->from;
    std::vector<trade::Btn> all;
    for (int j : trade::Owned())
        if (j != home && EndOf(j))
            all.push_back({NameOf(j), [settler, home, j]() {
                              std::string why;
                              if (!Start(settler, home, j, &why))
                                  settlers::Msg("No supply line: %s.", why.c_str());
                          }});
    std::vector<trade::Btn> bs = trade::PageOf(all, offset, [settler](int o) { ShowDestinations(settler, o); });
    trade::Ask("destinations",
               home < 0 ? std::string("A provisioner starts from a settlement of yours: bring this settler home first.")
                        : std::string("Supply line from ") + NameOf(home) + " to:",
               home < 0 ? std::vector<trade::Btn>{{"Close", nullptr}} : bs);
}

void SettlerButtons(UInt32 settler, std::vector<trade::Btn>& out)
{
    if (IsProvisioner(settler))
        out.push_back({"Stop the supply line", [settler]() {
                           Stop(settler, "the player");
                           settlers::Msg("The supply line is closed.");
                       }});
    else
        out.push_back({"Supply line to...", [settler]() { ShowDestinations(settler); }});
}

// ---------------------------------------------------------------------------------------------------
// The save's section "supply"

void Write()
{
    auto f = savefile::Begin("supply");
    for (const Line& l : g_lines)
    {
        const settle::Settlement* a = settle::Get(l.from);
        const settle::Settlement* b = settle::Get(l.to);
        // the six fields every build reads, then the leg's start (game hours) and wounded (read by this build only)
        f.Put("%08X %s %s %d %d %08X %.2f %d\n", l.settler, a ? a->id.c_str() : "?", b ? b->id.c_str() : "?", l.leg,
                l.trips, l.oldFlags, l.legStart, l.wounded ? 1 : 0);
    }
}

void Read()
{
    g_loaded.clear();
    auto f = savefile::Get("supply");
    if (!f)
        return;
    char line[256], a[64], b[64];
    while (f.Line(line, sizeof line))
    {
        Line l;
        unsigned s, fl;
        float ls = 0.f;
        int wounded = 0;
        int n = sscanf(line, "%x %63s %63s %d %d %x %f %d", &s, a, b, &l.leg, &l.trips, &fl, &ls, &wounded);
        if (n < 6)
            continue;
        l.settler = s, l.oldFlags = fl;
        l.from = settle::Find(a), l.to = settle::Find(b);
        l.hasLegStart = n >= 7, l.legStart = ls, l.wounded = n >= 8 && wounded == 1;
        if (l.leg != pw::kLegOut && l.leg != pw::kLegBack)
            l.leg = pw::kLegOut;
        if (l.from >= 0 && l.to >= 0 && l.from != l.to && l.from < Count() && l.to < Count() &&
            (int)g_loaded.size() < net::kMaxProvisioners)
            g_loaded.push_back(l);
    }
}

// ---------------------------------------------------------------------------------------------------

void Tick()
{
    Hook();
    if (g_afterLoad && !settlers::g_rebuild)
    {
        g_afterLoad = false;
        g_lines = g_loaded;
        g_loaded.clear();
        for (Line& l : g_lines)
        {
            l.sent = -1;  // its package is given again
        }
        Rebuild();  // a six-field line's leg starts now (provwalk Restore)
        Log("supply: after load %u lines", (unsigned)g_lines.size());
        g_packFindDue = true;
    }
    if (g_packFindDue)  // 51j: it deletes; and no line gets a new pack brahmin before the saved ones are found
    {
        if (settle::LoadSettling())
            return;
        g_packFindDue = false;
        PackFind();
    }
    DWORD now = GetTickCount();
    static DWORD last = 0;
    if (now - last < 1000)
        return;
    last = now;
    // 44f (review41 N2): nothing for a provisioner while the player's cell settles (settle::CellClock, as the settlers'
    // HoldAI's cell window; not while the player is away: the lines walk on then, by provwalk's virtual steps): no
    // Issue, no "its package again", no stuck nudge, no virtual MoveTo. A held order is done when the hold ends:
    // provwalk's state (sent, the leg, the last game hour) is untouched, so the next tick points, re-packages or steps
    // as it would have; a just-loaded one still has had3D false, so its OnLoaded package comes then.
    static DWORD heldLogged = 0;
    if (nvws::navgate::HoldAI(false, settle::MsSinceCellChange()) != nvws::navgate::kAIGo)
    {
        if (!g_lines.empty() && heldLogged != settle::CellChangedAt())
        {
            heldLogged = settle::CellChangedAt();
            Log("supply: %u lines held while the player's cell settles", (unsigned)g_lines.size());
        }
        return;
    }
    float hours = NowHours();
    pw::Pos bench[net::kMaxSettlements];
    Positions(bench);
    for (size_t k = 0; k < g_lines.size();)
    {
        Line& l = g_lines[k];
        if ((int)k >= g_net.provisioners)  // not restored (Rebuild logged it)
        {
            ++k;
            continue;
        }
        void* a = LookupForm(l.settler);
        if (!a || (build::FormFlags(a) & build::kFlagDeleted) || settlers::IsDead(a) || !settlers::Find(l.settler))
        {
            ++g_lost;
            settlers::Msg("A provisioner was lost: the supply line %s - %s is closed.", NameOf(l.from), NameOf(l.to));
            Stop(l.settler, "lost", true);  // g_lines changed: k now names the next line
            continue;
        }
        float* p = RefPos(a);
        bool loaded = Get3D(a) != nullptr;
        // linked elsewhere since Issue: another feature re-packaged it (the settlers module can't: OwnsAI)
        // 44d (review38 N2): pointers compared; the link's id is never read through it (a dangling link would be read)
        void* lk = l.link && loaded ? settlers::LinkedRef(a) : nullptr;
        const bool theirs = nvws::benches::LinkedElsewhere(lk, LookupForm(l.link));
        if (theirs)
        {
            ++g_retakes;
            Log("supply: %08X linked elsewhere, not %08X: its package again", l.settler, l.link);  // 44e (review40 N2)
            l.link = 0;  // counted once: Issue links it again
        }
        if (!loaded)  // APPROX(unloaded-walk) through provwalk::VirtualStep, see the top
        {
            pw::Pos to;
            float u = 0.f;
            float from = l.lastHours >= 0.f ? l.lastHours : hours;
            if (pw::VirtualStep(g_ws, g_net, (int)k, pw::Pos{p[0], p[1], true}, bench, from, hours, to, u))
            {
                MoveToward(l, a, TargetOf(k), to.x, to.y, u);
                ++g_steps;
            }
            l.lastHours = hours;
            l.movedAt = now, l.stuckN = 0, l.lastX = p[0], l.lastY = p[1];
        }
        else
            l.lastHours = hours;
        // the walk: provwalk's Tick (OnLoaded when its 3D just came: the package again)
        int legBefore = g_ws.w[k].leg;
        pw::Pos at{p[0], p[1], true};
        const bool justLoaded = loaded && !l.had3D;
        pw::Step st = justLoaded ? pw::OnLoaded(g_ws, g_net, (int)k, at, bench, hours)
                                 : pw::Tick(g_ws, g_net, (int)k, at, bench, hours, loaded);
        l.had3D = loaded;
        Carry(k, st, legBefore);
        if (justLoaded)
            PackCheck(l, true);  // npc 324: OnLoad, after OnLoaded healed a wounded one
        if (loaded)
            PackKeepUp(l, a);
        // APPROX(unstick): only while it walks (not while it waits at an end)
        bool walking = !Waiting(k) && g_ws.w[k].sent == TargetOf(k);
        float dx = p[0] - l.lastX, dy = p[1] - l.lastY;
        if (dx * dx + dy * dy > kStuckMove * kStuckMove || !l.movedAt || !walking)
            l.lastX = p[0], l.lastY = p[1], l.movedAt = now, l.stuckN = 0;
        bool stuck = walking && loaded && now - l.movedAt > kStuck && now - l.legAt > kStuck;
        void* to = stuck ? EndOf(TargetOf(k)) : nullptr;
        if (stuck && ++l.stuckN >= 2 && to)
        {
            float* e = RefPos(to);
            float ex = e[0] - p[0], ey = e[1] - p[1], d = sqrtf(ex * ex + ey * ey);
            float x = d > 1.f ? p[0] + ex / d * kNudge : p[0], y = d > 1.f ? p[1] + ey / d * kNudge : p[1], z = p[2];
            if (d > kNudge)
            {
                bool ground = GroundThroughActors(x, y, p[2] + 200.f, &z);  // through any actor standing there
                if (!ground)
                    z = p[2] + 30.f;
                RunCmd(a, "SetPos X %.1f", x);
                RunCmd(a, "SetPos Y %.1f", y);
                RunCmd(a, "SetPos Z %.1f", z + 10.f);
                ++g_nudges;
                Log("supply: %08X stuck again: moved %.0f toward %s, to %.0f %.0f %.0f%s", l.settler, kNudge,
                    NameOf(TargetOf(k)), x, y, z, ground ? "" : " (no ground found: its height)");
            }
        }
        else if (stuck)
            Log("supply: %08X has not moved in %u s: its package again", l.settler, (unsigned)(kStuck / 1000));
        if (theirs || stuck)  // provwalk points it again on the next tick (or holds it again)
        {
            g_ws.w[k].sent = -1;
            SyncBack(k);
            l.movedAt = now;
        }
        ++k;
    }
}

void OnMsg(NVSEMessage* msg)
{
    Hook();
    if (!msg)
        return;
    switch (msg->type)
    {
    case kMessage_SaveGame:
        Write();
        break;
    case kMessage_PreLoadGame:
        g_packFindDue = false;
        g_lines.clear();
        Rebuild();
        Read();
        break;
    case kMessage_PostLoadGame:
        g_afterLoad = true;
        break;
    case kMessage_ExitToMainMenu:
    case kMessage_NewGame:
        g_lines.clear(), g_loaded.clear(), g_lost = g_nudges = g_steps = g_rescues = g_retakes = g_legGround = 0;
        Rebuild();
        break;
    }
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string& line, void* a, DWORD now)
{
    (void)line, (void)a, (void)now;
    const std::string& c = t[0];
    if (c.rfind("ws_supply", 0) != 0)
        return 0;
    if (c == "ws_supply_start" && t.size() >= 4)  // ws_supply_start SETTLER FROM TO (settlement ids)
    {
        void* r = ResolveRefToken(t[1]);
        std::string why;
        bool ok = r && Start(FormID(r), settle::Find(t[2]), settle::Find(t[3]), &why);
        modlab::Out("ws_supply_start: %s%s", ok ? "ok" : "refused", why.empty() ? "" : (": " + why).c_str());
        modlab::Value("ws_supply_ok", ok ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_supply_stop" && t.size() >= 2)
    {
        void* r = ResolveRefToken(t[1]);
        if (r)
            Stop(FormID(r), "ws_supply_stop");
        modlab::Out("ws_supply_stop");
        return 1;
    }
    if (c == "ws_supply_who" && t.size() >= 2)  // a provisioner's leg, where it is, how far from where it walks to
    {
        void* r = ResolveRefToken(t[1]);
        int k = r ? IndexOf(FormID(r)) : -1;
        Line* l = k >= 0 ? &g_lines[k] : nullptr;
        void* end = l ? EndOf(TargetOf(k)) : nullptr;
        void* b = r ? BaseForm(r) : nullptr;
        float* p = r ? RefPos(r) : nullptr;
        float wait = l && Waiting(k) ? l->legStart - NowHours() : 0.f;  // game hours left at the end it reached
        // the ground under it, through its own body (GroundThroughActors); found only where collision is loaded (the
        // player's cells), else "ground -" (lab checks part 6, R1), with the bodies it passed before it gave up
        float gz = 0.f;
        int skips = 0, skipLayer = -1, groundLayer = -1;
        bool ground = p && GroundThroughActors(p[0], p[1], p[2] + 200.f, &gz, &skips, &skipLayer, &groundLayer);
        char gs[96] = "-";
        if (ground)
            snprintf(gs, sizeof gs, "%.0f (z %+.0f, layer %d; %d bodies passed, layer %d)", gz, p[2] - gz, groundLayer,
                     skips, skipLayer);
        else if (p)
            snprintf(gs, sizeof gs, "- (%d bodies passed, layer %d)", skips, skipLayer);
        modlab::Out("ws_supply_who: %08X line %d leg %d trips %d target %s dist %.0f at %.0f %.0f %.0f 3d %d lowflag %d "
                    "persist %d wait %.2f wounded %d ground %s",
                    r ? FormID(r) : 0, l ? 1 : 0, l ? l->leg : -1, l ? l->trips : -1, l ? NameOf(TargetOf(k)) : "-",
                    r && end ? settlers::Dist(r, end) : -1.f, p ? p[0] : 0.f, p ? p[1] : 0.f, p ? p[2] : 0.f,
                    r && Get3D(r) ? 1 : 0, b ? (BaseFlags(b) & kFlagNoLowLevel ? 1 : 0) : -1,
                    settlers::Persists(r) ? 1 : 0, wait, l && l->wounded ? 1 : 0, gs);
        modlab::Value("ws_supply_line", l ? 1.f : 0.f);
        modlab::Value("ws_supply_leg", l ? (float)l->leg : -1.f);
        modlab::Value("ws_supply_trips", l ? (float)l->trips : -1.f);
        modlab::Value("ws_supply_dist", r && end ? settlers::Dist(r, end) : -1.f);
        modlab::Value("ws_supply_x", p ? p[0] : 0.f);
        modlab::Value("ws_supply_y", p ? p[1] : 0.f);
        modlab::Value("ws_supply_z", p ? p[2] : 0.f);
        modlab::Value("ws_supply_3d", r && Get3D(r) ? 1.f : 0.f);
        modlab::Value("ws_supply_lowflag", b ? (BaseFlags(b) & kFlagNoLowLevel ? 1.f : 0.f) : -1.f);
        modlab::Value("ws_supply_persist", settlers::Persists(r) ? 1.f : 0.f);
        modlab::Value("ws_supply_wait", wait);
        modlab::Value("ws_supply_wounded", l && l->wounded ? 1.f : 0.f);
        modlab::Value("ws_supply_target", l ? (float)TargetOf(k) : -1.f);
        modlab::Value("ws_supply_ground", ground ? 1.f : 0.f);       // 1: a ground height was found
        modlab::Value("ws_supply_groundz", ground ? gz : 0.f);
        modlab::Value("ws_supply_above", ground ? p[2] - gz : 0.f);  // its z over the ground (< 0: under it)
        modlab::Value("ws_supply_groundskips", (float)skips);       // actor bodies the ray passed (its own: 1)
        // its pack brahmin (PackCheck): the id's low 24 bits (a float holds them exactly), ok when it is alive, of
        // NVWS_PackBrahmin, linked to the provisioner and persistent, and how far from it
        void* pk = l ? RefByID(l->pack) : nullptr;
        void* pkl = pk ? settlers::LinkedRef(pk) : nullptr;
        const bool pkOk = PackAlive(pk) && pkl == r && settlers::Persists(pk);
        const float pkDist = pk && r ? settlers::Dist(r, pk) : -1.f;
        modlab::Out("ws_supply_pack: %08X ok %d dist %.0f", l ? l->pack : 0, pkOk ? 1 : 0, pkDist);
        modlab::Value("ws_supply_pack", l ? (float)(l->pack & 0xFFFFFF) : 0.f);
        modlab::Value("ws_supply_packok", pkOk ? 1.f : 0.f);
        modlab::Value("ws_supply_packdist", pkDist);
        return 1;
    }
    if (c == "ws_supply_lines")  // every line, the links, the linked population
    {
        for (const Line& l : g_lines)
            modlab::Out("ws_supply_line: %08X %s -> %s leg %d trips %d", l.settler, NameOf(l.from), NameOf(l.to), l.leg,
                        l.trips);
        int i = t.size() >= 2              ? settle::Find(t[1])
                : settlers::g_settlers.empty() ? wsdaily::HereSite()
                                               : settlers::SiteOf(settlers::g_settlers[0]);
        std::string nw;
        for (int j : Network(i))
            nw += std::string(nw.empty() ? "" : ", ") + NameOf(j);
        modlab::Out("ws_supply_lines: %u, lost %d, nudges %d, unloaded steps %d, rescues %d, retakes %d; %s linked to %u, network [%s], linked population %.1f (weighted %.2f)",
                    (unsigned)g_lines.size(), g_lost, g_nudges, g_steps, g_rescues, g_retakes, NameOf(i), (unsigned)LinkedTo(i).size(),
                    nw.c_str(), LinkedPopulation(i, false), LinkedPopulation(i, true));
        modlab::Value("ws_supply_count", (float)g_lines.size());
        modlab::Value("ws_supply_lost", (float)g_lost);
        modlab::Value("ws_supply_nudges", (float)g_nudges);
        modlab::Value("ws_supply_steps", (float)g_steps);
        modlab::Value("ws_supply_rescues", (float)g_rescues);
        modlab::Value("ws_supply_legground", (float)g_legGround);  // 28: unloaded steps and rescues that found ground
        modlab::Value("ws_supply_retakes", (float)g_retakes);  // re-packaged by another feature (was Fake's job): 0
        modlab::Value("ws_supply_linked", (float)LinkedTo(i).size());
        modlab::Value("ws_supply_network", (float)Network(i).size());
        modlab::Value("ws_supply_linkedpop", LinkedPopulation(i, false));
        modlab::Value("ws_supply_linkedpopw", LinkedPopulation(i, true));
        int packs = 0;  // live NVWS_PackBrahmin refs in the world, any line's or none
        ForEachPack([&](void* f) { packs += settlers::IsDead(f) ? 0 : 1; });
        modlab::Out("ws_supply_packs: %d live, %d placed, %d moved back, %d failed", packs, g_packs,
                    g_packMoves, g_packFailed);
        modlab::Value("ws_supply_packs", (float)packs);
        modlab::Value("ws_supply_packmoves", (float)g_packMoves);
        modlab::Value("ws_supply_packfailed", (float)g_packFailed);
        modlab::Value("ws_supply_packwalled", (float)g_packWalled);  // 31 (review25 R4)
        return 1;
    }
    // tests (no wounds in NV's settlers yet): ws_supply_wound SETTLER 0|1|load. load: as if its 3D just loaded, so the
    // next tick takes provwalk::OnLoaded, which heals a wounded provisioner (F4's OnLoad, npc 315-324); it needs the
    // actor loaded now (out: "load 1"), else it heals when its 3D next loads
    if (c == "ws_supply_wound" && t.size() >= 3)
    {
        void* r = ResolveRefToken(t[1]);
        int k = r ? IndexOf(FormID(r)) : -1;
        if (t[2] == "load")
        {
            bool now3D = r && Get3D(r) != nullptr;
            if (k >= 0)
                g_lines[k].had3D = false;
            modlab::Out("ws_supply_wound: load %d", k >= 0 && now3D ? 1 : 0);
            modlab::Value("ws_supply_wound_load", k >= 0 && now3D ? 1.f : 0.f);
            return 1;
        }
        if (r)
            Wound(FormID(r), atoi(t[2].c_str()) != 0);
        modlab::Out("ws_supply_wound: %d", k >= 0 && g_lines[k].wounded ? 1 : 0);
        modlab::Value("ws_supply_wounded", k >= 0 && g_lines[k].wounded ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_supply_flag" && t.size() >= 3)  // tests: ws_supply_flag SETTLER 0|1: its base's No Low Level Processing
    {
        void* r = ResolveRefToken(t[1]);
        void* b = r ? BaseForm(r) : nullptr;
        if (b)
            BaseFlags(b) = atoi(t[2].c_str()) ? (BaseFlags(b) | kFlagNoLowLevel) : (BaseFlags(b) & ~kFlagNoLowLevel);
        modlab::Out("ws_supply_flag: %d", b ? (int)((BaseFlags(b) & kFlagNoLowLevel) != 0) : -1);
        return 1;
    }
    if (c == "ws_supply_clear")
    {
        while (!g_lines.empty())
            Stop(g_lines[0].settler, "ws_supply_clear");
        ForEachPack([](void* f) { build::DeleteRef(f); });  // a test run's leftovers (Stop deleted the lines' own)
        g_lost = g_rescues = g_legGround = 0, g_packs = g_packMoves = g_packFailed = g_packWalled = 0;
        modlab::Out("ws_supply_clear");
        return 1;
    }
    return 0;
}

bool Value(void* a, const std::string& prop, float& v)
{
    (void)a;
    if (prop == "ws_supply_count")
        v = (float)g_lines.size();
    else
        return false;
    return true;
}
#endif
}  // namespace supply
