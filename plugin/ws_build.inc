// ws_build.inc: Place, move, store, scrap (phase 1 step 3): costs from the workbench's inventory, the green/red outline, obstacle registration on place and on 3D load, store and scrap of placed pieces with their components back.
//
// Included into nvworkshop.cpp's anonymous namespace (one translation unit), after the engine helpers, snapping and
// placement hold, so everything above MyVerb there is usable here. One feature per file so parallel sessions don't edit
// the same file: keep this feature's code, state, verbs (prefix ws_) and values in here; change nvworkshop.cpp itself
// only for a helper every feature needs, and say so in the commit.
//
// How it works (PHASE1.md step 3 has the tests):
// - A piece is a base form whose first source file is NVWorkshop.esp. Its cost is its Fallout 4 recipe turned into New
//   Vegas items: Data\NVWorkshop\costs.txt, written by tools/costs.py (game-derived, not in git).
// - Placing: BeginPlace(base) starts the placement hold (the core's g_hold, as ws_hold does) on a stored piece of that
//   base if the workbench has one (free), else on a new ref. A hold the menu starts itself (g_hold for a new piece) is
//   adopted the same way. While held the piece is outlined green, or red when it can't go there (overlaps another piece,
//   the player stands in it, or the workbench is short of components). Drop() refuses with a message when red; else it
//   takes the components out of the workbench (new pieces only), stops the outline, registers the piece as a navmesh
//   obstacle (0x006c0c30, phase 0 spike 1) and tells the placed hooks.
// - Move: Grab(ref) unregisters the piece and holds it; Drop() puts it down (no cost), Cancel() puts it back.
// - Store: the piece is disabled and stays in the save as a stored piece; placing that base again re-enables it for free.
// - Scrap: half of its components go back (ScrapOf, Fallout 4's rule), then the piece is disabled and marked for delete.
// - Save and load: pieces are created refs made persistent (Persist and PersistSweep, below): the save keeps them, and they stay in
//   memory away from the settlement and through a cell reset. Obstacles aren't saved, so every piece is registered
//   again when its 3D loads (kMessage_OnRefSet3D, queued to the next frame).
// - Size: Fallout 4's workshop budget (draws and triangles per settlement, Sizes); over it a piece is red and refused.
// - Workbench: every settlement has its own (menu::WorkbenchOf, BENCHES.md), and its storage crate under it:
//   BenchRef(site, create). BenchRef(create) is here's; build mode works for the site whose bench opened it
//   (menu::OpenSite). Without a bench, Wolfhorn alone has a stand-in crate (the tests). APPROX(test-stand-in).
// - The storage crate (review14 S1): its base is NVWS_StoreCrate (NVWorkshop.esp CONT 0xF2E1, settlers_esp.py), a copy
//   of CrateShippingEmpty the build menu doesn't offer, so a CrateShippingEmpty the player builds (costs.txt has it) is
//   never taken for it. An old save's crate (CrateShippingEmpty) is adopted only when it is the bench's own, 300 under
//   it, and migrated once: its items into a new NVWS_StoreCrate, the old crate deleted (nvws::stores::PickCrate).
//   BenchRef's remembered crate is checked by base and forgotten at every load (an FF id from one save can name any
//   ref in another). With an NVWorkshop.esp from before 11 the crate stays a CrateShippingEmpty (logged once).
// - Persistence (lanes/research/persistence.md): PlaceAtMe makes a generic ref non-persistent, and a non-persistent
//   created ref in an exterior cell can be lost or reset when the cell resets (iHoursToRespawnCell, 72 game hours).
//   PersistSweep() makes every ref the workshop keeps persistent: placed and stored pieces, wires, the components
//   crate and every placed workbench (each settlement's, for supply lines). It runs every 3 s and on Drop, so pieces from a save made before this (all
//   non-persistent) are fixed within 3 s of the load. DeleteRef() takes the flag off again before Disable and
//   MarkForDelete, so a scrapped piece is deleted from the state the tip already deleted from.

// TESObjectREFR::SetRefPersists (0x00565480, thiscall, one bool; decomp/src/fallout_shared/tesobjectrefr.cpp
// fnv_00565480). true: sets form flag 0x400, marks the ref changed (vtable slot 18), and a ref in a non-persistent
// exterior cell goes into its worldspace's persistent cell (TESWorldSpace::AddPersistentReference 0x00587ff0, which
// refuses temporary refs). false: clears 0x400 and takes the ref out of the persistent cell again (0x00588030, the
// persistent cell's RemoveReference). Defined here, before every feature's namespace, so later includes (power,
// settlers) can call it; ws_settlers.inc in the names patch has its own identical copy inside namespace settlers,
// which hides this one there, and can be dropped for this one whenever that file is next touched.
inline void SetRefPersists(void* ref, bool on) { ((void(__thiscall*)(void*, bool))0x00565480)(ref, on); }
inline bool RefPersists(void* ref) { return ref && (*(UInt32*)((char*)ref + 0x08) & 0x400); }

// 52b (A's reading, round 53's second trade_test crash): a cell's scripted-ref list, [cell+0xC4]+0x4C (a list of
// {ref, next} nodes; the per-frame script pass 0x00455490 walks it through 0x0054c740). The engine lists a ref when it
// gains a script (AddReference 0x00548230, AddItem 0x00574fa0 for its first scripted item, Enable 0x00574400) and
// takes it off only where HasScript (0x005656d0: a scripted base, or scripted items in its inventory) is still true:
// RemoveReference 0x0054ca90. The ref's destructor (0x0055a430) strips its extra data, inventory included, first, so a
// ref whose only scripts were its items stays listed after it is freed, and the pass reads freed memory. RemoveAllItems
// doesn't take it off either, so every restock's first scripted AddItem lists a box once more.
// UnlistScripted takes every entry of ref off the lists of its parent cell ([ref+0x40]) and, in a worldspace, of that
// worldspace's persistent cell (GetParentWorldSpace 0x0054ddd0, its +0x34: Persist(true) lists it there), each under
// the cell's ref lock (0x00541ac0 / 0x00541ae0, recursive, as 0x0054c740 takes it). RemoveScriptedRef (0x00545590)
// drops the first match only, so it runs while an entry is left. Nothing happens for a ref that isn't listed.
// Called after Disable (which lists an actor) and before MarkForDelete in every delete, and before a vendor box's
// RemoveAllItems.
inline void* ScriptedRefList(void* cell)
{
    char* ld = cell ? *(char**)((char*)cell + 0xC4) : nullptr;  // loaded data: none, no list
    return ld ? ld + 0x4C : nullptr;
}
// ref's entries on cell's list, compared by address only (ref may already be freed: never read)
inline int ScriptedEntries(void* cell, const void* ref)
{
    int n = 0;
    for (void** node = (void**)ScriptedRefList(cell); node && n < 4096; node = (void**)node[1])
        n += node[0] == ref && ref;
    return n;
}
// the cells whose list may hold ref: its parent cell, and its worldspace's persistent cell
inline int ScriptedListCells(void* ref, void* out[2])
{
    void* c = ref ? *(void**)((char*)ref + 0x40) : nullptr;
    if (!c)
        return 0;
    int n = 0;
    out[n++] = c;
    void* ws = ((void*(__thiscall*)(void*))0x0054DDD0)(c);
    void* pc = ws ? *(void**)((char*)ws + 0x34) : nullptr;
    if (pc && pc != c)
        out[n++] = pc;
    return n;
}
inline int UnlistScripted(void* ref)
{
    void* cells[2];
    const int nc = ScriptedListCells(ref, cells);
    int removed = 0;
    for (int i = 0; i < nc; ++i)
    {
        if (!ScriptedRefList(cells[i]))
            continue;
        ((void(__thiscall*)(void*))0x00541AC0)(cells[i]);
        for (int k = 0; k < 256 && ScriptedEntries(cells[i], ref) > 0; ++k, ++removed)
            ((void(__thiscall*)(void*, void*))0x00545590)(cells[i], ref);
        ((void(__thiscall*)(void*))0x00541AE0)(cells[i]);
    }
    if (removed)
        Log("scripted refs: %08X taken off its cells' scripted-ref lists (%d entries)", FormID(ref), removed);
    return removed;
}

// a ref disabled and marked for delete, every way: an actor's talk ended first (EndTalk), off the obstacle manager's
// new-reference list (a freed turret there was read by the AI thread) and its cells' scripted-ref lists
namespace build
{
bool FreeLater(void* r);  // below: moved in the last few frames, so freed once the game has run its move
int ForgetInPackages(void* ref);  // below: who walks to it, follows it or sits on it doesn't any more
}
void DropRef(void* r)
{
    EndTalk(r);
    EndTalksWith(r);
    build::ForgetInPackages(r);
    RunCmd(r, "Disable");
    UnlistObstacle(r);
    UnlistScripted(r);
    if (!build::FreeLater(r))
        RunCmd(r, "MarkForDelete");
}

// 44: every actor the workshop links (settlers, brahmin, attackers, pack brahmin) that is linked to ref moves to its
// next anchor before ref is deleted (nvworkshop.cpp, after every feature's include)
namespace links
{
void BeforeGone(void* ref);
}

namespace build
{
// ---------------------------------------------------------------------------------------------------
// Values

const UInt32 kBenchStubBase = 0x00124824;  // CrateShippingEmpty: the crate base before 11 (CrateBase; 11 migrates)
const UInt32 kStoreCrate = 0xFE00F2E1;     // NVWS_StoreCrate (settlers_esp.py STORE_CRATE): the storage crate's base
const UInt8 kFormTypeContainer = 0x1B;     // TESObjectCONT
const UInt32 kShaderOk = 0x0015FF5F;       // fxCateye: bright green over the whole piece (tested 9 Dec, pms on a static)
const UInt32 kShaderBad = 0x0015FF60;      // fxSpotterShader: red
const UInt32 kHeldBad = 0xFE00F502;        // NVWS_HeldBad (outline_esp.py): fxCateye's whole-surface fill in red
const UInt32 kOutlineOk = 0xFE00F500;      // NVWS_OutlineOk (outline_esp.py): fxCateye's green on the silhouette only
const UInt32 kFlagDeleted = 0x20;
const UInt32 kFlagDisabled = 0x800;
const float kOverlapShrink = 6.f;          // pieces may touch and sink this far into each other before it counts

inline UInt32 FormFlags(void* f) { return *(UInt32*)((char*)f + 0x08); }
inline bool IsGone(void* r) { return !r || (FormFlags(r) & (kFlagDeleted | kFlagDisabled)); }

std::map<std::string, int> g_cues;  // tests: how often each was played
void Cue(const char* sound)
{
    ++g_cues[sound];
    RunCmd(Player(), "PlaySound %s", sound);
}

void Msg(const char* fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    // QueueUIMessage (0x007052f0): text, emotion, icon, sound, seconds, next-to-show
    ((bool(__cdecl*)(const char*, UInt32, const char*, const char*, float, bool))0x007052f0)(buf, 0, nullptr, nullptr,
                                                                                               3.f, false);
    Log("build: %s", buf);
#ifdef NVWS_TESTBUS
    modlab::Out("ws_build msg: %s", buf);
#endif
}

// ---------------------------------------------------------------------------------------------------
// Pieces and their costs

typedef std::vector<std::pair<UInt32, int>> Items;  // (New Vegas item form id, count)
std::map<UInt32, Items> g_pieceCost;                 // piece base, low 24 bits (NVWorkshop.esp)
std::map<UInt32, Items> g_baseCost;                  // any other base by full form id (New Vegas clutter)
std::map<UInt32, Items> g_pieceScrap;                // what scrapping a built piece gives back (24 Dec)
Items g_wireCost;                                    // what stringing one wire takes
std::map<UInt32, std::string> g_itemName;
bool g_costsLoaded = false;

void LoadCosts()
{
    if (g_costsLoaded)
        return;
    g_costsLoaded = true;
    std::string path = g_dir + "Data\\NVWorkshop\\costs.txt";
    FILE* f = fopen(path.c_str(), "r");
    if (!f)
    {
        Log("build: no %s (pieces are free)", path.c_str());
        return;
    }
    char line[512];
    int pieces = 0, bases = 0;
    while (fgets(line, sizeof line, f))
    {
        std::vector<std::string> t;
        for (char* p = strtok(line, " \t\r\n"); p; p = strtok(nullptr, " \t\r\n"))
            t.push_back(p);
        if (t.empty() || t[0][0] == '#')
            continue;
        if (t[0] == "item" && t.size() >= 3)
        {
            std::string n = t[2];
            for (size_t i = 3; i < t.size(); ++i)
                n += " " + t[i];
            g_itemName[ModID(strtoul(t[1].c_str(), nullptr, 16))] = n;  // ModID: the mod's own items (FE...)
            continue;
        }
        const bool nv = t[0] == "nv", back = t[0] == "scrap", wire = t[0] == "wire";
        size_t i = nv || back ? 1 : 0;
        if (i >= t.size())
            continue;
        UInt32 id = wire ? 0 : strtoul(t[i].c_str(), nullptr, 16);
        Items items;
        for (i = i + 1; i + 1 < t.size() && t[i][0] != ';'; i += 2)
            items.push_back({ModID(strtoul(t[i].c_str(), nullptr, 16)), atoi(t[i + 1].c_str())});
        if (wire)
            g_wireCost = items;
        else if (back)
            g_pieceScrap[id & 0xFFFFFFu] = items;
        else if (nv)
            g_baseCost[id] = items, ++bases;
        else
            g_pieceCost[id & 0xFFFFFFu] = items, ++pieces;
    }
    fclose(f);
    Log("build: costs for %d pieces, %d other bases, %u item names", pieces, bases, (unsigned)g_itemName.size());
}

std::string ItemName(UInt32 id)
{
    auto it = g_itemName.find(id);
    if (it != g_itemName.end())
        return it->second;
    char b[16];
    snprintf(b, sizeof b, "%08X", id);
    return b;
}

// A workshop piece: a base whose first source file (TESForm +0x10, TESFile +0x20 name) is NVWorkshop.esp,
// not the mod's own other records (0xE000 and up: the pieces' outlines, the components, the wires, the power light). PieceBaseFile reads the
// form only (47: OnRefSet3D calls it); IsPieceBase caches the answer.
bool PieceBaseFile(void* base)
{
    if (!base)
        return false;
    const char* file = *(const char**)((char*)base + 0x10);
    return file && _stricmp(file + 0x20, "NVWorkshop.esp") == 0 && (FormID(base) & 0xFFFFFFu) < 0xE000u;
}
std::map<UInt32, bool> g_isPiece;
bool IsPieceBase(void* base)
{
    if (!base)
        return false;
    UInt32 id = FormID(base);
    auto it = g_isPiece.find(id);
    if (it != g_isPiece.end())
        return it->second;
    bool r = PieceBaseFile(base);
    g_isPiece[id] = r;
    return r;
}
inline bool IsPiece(void* ref) { return ref && IsPieceRefType(FormType(ref)) && IsPieceBase(BaseForm(ref)); }

const Items* CostOf(UInt32 baseID)
{
    LoadCosts();
    void* b = LookupForm(baseID);
    if (b && IsPieceBase(b))
    {
        auto it = g_pieceCost.find(baseID & 0xFFFFFFu);
        return it == g_pieceCost.end() ? nullptr : &it->second;
    }
    auto it = g_baseCost.find(baseID);
    return it == g_baseCost.end() ? nullptr : &it->second;
}

// ---------------------------------------------------------------------------------------------------
// The workbench (stand-in) and its inventory

UInt32 g_benchID = 0;

template <class Fn>
void ForEachDynRef(Fn&& fn)
{
    refs::Walk(refs::kDyn, fn);  // objects and creatures (the turrets), with a base
}

// Every person and creature: those the game runs (ProcessLists 0x011E0E80's list, all four kinds of process, companions and
// wild ones too) and the created ones it doesn't. (ForEachDynRef is for pieces: it passes people over, so until 24 Dec what
// a settler held of a piece that went was never let go: page_test, the workbench deleted under three settlers walking to it.)
template <class Fn>
void ForEachActorRef(Fn&& fn)
{
    std::set<UInt32> seen;
    auto one = [&](void* f) {
        if (f && IsActorRef(f) && BaseForm(f) && !IsGone(f) && seen.insert(FormID(f)).second)
            fn(f);
    };
    one(Player());
    char* arr = (char*)0x011E0E80 + 4;
    const unsigned tail = ((unsigned(__thiscall*)(void*, int))0x005BE5C0)(arr, 3);
    for (unsigned i = 0; i < tail; ++i)
        one(((void*(__thiscall*)(void*, unsigned))0x00968670)(arr, i));
    refs::Walk(refs::kActor, one);
}

// Place a ref of base `baseID` on the ground `dist` units ahead of the player, levelled. Returns nothing: the new ref is
// found by its base form afterwards (the placer lends the spot and the player's yaw, level: 51m).
void PlaceAhead(UInt32 baseID, float dist)
{
    void* p = Player();
    if (!p)
        return;
    float* pos = RefPos(p);
    float yaw = RefRot(p)[2];
    float x = pos[0] + sinf(yaw) * dist, y = pos[1] + cosf(yaw) * dist, z = pos[2];
    GroundAt(p, x, y, pos[2], &z);
    const float at[3] = {x, y, z};
    placer::PlaceAtMe(baseID, at, yaw);
}

void DeleteRef(void* ref);
void Persist(void* ref);

// BenchRef's crate under each settlement's bench, and that bench, by site (cleared at a load)
struct Under
{
    UInt32 crate = 0, bench = 0;
};
std::vector<Under> g_under;
int g_crateMigrated = 0;                  // tests: old saves' crates moved into NVWS_StoreCrate

// The storage crate's base: NVWS_StoreCrate, or CrateShippingEmpty with an NVWorkshop.esp from before 11.
UInt32 CrateBase()
{
    const UInt32 own = ModID(kStoreCrate);
    void* f = LookupForm(own);
    if (f && FormType(f) == kFormTypeContainer)
        return own;
    static bool s_told = false;
    if (!s_told)
    {
        s_told = true;
        Log("build: NVWorkshop.esp has no CONT 0xF2E1 (tools/settlers_esp.py): the storage crate stays a "
            "CrateShippingEmpty, taken only from under the bench");
    }
    return kBenchStubBase;
}
inline bool IsCrateBase(UInt32 bid) { return bid == kBenchStubBase || bid == CrateBase(); }

// A new crate of `base`, hidden 300 units under the bench `mb` standing at bp (an activator holds no items; bp is the
// bench's target when it was just placed: menu::BenchPos, review15 S3). PlaceAhead, then found by its base as the id
// that wasn't there before (nvws::refs::NewRef: FF ids are reused, 20), then moved. The player is its owner
// (SetOwnership, A's review14 O1; F4's SetActorOwner at the claim, ws 542): no New Vegas exterior cell is owned, so it
// is never theft either way. Persistent at once (SetRefPersists), as the benches.
UInt32 PlaceUnder(UInt32 base, void* mb, const float bp[3])
{
    std::vector<unsigned> before, after;  // the new crate: the id that wasn't there before (FF ids are reused: 20)
    ForEachDynRef([&](void* f) {
        void* b = BaseForm(f);
        if (b && FormID(b) == base)
            before.push_back(FormID(f));
    });
    PlaceAhead(base, 150.f);
    ForEachDynRef([&](void* f) {
        void* b = BaseForm(f);
        if (b && FormID(b) == base && !(FormFlags(f) & kFlagDeleted))
            after.push_back(FormID(f));
    });
    const UInt32 id = PickNewRef("build: crate", base, before, after);
    if (void* r = id ? LookupForm(id) : nullptr)
    {
        // persistent from the moment it is made, as the benches are (menu::PlaceBenchAt): PersistSweep's every-3-s pass
        // came too late for a claim followed by a fast travel within 3 s, where the crate unloaded with its cell and
        // BenchRef(site) found nothing from afar (the menu session, 11 Dec)
        SetRefPersists(r, true);
        MoveStaticRef(r, bp[0], bp[1], bp[2] - nvws::stores::kUnder, 0.f);
        RunCmd(r, "SetOwnership");
        Log("build: the workbench's storage crate %08X (base %08X) under %08X", id, base, FormID(mb));
    }
    return id;
}

// Wolfhorn's index (as settlers::WolfSite, which is included later) and whether a site may have a crate: Wolfhorn, the
// starting settlement, or a claimed one (review15 S5; F4 has no container before the claim, BENCHES.md D5)
int WolfIdx()
{
    int w = settle::Find("wolfhorn");
    return w >= 0 ? w : 0;
}
bool MayHaveCrate(int site) { return site == WolfIdx() || settle::Owned(site); }

// A settlement's storage crate (BENCHES.md D3, D8): the crate hidden under that settlement's workbench. The workbench
// (NVWS_Workbench, or an old save's WorkBench) is an activator, and an activator holds no items (AddItem on it, then
// GetItemCount: 0, 10 Dec), so the stores live in a crate 300 units under it, found again by its base and its x, y under
// the bench (nvws::stores::PickCrate; 11 migrates an old save's CrateShippingEmpty once). create: place it if there is
// none, only for Wolfhorn or a claimed site (S5).
// Without a workbench, Wolfhorn alone has the stand-in crate (the tests' `ws_menu_bench del`; APPROX(test-stand-in)):
// one of the crate's base that is under no settlement's bench or spot (review15 S4), placed ahead of the player only
// while automatic bench placing is off (the tests turn it off with that verb; in a game a missing bench means no crate,
// and the update has no container, as F4's).
void* BenchRef(int site, bool create)
{
    nvws::benches::CrateCase cc;  // the decision is nvws::benches::PlanCrate (lanes/port/benches_test.cpp)
    cc.wolf = site == WolfIdx(), cc.owned = settle::Owned(site), cc.create = create, cc.autoBenchOff = !menu::g.autoBench;
    if ((int)g_under.size() < menu::NSites())
        g_under.resize(menu::NSites());
    float bp[3];
    void* mb = menu::WorkbenchOf(site);
    if (mb && menu::BenchPos(site, bp))
    {
        Under& u = g_under[site];
        const UInt32 own = CrateBase();
        UInt32 id = 0;
        bool old = false;  // an old save's crate (CrateShippingEmpty) while our base exists: migrated when create
        // remembered: a second look in the same frame once missed the new crate and placed another (three in one bus request, 10 Dec;
        // moves were the console's then, and showed a frame later).
        // Checked by base: the cache is cleared at a load, and a ref of another base is never a crate of ours.
        if (u.crate && u.bench == FormID(mb))
        {
            void* r = RefByID(u.crate);  // a reference still (20)
            void* b = r ? BaseForm(r) : nullptr;
            const UInt32 bid = b ? FormID(b) : 0;
            if (r && !(FormFlags(r) & kFlagDeleted) && (bid == own || bid == kBenchStubBase))
                id = u.crate, old = bid != own;
            else
                u.crate = 0;
        }
        if (!id)
        {
            std::vector<nvws::stores::CrateRef> refs;
            ForEachDynRef([&](void* f) {
                void* b = BaseForm(f);
                const UInt32 bid = b ? FormID(b) : 0;
                if (bid != own && bid != kBenchStubBase)
                    return;
                const float* fp = RefPos(f);
                nvws::stores::CrateRef c;
                c.id = FormID(f), c.base = bid, c.x = fp[0], c.y = fp[1], c.z = fp[2];
                c.deleted = (FormFlags(f) & kFlagDeleted) != 0;
                refs.push_back(c);
            });
            const nvws::stores::CratePick pk = nvws::stores::PickCrate(refs, bp, own, kBenchStubBase);
            if (pk.at >= 0)
                id = refs[pk.at].id, old = pk.migrate;
        }
        cc.bench = true, cc.found = id != 0, cc.old = old;
        const nvws::benches::CrateAct act = nvws::benches::PlanCrate(cc);
        if (act == nvws::benches::kMigrate)
        {
            // once per old save: everything in the old crate (components, food, water, scrap, caps; its base holds
            // nothing) into a new crate of our base, in its own order, then the old crate deleted
            if (UInt32 nid = PlaceUnder(own, mb, bp))
            {
                void* o = LookupForm(id);
                RunCmd(o, "RemoveAllItems %08X", nid);
                DeleteRef(o);
                ++g_crateMigrated;
                Log("build: the old storage crate %08X (CrateShippingEmpty) moved into %08X (NVWS_StoreCrate)", id,
                    nid);
                id = nid, old = false;
            }
        }
        if (act == nvws::benches::kPlace)
            id = PlaceUnder(own, mb, bp);
        if (id)
        {
            u.crate = id, u.bench = FormID(mb);
            return LookupForm(id);
        }
        return nullptr;  // a bench without a crate yet (create false, or an unclaimed site): never the stand-in
    }
    const nvws::benches::CrateAct act = nvws::benches::PlanCrate(cc);
    if (act == nvws::benches::kNone)
        return nullptr;  // only Wolfhorn has a stand-in
    // the stand-in. With our base only a crate of ours is taken; with an NVWorkshop.esp from before 11 any
    // CrateShippingEmpty is, as before (logged by CrateBase). Never one under a settlement's bench or spot.
    const UInt32 base = CrateBase();
    if (g_benchID)
    {
        void* r = LookupForm(g_benchID);
        void* b = r ? BaseForm(r) : nullptr;
        if (r && b && IsCrateBase(FormID(b)) && !(FormFlags(r) & kFlagDeleted) &&
            !menu::NearAnyBench(RefPos(r)[0], RefPos(r)[1]))
            return r;
        g_benchID = 0;
    }
    UInt32 found = 0;
    ForEachDynRef([&](void* f) {
        void* b = BaseForm(f);
        if (b && FormID(b) == base && !(FormFlags(f) & kFlagDeleted) && !menu::NearAnyBench(RefPos(f)[0], RefPos(f)[1]))
            found = FormID(f);
    });
    if (!found && act == nvws::benches::kStandInPlace)
    {
        std::vector<unsigned> before, after;  // as PlaceUnder (20)
        ForEachDynRef([&](void* f) {
            void* b = BaseForm(f);
            if (b && FormID(b) == base)
                before.push_back(FormID(f));
        });
        PlaceAhead(base, 150.f);
        ForEachDynRef([&](void* f) {
            void* b = BaseForm(f);
            if (b && FormID(b) == base && !(FormFlags(f) & kFlagDeleted))
                after.push_back(FormID(f));
        });
        found = PickNewRef("build: stand-in", base, before, after);
        if (void* r = found ? LookupForm(found) : nullptr)
        {
            // never left where a settlement's crate would be (S4: it would not be found again, and another placed)
            float* rp = RefPos(r);
            float x = rp[0], y = rp[1];
            for (int k = 0; k < 8 && menu::NearAnyBench(x, y); ++k)
                x += 100.f;
            MoveStaticRef(r, x, y, rp[2], RefRot(Player())[2] * 57.29578f + 180.f);
            Persist(r);
            Log("build: placed the stand-in workbench %08X", found);
        }
    }
    g_benchID = found;
    return found ? LookupForm(found) : nullptr;
}
// here's crate (the settlement the player is in, else Wolfhorn): the test verbs and the callers that mean "here"
void* BenchRef(bool create = true) { return BenchRef(menu::Here(), create); }

int ItemCount(void* cont, UInt32 itemID)
{
    void* item = LookupForm(itemID);
    if (!cont || !item)
        return 0;
    double r = 0;
    // GetItemCount's body (0x0059d8e0, called by the script command 0x005c6a70): ref, item or form list, unused, result
    ((bool(__cdecl*)(void*, void*, void*, double*))0x0059d8e0)(cont, item, nullptr, &r);
    return (int)(r + 0.5);
}

// What a settlement is short of for one of baseID ("" = can afford; no cost table = free). Its workbench, the linked ones
// and the player's bag pay, junk too (ws_stock.inc).
std::string Shortfall(UInt32 baseID, int site)
{
    const Items* c = CostOf(baseID);
    return c ? stock::Shortfall(*c, site) : "";
}

std::string ItemsText(const Items& items)
{
    std::string s;
    for (const auto& it : items)
    {
        char b[160];
        snprintf(b, sizeof b, "%s%d %s", s.empty() ? "" : ", ", it.second, ItemName(it.first).c_str());
        s += b;
    }
    return s.empty() ? "nothing" : s;
}

// Put base's components into the container. Returns the number of items given, or -1 if the base has no component
// table or there is no container. 47b (review36 N2): no fallback to here's crate for a null container (BenchRef()):
// no caller passed one, and it would have picked here, not the open site. (The clutter module has its own.)
int GiveItems(const Items& items, void* cont)
{
    if (!cont)
        return -1;
    int n = 0;
    for (const auto& it : items)
        if (it.second > 0)
        {
            RunCmd(cont, "AddItem %08X %d 1", ModID(it.first), it.second);
            n += it.second;
        }
    return n;
}
int GiveComponents(UInt32 baseFormID, void* containerRef)
{
    const Items* c = CostOf(baseFormID);
    return c ? GiveItems(*c, containerRef) : -1;
}

// What scrapping a BUILT piece gives back (24 Dec; before, its whole cost): costs.txt's scrap lines, worked out by
// tools/costs.py as GetAdjustedScrapCount 0x140665370 does: half of each part, cut to a whole number, a component's
// again by its scrap scalar (steel, wood, cloth, rubber 1; concrete, ceramic, leather, plastic 0.5; the rest 0).
// Storing and moving cost nothing, as in Fallout 4. It has no undo: a piece placed by mistake is moved or stored for
// free, or scrapped at this loss (ScrapReference 0x1402084c0 looks at no time or "just placed" flag). A piece without
// a line (an older costs.txt): half of its cost, cut.
Items ScrapOf(UInt32 baseFormID)
{
    const Items* c = CostOf(baseFormID);  // (loads the table)
    auto it = g_pieceScrap.find(baseFormID & 0xFFFFFFu);
    if (it != g_pieceScrap.end())
        return it->second;
    Items half;
    if (c)
        for (const auto& i : *c)
            if (i.second / 2 > 0)
                half.push_back({i.first, i.second / 2});
    return half;
}

bool TakeComponents(UInt32 baseID, int site)
{
    const Items* c = CostOf(baseID);
    return !c || stock::Take(*c, site);
}

// Building gives XP (12 Dec, the port audit's Placing): Workshop::PlaceCurrentReference (0x14020cda0) calls
// RewardWorkshopExperience (0x1401fc400) for a new piece whose recipe's components it took (not a stored piece, not
// with bInfiniteItems): floor(value x fWorkshopExperienceMult + fWorkshopExperienceBase), 0 to fWorkshopExperienceMax
// (Fallout4.esm: 0.1, 2, 25), value the recipe's components' summed value (TESValueForm::GetFormValue 0x140169b10),
// given through Actor::RewardExperience; here the console's RewardXP. Data\NVWorkshop\xp.txt (tools/xpfile.py) has
// each piece's; a base with no line (New Vegas's own models: no F4 recipe) gives the base, 2: APPROX(nv-models).
std::map<UInt32, int> g_xp;  // piece fid (low 24 bits) -> XP
bool g_xpLoaded = false;
int g_xpGiven = 0, g_xpLast = 0;  // tests: XP given since the game started, the last placing's

int XpOf(UInt32 baseID)
{
    if (!g_xpLoaded)
    {
        g_xpLoaded = true;
        if (FILE* f = fopen((g_dir + "Data\\NVWorkshop\\xp.txt").c_str(), "r"))
        {
            char line[256];
            unsigned fid;
            int xp;
            while (fgets(line, sizeof line, f))
                if (line[0] != '#' && sscanf(line, "%x %d", &fid, &xp) == 2)
                    g_xp[fid & 0xFFFFFFu] = xp;
            fclose(f);
        }
        Log("build: building XP for %u pieces", (unsigned)g_xp.size());
    }
    void* b = LookupForm(baseID);
    auto it = b && IsPieceBase(b) ? g_xp.find(baseID & 0xFFFFFFu) : g_xp.end();
    return it != g_xp.end() ? it->second : 2;
}

void RewardBuildXP(UInt32 baseID)
{
    g_xpLast = XpOf(baseID);
    if (g_xpLast > 0)
        RunCmd(Player(), "RewardXP %d", g_xpLast);
    g_xpGiven += g_xpLast;
    Log("build: built %08X: %d XP", baseID, g_xpLast);
}

// ---------------------------------------------------------------------------------------------------
// Outline (effect shader on the ref: 0 off, 1 green, 2 red); also for phase 2 (the selected settler)

std::map<UInt32, int> g_outline;
const int kOutlineLines = 8;  // + 1, 2, 3, 4: that state shown by the piece's own lines (ws_ghost.inc)
int ShownState(int v) { return v > kOutlineLines ? v - kOutlineLines : v; }

// Fallout 4 outlines the held piece (bWorkshopShaderOutlineByDefault 1; SetVATShaderColor 1 placeable, 3 not). Ours:
// As Fallout 4 draws them (audit/HUD_F4.md, f4_placing_new, f4_move_mode, f4_store_confirm): a held piece solid
// green (1) or red (2), New Vegas's own shaders over the whole piece; a placed piece under the crosshair (3) outlined by
// lines along its edges (ws_ghost.inc); a settler, or without the lines' data, by NVWorkshop.esp's edge-only green (outline_esp.py: fxCateye's edge narrowed to the silhouette) when the lab has it,
// else New Vegas's own. APPROX(outline-shader): an edge effect, not F4's outline pass; the red one pulses (fxSpotterShader).
UInt32 OutlineShader(int st)
{
    if (st == 3)
    {
        const UInt32 own = ModID(kOutlineOk);
        if ((own >> 24) != 0xFE && LookupForm(own))
            return own;
        return kShaderOk;
    }
    if (st == 2)  // red where it can't go: the green's own fill in red when the lab has it (F4's red), else New Vegas's
    {
        const UInt32 own = ModID(kHeldBad);
        if ((own >> 24) != 0xFE && LookupForm(own))
            return own;
        return kShaderBad;
    }
    return kShaderOk;
}

void Outline(void* ref, int st)
{
    if (!ref)
        return;
    UInt32 id = FormID(ref);
    auto it = g_outline.find(id);
    int cur = it == g_outline.end() ? 0 : it->second;
    if (cur == st || (st && cur == kOutlineLines + st))
        return;
    if (FormFlags(ref) & kFlagDeleted)  // on its way out: DeleteRef took its outline off already
    {
        g_outline.erase(id);
        return;
    }
    if (cur > kOutlineLines && st)  // the same piece, another colour
    {
        ghost::Paint(id, st);
        g_outline[id] = kOutlineLines + st;
        return;
    }
    if (cur > kOutlineLines)
        ghost::TakeOff(id);
    else if (cur)
        RunCmd(ref, "sms %08X", OutlineShader(cur));
    if (st && ghost::Wear(ref))
    {
        ghost::Paint(id, st);
        g_outline[id] = kOutlineLines + st;
    }
    else if (st)
    {
        RunCmd(ref, "pms %08X", OutlineShader(st));
        g_outline[id] = st;
    }
    else
        g_outline.erase(id);
}

// ---------------------------------------------------------------------------------------------------
// Navmesh obstacles

int g_obsAdds = 0, g_obsOnLoad = 0, g_obsRemoves = 0, g_obsActorsSkipped = 0;
// 52g, test builds only (ws_build_obs_actors register): the old registration, for the repro
bool g_obsRegisterActors = false;
std::mutex g_queueLock;
std::vector<UInt32> g_loaded;  // dynamic refs whose 3D loaded (OnRefSet3D), handled next frame on the main thread

// 52g: never an actor (the turrets: ACRE pieces). The engine takes a ref into its obstacle map only once it has obstacle
// data, which needs a base with the obstacle flag (0x02000000); no creature or NPC base has it (CrTurret01 0007B235:
// flags 00000000), so an actor stays on the new-reference list for as long as it lives, read every update, and gives no
// navmesh cut. New Vegas's own turrets are never obstacles; actors keep apart through their own avoidance.
// Doors (13 Dec, the creator: whether settlers open the new doors or walk round them). A placed door was cut out of the
// navmesh like a wall (0x006c0c30): no triangle under a closed door, so no path through it and settlers went round (or
// stayed shut in). The engine treats its own doors otherwise. At a cell's load (UpdateNavMeshObstacles 0x005575d0) a
// door that stands open and swings (not sliding: TESObjectDOOR 0x00518080, flag 0x10) is cut by its open leaf, and a
// closed one goes to UpdateDoorObstacle (0x006c0f10): any cut taken back out, and the triangles under it marked closed
// for that door (NavMesh::AddDoorObstacle 0x006997e0, triangle flag 0x1000, NavMeshClosedDoorInfo), which a path may
// cross; the actor opens the door on the way (ClosedDoorPathFilter). When the door's Open or Close sequence ends, the
// engine switches it itself (ProcessOpenCloseEvent 0x0047ac70, under bCutDoors:Pathfinding, default 1: 0x006c0dc0 on
// open, 0x006c0f10 on close). Gone or disabled, a door leaves through 0x006c1060 (the cut and the closed-door marks).
bool IsDoorRef(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    return b && FormType(b) == 0x1C;
}
bool DoorStandsOpen(void* ref)  // BGSOpenCloseForm::GetOpenState (0x0047b250) == OPEN, a swinging door
{
    void* b = BaseForm(ref);
    return ((int(__cdecl*)(void*))0x0047b250)(ref) == 1 && !((bool(__thiscall*)(void*))0x00518080)(b);
}
int g_obsDoors = 0;
bool (*g_navOwns)(void* ref) = nullptr;  // ws_navbuild.inc cuts the navmesh for this piece itself

void RegisterObstacle(void* ref)
{
    if (g_navOwns && g_navOwns(ref))
        return;
    if (IsActorRef(ref) && !g_obsRegisterActors)
    {
        ++g_obsActorsSkipped;
        return;
    }
    if (IsDoorRef(ref) && !DoorStandsOpen(ref))
    {
        if (void* mgr = GetNavMeshObstacleManager())
        {
            ((void(__thiscall*)(void*, void*))0x006c0f10)(mgr, ref);  // UpdateDoorObstacle: a closed door
            ++g_obsDoors;
        }
        return;
    }
    if (void* mgr = GetNavMeshObstacleManager())
    {
        AddGeneralObstacleReference(mgr, ref);  // 0x006c0c30: queued on +0x2C, taken into map +0x1C by the manager
        ++g_obsAdds;
    }
}

// Before another game is loaded (24 Dec): our refs off the new-reference list (+0x2C). The manager takes a ref off that list
// once it has obstacle data; a piece without any (a rug, a crop: nothing to walk round) stays on it as long as it lives, and
// the destructor takes off only refs whose base has the obstacle flag, none of ours. So the load freed them on the list,
// and its next update read them: a crash at PostLoadGame, loading one base after another (Spring Mt., then Wolfhorn: 3 of 3).
int g_obsBeforeLoad = 0;
void UnlistAll()
{
    void* mgr = GetNavMeshObstacleManager();
    if (!mgr)
        return;
    std::vector<void*> ours;
    EnterCriticalSection((CRITICAL_SECTION*)mgr);
    int k = 0;
    for (UInt32* node = (UInt32*)((char*)mgr + 0x2C); node && k < 65536; node = (UInt32*)(uintptr_t)node[1], ++k)
        if (void* ref = (void*)(uintptr_t)node[0])
            if ((FormID(ref) & 0xFF000000u) == 0xFF000000u)
                ours.push_back(ref);
    LeaveCriticalSection((CRITICAL_SECTION*)mgr);
    for (void* r : ours)
        ((void(__thiscall*)(void*, void*))0x006c0c80)(mgr, r);
    g_obsBeforeLoad = (int)ours.size();
    if (!ours.empty())
        Log("build: %d refs without obstacle data taken off the obstacle manager's new-reference list before the game goes", (int)ours.size());
}

void UnregisterObstacle(void* ref)
{
    if (void* mgr = GetNavMeshObstacleManager())
    {
        // 0x006c0c80, the engine's counterpart of 0x006c0c30: takes the ref off the pending list (+0x2C), turns off its
        // obstacle bodies and queues its form id (+0x34) for the manager's next update (0x006c3640) to remove. Calling
        // the removal itself (0x006c1590) from here crashed the game a second later (9 Dec): it belongs in that update.
        if (IsDoorRef(ref))
            ((void(__thiscall*)(void*, void*))0x006c1060)(mgr, ref);  // a door: its cut and its closed-door marks
        else
            ((void(__thiscall*)(void*, void*))0x006c0c80)(mgr, ref);
        ++g_obsRemoves;
    }
}

// Is the ref in the obstacle map (+0x1C, keyed by form id)? NiTMapBase::GetAt (0x006c62d0) hands back a NiPointer: the
// count it adds is taken off again (the map still holds its own).
bool IsObstacle(void* ref)
{
    void* mgr = GetNavMeshObstacleManager();
    if (!mgr || !ref)
        return false;
    void* o = nullptr;
    bool in = ((bool(__thiscall*)(void*, UInt32, void**))0x006c62d0)((char*)mgr + 0x1c, FormID(ref), &o);
    if (o)
        InterlockedDecrement((volatile LONG*)((char*)o + 4));
    return in && o;
}

// ---------------------------------------------------------------------------------------------------
// Hooks for other features (phase 2: settle::OnPlaced / OnRemoved)

std::vector<void (*)(void*)> g_onPlaced, g_onRemoved;
void AddPlacedHook(void (*fn)(void*)) { g_onPlaced.push_back(fn); }
void AddRemovedHook(void (*fn)(void*)) { g_onRemoved.push_back(fn); }
std::vector<void (*)(void*)> g_onBuilt;  // a new piece put down (not a move): F4's HandleCreation(bNewlyBuilt)
void AddBuiltHook(void (*fn)(void*)) { g_onBuilt.push_back(fn); }
// a moved actor piece made again at its spot (RemadeHere): the features' records move from the old ref to the new one
std::vector<void (*)(UInt32, UInt32)> g_onRemade;
void AddRemadeHook(void (*fn)(UInt32 was, UInt32 made)) { g_onRemade.push_back(fn); }
// a ref deleted (DeleteRef): the game hands its form id to the next ref made, so records by form id go with it
std::vector<void (*)(UInt32)> g_onDeleted;
void AddDeletedHook(void (*fn)(UInt32 id)) { g_onDeleted.push_back(fn); }

// Every placed piece (enabled, not deleted), the held new piece excluded.
template <class Fn>
void ForEachPlaced(Fn&& fn);

// ---------------------------------------------------------------------------------------------------
// The build hold

enum Kind
{
    kNone,
    kNew,   // a new or stored piece: costs (new only) are taken on drop
    kMove,  // a placed piece picked up: drop is free, cancel puts it back
};

struct BuildState
{
    Kind kind = kNone;
    UInt32 refID = 0;
    UInt32 baseID = 0;
    bool fromStore = false;
    float ox = 0, oy = 0, oz = 0, oyaw = 0;  // kMove: where it was
    bool valid = true, affordable = true;
    std::string why;
    DWORD lastCheck = 0;
    int shown = 0;    // the outline shown (1 green, 2 red; 0 none yet)
    int against = 0;  // evaluations in a row that disagreed with it
    bool expanded = false;  // kMove: the whole structure's (Expand: once per edit, ProcessExpandActiveEdit's flag)
} g_b;

bool g_mode = false;     // build mode: keys and the crosshair highlight (the menu turns it on)
void RepairKeys(void* target);  // ws_daily.inc: a damaged piece under the crosshair offers repair (R)
bool NeedsRepair(void* piece);  // ws_daily.inc: damaged, destroyed, or a dead turret
UInt32 g_targetID = 0;   // highlighted piece under the crosshair (build mode, not holding)

template <class Fn>
void ForEachPlaced(Fn&& fn)
{
    refs::Walk(refs::kOurs, [&](void* f) {  // (fn may place or delete one)
        if (!IsGone(f) && IsPiece(f) && !(g_b.kind == kNew && FormID(f) == g_b.refID))
            fn(f);
    });
}

// A piece's footprint: a rectangle in x, y (turned by its yaw) and a height interval, from snap.txt's @bounds.
struct Box2
{
    float cx, cy, ax[2], ay[2], hx, hy, z0, z1;
};

bool MakeBox(void* ref, const float pos[3], float psi, float shrink, Box2& b)
{
    const std::vector<float>* bb = BoundsOf(ref);
    if (!bb)
        return false;
    const std::vector<float>& B = *bb;
    float c = cosf(psi), s = sinf(psi);
    b.ax[0] = c, b.ax[1] = -s;  // local x in world (SnapWorld's rotation)
    b.ay[0] = s, b.ay[1] = c;
    float lx = (B[0] + B[3]) / 2, ly = (B[1] + B[4]) / 2;
    b.cx = pos[0] + lx * c + ly * s;
    b.cy = pos[1] - lx * s + ly * c;
    b.hx = std::max(0.f, (B[3] - B[0]) / 2 - shrink);
    b.hy = std::max(0.f, (B[4] - B[1]) / 2 - shrink);
    b.z0 = pos[2] + std::max(B[2], BaseZ(ref)) + shrink;  // (what is under its base is in what it stands on)
    b.z1 = pos[2] + B[5] - shrink;
    return true;
}

// Workshop::GetRestrictedBuildRadius (0x140205540, decompiled): a turret (an immobile actor), flora (FLOR) and a piece
// with the keyword WorkshopUseMinimumBuildRadius keep other pieces out to their 3D bound radius, capped at
// fWorkshopRestrictedBuildMaxTurretRadius 70, ...MaxFloraRadius 50 and ...MaxKeywordRadius 50; anything else 0.
// CheckBuildRadius (0x140205610, decompiled) asks havok for anything within it (getClosestPoints), and its
// collector's addHit (0x140251230, decompiled) counts only the refs whose own radius is not 0. The radius is the 3D's
// bound radius (`Get3D(ref)->radius`, 0x140205540), capped as above: the same here from New Vegas's NiAVObject world
// bound (+0x20, NiSphere: centre, radius); without 3D, half the @bounds box's diagonal (APPROX(radius-no-3d)). The
// kinds of flora and keyword come from Fallout4.esm (snapprops.txt, gen_snapprops.py); the actor test's second
// condition (0x1401eecf0, still open) isn't read: every placed creature piece (our turrets) counts.
float RestrictedRadius(void* ref)
{
    float cap = 0.f;
    if (FormType(ref) == kFormType_Creature)
        cap = 70.f;
    else if (const SnapProps* sp = SnapPropsOf(ref))
        cap = sp->restricted == 2 ? 50.f : sp->restricted == 3 ? 50.f : 0.f;
    if (cap <= 0.f)
        return 0.f;
    if (void* n = Get3D(ref))
        if (const float* wb = *(const float**)((char*)n + 0x20))
            if (wb[3] > 0.f)
                return std::min(cap, wb[3]);
    const std::vector<float>* bb = BoundsOf(ref);
    if (!bb)
        return cap;
    const std::vector<float>& B = *bb;
    const float dx = B[3] - B[0], dy = B[4] - B[1], dz = B[5] - B[2];
    return std::min(cap, 0.5f * sqrtf(dx * dx + dy * dy + dz * dz));
}

// how far a point is from a box (0 inside)
float PointBoxDist(const Box2& b, const float p[3])
{
    const float dx = p[0] - b.cx, dy = p[1] - b.cy;
    const float u = fabsf(dx * b.ax[0] + dy * b.ax[1]) - b.hx, v = fabsf(dx * b.ay[0] + dy * b.ay[1]) - b.hy;
    const float w = p[2] < b.z0 ? b.z0 - p[2] : p[2] > b.z1 ? p[2] - b.z1 : 0.f;
    const float uu = std::max(0.f, u), vv = std::max(0.f, v);
    return sqrtf(uu * uu + vv * vv + w * w);
}

// a piece's middle (its @bounds box's centre, or its origin)
void MiddleOf(void* ref, const float pos[3], float psi, float out[3])
{
    out[0] = pos[0], out[1] = pos[1], out[2] = pos[2];
    if (const std::vector<float>* bb = BoundsOf(ref))
    {
        const std::vector<float>& B = *bb;
        const float lx = (B[0] + B[3]) / 2, ly = (B[1] + B[4]) / 2, c = cosf(psi), sn = sinf(psi);
        out[0] += lx * c + ly * sn, out[1] += -lx * sn + ly * c, out[2] += (B[2] + B[5]) / 2;
    }
}

bool Overlap(const Box2& a, const Box2& b)
{
    if (a.z1 <= b.z0 || b.z1 <= a.z0)
        return false;
    float d[2] = {b.cx - a.cx, b.cy - a.cy};
    const float* axes[4] = {a.ax, a.ay, b.ax, b.ay};
    for (const float* A : axes)
    {
        float ra = a.hx * fabsf(a.ax[0] * A[0] + a.ax[1] * A[1]) + a.hy * fabsf(a.ay[0] * A[0] + a.ay[1] * A[1]);
        float rb = b.hx * fabsf(b.ax[0] * A[0] + b.ax[1] * A[1]) + b.hy * fabsf(b.ay[0] * A[0] + b.ay[1] * A[1]);
        if (fabsf(d[0] * A[0] + d[1] * A[1]) > ra + rb)
            return false;
    }
    return true;
}

// The pieces' collision against each other, part by part (boxes.txt), where Fallout 4 asks Havok for the refs the held
// shape meets (Update 0x1401ef4e0): asked only when their footprints (above) overlap, so a room can be furnished and a
// wall can't be walked through. APPROX(boxes): upright boxes for convex parts. The held one's boxes give both shrinks,
// so what stands on a floor's top or touches a wall is free, and the other's gaps stay closed.
bool PartBox(void* ref, const float* v, const float pos[3], float c, float s, float shrink, Box2& b)
{
    b.ax[0] = c, b.ax[1] = -s, b.ay[0] = s, b.ay[1] = c;
    const float lx = (v[0] + v[3]) / 2, ly = (v[1] + v[4]) / 2;
    b.cx = pos[0] + lx * c + ly * s, b.cy = pos[1] - lx * s + ly * c;
    b.hx = std::max(0.f, (v[3] - v[0]) / 2 - shrink), b.hy = std::max(0.f, (v[4] - v[1]) / 2 - shrink);
    b.z0 = pos[2] + std::max(v[2], BaseZ(ref)) + shrink, b.z1 = pos[2] + v[5] - shrink;
    return v[5] > BaseZ(ref);
}
bool PartsMeet(void* held, const float pos[3], float psi, void* o, float shrink)
{
    auto parts = [](void* r) {
        auto it = g_boxes.find(FormID(BaseForm(r)) & 0xFFFFFFu);
        return it != g_boxes.end() ? &it->second : BoundsOf(r);
    };
    const std::vector<float>*mine = parts(held), *its = parts(o);
    if (!mine || !its)
        return true;
    const float ch = cosf(psi), sh = sinf(psi), co = cosf(RefRot(o)[2]), so = sinf(RefRot(o)[2]);
    Box2 whole, a, b;
    if (!MakeBox(held, pos, psi, 0.f, whole))
        return true;
    std::vector<Box2> close;
    for (size_t i = 0; i + 5 < its->size(); i += 6)
        if (PartBox(o, &(*its)[i], RefPos(o), co, so, 0.f, b) && Overlap(whole, b))
            close.push_back(b);
    for (size_t i = 0; i + 5 < mine->size() && !close.empty(); i += 6)
        if (PartBox(held, &(*mine)[i], pos, ch, sh, shrink, a))
            for (const Box2& n : close)
                if (Overlap(a, n))
                    return true;
    return false;
}

// ---------------------------------------------------------------------------------------------------
// Steep ground: a held piece that isn't snapped is invalid when the ground under its footprint slopes more than its
// kind allows. Fallout 4 lets foundations stand on slopes (their legs reach down) but not most other things:
// foundations (pieces.tsv EDID "...Foundation...") 45 degrees, the rest 25. The ground is whatever a ray straight down
// at each of the footprint's four corners meets (terrain, rock, another piece; the held piece skipped): New Vegas's
// hillsides are mostly rock meshes standing hundreds of units over the terrain's heightfield, so the heightfield alone
// read slopes that weren't there and missed the rock's. The slope is the steepest gradient of the plane through the
// four heights, taken just outside the footprint and at least 96 x 96 units so a thin wall reads the hillside, not
// one bump of it; a corner over an edge reads the ground far below it (GroundSlope).
const float kSlopeDefault = 25.f, kSlopeFoundation = 45.f, kSlopePad = 48.f;
float g_slopeOverride = -1.f;          // ws_build_slopelimit (tests); < 0: the kind's limit
std::map<UInt32, bool> g_foundation;   // piece fid (low 24 bits) -> a foundation
std::map<UInt32, std::pair<int, int>> g_drawsTris;  // piece fid (low 24 bits) -> its mesh's shapes (draws), triangles
bool g_kindsLoaded = false;

void LoadKinds()
{
    if (g_kindsLoaded)
        return;
    g_kindsLoaded = true;
    std::vector<std::string> lines;
    if (!menu::ReadLines(g_dir + "Data\\NVWorkshop\\pieces.tsv", lines) || lines.size() < 2)
        return;
    std::vector<std::string> cols = menu::SplitTab(lines[0]);
    int cf = (int)(std::find(cols.begin(), cols.end(), "fid") - cols.begin());
    int ce = (int)(std::find(cols.begin(), cols.end(), "edid") - cols.begin());
    int ct = (int)(std::find(cols.begin(), cols.end(), "tris") - cols.begin());
    int cs = (int)(std::find(cols.begin(), cols.end(), "shapes") - cols.begin());
    for (size_t i = 1; i < lines.size(); ++i)
    {
        std::vector<std::string> v = menu::SplitTab(lines[i]);
        if ((int)v.size() <= std::max(cf, ce))
            continue;
        std::string e = v[ce];
        std::transform(e.begin(), e.end(), e.begin(), ::tolower);
        UInt32 id = (UInt32)strtoul(v[cf].c_str(), nullptr, 16) & 0xFFFFFFu;
        g_foundation[id] = e.find("foundation") != std::string::npos;
        if (ct < (int)v.size() && cs < (int)v.size())
            g_drawsTris[id] = {std::max(1, atoi(v[cs].c_str())), atoi(v[ct].c_str())};
    }
}

float SlopeLimit(UInt32 baseID)
{
    if (g_slopeOverride >= 0.f)
        return g_slopeOverride;
    LoadKinds();
    auto it = g_foundation.find(baseID & 0xFFFFFFu);
    return it != g_foundation.end() && it->second ? kSlopeFoundation : kSlopeDefault;
}

// ---------------------------------------------------------------------------------------------------
// Settlement size, as Fallout 4's workshop budget. Fallout 4 gives every workshop two limits, WorkshopMaxDraws and
// WorkshopMaxTriangles (actor values; WorkshopScript's MaxDraws/MaxTriangles properties set them per workshop:
// 1,000 draws at 13 of its 30, 1,500 at 6, 1,200 or 1,250 at 4, 400 and 500, 1,600 to 5,000 at the other 5), adds each built object's draw calls and triangles to WorkshopCurrentDraws
// and WorkshopCurrentTriangles, shows the larger share of the two as the size bar, and refuses a piece that would take it
// past full. Here: a piece's draws are its mesh's shapes and its triangles its mesh's (pieces.tsv's shapes and tris
// columns, from the converted nifs), summed over the placed pieces (enabled: stored pieces don't count, as in Fallout 4)
// in each settlement (settle::At of the piece; -1 for pieces outside every settlement, one more budget). The limits are
// 1,500 draws and 1,500,000 triangles everywhere, at or above two thirds of Fallout 4's workshops and under its biggest: New Vegas draws a scene on one core with Direct3D 9 and
// already fills the settlement with its own clutter, so its biggest budget's worth of draw calls on top would cost
// more than it did there. That still holds about 300 shack walls or 60 complete metal prefabs. Shown as the
// stat bar's SIZE meter and checked in Evaluate: once it is full a new or stored piece (or one moved into another
// settlement) is red, "the settlement is at its size limit", and Drop refuses it with that message.
const float kMaxDraws = 1500.f, kMaxTris = 1500000.f;
float g_maxDraws = kMaxDraws, g_maxTris = kMaxTris;  // ws_build_size sets them (tests)

struct Size
{
    int draws = 0;
    double tris = 0;
    float Frac() const { return std::max(draws / g_maxDraws, (float)(tris / g_maxTris)); }
};

Size SizeOfBase(UInt32 baseID)
{
    LoadKinds();
    Size s;
    auto it = g_drawsTris.find(baseID & 0xFFFFFFu);
    if (it != g_drawsTris.end())
        s.draws = it->second.first, s.tris = it->second.second;
    else
        s.draws = 1;
    return s;
}

std::map<int, Size> g_sizes;  // settlement -> the size of its placed pieces (the held piece left out)
DWORD g_sizesAt = 0;          // when worked out (0: again now; Placed and Removed clear it)

const std::map<int, Size>& Sizes()
{
    DWORD now = GetTickCount();
    if (g_sizesAt && now - g_sizesAt < 1000)
        return g_sizes;
    g_sizesAt = now ? now : 1;
    g_sizes.clear();
    UInt32 held = g_b.kind != kNone ? g_b.refID : 0;
    ForEachPlaced([&](void* f) {
        if (FormID(f) == held)
            return;
        Size& z = g_sizes[settle::At(RefPos(f))];
        Size p = SizeOfBase(FormID(BaseForm(f)));
        z.draws += p.draws, z.tris += p.tris;
    });
    if (g_b.kind == kMove && held)  // a moved piece still counts where it was until it's dropped
    {
        float o[3] = {g_b.ox, g_b.oy, g_b.oz};
        Size& z = g_sizes[settle::At(o)];
        Size p = SizeOfBase(g_b.baseID);
        z.draws += p.draws, z.tris += p.tris;
    }
    return g_sizes;
}

Size SizeOf(int settlement)
{
    const std::map<int, Size>& m = Sizes();
    auto it = m.find(settlement);
    return it == m.end() ? Size{} : it->second;
}

// The size line: "Size 42%: 630 of 1500 draws, 0.41M of 1.50M triangles".
std::string SizeLine(int settlement)
{
    Size s = SizeOf(settlement);
    char b[128];
    snprintf(b, sizeof b, "Size %d%%: %d of %.0f draws, %.2fM of %.2fM triangles", (int)floorf(s.Frac() * 100.f + 0.5f),
             s.draws, g_maxDraws, s.tris / 1e6, g_maxTris / 1e6);
    return b;
}

// Why the held piece can't go at pos for its size ("" when it can).
std::string SizeRefusal(const float* pos)
{
    if (g_b.kind == kNone)
        return "";
    int at = settle::At(pos);
    if (g_b.kind == kMove)
    {
        float o[3] = {g_b.ox, g_b.oy, g_b.oz};
        if (settle::At(o) == at)
            return "";
    }
    // Fallout 4 asks what stands, never the piece: with any room left the next one goes (GetBudgetFraction < 1 in
    // CheckAndSetItemForPlacement 0x140bf2130 and before each new copy, 0x140befe80), so the meter does reach its full mark
    return SizeOf(at).Frac() < 1.f ? "" : "the settlement is at its size limit";
}

// The top of the ground at (x, y): a ray from zRef + 2500 down to zRef - 2500 (the held piece skipped; Evaluate's
// check passes zRef 2,400 under the piece's bottom, so its ray starts 100 over it). Rays only:
// TES::GetLandHeight (0x004572e0) faulted on cells away from the player (nvac, 10 Dec) and the game hung after.
bool TopZ(float x, float y, float zRef, float* out)
{
    float from[3] = {x, y, zRef + 2500.f}, to[3] = {x, y, zRef - 2500.f}, hit[3] = {};
    int layer = -1;
    void* skip = g_hold.active && g_hold.refID ? LookupForm(g_hold.refID) : nullptr;
    if (!RaycastSkip(Player(), from, to, hit, &layer, skip) || !std::isfinite(hit[2]))
        return false;
    *out = hit[2];
    return true;
}

// The placed pieces within reach of (x, y) other than skip, for GroundSlope's corners (35)
std::vector<void*> PiecesNear(float x, float y, UInt32 skip, float reach = 1200.f)
{
    std::vector<void*> out;
    for (UInt32 id : refs::Ours())
    {
        if (id == skip)
            continue;
        void* o = LookupForm(id);
        if (!o || IsGone(o) || !IsPiece(o) || !Get3D(o))
            continue;
        float* op = RefPos(o);
        if (fabsf(op[0] - x) <= reach && fabsf(op[1] - y) <= reach)
            out.push_back(o);
    }
    return out;
}

// The ground's slope in degrees under a footprint whose bottom is at z: rays from z + up down to z - down. pieces: the
// placed pieces near (PiecesNear); a corner landing in one's bounds is left out (35, SlopeFromCorners).
float GroundSlope(const Box2& b, float z, void* skip, float up = 300.f, float down = 450.f,
                  const std::vector<void*>* pieces = nullptr)
{
    void* p = Player();
    // the corners 12 units outside the footprint: the held piece's own box holds the ground under it where it has legs
    // (a foundation), and the rays skip hits inside that box, so rays through it found nothing (90 on flat ground)
    // A corner whose ray finds nothing within `down` tries again from 2,500 above to 2,500 below: ground far below is an
    // edge, and its height makes the slope steep by itself. A corner that still finds nothing (the cells' collision not
    // attached: after a long console SetPos no ray found ground for minutes, and power_test read 90 degrees on flat
    // ground in the lab, 10 Dec; MoveTo fixes the lab, this keeps the check from blocking on it) is left out:
    // one missing corner is put on the plane through the other three; with two or more missing the slope is unknown
    // and reads 0, so it never blocks a piece.
    float hx = std::max(b.hx + 12.f, kSlopePad), hy = std::max(b.hy + 12.f, kSlopePad), h[4];
    bool got[4], onPiece[4] = {};
    int n = 0, nPiece = 0;
    for (int i = 0; i < 4; ++i)
    {
        float sx = (i & 1) ? hx : -hx, sy = (i & 2) ? hy : -hy;
        float from[3] = {b.cx + sx * b.ax[0] + sy * b.ay[0], b.cy + sx * b.ax[1] + sy * b.ay[1], z + up};
        float to[3] = {from[0], from[1], z - down}, hit[3] = {};
        int layer = -1;
        got[i] = RaycastSkip(p, from, to, hit, &layer, skip) && std::isfinite(hit[2]);  // (a hit came back NaN once)
        if (!got[i])
        {
            from[2] = z + 2500.f, to[2] = z - 2500.f;
            got[i] = RaycastSkip(p, from, to, hit, &layer, skip) && std::isfinite(hit[2]);
        }
        h[i] = got[i] ? hit[2] : 0.f;
        if (got[i] && pieces)
            for (void* o : *pieces)
                if (InsideRefBounds(o, hit, 6.f))
                {
                    onPiece[i] = true;
                    break;
                }
        n += got[i] && !onPiece[i];
        nPiece += onPiece[i];
    }
    bool known = false;
    const float r = nvws::benches::SlopeFromCorners(h, got, onPiece, hx, hy, &known);
    if (!known && nPiece == 0)  // (corners on pieces: a wall on a foundation, every hold frame; not logged)
        Log("build: slope unknown (%d of 4 corners found ground) at %.0f %.0f", n, b.cx, b.cy);
    return r;
}

// the pieces a moved piece carries (the stacking section below Removed)
struct Carried
{
    UInt32 id;
    float lx, ly, lz, dyaw;  // in the moved piece's frame
    float ox, oy, oz, oyaw;  // where it was
};
std::vector<Carried> g_carry;
std::vector<UInt32> g_carryHidden;  // stacked pieces a move disabled instead of carrying (PrepareToMoveStackedItem)
float g_carryAt[4] = {0, 0, 0, 0};  // the moved piece's pose the carried pieces were last put at

// where a carried piece goes with the moved piece at (x, y, z, yaw)
void CarriedPose(const Carried& k, float x, float y, float z, float yawDeg, float out[4])
{
    const float psi = yawDeg / 57.29578f, c = cosf(psi), sn = sinf(psi);
    out[0] = x + k.lx * c + k.ly * sn, out[1] = y - k.lx * sn + k.ly * c, out[2] = z + k.lz, out[3] = yawDeg + k.dyaw;
}

float g_slope = -1.f;  // the held piece's last slope (-1: snapped)

// Can the held piece go where the hold put it? Sets g_b.valid / affordable / why.
// Workshop::GetGroundInfo (0x1402058d0, read in full from its disassembly, 21 Dec): an unsnapped piece is supported when
// at least three of five rays find something under it: at its footprint's middle and its corners pulled in to
// fWorkshopSupportedItemBoundsMult (0.9), each from fWorkshopSupportedItemRayCastStart (16) over the ground's height (32
// more for a piece that sinks), down to 48 under it (fWorkshopSupportedItemRayCastLength 64). A piece more than 64 under
// the ground needs none. The held piece and what it carries aren't hits (RaycastSkip). This is Fallout 4's only limit on
// slopes: a wide floor stands on about 22 degrees, a narrow fence on 40, and a foundation block sunk into a hillside on
// any. (Until 21 Dec: one ray of five, and slope limits of our own, 25 and 45 degrees, "too steep"; both reviews and
// the disassembly found no such limit in Fallout 4.) Out: how many hit.
const float kSupportRayStart = 16.f, kSupportRayUnder = 48.f, kSupportBoundsMult = 0.9f;
const int kSupportRays = 3;
int SupportRays(void* ref, const float* pos, float psi, float ground)
{
    const std::vector<float>* bb = BoundsOf(ref);
    if (!bb)
        return 5;
    const std::vector<float>& B = *bb;
    const float c = cosf(psi), sn = sinf(psi), k = kSupportBoundsMult * 0.5f;
    const float mx = (B[0] + B[3]) * 0.5f, my = (B[1] + B[4]) * 0.5f, hx = (B[3] - B[0]) * k, hy = (B[4] - B[1]) * k;
    const float lx[5] = {mx, mx - hx, mx + hx, mx - hx, mx + hx}, ly[5] = {my, my - hy, my - hy, my + hy, my + hy};
    const float top = ground + kSupportRayStart + (SinkDepthOf(ref) > 0.f ? 32.f : 0.f);
    // OURS(sink-by-hand), for a piece put into the earth by hand: down from its own base, not from the ground over it, so the deeper it
    // is, the more of a slope holds it (a fence down a hill, 21 Dec; past 64 in it needs none, as in Fallout 4)
    const float under = std::min(ground, pos[2] + BaseZ(ref)) - kSupportRayUnder;
    int n = 0;
    for (int i = 0; i < 5; ++i)
    {
        const float wx = pos[0] + lx[i] * c + ly[i] * sn, wy = pos[1] - lx[i] * sn + ly[i] * c;
        const float from[3] = {wx, wy, top}, to[3] = {wx, wy, under};
        void* on = nullptr;
        if (hold4::HeldThere(from, to, ref, &on))
            ++n;
        else
        {
            // the ground there is over the ray's start (a hill's face beside the piece): a ray started inside a hill
            // finds nothing. APPROX(land-height): the land's height, as the hold's own ground
            float land = 0.f;
            if (LandNearPlayer(wx, wy, &land) && land >= under)
                ++n;
        }
    }
    return n;
}

void Evaluate(void* ref)
{
    void* p = Player();
    g_b.why.clear();
    g_b.affordable = true;
    float pos[3] = {g_hold.lastX, g_hold.lastY, g_hold.lastZ};
    float psi = g_hold.lastYaw / 57.29578f;
    // only inside the settlement whose bench opened build mode (review17 M1), new, stored or moved alike
    const int open = menu::g.openSite;
    if (nvws::benches::OutsideOpenSite(open, settle::At(pos), !settle::All().empty()))
    {
        const settle::Settlement* st = settle::Get(open);
        g_b.why = std::string("outside ") + (st ? st->name : std::string("the settlement"));
    }
    if (g_b.kind == kNew && !g_b.fromStore && !StoredHere(g_b.baseID))
    {
        std::string s = Shortfall(g_b.baseID, menu::OpenSite());
        if (!s.empty())
        {
            g_b.affordable = false;
            if (g_b.why.empty())
                g_b.why = "not enough components: " + s;
        }
    }
    if (g_b.why.empty())
        g_b.why = SizeRefusal(pos);
    Box2 me;
    // inside the settlement (Fallout 4's workshop border, ws_border.inc draws it): with the player in a settlement, the
    // piece's footprint (its four corners and centre) must be in that settlement too. Outside every settlement (the
    // test spots) nothing is refused for it.
    if (g_b.why.empty() && settle::Current() >= 0)
    {
        bool out = settle::At(pos) != settle::Current();
        if (!out && MakeBox(ref, pos, psi, 0.f, me))
            for (int i = 0; i < 4 && !out; ++i)
            {
                float sx = (i & 1) ? me.hx : -me.hx, sy = (i & 2) ? me.hy : -me.hy;
                float c[3] = {me.cx + sx * me.ax[0] + sy * me.ay[0], me.cy + sx * me.ax[1] + sy * me.ay[1], pos[2]};
                out = settle::At(c) != settle::Current();
            }
        if (out)
            g_b.why = "outside the settlement";
    }
    // a carried piece outside the settlement makes the placing invalid (UpdateMovingStackedItems:
    // IsLocationWithinBuildableArea). APPROX(carried-origin): its origin, by our settlement areas
    if (g_b.why.empty() && settle::Current() >= 0)
        for (const Carried& k : g_carry)
        {
            float q[4];
            CarriedPose(k, pos[0], pos[1], pos[2], g_hold.lastYaw, q);
            if (settle::At(q) != settle::Current())
            {
                g_b.why = "a piece on it would be outside the settlement";
                break;
            }
        }
    // crops in soil, most pieces not in water (Workshop::IsLocationValid 0x140208cc0)
    if (g_b.why.empty())
        g_b.why = surface::Refusal(ref, pos);
    if (g_b.why.empty() && g_b.kind == kMove)
        g_b.why = power::WiresRefuse(ref, pos, g_hold.lastYaw);
    if (g_b.why.empty() && p && MakeBox(ref, pos, psi, 0.f, me))
    {
        // the player standing in it (feet to chest)
        float* pp = RefPos(p);
        Box2 pl = {pp[0], pp[1], {1, 0}, {0, 1}, 20.f, 20.f, pp[2] + 10.f, pp[2] + 100.f};
        if (Overlap(me, pl))
            g_b.why = "you're standing in the way";
    }
    g_slope = -1.f;
    // 49e: the hold's ground ray found nothing under it (nvws::benches::NoGroundYet): no slope or height to read, so
    // refused until the cells' collision is there, not stood at the aim's height
    if (g_b.why.empty() && g_hold.noGround && !g_hold.snapTarget)
        g_b.why = nvws::benches::NoGroundWhy(g_hold.noGround);  // 49f: "no ground here yet" or "... within reach"
    // a ClampUp piece (CastSelection's ceiling branch, decompiled 20 Dec) hangs from a ceiling: with none over it
    // CastSelection returns false; the slope and the ground under it aren't its support, nor a wall piece's on a wall
    if (g_b.why.empty() && !g_hold.snapTarget && g_hold.clampUp && !g_hold.ceilOk)
        g_b.why = "needs a ceiling over it";
    if (g_b.why.empty() && !g_hold.snapTarget && g_hold.forward && !g_hold.onWall)  // ... and its ForwardCast branch
        g_b.why = g_hold.wallHits == 1 || g_hold.wallHits == 2 ? "not enough wall behind it" : "needs a wall behind it";
    if (g_b.why.empty() && !g_hold.snapTarget && g_hold.onDoor)
        g_b.why = "not on a door";
    if (g_b.why.empty() && !g_hold.snapTarget)  // the keyword WorkshopItemMustSnap (17 doors), status 0xb in Update 0x1401ef4e0
        if (const SnapProps* sp = SnapPropsOf(ref); sp && sp->mustSnap)
            g_b.why = "needs a doorway";
    if (g_b.why.empty() && !g_hold.snapTarget && !g_hold.clampUp && !g_hold.onWall && MakeBox(ref, pos, psi, 0.f, me))
    {
        const float own = pos[2] + BaseZ(ref);
        const float ground = g_hold.groundOk ? g_hold.groundZ : own;  // the ground the hold found under it
        const std::vector<void*> nearPieces = PiecesNear(pos[0], pos[1], g_b.refID);
        g_slope = GroundSlope(me, ground, ref, 300.f, 450.f, &nearPieces);  // (the state line's; it refuses nothing)
        if (g_slopeOverride >= 0.f && g_slope > g_slopeOverride)            // but in a test that sets a limit
        {
            char b[80];
            snprintf(b, sizeof b, "too steep (%.0f degrees, %.0f allowed)", g_slope, g_slopeOverride);
            g_b.why = b;
        }
        // held higher than the clamp onto the ground brings down (or lifted by hand): not placeable
        if (g_b.why.empty() && own - ground > kSupportRayUnder)
        {
            char b[80];
            snprintf(b, sizeof b, "not on the ground (%.0f over it)", own - ground);
            g_b.why = b;
        }
        if (g_b.why.empty() && ground - own <= 64.f)
        {
            const int n = SupportRays(ref, pos, psi, ground);
            if (n < kSupportRays)
            {
                char b[80];
                snprintf(b, sizeof b, "not enough ground under it (%d of 5 points)", n);
                g_b.why = b;
            }
        }
    }
    // a snapped piece may go further into others: its F4 overlap (SnapOverlapOf) in place of our 6 when larger. APPROX(boxes):
    // F4 counts the refs its shape meets (hknpCountIntersectingRefsCollector, with fWorkshopSnapIntersectAdjust 8);
    // ours shrinks the @bounds boxes
    const float myShrink = g_hold.snapTarget ? std::max(kOverlapShrink, SnapOverlapOf(ref)) : kOverlapShrink;
    // ... and it doesn't ask at all for one that must be snapped, or that hangs on a wall (Update 0x1401ef4e0)
    const SnapProps* own = SnapPropsOf(ref);
    const bool unasked = g_hold.snapTarget && (g_hold.forward || (own && own->mustSnap));
    if (g_b.why.empty() && !unasked && MakeBox(ref, pos, psi, myShrink, me))
    {
        for (UInt32 id : refs::Ours())
        {
            if (id == g_b.refID || id == g_hold.snapTarget || HoldCarries(id) ||
                std::find(g_hold.hungOn.begin(), g_hold.hungOn.end(), id) != g_hold.hungOn.end())
                continue;
            void* o = LookupForm(id);
            if (!o || IsGone(o) || !IsPiece(o) || !Get3D(o))
                continue;
            float* op = RefPos(o);
            if (fabsf(op[0] - pos[0]) > 1200.f || fabsf(op[1] - pos[1]) > 1200.f)
                continue;
            Box2 ob;
            if (MakeBox(o, op, RefRot(o)[2], kOverlapShrink, ob) && Overlap(me, ob) &&
                PartsMeet(ref, pos, psi, o, myShrink + kOverlapShrink))
            {
                char b[64];
                snprintf(b, sizeof b, "overlaps piece %08X", id);
                g_b.why = b;
                break;
            }
        }
    }
    // New Vegas's own walls, rocks, trees and things, and whoever stands there: not asked of a snapped piece (Update
    // 0x1401ef4e0). Pieces of ours are above.
    if (g_b.why.empty() && g_hold.snapTarget && g_hold.snapUnder)
        g_b.why = "it would be under the ground";
    if (g_b.why.empty() && !g_hold.snapTarget && hold4::OverlapOn())
        g_b.why = hold4::InTheWay(ref, pos, psi, g_hold.groundOk ? g_hold.groundZ : -1e30f, g_hold.onWall, g_hold.hungOn);
    // the restricted build radius round turrets, flora and keyworded pieces: the held one's, against pieces that have one;
    // not asked of a snapped piece (Update 0x1401ef4e0: only when !bSnapped)
    if (g_b.why.empty() && !g_hold.snapTarget)
    {
        const float mine = RestrictedRadius(ref);
        float hm[3];
        MiddleOf(ref, pos, psi, hm);
        for (UInt32 oid : refs::Ours())
        {
            void* o = LookupForm(oid);
            if (!g_b.why.empty())
                break;
            if (!o || o == ref || IsGone(o) || !IsPiece(o) || !Get3D(o) || HoldCarries(oid))
                continue;
            float* op = RefPos(o);
            if (fabsf(op[0] - pos[0]) > 400.f || fabsf(op[1] - pos[1]) > 400.f)
                continue;
            // F4's collector counts only a piece that has a radius of its own (CheckBuildRadiusCollector::addHit
            // 0x140251230: FindBodyIdRef, not the held ref, GetRestrictedBuildRadius != 0), and CheckBuildRadius
            // (0x140205610) asks nothing when the held piece has none. Was: either radius, so the floor or stairs a
            // turret stood on (radius 0) refused it, "too close to piece (41 of 70)" on Shack Stairwell Floor's upper
            // floor (the creator's playtest, 13 Dec), and a floor was refused near a turret.
            const float theirs = RestrictedRadius(o);
            if (mine <= 0.f || theirs <= 0.f)
                continue;
            // the held piece's sphere (its radius, at its middle: APPROX(radius-middle) for F4's sphere at the location asked) against
            // the other's box (F4: its collision, getClosestPoints)
            float om[3];
            MiddleOf(o, op, RefRot(o)[2], om);
            Box2 ob;
            const bool oBox = MakeBox(o, op, RefRot(o)[2], 0.f, ob);
            const float dMine = oBox ? PointBoxDist(ob, hm) : sqrtf((om[0] - hm[0]) * (om[0] - hm[0]) +
                                                                    (om[1] - hm[1]) * (om[1] - hm[1]) +
                                                                    (om[2] - hm[2]) * (om[2] - hm[2]));
            if (dMine < mine)
            {
                char b[80];
                snprintf(b, sizeof b, "too close to piece %08X (%.0f of %.0f)", FormID(o), dMine, mine);
                g_b.why = b;
            }
        }
    }
    g_b.valid = g_b.why.empty();
}

void EndHold()
{
    g_holdFree.on = false;  // a test's pinned free pose is for that hold only
    g_hold.active = false;
    g_hold.pendingCapture = false;
    HoldSeenStop();  // 29 (review24 nit)
    g_b = BuildState{};
}

void StartHoldOn(void* ref, Kind kind, bool fromStore)
{
    g_hold = HoldState{};
    HoldSeenStop();  // 29 (review24 nit): a placed piece's hold captures nothing
    g_hold.active = true;
    g_hold.refID = FormID(ref);
    g_hold.yawDeg = RefRot(ref)[2] * 57.29578f;
    g_hold.lastTick = GetTickCount();
    float* rp = RefPos(ref);
    g_hold.lastX = rp[0], g_hold.lastY = rp[1], g_hold.lastZ = rp[2], g_hold.lastYaw = g_hold.yawDeg;
    g_hold.grabbed = kind == kMove;  // held from where it stands (UpdatePlacementHold)
    g_b = BuildState{};
    g_b.kind = kind;
    g_b.refID = FormID(ref);
    g_b.baseID = FormID(BaseForm(ref));
    g_b.fromStore = fromStore;
    g_b.ox = rp[0], g_b.oy = rp[1], g_b.oz = rp[2], g_b.oyaw = g_hold.yawDeg;
}

// below: a deleted door waiting for its free (disabled, not yet marked deleted), or one that was when the loaded save was made
bool DoorDue(UInt32 id);
bool WasDue(UInt32 id);
// Stored in the open settlement: disabled, not deleted, a piece, not a door on its way out
bool StoredHereRef(void* f)
{
    const UInt32 fl = FormFlags(f);
    if (!(fl & kFlagDisabled) || (fl & kFlagDeleted) || !IsPiece(f) || DoorDue(FormID(f)) || WasDue(FormID(f)))
        return false;
    const int at = settle::At(RefPos(f));
    return at < 0 || at == menu::OpenSite();
}

// A stored piece of this base (disabled, not deleted), or 0.
UInt32 FindStored(UInt32 baseID)
{
    UInt32 found = 0;
    ForEachDynRef([&](void* f) {
        if (FormID(BaseForm(f)) == baseID && StoredHereRef(f))
            found = FormID(f);
    });
    return found;
}

// How many of a base are stored in the open settlement, from one scan at most twice a second (the menu's counts and the
// hold ask every frame). Fallout 4's GetAvailableCount (0x14020d7f0) counts them with what the components make, and
// PlaceCurrentReference uses one up (UseDeletedItem, called at 0x14020cfa7) before any component. Until 21 Dec only
// the test verb found them: a piece stored from the menu's build mode was gone, and the next cost full price (the review)
DWORD g_storedAt = 0;  // 0: scan again
int StoredHere(UInt32 baseID)
{
    static std::map<UInt32, int> n;
    static int site = -2;
    const DWORD now = GetTickCount();
    if (!g_storedAt || now - g_storedAt > 500 || site != menu::OpenSite())
    {
        n.clear();
        ForEachDynRef([&](void* f) {
            if (StoredHereRef(f))
                n[FormID(BaseForm(f))]++;
        });
        g_storedAt = now ? now : 1, site = menu::OpenSite();
    }
    auto it = n.find(baseID);
    return it == n.end() ? 0 : it->second;
}

int CountStored(UInt32 baseID = 0)
{
    int n = 0;
    ForEachDynRef([&](void* f) {
        UInt32 fl = FormFlags(f);
        if ((fl & kFlagDisabled) && !(fl & kFlagDeleted) && !DoorDue(FormID(f)) && IsPiece(f) && (!baseID || FormID(BaseForm(f)) == baseID))
            ++n;
    });
    return n;
}

// Start placing a piece of this base: a stored one if there is one (free), else a new one (paid on drop).
bool BeginPlace(UInt32 baseID, bool fresh = false)  // fresh (tests): a new ref as the menu's pick, stored ones or not
{
    if (g_hold.active)
    {
        Msg("Already holding a piece.");
        return false;
    }
    void* base = LookupForm(baseID);
    if (!base || !IsPieceBase(base))
    {
        Msg("%08X is not a workshop piece.", baseID);
        return false;
    }
    if (UInt32 sid = fresh ? 0u : FindStored(baseID))
    {
        void* r = LookupForm(sid);
        RunCmd(r, "Enable");
        StartHoldOn(r, kNew, true);
        Log("build: placing stored %08X (base %08X)", sid, baseID);
        return true;
    }
    // a new ref, captured by the core's hold once it exists (as ws_hold), then adopted in Tick
    g_hold = HoldState{};
    g_hold.active = true;
    g_hold.pendingCapture = true;
    g_hold.pendingBaseID = baseID;
    HoldBefore(baseID);  // the refs of the base already there (24)
    g_hold.lastTick = GetTickCount();
    PlaceAhead(baseID, g_hold.dist);
    g_b = BuildState{};
    g_b.baseID = baseID;
    Log("build: placing new %08X", baseID);
    return true;
}

void Persist(void* ref);

void Placed(void* ref)
{
    Persist(ref);
    Outline(ref, 0);
    RegisterObstacle(ref);
    g_sizesAt = 0;
    for (auto fn : g_onPlaced)
        fn(ref);
}

// The hooks first; none of them needs the obstacle gone (Unassign and the bed cleanup read only form ids and the
// settlers' own lists).
void Removed(void* ref)
{
    Outline(ref, 0);
    g_sizesAt = 0;
    for (auto fn : g_onRemoved)
        fn(ref);
    UnregisterObstacle(ref);
}

// ---- Stacked pieces and support (Fallout 4's Workshop stacking; the lead's port audit, 12 Dec)
// Fallout 4 links a placed piece to what it stands on: TESObjectREFR::SetLinkedRef(support,
// WorkshopStackedItemParentKEYWORD 0x1C5EDD) in CheckStackItem 0x14020fb20 (decompiled), and IsDirectlyStackedOn
// 0x140205470 and IsStacked 0x140205440 (decompiled) read the link back. New Vegas's linked ref (one per ref, no keyword:
// TESObjectREFR::GetLinkedRef 0x00569b80, JIP's SetLinkedRef) holds the same link; pieces have no other linked ref.
inline void* StackParentOf(void* ref) { return ref ? ((void*(__thiscall*)(void*))0x00569b80)(ref) : nullptr; }
void SetStackParent(void* child, void* parent)
{
    if (parent)
        RunCmd(child, "SetLinkedRef %08X", FormID(parent));
    else if (StackParentOf(child))
        RunCmd(child, "SetLinkedRef");  // none: the link cleared
}

// A wire (power's NVWS_WireNN statics, 0xF100 + k): Fallout 4's IsSpline, which never stacks
inline bool IsWireRef(void* r)
{
    void* b = r ? BaseForm(r) : nullptr;
    const UInt32 lo = b ? FormID(b) & 0xFFFFFFu : 0;
    return lo >= 0xF100 && lo < 0xF140;
}

// The pieces linked to ref (Workshop::ForEachStackedItem 0x140228640, decompiled: the refs whose link under the keyword
// is ref), and with depth, theirs too (each piece once; a link loop can't run away)
std::vector<void*> StackedOn(void* ref, bool deep)
{
    std::vector<void*> out;
    if (!ref)
        return out;
    std::vector<void*> all;
    ForEachDynRef([&](void* f) {
        if (f != ref && !IsGone(f) && IsPiece(f) && StackParentOf(f))
            all.push_back(f);
    });
    std::vector<void*> frontier{ref};
    for (int depth = 0; depth < 32 && !frontier.empty(); ++depth)
    {
        std::vector<void*> next;
        for (void* f : all)
            if (std::find(frontier.begin(), frontier.end(), StackParentOf(f)) != frontier.end() &&
                std::find(out.begin(), out.end(), f) == out.end())
                next.push_back(f), out.push_back(f);
        if (!deep)
            break;
        frontier = next;
    }
    return out;
}

// What a placed piece stands on: Fallout 4 takes the ref the hold settled on (hCurrentSettledRef, set in Workshop::Update
// 0x1401ef4e0 from the ground under the piece; GetGroundInfo 0x1402058d0 casts from fWorkshopSupportedItemRayCastStart
// 16 over the piece's bottom down fWorkshopSupportedItemRayCastLength 64, at its bounds times
// fWorkshopSupportedItemBoundsMult 0.9). APPROX(settled-ref) (GetGroundInfo 0x1402058d0, not ported exactly): rays from 16 over the bottom down 64, at the
// footprint's centre, then its four corners pulled in to 0.9; the first placed piece one meets. Not land, not itself,
// nothing it carries.
bool ForwardCastOf(void* ref, float* turn = nullptr);  // below, with DropUnsupported
void* SettledOn(void* ref)
{
    const std::vector<float>* bb = BoundsOf(ref);
    if (!ref || !bb)
        return nullptr;
    const std::vector<float>& B = *bb;
    float* pos = RefPos(ref);
    const float psi = RefRot(ref)[2], c = cosf(psi), sn = sinf(psi);
    const float mx = (B[0] + B[3]) * 0.5f, my = (B[1] + B[4]) * 0.5f, hx = (B[3] - B[0]) * 0.45f, hy = (B[4] - B[1]) * 0.45f;
    const float bottom = pos[2] + BaseZ(ref);
    // a ClampUp piece settles on what is over it (CastSelection's ceiling branch puts GroundInfo's pCeilingRef on the
    // clamped refs, 20 Dec): the rays go up from its top
    const SnapProps* spc = SnapPropsOf(ref);
    const bool up = spc && spc->clamp > 0.f;
    // a ForwardCast piece (P-WS-AutoPlace) on a wall settles on the wall behind it: CastSelection puts the refs its four
    // rays hit on the clamped refs (20 Dec). A small ball from inside its back to 24 past it, at its middle, then near its
    // corners (a ray that steps past a flat sign's own body starts behind the wall's face: signs belonged to no wall); on no
    // wall, the rays down as any piece's. Its back is its marker's +y (ForwardCastZRot): four shelves hang side on,
    // four heads and a wall box back to front
    float turn = 0.f;
    if (!up && ForwardCastOf(ref, &turn))
    {
        const float ux = -sinf(turn), uy = cosf(turn);  // to the wall, in the piece's own frame
        const float deep = (fabsf(ux) * (B[3] - B[0]) + fabsf(uy) * (B[4] - B[1])) * 0.5f;
        const float wide = std::min(fabsf(uy) * hx + fabsf(ux) * hy, 50.f), high = std::min((B[5] - B[2]) * 0.45f, 50.f);
        const float across[5] = {0.f, -wide, wide, -wide, wide}, up1[5] = {0.f, -high, -high, high, high};
        for (int i = 0; i < 5; ++i)
        {
            const auto at = [&](float d, float out[3]) {
                const float x = mx + ux * d + uy * across[i], y = my + uy * d - ux * across[i];
                out[0] = pos[0] + x * c + y * sn, out[1] = pos[1] - x * sn + y * c, out[2] = pos[2] + (B[2] + B[5]) * 0.5f + up1[i];
            };
            float from[3], to[3];
            at(deep - 8.f, from), at(deep + 24.f, to);
            const float way[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
            solid::BoxShape ball;
            ball.radius = 0.5f * solid::kHk;
            const solid::Xf start = solid::Pose(from, 0.f);
            solid::Met met;
            void* w = solid::World(Player());
            if (w && solid::Cast(w, &ball, start, way, solid::Near(w, &ball, start, way, [&](const solid::Body& b) {
                                     return b.ref != ref && hold4::Asked(b, hold4::kStandOn | hold4::Layers({26})) && !(b.ref && (IsActorRef(b.ref) ||
                                            IsGone(b.ref) || IsWireRef(b.ref)));
                                 }), [](const solid::Met&) { return true; }, &met) && met.ref && IsPiece(met.ref))
                return met.ref;  // (the first thing there, and one of ours: a house's own wall stops it)
        }
    }
    const float z0 = up ? pos[2] + B[5] - 16.f : bottom + 16.f, z1 = up ? z0 + 64.f : z0 - 64.f;
    const float lx[5] = {mx, mx - hx, mx + hx, mx - hx, mx + hx}, ly[5] = {my, my - hy, my - hy, my + hy, my + hy};
    for (int i = 0; i < 5; ++i)
    {
        const float wx = pos[0] + lx[i] * c + ly[i] * sn, wy = pos[1] - lx[i] * sn + ly[i] * c;
        float from[3] = {wx, wy, z0}, to[3] = {wx, wy, z1}, hit[3] = {};
        int layer = -1;
        void* hr = nullptr;
        if (RaycastSkip(Player(), from, to, hit, &layer, ref, nullptr, &hr) && hr && hr != ref && IsPiece(hr) &&
            !IsGone(hr) && !IsWireRef(hr))
            return hr;
    }
    return nullptr;
}

// Workshop::CheckStackItem (0x14020fb20, decompiled), from PlaceCurrentReference: the placed piece links to the ref it
// settled on when that ref can be moved (ItemCanBeMoved: a piece), the placed piece isn't a loose item a container
// could hold (ours are statics and creatures: never), isn't a wire (IsSpline), and either has no snap points
// (HasSnapPoints 0x1401ff400, decompiled: a connect point parented to WorkshopConnectPoints; hassnap.txt, from the F4
// nifs by gen_hassnap.py, so a picture's lone P-WS-AutoPlace isn't one) or the placing is forced. Forced (20 Dec, from
// the exe: the flags PlaceCurrentReference reads, 0x1458dff16 and 0x1458dff1c, are the held piece's
// PlacementItemData +0xB6 and +0xBC, which Set 0x14024b8a0 writes) is ForwardCast (a P-WS-AutoPlace point) or
// StacksWhenSnapped (WorkshopStacksWhenSnappedAV, WorkshopSnapStacks 0x24A006: no Fallout4.esm piece sets it). So a
// wall snapped onto a floor doesn't stand on it, as in F4: it stays where it is when the floor moves or goes (was
// APPROX(stack-forced): forced = the hold snapped, walls rode with their floor). A table, a chair or a picture set on it does. A
// piece placed on nothing, or not allowed, loses its old link (F4 leaves it: a moved piece's link to where it was).
// Never onto what it carries. DropUnsupported's relink (DropUnsupportedItems) is never forced: force false.
bool ForcedStack(void* ref)
{
    const SnapProps* sp = SnapPropsOf(ref);
    return ForwardCastOf(ref) || (sp && sp->stacks);
}
void CheckStack(void* ref, bool force)
{
    void* on = SettledOn(ref);
    const std::vector<SnapPt>* sp = SnapOf(ref);
    bool hasSnap = sp && !sp->empty();
    if (void* b = BaseForm(ref))  // F4's HasSnapPoints where hassnap.txt has the piece (wall decor: none)
    {
        auto it = g_hasSnap.find(FormID(b) & 0xFFFFFFu);
        if (it != g_hasSnap.end())
            hasSnap = it->second;
    }
    bool ok = on && !IsWireRef(ref) && (force || !hasSnap);
    int depth = 0;
    for (void* up = on; ok && up && depth < 64; up = StackParentOf(up), ++depth)
        if (up == ref)
            ok = false;  // a loop: what it stands on stands on it
    if (ok)
    {
        SetStackParent(ref, on);
        Log("build: %08X stands on %08X (stacked)", FormID(ref), FormID(on));
    }
    else
        SetStackParent(ref, nullptr);
}

// Moving a piece carries what stands on it: Workshop::PrepareToMoveStackedItem 0x14020f8a0 (decompiled) adds each
// stacked piece (AddMovingStackedItem 0x14020efd0, open: its transform in the moved piece's frame),
// UpdateMovingStackedItems 0x14020f640 (decompiled) puts each at the moved piece's transform times its own every frame,
// CommitMovingStackedItems 0x14020ecf0 (decompiled) makes them static again where they are, RevertMovingStackedItems
// 0x14020eb30 (decompiled) puts them back. A carried piece outside the buildable area makes the placing invalid
// (UpdateMovingStackedItems' IsLocationWithinBuildableArea). APPROX(carry-all): every stacked piece is carried (F4 carries the ones
// with scrap components, on its drop list, or loose; the rest take a virtual call at 0x580 not read yet); the whole
// tree under the moved piece, as ForEachStackedItem's depth. (Carried, g_carry and CarriedPose: before Evaluate.)

// Workshop::PrepareToMoveStackedItem (0x14020f8a0, decompiled), for each piece stacked on the moved one and on those
// (the visitors 0x14021d520 / 0x14021d9a0 go on to a piece's own riders either way): carried (AddMovingStackedItem)
// when a recipe makes it (InitItemRecipeMaps' second map), it is a MISC with scrap components, or it is a loose item;
// otherwise disabled (the virtual call at +0x580, TESObjectREFR::Disable by its vtable's RTTI). RevertMovingStackedItems
// enables those again (Tab); CommitMovingStackedItems leaves them disabled. Ours: snapprops.txt's sixth column (3, a
// recipe, or 2: carried; 1, a scrap list's piece, or 0: disabled); a piece without a line is carried when it has a
// recipe. APPROX(stored-disabled): a disabled piece is a stored one here (CountStored counts disabled pieces), so the workbench gets it
// once the move is placed; F4 keeps the ref disabled.
bool CarriedWhenMoved(void* f)
{
    if (const SnapProps* sp = SnapPropsOf(f))
        if (sp->unsupported >= 0)
            return sp->unsupported >= 2;
    const Items* c = CostOf(FormID(BaseForm(f)));
    return c && !c->empty();
}

// Where a piece stands (x y z, yaw in radians). During an expand, the pieces Cancel just put back answer with the place
// they were put back to: read straight after Cancel's SetPos, the ref still gave the place the hold had moved it to
// (expand_test 20 Dec: the wall carried from 279 off and put back there)
std::map<UInt32, std::array<float, 4>> g_poseAt;
void PoseNow(void* r, float q[4])
{
    auto it = g_poseAt.find(FormID(r));
    if (it != g_poseAt.end())
    {
        for (int i = 0; i < 4; ++i)
            q[i] = it->second[i];
        return;
    }
    const float* p = RefPos(r);
    q[0] = p[0], q[1] = p[1], q[2] = p[2], q[3] = RefRot(r)[2];
}

// f carried with root, in root's frame (AddMovingStackedItem 0x14020efd0)
void CarryOne(void* root, void* f)
{
    float rp[4], fp[4];
    PoseNow(root, rp);
    PoseNow(f, fp);
    const float psi = rp[3], c = cosf(psi), sn = sinf(psi);
    Outline(f, 0);
    UnregisterObstacle(f);
    const float dx = fp[0] - rp[0], dy = fp[1] - rp[1];
    Carried k{FormID(f), dx * c - dy * sn, dx * sn + dy * c, fp[2] - rp[2], (fp[3] - psi) * 57.29578f,
              fp[0], fp[1], fp[2], fp[3] * 57.29578f};
    g_carry.push_back(k);
    g_holdCarried.push_back(k.id);
}

// what stands on top (all the way up) goes with root, or is disabled (PrepareToMoveStackedItem)
void CarryStacked(void* root, void* top)
{
    for (void* f : StackedOn(top, true))
    {
        if (!CarriedWhenMoved(f))
        {
            Outline(f, 0);
            UnregisterObstacle(f);
            g_carryHidden.push_back(FormID(f));
            g_holdCarried.push_back(FormID(f));
            RunCmd(f, "Disable");
            Log("build: moving %08X disables %08X (not carried: PrepareToMoveStackedItem)", FormID(root), FormID(f));
            continue;
        }
        CarryOne(root, f);
    }
}

void StartCarry(void* root)
{
    g_carry.clear();
    g_carryHidden.clear();
    g_holdCarried.clear();
    float* rp = RefPos(root);
    const float psi = RefRot(root)[2];
    CarryStacked(root, root);
    g_carryAt[0] = rp[0], g_carryAt[1] = rp[1], g_carryAt[2] = rp[2], g_carryAt[3] = psi * 57.29578f;
    if (!g_carry.empty() || !g_carryHidden.empty())
        Log("build: moving %08X carries %u stacked piece(s), disables %u", FormID(root), (unsigned)g_carry.size(),
            (unsigned)g_carryHidden.size());
}

void UpdateCarry(float x, float y, float z, float yawDeg, bool force = false)
{
    if (g_carry.empty())
        return;
    if (!force && fabsf(x - g_carryAt[0]) < 0.01f && fabsf(y - g_carryAt[1]) < 0.01f && fabsf(z - g_carryAt[2]) < 0.01f &&
        fabsf(yawDeg - g_carryAt[3]) < 0.01f)
        return;
    g_carryAt[0] = x, g_carryAt[1] = y, g_carryAt[2] = z, g_carryAt[3] = yawDeg;
    for (const Carried& k : g_carry)
        if (void* f = LookupForm(k.id))
        {
            float q[4];
            CarriedPose(k, x, y, z, yawDeg, q);
            Collision(f, false);
            MoveStaticRef(f, q[0], q[1], q[2], q[3]);
        }
}

// A live actor piece (a turret) that was moved along with something else is made again where it stands, as the held one
// is at its drop (RemadeHere: a moved turret doesn't fight), its link to what it stands on kept. Anything else as it is.
void* RemadeHere(void* held, UInt32 baseID, float x, float y, float z, float yawDeg, bool moved);
// (at: x, y, z and yaw in degrees, where it is to stand)
void* FreshActor(void* f, const float* at = nullptr)
{
    if (!f || !IsActorRef(f) || settle::CondExec(settle::kGetDeadExec, f) != 0)
        return f;
    void* on = StackParentOf(f);
    const float* p = RefPos(f);
    const float x = at ? at[0] : p[0], y = at ? at[1] : p[1], z = at ? at[2] : p[2],
                yaw = at ? at[3] : RefRot(f)[2] * 57.29578f;
    void* made = RemadeHere(f, FormID(BaseForm(f)), x, y, z, yaw, true);
    if (made && made != f && on)
        SetStackParent(made, on);
    return made;
}

// What a container piece holds goes into the settlement's workbench before the piece goes (Fallout 4's Workshop::
// DestroyItem 0x140207b10 and ScrapReference 0x1402084c0 call RemoveAllItems 0x1403fe6d0), whichever way it goes: stored,
// scrapped, or gone with what it stood on (its goods stayed in it until 25 Dec, and went with it when one like it was placed)
void EmptyIntoBench(void* ref)
{
    void* b = BaseForm(ref);
    if (!b || FormType(b) != kFormTypeContainer)
        return;
    if (void* bench = BenchRef(menu::OpenSite(), true))
    {
        const bool any = trade::HoldsAny(ref);
        RunCmd(ref, "RemoveAllItems %08X", FormID(bench));
        if (any)
            Msg("Contents transferred to the Workbench.");  // F4's own words (0x140207b10, 0x1402084c0)
    }
}

void CommitCarry()
{
    const std::vector<Carried> carried = g_carry;  // (making an actor again reads the stack: not the list being walked)
    for (const Carried& k : carried)
        if (void* f = LookupForm(k.id))
            if (!IsGone(f))
                Collision(f, true), Placed(FreshActor(f));
    for (UInt32 id : g_carryHidden)  // left disabled (CommitMovingStackedItems): out of the settlement's pieces
        if (void* f = LookupForm(id))
        {
            SetStackParent(f, nullptr);
            EmptyIntoBench(f);
            Removed(f);
        }
    g_carry.clear();
    g_carryHidden.clear();
    g_holdCarried.clear();
}
void RevertCarry()
{
    for (const Carried& k : g_carry)
        if (void* f = LookupForm(k.id))
            if (!IsGone(f))
            {
                Collision(f, true);
                MoveStaticRef(f, k.ox, k.oy, k.oz, k.oyaw);
                const float was[4] = {k.ox, k.oy, k.oz, k.oyaw};
                if (g_poseAt.empty() && IsActorRef(f))  // (an expand puts back and picks up again in one go)
                    Placed(FreshActor(f, was));
                else
                    RegisterObstacle(f);
            }
    for (UInt32 id : g_carryHidden)  // RevertMovingStackedItems: enabled again
        if (void* f = LookupForm(id))
        {
            RunCmd(f, "Enable");
            RegisterObstacle(f);
        }
    g_carry.clear();
    g_carryHidden.clear();
    g_holdCarried.clear();
}

// Removing a support. Workshop::HandleUnsupportedItem (0x14020e870, decompiled), for each piece that stood on one stored,
// scrapped or moved away: the link is cleared; a loose item a container could hold just falls (ours: none); a piece on
// one form list (0x1436dbda0) is scrapped, components back; one with a flag actor value (0x1458dfd58) is stored ("wall
// items stored"); one on a second list (0x1436dbdd0), or with scrap components (ItemHasScrapComponents), is queued to
// drop (QueueDropUnsupportedItem 0x14020e5d0, decompiled: lowest first); anything else is deleted. The two lists are
// the maps InitItemRecipeMaps fills (scrap recipes, build recipes), so a piece with a recipe drops and a free one is
// deleted; the actor value isn't read.
std::vector<UInt32> g_dropQueue;  // lowest first, as QueueDropUnsupportedItem keeps it
DWORD g_dropQueuedAt = 0;         // the last queuing: the drops wait 300 ms, for the support's Disable to take
void QueueDrop(void* f)
{
    const UInt32 id = FormID(f);
    g_dropQueuedAt = GetTickCount();
    if (std::find(g_dropQueue.begin(), g_dropQueue.end(), id) != g_dropQueue.end())
        return;
    const float z = RefPos(f)[2];
    for (size_t i = 0; i < g_dropQueue.size(); ++i)
        if (void* o = LookupForm(g_dropQueue[i]))
            if (!(z > RefPos(o)[2]))
            {
                g_dropQueue.insert(g_dropQueue.begin() + i, id);
                return;
            }
    g_dropQueue.push_back(id);
}

void HandleUnsupported(void* child)
{
    // Workshop::HandleUnsupportedItem (0x14020e870, decompiled): the link cleared; then, by the maps InitItemRecipeMaps
    // builds from the recipes (gen_snapprops.py's sixth column): a piece a scrap list makes (WorkshopScrappableKeyword)
    // is scrapped, one with WorkshopStacksWhenSnappedAV non-zero is stored (DestroyItem), one any other recipe makes
    // drops (QueueDropUnsupportedItem), others are deleted (DeleteWorkshopItem). A scrapped, stored or deleted piece's
    // own riders lose their support in turn.
    SetStackParent(child, nullptr);
    const UInt32 base = FormID(BaseForm(child));
    const SnapProps* sp = SnapPropsOf(child);
    const Items* c = CostOf(base);
    int what = sp && sp->unsupported >= 0 ? sp->unsupported : (c && !c->empty() ? 3 : 0);
    if (what == 3)
    {
        QueueDrop(child);
        Log("build: %08X lost what it stood on: drops", FormID(child));
        return;
    }
    for (void* f : StackedOn(child, false))
        HandleUnsupported(f);
    EmptyIntoBench(child);  // (F4 does it for the scrapped and the stored; a deleted one's goods are lost there)
    Removed(child);
    if (what == 1)
    {
        int n = GiveItems(ScrapOf(base), BenchRef(menu::OpenSite(), true));
        Log("build: %08X lost what it stood on: scrapped (%d components back)", FormID(child), n);
        DeleteRef(child);
    }
    else if (what == 2)
    {
        Log("build: %08X lost what it stood on: stored", FormID(child));
        RunCmd(child, "Disable");
    }
    else
    {
        Log("build: %08X lost what it stood on: deleted", FormID(child));
        DeleteRef(child);
    }
}

// what stood directly on ref, before ref goes (stored, scrapped, deleted)
void SupportGoing(void* ref)
{
    for (void* f : StackedOn(ref, false))
        if (!HoldCarries(FormID(f)))
            HandleUnsupported(f);
}

// Workshop::DropUnsupportedItems (0x14020fc00, decompiled 19 Dec), from Update and ProcessExitWorkshop: each queued
// piece whose PlacementItemData has neither ForwardCast (a P-WS-AutoPlace connect point: wall-mounted pieces) nor
// ClampUp (WorkshopItemClampDirection > 0: ceiling pieces), and isn't flora (FLOR), falls to the ground GetGroundInfo
// finds and links to what it settled on; the others are stored in the workbench (DestroyItem), and when any was, the
// UIWorkshopModeItemStore sound and sWorkshopWallItemsStored ("Clamped items were stored in the Workbench.", the exe's
// text) on the HUD. APPROX(straight-down): GetGroundInfo (0x1402058d0) isn't ported exactly, and ours are statics (no Havok fall): each
// goes straight down onto what is under it (its footprint's centre and corners, the highest hit, then the land), the
// pieces stacked on it going down with it, and then links to what it landed on (CheckStack, as a placing). The sound
// isn't played (New Vegas has no such sound; the store's own sounds are the menu's).
bool ForwardCastOf(void* ref, float* turn)
{
    if (const std::vector<SnapPt>* sp = SnapOf(ref))
        for (const SnapPt& p : *sp)
            if (!_stricmp(p.name.c_str(), "P-WS-AutoPlace"))
            {
                if (turn)
                    *turn = p.a;  // the marker's own (ForwardCastZRot)
                return true;
            }
    return false;
}

bool StoredWhenUnsupported(void* ref)
{
    const SnapProps* sp = SnapPropsOf(ref);
    return ForwardCastOf(ref) || (sp && sp->clamp > 0.f) || (sp && sp->restricted == 2);
}
int g_dropStored = 0;  // tests: pieces DropUnsupported stored instead of dropping

void DropUnsupported()
{
    // F4 drops them from Update, frames later; ours wait 300 ms: the console's Disable of the store takes effect a frame
    // or two on, and a drop the same frame met the stored floor still there (stack_test, 12 Dec)
    if (g_dropQueue.empty() || GetTickCount() - g_dropQueuedAt < 300)
        return;
    std::vector<UInt32> q;
    q.swap(g_dropQueue);
    bool stored = false;
    for (UInt32 id : q)
    {
        void* f = LookupForm(id);
        if (f && !IsGone(f) && StoredWhenUnsupported(f))
        {
            // DestroyItem(aStore): its own riders lose their support, as HandleUnsupported's store
            for (void* r : StackedOn(f, false))
                HandleUnsupported(r);
            EmptyIntoBench(f);
            Removed(f);
            RunCmd(f, "Disable");
            Log("build: %08X lost what it stood on: stored (forward cast, clamped or flora)", id);
            stored = true, ++g_dropStored;
            continue;
        }
        const std::vector<float>* bb = f ? BoundsOf(f) : nullptr;
        if (!f || IsGone(f) || !bb)
            continue;
        const std::vector<float>& B = *bb;
        float* pos = RefPos(f);
        const float psi = RefRot(f)[2], c = cosf(psi), sn = sinf(psi);
        const float mx = (B[0] + B[3]) * 0.5f, my = (B[1] + B[4]) * 0.5f, hx = (B[3] - B[0]) * 0.45f, hy = (B[4] - B[1]) * 0.45f;
        const float bottom = pos[2] + BaseZ(f);
        const float lx[5] = {mx, mx - hx, mx + hx, mx - hx, mx + hx}, ly[5] = {my, my - hy, my - hy, my + hy, my + hy};
        float best = -1e9f;
        const std::vector<void*> riders = StackedOn(f, true);
        for (int i = 0; i < 5; ++i)
        {
            const float wx = pos[0] + lx[i] * c + ly[i] * sn, wy = pos[1] - lx[i] * sn + ly[i] * c;
            float from[3] = {wx, wy, bottom + 8.f}, to[3] = {wx, wy, bottom - 4000.f}, hit[3] = {};
            int layer = -1;
            void* hr = nullptr;
            if (RaycastSkip(Player(), from, to, hit, &layer, f, nullptr, &hr) && hit[2] <= bottom + 1.f &&
                std::find(riders.begin(), riders.end(), hr) == riders.end() && !(hr && IsGone(hr)))
                best = std::max(best, hit[2]);
        }
        if (best < -1e8f || bottom - best < 0.5f)
        {
            CheckStack(f, false);
            continue;
        }
        const float dz = best - bottom;
        for (void* r : riders)
        {
            UnregisterObstacle(r);
            float* rp = RefPos(r);
            const float to[4] = {rp[0], rp[1], rp[2] + dz, RefRot(r)[2] * 57.29578f};
            MoveStaticRef(r, to[0], to[1], to[2], to[3]);
            if (IsActorRef(r))
                Placed(FreshActor(r, to));
            else
                RegisterObstacle(r);
        }
        UnregisterObstacle(f);
        const float to[4] = {pos[0], pos[1], pos[2] + dz, psi * 57.29578f};  // (before the move: pos is the ref's own, new at once)
        MoveStaticRef(f, to[0], to[1], to[2], to[3]);
        f = FreshActor(f, to);
        Placed(f);
        CheckStack(f, false);
        Log("build: %08X dropped %.1f onto %s", id, -dz, StackParentOf(f) ? "a piece" : "the ground");
    }
    if (stored)
        clutter::HudMessage("Clamped items were stored in the Workbench.", false, 1.5f);  // sWorkshopWallItemsStored
}

// A Cancel while the held piece's ref wasn't captured yet (the PlaceAtMe a frame or two away): the hold stays until it
// is, then the piece is put back (Tick), so no ref is left behind (Tab right after a placing, with the repeat copy
// not there yet). Given up after 3 s.
bool g_cancelOnCapture = false;
DWORD g_cancelAt = 0;
unsigned g_cancelHold = 0;  // the put-back hold's start (g_holdStarts then)
int g_repeats = 0, g_repeatShort = 0, g_cancelLate = 0;

// Fallout 4: after a new piece goes down, a fresh copy of it is in hand at once, the same way round, while the workbench
// can pay for another; if it can't, the HUD says so and the hands are empty (the creator's playtest, 12 Dec: "after
// placing, your hands are empty"). Started as the menu starts a pick (menu::StartPlacement), paid on its drop.
// Returns "" or what the workbench is short of.
std::string HoldAnother(UInt32 base, float yawDeg)
{
    std::string why = Shortfall(base, menu::OpenSite());
    if (!why.empty() && !StoredHere(base))
    {
        g_repeatShort++;
        Log("build: no other %08X in hand: short of %s", base, why.c_str());
        return why;
    }
    // the next copy is held as the last was (CreateNewReference 0x1402071b0 resets the offsets only for another item):
    // its distance, its pan, and a height set by hand, so a row of fences set 40 into a slope stays 40 in
    const HoldState was = g_hold;
    menu::StartPlacement(base);
    g_hold.yawDeg = yawDeg;
    g_hold.push = was.push, g_hold.pan = was.pan, g_hold.lift = was.lift;
    g_hold.zOffset = was.zOffset, g_hold.heightSet = was.heightSet, g_hold.snapDrop = was.snapDrop;
    g_repeats++;
    Log("build: another %08X in hand (yaw %.1f)", base, yawDeg);
    return "";
}

// repeat: the player's own placing (the place key), which holds another new piece after it (HoldAnother); the tests'
// ws_build_drop doesn't unless asked (ws_build_drop repeat), so their counts of a base's refs stay as they were
// A new actor piece (our turrets: creatures) is made again where it is placed, and the held one goes. A turret moved
// after it was made doesn't fight: in the lab (12 Dec, the lead's "turrets don't fight") a laser turret built through
// the hold, which moves the held ref every frame from where PlaceAtMe made it, was bitten to death by a young
// nightstalker without firing in 6 of 7 fights, also after Disable/Enable, ResetAI or its ExtraStartingPosition set to
// the spot; one put straight at the spot (ws_build_put: PlaceAtMe there, one move) killed it in 2-3 s every time (4 of
// 4), and one put 300 units off and moved to the same spot never fired. APPROX(remade-turret): F4 places the held ref
// itself, and New Vegas's actors give no way found yet to clear the fault.
// A moved turret (kMove) has it too (12 Dec, turret_test --move --face in the lab: moved 250 units it killed 2 of 4, one
// built in its place 4 of 4), so it is made again as well, `moved`: its lost health goes onto the new one, the pieces
// stacked on it stand on the new one, and the features' records (wires and power, ws_power.inc; damage, ws_daily.inc)
// move over (AddRemadeHook). A dead one keeps its ref: it doesn't fight, and repair (Resurrect) brings it back as it is.
float HealthLost(void* actor)
{
    void* avo = (char*)actor + 0xA4;  // Actor's ActorValueOwner (ws_daily.inc Charisma); health is actor value 16
    auto slot = [&](int i) { return ((float(__thiscall*)(void*, int))(*(void***)avo)[i])(avo, 16); };
    // GetBaseActorValueFloat (slot 1) - GetCurrentActorValue (slot 3), as the modlab harness reads them (modlab.cpp
    // GetBaseAV, GetAV); slot 4 read 0 on a whole turret (-90 lost, 12 Dec)
    return slot(1) - slot(3);
}

UInt32 g_dropped = 0;  // the ref the last drop left in the world (one made again is a new one: RemadeHere)

void* RemadeHere(void* held, UInt32 baseID, float x, float y, float z, float yawDeg, bool moved)
{
    const float lost = moved && IsActorRef(held) ? HealthLost(held) : 0.f;
    const std::vector<void*> stacked = moved ? StackedOn(held, false) : std::vector<void*>();
    std::vector<UInt32> before;
    ForEachDynRef([&](void* f) {
        if (BaseForm(f) && FormID(BaseForm(f)) == baseID)
            before.push_back(FormID(f));
    });
    const float at[3] = {x, y, z};
    placer::PlaceAtMe(baseID, at, yawDeg / 57.29578f);
    void* made = nullptr;
    ForEachDynRef([&](void* f) {
        if (!made && f != held && BaseForm(f) && FormID(BaseForm(f)) == baseID && !IsGone(f) &&
            std::find(before.begin(), before.end(), FormID(f)) == before.end())
            made = f;
    });
    if (!made)
    {
        Log("build: %08X couldn't be made again at its spot: the held ref stays", FormID(held));
        return held;
    }
    MoveStaticRef(made, x, y, z, yawDeg);
    Outline(held, 0);
    if (g_dropped == FormID(held))
        g_dropped = FormID(made);
    if (lost > 0.5f)
        RunCmd(made, "DamageAV Health %.2f", lost);
    for (auto fn : g_onRemade)
        fn(FormID(held), FormID(made));
    Log("build: actor piece %08X made again at its spot as %08X (the held one deleted%s; %.0f health lost)", FormID(held),
        FormID(made), moved ? ", moved" : "", lost);
    DeleteRef(held);  // (unlinks what stood on it: stood on the new one below)
    for (void* f : stacked)
        if (!IsGone(f))
            SetStackParent(f, made);
    return made;
}

bool Drop(bool repeat = false)
{
    void* ref = g_b.kind != kNone && g_hold.active ? LookupForm(g_b.refID) : nullptr;
    if (!ref)
    {
        Msg("Not holding a piece.");
        return false;
    }
    Evaluate(ref);
    if (!g_b.valid)
    {
        Cue(kCueNo);
        Msg("Can't place it: %s.", g_b.why.c_str());
        return false;
    }
    const UInt32 stored = g_b.kind == kNew && !g_b.fromStore ? FindStored(g_b.baseID) : 0;
    if (stored)
    {
        // one of these in the workbench: it is used up, and no component is (no XP again either)
        Log("build: %08X placed from the workbench's stored %08X", g_b.baseID, stored);
        DeleteRef(LookupForm(stored));
        g_storedAt = 0;
    }
    else if (g_b.kind == kNew && !g_b.fromStore)
    {
        const int site = menu::OpenSite();
        if (!TakeComponents(g_b.baseID, site))
        {
            Cue(kCueNo);
            Msg("Can't place it: not enough components: %s.", Shortfall(g_b.baseID, site).c_str());
            return false;
        }
        if (!stock::Free())  // (god mode: bfree in PlaceCurrentReference)
            RewardBuildXP(g_b.baseID);
    }
    MoveStaticRef(ref, g_hold.lastX, g_hold.lastY, g_hold.lastZ, g_hold.lastYaw);
    const Items* c = CostOf(g_b.baseID);
    Kind k = g_b.kind;
    bool st = g_b.fromStore;
    const UInt32 base = g_b.baseID;
    const float yaw = g_hold.lastYaw;
    if (k == kMove)  // what stood on it comes along and is static again where it is (CommitMovingStackedItems)
        UpdateCarry(g_hold.lastX, g_hold.lastY, g_hold.lastZ, g_hold.lastYaw, true);
    EndHold();
    if (IsActorRef(ref) && (k == kNew || (k == kMove && settle::CondExec(settle::kGetDeadExec, ref) == 0)))  // GetDead
        ref = RemadeHere(ref, base, g_hold.lastX, g_hold.lastY, g_hold.lastZ, yaw, k == kMove);
    Collision(ref, true);  // (a dead turret, or one that couldn't be made again, keeps the held ref)
    g_dropped = FormID(ref);
    Cue(kCuePlace);
    Placed(ref);
    if (k == kNew)
        for (auto fn : g_onBuilt)
            fn(ref);
    CommitCarry();
    CheckStack(ref, ForcedStack(ref));  // PlaceCurrentReference's CheckStackItem: it stands on what it settled on
    // No message on placing or moving: Fallout 4's PlaceCurrentReference shows sWorkshopItemsUsed only with
    // bWorkshopShowItemsUsedMessage, which is 0 (the port audit, 12 Dec). The one message kept is the hold that can't
    // start again for want of components (Fallout 4 has none: its menu greys the recipe out).
    if (k == kNew && !st && repeat)
    {
        std::string why = HoldAnother(base, yaw);
        if (!why.empty())
            Msg("Placed (%s). Can't build another: short of %s.", c ? ItemsText(*c).c_str() : "free", why.c_str());
    }
    (void)c;
    return true;
}

// Doors are freed 3 s after the rest of their delete (13 Dec, door_test, a crash 340 ms after a placed door's delete,
// twice in four runs). A closed door's navmesh triangles carry its form id (NavMeshClosedDoorInfo, NavMesh::AddDoorObstacle
// 0x006997e0); 0x006c1060 only queues their removal for the obstacle manager's next update, and meanwhile an NPC's path
// search on the AI thread crossing them looks the door up by id and reads it (AddAdjacentNodes 0x006a8dc0 ->
// DoorAccessData 0x00501d20 -> the ref's extra data): freed by then, the read faulted. The engine disables its own doors
// (the ref stays); ours are disabled at once and freed once the marks are gone and any search then running has ended.
// A ref moved in the last few frames is freed late too, by frames: its move is still in the game's queue (MovedLately).
struct DueFree
{
    UInt32 id;
    DWORD at;
    UInt32 frame = 0;  // not before this frame (g_frame)
};
std::vector<DueFree> g_doorsDue;
bool DoorDue(UInt32 id)
{
    for (const DueFree& d : g_doorsDue)
        if (d.id == id)
            return true;
    return false;
}
const DWORD kDoorFreeMs = 3000;

int g_freedLate = 0;
#ifdef NVWS_TESTBUS
// ws_build_latefree 0|1 (test builds): the late free off or on, and the moves the game's queue ran since the last call: on an
// id that was no ref any more ("lost": what crashed), and in all. The main queue's callback (+0x20 of the processor,
// 0x0087b990) is wrapped; a task is 8 dwords: 31, the command's opcode, the ref's form id, its arguments (0x0087a8b0).
bool g_lateOff = false;
int g_queueMoves = 0, g_queueLost = 0;
void(__cdecl* g_queueRun)(const int*) = nullptr;
void __cdecl CountQueued(const int* task)
{
    if (task[0] == 31)
    {
        void* f = LookupForm((UInt32)task[2]);
        ++g_queueMoves;
        if (!f || FormType(f) < 0x3A || FormType(f) > 0x40)
        {
            ++g_queueLost;
            if (f)
                return Log("build: a queued move of %08X, now a form of type %02X: not run", task[2], FormType(f));
        }
    }
    g_queueRun(task);
}
void WatchQueue()
{
    char* q = *(char**)0x011df1a8;
    char* p = q ? *(char**)q : nullptr;
    if (p && !g_queueRun)
        g_queueRun = *(decltype(g_queueRun)*)(p + 0x20), *(void**)(p + 0x20) = (void*)&CountQueued;
}
#endif
bool FreeLater(void* r)
{
#ifdef NVWS_TESTBUS
    if (g_lateOff)
        return false;
#endif
    if (!MovedLately(FormID(r)))
        return false;
    if (!DoorDue(FormID(r)))
        g_doorsDue.push_back({FormID(r), GetTickCount(), g_frame + kMoveFrames}), ++g_freedLate;
    return true;
}

void FreeDueDoors(bool all)
{
    const DWORD now = GetTickCount();
    for (size_t i = 0; i < g_doorsDue.size();)
    {
        if (!all && ((int)(now - g_doorsDue[i].at) < 0 || (int)(g_frame - g_doorsDue[i].frame) < 0))
        {
            ++i;
            continue;
        }
        void* r = LookupForm(g_doorsDue[i].id);
        if (r && !(FormFlags(r) & kFlagDeleted))
        {
            if (RefPersists(r))
                SetRefPersists(r, false);
            UnlistObstacle(r);
            UnlistScripted(r);
            RunCmd(r, "MarkForDelete");
        }
        g_doorsDue.erase(g_doorsDue.begin() + i);
    }
}

// A placed ref, persistent or not, deleted: the console's MarkForDelete (opcode 0x11BB, 0x005d8e20) marks it deleted
// (vtable slot 49, 0x00564930: flag 0x20, a form change unless temporary) and, for a created ref (no source file,
// 0x00484e60), queues it on the list the per-frame cleanup 0x005aa720 frees. That path has only been run on
// non-persistent refs (the tip's scrap), so the persistent flag comes off first: SetRefPersists(false) takes the ref out
// of the persistent cell, back to where PlaceAtMe left it. A piece in the persistent cell can't be left behind.
// A seat or bed going away (17 Dec). MiddleHighProcess keeps the furniture its actor last used at +0x140
// (m_pFurnitureReference; its marker at +0x144, the sit/sleep state at +0x13D, middlehighprocess.h) after the actor gets
// up, and the engine goes on reading it: the furniture marker through the ref's 3D (FUN_00921080 0x00921080,
// middlehighprocess.cpp:2191) and its ExtraUsedMarkers (0x00568020, tesobjectrefr.cpp:12451). furn_test's seat deleted
// 3 s after the player stood faulted there 28 times under NVAC, and once the freed seat crashed the game. Each process
// that holds the piece is set back to no furniture through the engine's own setter, UpdateSitSleepState (0x00920d00,
// MiddleHighProcess and HighProcess vtable slot 304, +0x4C0): state 0, no ref, marker 0x7F (FUN_00921080's "none").
// The player and every created actor are looked at (settlers and spawned NPCs; New Vegas's own NPCs don't use our
// pieces). Returns how many processes were released.
// Runs fn(actor, process, sit/sleep state) for everyone who sits or lies on this furniture, or is on the way into it
template <class Fn>
void ForEachUser(void* ref, Fn&& fn)
{
    void* base = BaseForm(ref);
    if (!base || FormType(base) != 0x27)  // TESFurniture
        return;
    auto user = [&](void* a) {
        if (!a || !IsActorRef(a) || ffguard::Readable((uintptr_t)a, 0x6C) == false)
            return;
        void* proc = *(void**)((char*)a + 0x68);
        if (!proc || !ffguard::Readable((uintptr_t)proc, 0x148))
            return;
        UInt32 vt = *(UInt32*)proc;
        if (vt != 0x0108904C && vt != 0x01087864)  // MiddleHighProcess, HighProcess: the ones with the field
            return;
        if (*(void**)((char*)proc + 0x140) != ref)
            return;
        fn(a, proc, *(unsigned char*)((char*)proc + 0x13D));
    };
    ForEachActorRef(user);
}
int ReleaseFurniture(void* ref)
{
    int n = 0;
    ForEachUser(ref, [&](void* a, void* proc, int state) {
        typedef void(__thiscall * SitFn)(void*, void*, int, void*, unsigned char);
        ((SitFn)(*(void***)proc)[304])(proc, a, 0, nullptr, 0x7F);
        Log("build: %08X's process let go of %08X (sit/sleep state %d)", FormID(a), FormID(ref), state);
        ++n;
    });
    return n;
}
// Fallout 4 doesn't let furniture somebody uses be selected (FindWorkshopEditItem::IsValid 0x140244ce0, HasUsedMarker);
// here it is said, and the piece stays: the sleeper was left lying in the air
bool InUse(void* ref)
{
    bool used = false;
    ForEachUser(ref, [&](void* a, void*, int state) { used = used || (state != 0 && !IsGone(a)); });
    return used;
}
bool Refused(bool inUse)
{
    if (inUse)
        Cue(kCueNo), Msg("Someone is using it.");
    return inUse;
}

// The actors' packages forget a ref that is going (22 Dec, page_test: the workbench deleted 2.5 s after the player came to
// the farmstead, and the AI thread read it freed, 0x0092A328 in Proc9::UpdatePackageState). A sandbox package keeps its own
// pointer to its location (SandBoxActorPackageData +0x10: the linked ref), to its furniture and to its targets, so moving
// the link (links::BeforeGone) isn't enough. The game clears them in the ref's destructor (0x0055A430 ->
// 0x0096F600, processlists.cpp:10824) but passes over an actor that is still loading. The same call here for every
// actor: its process's SetReferenceTarget (slot 2: 0x008D0870 in BaseProcess, LowProcess and MiddleLowProcess, 0x00914BE0 in the two above), which hands
// the ref to the package data's own (0x009F40C0).
// The package itself points at the ref too when it was made for it: sitting down gives the player a package whose location is the
// seat, and with the seat gone while they sat down their next movement could read it freed (0x008E5E90 through 0x00675DE0, once in
// pieces_test, 25 Dec: a crash without NVAC). It is ended as the game ends one when an actor goes (0x00881680), and what a kept
// package still points with is cleared: the readers know a location without a ref.
// Last the process's ClearReferenceRecords (slot 287, 0x0090CC10), which the game's own clearing calls: LowProcess +0x44, the ref
// it walks to, is saved with the game, and right after a load every actor is still loading (25 Dec, gear_test: the marker of a
// saved walk deleted at the load, read freed 0.08 s later at 0x008E785B in WalkProcess::ProcessPackageMovement). All four
// kinds of process have it, near the player or far (LowProcess::Update reads the ref too, 0x0090AFE7); BaseProcess has not.
// Returns how many actors had it in any of these.
int ForgetInPackages(void* ref)
{
    int n = 0;
    auto place = [&](void* pack) -> void** {  // where the package points at ref: its location (+0x2C, kind 0) or target (+0x30, kind 0)
        for (const int k : {0x2C, 0x30})
        {
            char* to = ffguard::Readable((uintptr_t)pack, 0x34) ? *(char**)((char*)pack + k) : nullptr;
            const int at = k == 0x2C ? 8 : 4;
            if (to && ffguard::Readable((uintptr_t)to, 12) && *to == 0 && *(void**)(to + at) == ref)
                return (void**)(to + at);
        }
        return nullptr;
    };
    ForEachActorRef([&](void* a) {
        if (a == ref || !ffguard::Readable((uintptr_t)a, 0x6C))
            return;
        void* proc = *(void**)((char*)a + 0x68);
        if (!proc || !ffguard::Readable((uintptr_t)proc, 0x40))
            return;
        void** vt = *(void***)proc;
        if (!ffguard::Readable((uintptr_t)vt, 12) || ((UInt32)vt[2] != 0x008D0870 && (UInt32)vt[2] != 0x00914BE0))
            return;
        bool had = false;
        void* data = ((void*(__thiscall*)(void*))0x008D0430)(proc);  // the current package's data
        if (data && ffguard::Readable((uintptr_t)data, 0x14) && *(UInt32*)data == 0x010935F8 &&
            *(void**)((char*)data + 0x10) == ref)  // SandBoxActorPackageData, its location
            had = true;
        ((void(__thiscall*)(void*, void*))vt[2])(proc, ref);
        auto now = [&] { return ((void*(__thiscall*)(void*))vt[0x22C / 4])(proc); };  // its package
        if (void* pack = now(); pack && place(pack))
        {
            had = true;
            ((void(__thiscall*)(void*, int))0x00881680)(a, 0);
            int kept = 0;
            if (pack = now(); pack)
                while (void** p = place(pack))
                    *p = nullptr, ++kept;
            Log("links: %08X's package was for %08X: %s", FormID(a), FormID(ref), kept ? "it doesn't point there now" : "ended");
        }
        if (ffguard::Readable((uintptr_t)proc, 0x84) && ffguard::Readable((uintptr_t)vt, 288 * 4) && (UInt32)vt[287] == 0x0090CC10)
        {
            had |= *(void**)((char*)proc + 0x44) == ref;
            ((void(__thiscall*)(void*, void*))vt[287])(proc, ref);
        }
        n += had;
    });
    return n;
}

void DeleteRef(void* ref)
{
    if (!ref)
        return;
    // its outline first, while it is there: taken off when the crosshair's target changed, some frames later, the sms ran
    // on the freed ref and the game threw (its base's name by dynamic_cast on freed memory, 0x00482720 from sms
    // 0x005d2130: "an unhandled C++ exception half a second after a ws_del", 12 and 21 Dec)
    Outline(ref, 0);
    if (g_targetID == FormID(ref))
        g_targetID = 0;
    ReleaseFurniture(ref);
    EndTalk(ref);  // a pack animal somebody talks to (both do nothing for a ref that is nobody)
    EndTalksWith(ref);
#ifdef NVWS_TESTBUS
    lchk::Step("delete %08X base %08X type %02X persistent %d", FormID(ref), BaseForm(ref) ? FormID(BaseForm(ref)) : 0,
               FormType(ref), RefPersists(ref) ? 1 : 0);
#endif
    for (auto fn : g_onDeleted)
        fn(FormID(ref));
    links::BeforeGone(ref);  // 44: actors linked to it move first (the link would point at freed memory a frame later)
    if (const int n = ForgetInPackages(ref))
        Log("links: %08X was still %d actor(s)' package location or goal: forgotten", FormID(ref), n);
    // pieces stacked on it: their links go too (the same freed memory); Store and Scrap handle them first
    // (SupportGoing), a plain delete (a test's ws_del, a new piece put back) only unlinks them
    if (IsPiece(ref))
        for (void* f : StackedOn(ref, false))
            SetStackParent(f, nullptr);
    // 52g: every delete leaves the obstacle manager with nothing of ref's. A registered piece that skipped Removed (one
    // disabled by other means, or held) is unregistered as Removed would (its cut out); one
    // Removed already took off has its id queued, and isn't touched again.
    const ObstacleState os = ObstacleOf(GetNavMeshObstacleManager(), ref);
    if (os.mapped && !os.queued)
        UnregisterObstacle(ref);
    if (RefPersists(ref))
        SetRefPersists(ref, false);
    RunCmd(ref, "Disable");
    UnlistObstacle(ref);  // 52g: off the new-reference list (the turret crash: a freed turret read by AI thread 1)
    UnlistScripted(ref);  // 52b: before it is freed (Disable lists an actor, so after it)
    if (IsDoorRef(ref))  // freed later, its navmesh marks gone first (g_doorsDue above)
    {
        if (!DoorDue(FormID(ref)))
            g_doorsDue.push_back({FormID(ref), GetTickCount() + kDoorFreeMs, g_frame + kMoveFrames});
        return;
    }
    if (FreeLater(ref))
        return;
    RunCmd(ref, "MarkForDelete");
}

void Persist(void* ref)
{
    if (ref && !(FormFlags(ref) & kFlagDeleted) && !RefPersists(ref))
        SetRefPersists(ref, true);
}

// The refs the workshop keeps, made persistent (see the top of the file). Not: the piece being held as new (persistent
// once dropped), power's lights (power lays them again from the grid every 250 ms, and takes them away whenever a
// grid loses power), clutter's highlight light (gone when the highlight ends), settlers (ws_settlers.inc).
int PersistSweep()
{
    int n = 0;
    UInt32 held = g_b.kind == kNew ? g_b.refID : 0;
    UInt32 holding = g_hold.active ? g_hold.refID : 0;
    const UInt32 ownBench = menu::OwnBenchBase();  // the settlements' workbenches (review15 S2), once before the loop
    UInt32 wire0 = ModID(0xFE00F100u), wireN = ModID(0xFE00F1FFu);  // NVWS_WireNN (ws_power.inc kWireLow)
    const UInt32 crate = CrateBase();
    ForEachDynRef([&](void* f) {
        if ((FormFlags(f) & kFlagDeleted) || RefPersists(f) || DoorDue(FormID(f)))
            return;
        UInt32 id = FormID(f);
        if (id == held || id == holding)
            return;
        void* b = BaseForm(f);
        UInt32 bid = b ? FormID(b) : 0;
        // a created crate of the storage crate's base is the components crate (BenchRef: under the menu's bench, or
        // ahead); CrateShippingEmpty as well, an old save's crate before its migration
        // every placed workbench, not only the one the menu found: a provisioner's leg ends on the far settlement's bench,
        // which must stay in memory while its cell is unloaded (lanes/research/phase3_review.md W3)
        if (IsPieceBase(b) || (bid >= wire0 && bid <= wireN && (wire0 >> 24) != 0xFE) || bid == kBenchStubBase ||
            bid == crate || bid == ownBench || bid == menu::kBenchBase)
        {
            SetRefPersists(f, true);
            ++n;
        }
    });
    if (n)
        Log("build: %d refs made persistent", n);
    return n;
}

void Cancel()
{
    if (g_hold.active && g_hold.pendingCapture)
    {
        // its ref not there yet: put back once it is (Tick)
        if (!g_cancelOnCapture)
            Log("build: put back before its ref was captured: waits for it (%08X)", g_hold.pendingBaseID);
        g_cancelOnCapture = true;
        g_cancelAt = GetTickCount();
        g_cancelHold = g_holdStarts;
        return;
    }
    g_cancelOnCapture = false;
    // captured but not adopted yet (Tick adopts it, after the menu's keys in the same frame): a Tab on the capture's
    // frame put back nothing and the new ref stayed, unowned (repeat_place_test's E then Tab, 12 Dec, with E placing on
    // its release): adopted here first, as Tick would, so it goes back
    if (g_hold.active && g_hold.refID && g_hold.refID != g_b.refID)
    {
        void* r = LookupForm(g_hold.refID);
        if (IsPiece(r))
        {
            g_b = BuildState{};
            g_b.kind = kNew;
            g_b.refID = g_hold.refID;
            g_b.baseID = FormID(BaseForm(r));
            g_cancelLate++;
            Log("build: put back on its capture's frame: %08X adopted to go back", g_b.refID);
        }
    }
    void* ref = g_b.refID ? LookupForm(g_b.refID) : nullptr;
    Kind k = g_b.kind;
    bool st = g_b.fromStore;
    BuildState b = g_b;
    EndHold();
    if (!ref)
        return;
    Outline(ref, 0);
    Collision(ref, true);
    if (k == kNew && st)
        RunCmd(ref, "Disable");  // back into the workbench
    else if (k == kNew)
        DeleteRef(ref);
    else if (k == kMove)
    {
        MoveStaticRef(ref, b.ox, b.oy, b.oz, b.oyaw);
        const float was[4] = {b.ox, b.oy, b.oz, b.oyaw};
        if (g_poseAt.empty() && IsActorRef(ref))
            Placed(FreshActor(ref, was));
        else
            RegisterObstacle(ref);
        RevertCarry();  // RevertMovingStackedItems: what it carried goes back too
    }
}

bool Grab(void* ref)
{
    if (g_hold.active)
    {
        Msg("Already holding a piece.");
        return false;
    }
    if (!IsPiece(ref) || IsGone(ref))
    {
        Msg("Nothing to move there.");
        return false;
    }
    if (Refused(InUse(ref)))
        return false;
    Cue(kCuePick);
    Outline(ref, 0);
    UnregisterObstacle(ref);
    StartHoldOn(ref, kMove, false);
    StartCarry(ref);  // PrepareToMoveStackedItem for each piece stacked on it
    return true;
}

// Moving a whole structure: Fallout 4's activate key held over a second on a placed piece, nothing in hand
// (WorkshopMenu::HandleEvent 0x140befe80: UpdateActiveEdit(multi) then ExpandActiveEdit 0x140219cf0, which sets the flag
// Workshop::ProcessExpandActiveEdit 0x140219d00 reads; both decompiled 20 Dec). Ours: G (the move key) held 1 s.
// ProcessExpandActiveEdit, once per edit:
// - the picked piece must be a multi-select item (IsValidMultiSelectItem 0x1402054b0): a workshop item, not a wire
//   (IsSpline), not stacked on another (no link under the stack keyword: what stands on a piece comes with it), an
//   actor only when immobile (turrets; settlers never), and one the workshop could make (WorkshopCanCreateRef);
// - the group grows from it, round after round until a round adds nothing: every body whose box meets one of the
//   group's boxes widened by 0.1 Havok units on each side (the lambda 0x14021aaa0, the constant at 0x142c66ac0: 7 units
//   here at F4's scale) joins when it is the same kind of item and linked to this workshop (ours: a piece in the open
//   settlement);
// - the piece held is the lowest (its box's bottom; within 5 units counts as as low) nearest the middle of the group's
//   footprint (0.5 at 0x142c4b1a0; nearest by x and y); every other one, and what stands on each, is carried with it
//   (the scrap set's visitor 0x14021a970: AddMovingStackedItem, then the piece's stacked children), so the group
//   moves, turns, is placed and is put back as one (UpdateMovingStackedItems, Commit/RevertMovingStackedItems).
// A group of one changes nothing. APPROX(multi-box): a piece's box is its @bounds turned by its yaw, not each
// collision body's (F4 queries every body); the group's footprint is the boxes' x/y extent.
struct Box3 { float x0, y0, z0, x1, y1, z1; };
bool WorldBox(void* r, Box3& o)
{
    const std::vector<float>* bb = BoundsOf(r);
    if (!bb || bb->size() < 6)
        return false;
    float p[4];
    PoseNow(r, p);
    const float psi = p[3], c = cosf(psi), sn = sinf(psi);
    o = {1e30f, 1e30f, p[2] + (*bb)[2], -1e30f, -1e30f, p[2] + (*bb)[5]};
    for (int i = 0; i < 4; ++i)
    {
        const float lx = (*bb)[(i & 1) ? 3 : 0], ly = (*bb)[(i & 2) ? 4 : 1];
        const float wx = p[0] + lx * c + ly * sn, wy = p[1] - lx * sn + ly * c;
        o.x0 = std::min(o.x0, wx), o.x1 = std::max(o.x1, wx), o.y0 = std::min(o.y0, wy), o.y1 = std::max(o.y1, wy);
    }
    return true;
}
bool MultiSelectable(void* f)
{
    return f && IsPiece(f) && !IsGone(f) && Get3D(f) && !IsWireRef(f) && !StackParentOf(f) &&
           !(FormFlags(f) & kFlagDisabled) && (!IsActorRef(f) || FormType(f) == 0x3C);  // ACRE: our only actor pieces are turrets
}
const float kExpandPad = 7.f;      // 0.1 Havok units (0x142c66ac0) at F4's scale (fBS2HkScale 0.0142875)
const float kExpandLowTol = 5.f;   // ProcessExpandActiveEdit's height tolerance
struct GHold { bool armed = false; DWORD downAt = 0; } g_gHold;  // G's press that picked a piece up
const DWORD kExpandHoldMs = 1000;  // WorkshopMenu::HandleEvent: QHeldDownSecs() > 1.0
int g_expandGroup = 0;             // tests: the last expand's group size (0: none yet)
UInt32 g_expandHeld = 0;           // tests: the piece the last expand holds

// The group around start (start first), and the piece to hold
std::vector<void*> ExpandGroup(void* start, void** held)
{
    std::vector<void*> group{start};
    std::vector<Box3> boxes;
    Box3 b0;
    if (!MultiSelectable(start) || !WorldBox(start, b0))
        return group;
    boxes.push_back(b0);
    const int site = settle::At(RefPos(start));
    std::vector<void*> pool;
    ForEachDynRef([&](void* f) {
        if (f != start && MultiSelectable(f) && settle::At(RefPos(f)) == site)
            pool.push_back(f);
    });
    float lowest = b0.z0, fx0 = b0.x0, fy0 = b0.y0, fx1 = b0.x1, fy1 = b0.y1;
    std::vector<void*> low{start};
    for (bool found = true; found;)
    {
        found = false;
        for (size_t i = 0; i < pool.size(); ++i)
        {
            Box3 c;
            if (!pool[i] || !WorldBox(pool[i], c))
                continue;
            bool meets = false;
            for (const Box3& g : boxes)
                if (c.x0 <= g.x1 + kExpandPad && c.x1 >= g.x0 - kExpandPad && c.y0 <= g.y1 + kExpandPad &&
                    c.y1 >= g.y0 - kExpandPad && c.z0 <= g.z1 + kExpandPad && c.z1 >= g.z0 - kExpandPad)
                {
                    meets = true;
                    break;
                }
            if (!meets)
                continue;
            group.push_back(pool[i]), boxes.push_back(c), found = true;
            const float dz = fabsf(lowest - c.z0);
            if (dz > kExpandLowTol && c.z0 < lowest)
                lowest = c.z0, low.assign(1, pool[i]);
            else if (dz <= kExpandLowTol)
                low.push_back(pool[i]);
            fx0 = std::min(fx0, c.x0), fy0 = std::min(fy0, c.y0), fx1 = std::max(fx1, c.x1), fy1 = std::max(fy1, c.y1);
            pool[i] = nullptr;
        }
    }
    *held = low[0];
    if (low.size() > 1)
    {
        const float mx = fx0 + (fx1 - fx0) * 0.5f, my = fy0 + (fy1 - fy0) * 0.5f;
        float best = 3.4e38f;
        for (void* f : low)
        {
            float q[4];
            PoseNow(f, q);
            const float d = (q[0] - mx) * (q[0] - mx) + (q[1] - my) * (q[1] - my);
            if (d < best)
                best = d, *held = f;
        }
    }
    return group;
}

// The held move becomes the whole group's: the single move goes back first (it may have followed the crosshair for
// the second the key was held), then the group's piece is held and the rest carried
bool Expand()
{
    if (!g_hold.active || g_b.kind != kMove || g_b.expanded)
        return false;
    void* start = LookupForm(g_b.refID);
    if (!start || !MultiSelectable(start))
        return false;
    g_b.expanded = true;
    const UInt32 startID = FormID(start);
    g_poseAt.clear();
    g_poseAt[startID] = {g_b.ox, g_b.oy, g_b.oz, g_b.oyaw / 57.29578f};
    for (const Carried& k : g_carry)
        g_poseAt[k.id] = {k.ox, k.oy, k.oz, k.oyaw / 57.29578f};
    Cancel();  // puts it, and what it carried, back where they were
    void* held = start;
    std::vector<void*> group = ExpandGroup(start, &held);
    g_expandGroup = (int)group.size(), g_expandHeld = FormID(held);
    if (!Grab(held))
        return g_poseAt.clear(), false;
    g_b.expanded = true;
    {
        float hq[4];
        PoseNow(held, hq);  // the held piece's own origin, if Cancel just put it back
        g_b.ox = hq[0], g_b.oy = hq[1], g_b.oz = hq[2], g_b.oyaw = hq[3] * 57.29578f;
        g_hold.lastX = hq[0], g_hold.lastY = hq[1], g_hold.lastZ = hq[2];
    }
    if (group.size() > 1)
    {
        for (void* f : group)
            if (f != held)
            {
                CarryOne(held, f);
                const Carried k = g_carry.back();
                CarryStacked(held, f);
                float fp[4];
                PoseNow(f, fp);
                Log("build: expand carries %08X at %.1f %.1f %.1f, in %08X's frame %.1f %.1f %.1f", FormID(f), fp[0], fp[1],
                    fp[2], FormID(held), k.lx, k.ly, k.lz);
            }
        float hp[4];
        PoseNow(held, hp);
        g_carryAt[0] = hp[0], g_carryAt[1] = hp[1], g_carryAt[2] = hp[2], g_carryAt[3] = hp[3] * 57.29578f;
        Msg("Moving the whole structure.");
    }
    Log("build: expand from %08X: a group of %u, holding %08X, carrying %u, disabling %u", startID, (unsigned)group.size(),
        FormID(held), (unsigned)g_carry.size(), (unsigned)g_carryHidden.size());
    g_poseAt.clear();
    return true;
}

// Workshop::CanStoreRef (0x140213720): nothing destroyed or dead is stored (one placed again is a new one, whole: a free
// repair). Fallout 4's bar offers no STORE there; ours greys it and says why. What stood on a stored piece is
// HandleUnsupported's, damaged or not, as F4's DestroyItem.
bool Store(void* ref)
{
    if (!IsPiece(ref) || IsGone(ref))
    {
        Msg("Nothing to store there.");
        return false;
    }
    if (NeedsRepair(ref))
    {
        Msg("Repair it before storing it.");
        return false;
    }
    if (Refused(InUse(ref)))
        return false;
    if (g_b.refID == FormID(ref))
    {
        if (g_b.kind == kNew)  // never placed: a stored one goes back, a new one was never paid for
        {
            Cancel();
            return true;
        }
        RevertCarry();  // stored while moved: what it carried goes back first, then loses it
        EndHold();
    }
    Cue(kCueStore);
    SupportGoing(ref);  // HandleUnsupportedItem for what stood on it
    EmptyIntoBench(ref);
    Removed(ref);
    RunCmd(ref, "Disable");
    g_storedAt = 0;
    UInt32 base = FormID(BaseForm(ref));
    Msg("Stored (%d of these in the workbench).", CountStored(base));
    return true;
}

bool Scrap(void* ref)
{
    if (!IsPiece(ref) || IsGone(ref))
    {
        Msg("Nothing to scrap there.");
        return false;
    }
    if (Refused(InUse(ref)))
        return false;
    if (g_b.refID == FormID(ref))
    {
        if (g_b.kind == kNew && !g_b.fromStore)  // never paid for: nothing to give back
        {
            Cancel();
            return true;
        }
        RevertCarry();
        EndHold();
    }
    Cue(kCueScrap);
    SupportGoing(ref);
    EmptyIntoBench(ref);
    UInt32 base = FormID(BaseForm(ref));
    Removed(ref);
    const Items back = ScrapOf(base);
    GiveItems(back, BenchRef(menu::OpenSite(), true));
    DeleteRef(ref);
    Msg("Scrapped: %s back.", ItemsText(back).c_str());
    return true;
}

// The placed piece under the crosshair (the look ray from the eye, as the hold's; the hit point inside a piece's bounds).
float g_aimHit[3] = {0, 0, 0};
float g_aimEye[3], g_aimTo[3];  // the last look's ray: from the eye to what it met, or to its end
void* CrosshairPiece(float maxDist = 700.f)
{
    void* p = Player();
    if (!p)
        return nullptr;
    float* pp = RefPos(p);
    float* pr = RefRot(p);
    float cp = cosf(pr[0]);
    float eye[3];
    EyePos(p, eye);
    float to[3] = {eye[0] + sinf(pr[2]) * cp * maxDist, eye[1] + cosf(pr[2]) * cp * maxDist,
                   eye[2] - sinf(pr[0]) * maxDist};
    float hit[3];
    void* col = nullptr;
    const bool met = Raycast(p, eye, to, hit, nullptr, &col);
    memcpy(g_aimEye, eye, sizeof eye), memcpy(g_aimTo, met ? hit : to, sizeof hit);
    if (!met)
        return brk::Aimed(eye, to, true);
    g_aimHit[0] = hit[0], g_aimHit[1] = hit[1], g_aimHit[2] = hit[2];
    // the piece the ray met is the one aimed at; the boxes below only when it met none (a wire's or a sign's
    // collision without a ref). Was the boxes alone, the nearest origin: a chair on a floor could pick the floor
    // Only a live one: a piece's body stays in the world for a few frames after its ref is deleted and freed, and its node
    // still names that ref (21 Dec, sink_test: the outline's sms on a freed block, a crash 100 ms after its delete)
    bool other = false;  // it met something build mode has a use for itself: a loose thing, a person, scrap
    if (void* hr = clutter::RefFromCollidable(col))
        if (LookupForm(FormID(hr)) == hr && BaseForm(hr))
        {
            if (IsPiece(hr) && !IsGone(hr) && !IsWireRef(hr))
            {
                void* rug = brk::Aimed(eye, hit, true, true);  // one that lies on it, which the ray doesn't meet
                return rug ? rug : hr;
            }
            other = FormType(BaseForm(hr)) != 0x20 || clutter::Scrappable(FormID(hr));
        }
    if (other)  // (a gun lying on a floor is inside the floor's box: it is the gun that is aimed at)
        return brk::Aimed(eye, hit, false);
    void* best = nullptr;
    float bestD = 1e9f;
    for (UInt32 id : refs::Ours())
    {
        void* o = LookupForm(id);
        if (!o || IsGone(o) || !IsPiece(o) || !InsideRefBounds(o, hit, 8.f))
            continue;
        float* op = RefPos(o);
        float d = (op[0] - hit[0]) * (op[0] - hit[0]) + (op[1] - hit[1]) * (op[1] - hit[1]);
        if (d < bestD)
            bestD = d, best = o;
    }
    return best ? best : brk::Aimed(eye, hit, true);  // (nothing in front of a broken piece but its hole)
}

void* RefArg(const std::string& tok)
{
    if (tok.empty() || tok == "crosshair")
        return CrosshairPiece();
    return ResolveRefToken(tok);
}

// Fallout 4 keeps the weapon away in all of workshop mode: Workshop::Update 0x1401ef4e0 puts it away every frame, and the
// mode's input layer (StartWorkshop 0x14020a3a0) has fighting, sneaking and V.A.T.S. off. New Vegas's DisablePlayerControls
// does the weapon and V.A.T.S. by its third flag (0x005a03f0's 8, asked before V.A.T.S. starts), sneaking by its last. Given
// back when build mode ends, however it ends, and before a load or a new game. A raid doesn't end Fallout 4's workshop mode
// (RequestExitWorkshop 0x14020a7b0 is asked by its menu, by walking off and by scripts, none of them the attack's): the
// player leaves it, and can draw. Every frame, as there: a script that enables the controls meanwhile doesn't give them back
// before build mode ends. Only what was on is given back: a quest's own lock stays.
UInt32 g_fightOff = 0;  // what build mode took of the disabled controls (PlayerCharacter +0x680): 8 fighting, 0x40 sneaking
void FightOff(bool off)
{
    char* p = (char*)Player();
    const UInt32 on = p ? 0x48 & ~*(UInt32*)(p + 0x680) : 0, now = off ? on : g_fightOff;
    if (!now)
        return;
    RunCmd(nullptr, "%sPlayerControls 0 0 %d 0 0 0 %d", off ? "Disable" : "Enable", now & 8 ? 1 : 0, now & 0x40 ? 1 : 0);
    g_fightOff = off ? g_fightOff | on : 0;
}

void SetMode(bool on)
{
    if (on != g_mode)
        Cue(on ? kCueEnter : kCueLeave);
    g_mode = on;
    if (!on && g_targetID)
    {
        if (void* r = LookupForm(g_targetID))
            Outline(r, 0);
        g_targetID = 0;
    }
    if (!on)
        command::Light(false), ghost::Before(nullptr, nullptr, nullptr);
}

// ---------------------------------------------------------------------------------------------------
// Frame and messages

// Down this frame, up the last: the game's own key state (the core's KeyPressed, nvworkshop.cpp: GetAsyncKeyState saw
// nothing fullscreen under Proton). Takes a VK code; the menu and power call it as build::KeyPressed.
bool KeyPressed(int vk) { return ::KeyPressed(vk); }

// Fallout 4 places a held piece with its activate key or the left mouse button; Return too. Each press is logged once,
// so a missed key and a refused drop can be told apart (10 Dec playtest: Enter "didn't work" on a red piece).
// E places on its release, as Fallout 4's activate key does in workshop mode (WorkshopMenu::HandleEvent 0x140befe80,
// the menu session's port, Wave 14): held 0.25 s or more (0x142c5fdb0 against the event's heldDownSecs) it enters
// adjust mode instead (g_hold.adjust: the mouse pushes, pans and lifts the piece, HoldTick), and its release then ends
// adjust mode without placing. Only a press seen while holding counts: the E that opened the menu or the walking bar,
// let go once its preview is held, places nothing. Called once a frame while a piece is held.
struct EHold
{
    bool down = false;    // E down at the last call
    bool armed = false;   // its press was seen here
    DWORD downAt = 0;
    unsigned lastTick = 0;  // the frame (g_ticks) of the last call
    // a press made while the copy in hand was still loading (its ref not captured yet), let go before it came: it
    // places that copy once it is there. For the hold it was made in only (g_holdStarts)
    bool queued = false;
    unsigned queuedFor = 0;
    int adjusts = 0, releases = 0, late = 0, queues = 0;  // tests
} g_eHold;
unsigned g_ticks = 0;  // build::Tick's frames
const DWORD kAdjustHoldMs = 250;
// E let go this soon after its press, with nothing moved in adjust mode, still places: the creator's 21 Dec session had
// 20 presses past the 250 ms, five of them let go 15 to 200 ms after it, and each of those placed nothing (OURS(late-release):
// Fallout 4 drops them too, with a key that has no other use there).
const DWORD kAdjustLateMs = 500;
// E's edges while a copy loads (Tick, before its ref is captured)
void WatchPlaceKey()
{
    const DWORD now = GetTickCount();
    const bool down = ::KeyDown('E');
    if (g_ticks - g_eHold.lastTick > 1)
        g_eHold.down = down, g_eHold.armed = false;
    g_eHold.lastTick = g_ticks;
    if (down && !g_eHold.down)
        g_eHold.armed = true, g_eHold.downAt = now;
    if (!down && g_eHold.down && g_eHold.armed)
        g_eHold.armed = false, g_eHold.queued = true, g_eHold.queuedFor = g_holdStarts, g_eHold.queues++;
    g_eHold.down = down;
}
// The bar's selection isn't in hand yet (its preview is loading, the last one still held): this press places nothing
// now, and the new piece once it is there (menu::WalkTick; the review, 21 Dec: an arrow and a quick E built and charged
// the piece before)
bool g_placeBlocked = false;
void BlockPlaceKey() { g_placeBlocked = true; }
// E let go in the very frame Tab goes down (a slow frame: 23 Dec, a lab at 100% CPU): E came first, so its piece is placed
// before Tab takes the next one away
void PlaceBeforeTab()
{
    if (!g_mode || !g_hold.active || g_hold.adjust || g_b.kind == kNone || !g_eHold.armed || !g_eHold.down || ::KeyDown('E'))
        return;
    g_eHold.armed = g_eHold.down = false;
    Log("build: E let go with Tab, holding %08X: %s", g_b.refID, g_b.valid ? "placing" : g_b.why.c_str());
    Drop(true);
}
void QueuePlaceKey() { g_eHold.queued = true, g_eHold.queuedFor = g_holdStarts, g_eHold.queues++; }
const char* PlaceKeyPressed()
{
    const DWORD now = GetTickCount();
    const bool down = ::KeyDown('E');
    if (g_placeBlocked)
    {
        g_placeBlocked = false;
        g_eHold.down = down, g_eHold.armed = g_eHold.queued = false, g_eHold.lastTick = g_ticks;
        return nullptr;
    }
    // not called last frame (no hold): a key already down isn't a press here. By frames, not milliseconds (it was 100
    // ms, and a frame that long lost the press; the creator's session had 130 of 200 ms and more)
    if (g_ticks - g_eHold.lastTick > 1)
        g_eHold.down = down, g_eHold.armed = false;
    g_eHold.lastTick = g_ticks;
    if (g_eHold.queued)
    {
        g_eHold.queued = false;
        if (g_eHold.queuedFor == g_holdStarts)
            return "E (pressed while it loaded)";
    }
    const bool pressed = down && !g_eHold.down, released = !down && g_eHold.down;
    g_eHold.down = down;
    if (pressed)
        g_eHold.armed = true, g_eHold.downAt = now;
    if (down && g_eHold.armed && !g_hold.adjust && now - g_eHold.downAt >= kAdjustHoldMs)
    {
        g_hold.adjust = true;
        g_hold.adjustUsed = false;
        g_hold.adjusts++, g_eHold.adjusts++;
        Log("build: E held %u ms: adjust mode", (unsigned)(now - g_eHold.downAt));
    }
    if (released && g_eHold.armed)
    {
        g_eHold.armed = false;
        g_eHold.releases++;
        if (g_hold.adjust)
        {
            g_hold.adjust = false;
            if (!g_hold.adjustUsed && now - g_eHold.downAt < kAdjustLateMs)
            {
                g_eHold.late++;
                return "E (held a little long)";
            }
            Log("build: E released: adjust mode off (push %.0f pan %.0f height %s%.0f snapped %+.0f)", g_hold.push,
                g_hold.pan, g_hold.heightSet ? "" : "free ", g_hold.zOffset, g_hold.snapDrop);
            return nullptr;
        }
        return "E";
    }
    if (KeyPressed(VK_RETURN))
        return "Return";
    if (KeyPressed(VK_LBUTTON))
        return "left click";
    return nullptr;
}

// Tests (ws_build_holdat): turns the player and sets the distance so that the held piece's origin comes to x y, standing
// on the ground there. 0: it isn't held Fallout 4's way.
struct { bool on = false; float x = 0.f, y = 0.f; } g_holdAtNext;
int HoldAt(float x, float y)
{
    void* p = Player();
    void* r = g_hold.refID ? LookupForm(g_hold.refID) : nullptr;
    const std::vector<float>* bb = r ? BoundsOf(r) : nullptr;
    const SnapProps* sp = SnapPropsOf(r);
    if (!p || !bb || !g_holdF4 || g_holdFree.on || ForwardCastOf(r) || (sp && sp->clamp > 0.f))
        return 0;
    const std::vector<float>& B = *bb;
    const GroundMarks* gm = MarksOf(r);
    const bool rot = gm && gm->rot;
    const float mx = rot ? gm->r[0] : (B[0] + B[3]) * 0.5f, my = rot ? gm->r[1] : (B[1] + B[4]) * 0.5f,
                mz = rot ? gm->r[2] : (B[2] + B[5]) * 0.5f;
    const float psi = g_hold.yawDeg / 57.29578f, co = cosf(psi), sn = sinf(psi);
    const float* pp = RefPos(p);
    float gz = pp[2], land = 0.f;
    GroundAtSkip(p, x, y, pp[2] - 1900.f, &gz, r);
    if (FootLandMax(r, x, y, psi, &land))
        gz = std::max(gz, land);
    float eye[3];
    EyePos(p, eye);
    const float v[3] = {x + mx * co + my * sn - eye[0], y - mx * sn + my * co - eye[1], gz + mz - BaseZ(r) - eye[2]};
    const float flat = sqrtf(v[0] * v[0] + v[1] * v[1]), d = sqrtf(flat * flat + v[2] * v[2]);
    const float ex = B[3] - B[0], ey = B[4] - B[1], ez = B[5] - B[2];
    const float rest = std::min(750.f, std::max(300.f, sqrtf(ex * ex + ey * ey + ez * ez)));
    g_hold.push = d - rest, g_hold.pan = 0.f, g_hold.lift = 0.f, g_hold.grabbed = false;
    const float yawTo = atan2f(v[0], v[1]) * 57.29578f;
    RunCmd(p, "SetAngle Z %.3f", yawTo < 0.f ? yawTo + 360.f : yawTo);
    RunCmd(p, "SetAngle X %.3f", -atan2f(v[2], std::max(flat, 1.f)) * 57.29578f);
    return 1;
}

void PutBackHeld();
void Tick()
{
    ++g_ticks;
    ++g_frame;
    for (auto it = g_movedAt.begin(); it != g_movedAt.end();)
        it = g_frame - it->second < kMoveFrames ? std::next(it) : g_movedAt.erase(it);
    for (auto it = g_staleMoves.begin(); it != g_staleMoves.end();)
        it = (int)(it->second - g_frame) > 0 ? std::next(it) : g_staleMoves.erase(it);
    if (g_holdAtNext.on && g_hold.active && !g_hold.pendingCapture && g_hold.refID)
        g_holdAtNext.on = false, HoldAt(g_holdAtNext.x, g_holdAtNext.y);
    LoadCosts();
    FreeDueDoors(false);
    PutBackHeld();
    // what a moved piece carries goes with it (UpdateMovingStackedItems), and pieces that lost their support fall
    // (DropUnsupportedItems, from Workshop::Update); a carry left over by a hold that ended any other way goes back
    if (g_hold.active && g_b.kind == kMove)
        UpdateCarry(g_hold.lastX, g_hold.lastY, g_hold.lastZ, g_hold.lastYaw);
    else if (!g_carry.empty() || !g_carryHidden.empty())
        RevertCarry();
    DropUnsupported();
    static DWORD lastSweep = 0;
    if (GetTickCount() - lastSweep >= 3000)
        lastSweep = GetTickCount(), PersistSweep();
    // obstacles for pieces whose 3D loaded (placed this session, or from a save)
    std::vector<UInt32> loaded;
    {
        std::lock_guard<std::mutex> lk(g_queueLock);
        loaded.swap(g_loaded);
    }
    std::vector<UInt32> later;
    for (UInt32 id : loaded)
    {
        void* r = LookupForm(id);
        if (!r || IsGone(r) || !IsPiece(r))
            continue;
        if (g_hold.active && (id == g_hold.refID || (g_hold.pendingCapture && FormID(BaseForm(r)) == g_hold.pendingBaseID)))
        {
            if (g_hold.pendingCapture)
                later.push_back(id);  // maybe the new held piece: decide once it's captured
            continue;
        }
        if (Get3D(r))
        {
            if (IsActorRef(r) && !g_obsRegisterActors)  // 52g: no actor
                ++g_obsActorsSkipped;
            else
                RegisterObstacle(r), ++g_obsOnLoad;
        }
    }
    if (!later.empty())
    {
        std::lock_guard<std::mutex> lk(g_queueLock);
        g_loaded.insert(g_loaded.end(), later.begin(), later.end());
    }

    // a late put-back is for its own hold only: one that ended, was replaced by another start (a pick right after a
    // preview put back before its capture: menu_recipe_test, 12 Dec, the Barrel Grill put back as soon as it was in
    // hand) or is one build already holds, drops it; a capture that never comes is given up after 3 s
    if (g_cancelOnCapture)
    {
        if (!g_hold.active)
            g_cancelOnCapture = false;
        else if (g_hold.pendingCapture)
        {
            if (g_holdStarts != g_cancelHold)
                g_cancelOnCapture = false;
            else if (GetTickCount() - g_cancelAt > 3000)
            {
                Log("build: a put-back piece's ref was never captured: its hold given up");
                g_cancelOnCapture = false;
                EndHold();
            }
        }
        else if (g_hold.refID == g_b.refID)
            g_cancelOnCapture = false;
    }
    // adopt a hold of a new piece (BeginPlace's once captured, or one the menu started)
    if (g_hold.active && !g_hold.pendingCapture && g_hold.refID && g_hold.refID != g_b.refID)
    {
        void* r = LookupForm(g_hold.refID);
        if (IsPiece(r))
        {
            g_b = BuildState{};
            g_b.kind = kNew;
            g_b.refID = g_hold.refID;
            g_b.baseID = FormID(BaseForm(r));
            Log("build: holding new %08X (base %08X)", g_b.refID, g_b.baseID);
            if (g_cancelOnCapture)
            {
                Log("build: %08X put back now it is captured", g_b.refID);
                g_cancelLate++;
                Cancel();
            }
        }
    }

    // a hold ended outside build (the core's ws_drop): the piece stays, so it is placed
    if (g_b.kind != kNone && !g_hold.active)
    {
        void* r = LookupForm(g_b.refID);
        g_b = BuildState{};
        if (r && !IsGone(r))
            Collision(r, true), Placed(r);
    }

    DWORD now = GetTickCount();
    FightOff(g_mode || menu::g.buildMode);
    if (g_b.kind != kNone)
    {
        void* r = LookupForm(g_b.refID);
        if (r && Get3D(r) && now - g_b.lastCheck >= 100)
        {
            g_b.lastCheck = now;
            Evaluate(r);
            // hysteresis: the colour changes once two evaluations in a row (200 ms) say so, so a piece on the edge of
            // valid doesn't flicker (10 Dec playtest); Drop evaluates afresh either way
            int want = g_b.valid ? 1 : 2;
            g_b.against = want == g_b.shown ? 0 : g_b.against + 1;
            if (!g_b.shown || g_b.against >= 2)
            {
                g_b.shown = want;
                g_b.against = 0;
            }
            Outline(r, g_b.shown);
        }
        // G still down a second after it picked the piece up: the whole structure (Expand; F4's activate held 1 s)
        if (g_gHold.armed && g_b.kind == kMove)
        {
            if (!::KeyDown('G'))
                g_gHold.armed = false;
            else if (now - g_gHold.downAt >= kExpandHoldMs)
            {
                g_gHold.armed = false;
                Expand();
            }
        }
        if (g_mode && !menu::ConfirmBusy() && !menu::KeysElsewhere())  // (a store or scrap box up or just answered: its keys and clicks are its own)
        {
            if (g_b.kind == kMove && KeyPressed('X'))  // F4's R) SCRAP while moving: the box first, else at once
            {
                if (void* r = LookupForm(g_b.refID))
                    if (!menu::ConfirmAsk(2, r))
                        Scrap(r);
                return;
            }
            const char* k = PlaceKeyPressed();
            if (k && k[0] != 'E')
                g_eHold.armed = false;  // (a click with E held, adjusting: E's release then places no second copy)
            if (k)
            {
                Log("build: %s pressed, holding %08X: %s", k, g_b.refID, g_b.valid ? "placing" : g_b.why.c_str());
                Drop(true);  // refused: "Can't place it: <why>." on the HUD; placed: another in hand (HoldAnother)
            }
            if (KeyPressed(VK_BACK))
                Cancel();
        }
        return;
    }
    if (g_mode && g_hold.active && g_hold.pendingCapture && !menu::KeysElsewhere())
        WatchPlaceKey();  // (the copy after a placing: E pressed before its ref is there)
    command::Frame();  // D3: the command state ends with build mode, the settler, or the build area
    // a loose thing in hand: the keys are its own. (24 Dec: G with a can in hand and a bench behind it took the bench up
    // instead of setting the can down.) The frame it is set down in counts too: that press of G was the can's.
    static bool wasLoose = false;
    const bool looseNow = loose::Holding(), mine = looseNow || wasLoose;
    wasLoose = looseNow;
    if (g_mode && mine)
    {
        if (void* o = g_targetID ? LookupForm(g_targetID) : nullptr)
            Outline(o, 0);
        g_targetID = 0;
        return;
    }
    if (g_mode)
    {
        static DWORD lastAim = 0;
        if (now - lastAim >= 100)
        {
            lastAim = now;
            void* t = ghost::Before(CrosshairPiece(), g_aimEye, g_aimTo);
            if (wirehand::Look(g_aimEye, g_aimTo))  // a hanging wire in front of it: that is what is aimed at
                t = nullptr;
            UInt32 tid = t ? FormID(t) : 0;
            if (tid != g_targetID)
            {
                if (void* o = g_targetID ? LookupForm(g_targetID) : nullptr)
                    Outline(o, 0);
                if (t)
                    Outline(t, 3);  // aimed at: outlined, not filled (F4)
                g_targetID = tid;
            }
            command::Light(true);  // the aimed settler's jobs and bed
        }
        // provisional keys until the menu session binds its own: G move, Z store, X scrap
        void* t = g_targetID ? LookupForm(g_targetID) : nullptr;
        if (menu::ConfirmBusy() || menu::KeysElsewhere())
            return;
        for (int k : {'X', 'Q'})  // D3: X moves an aimed settler to another settlement, Q its supply line
            if (KeyPressed(k) && command::TakeKey(k))
                return;
        if (KeyPressed('G') && t)
        {
            g_targetID = 0;
            if (Grab(t))
                g_gHold.armed = true, g_gHold.downAt = now;
        }
        // F4's confirm box first (ws_menu.inc), else at once; none for a piece Store refuses
        if (KeyPressed('Z') && t && (NeedsRepair(t) || InUse(t) || !menu::ConfirmAsk(1, t)))
            g_targetID = 0, Store(t);
        if (!t && wirehand::g_aimed && KeyPressed('X'))
            wirehand::TakeKey();
        if (KeyPressed('X') && t && (InUse(t) || !menu::ConfirmAsk(2, t)))
            g_targetID = 0, Scrap(t);
        RepairKeys(g_targetID ? t : nullptr);
        ghost::Keys();
    }
}

// A save made with a piece in hand holds that piece as if it stood there (the review, 21 Dec: a new one came back free and
// placed, a moved one where it hung). What is in hand goes into the save's file (<save>.nvws, "held"), and after a load
// it is put back, as Cancel does: a new piece deleted, a stored one stored, a moved one and what it carried where they
// were, and what the move hid shown.
struct WasHeld { char kind; UInt32 ref; float at[4]; };
std::vector<WasHeld> g_wasHeld;
DWORD g_wasHeldAt = 0;
int g_heldBack = 0;  // tests
bool WasDue(UInt32 id)
{
    for (const WasHeld& w : g_wasHeld)
        if (w.kind == 'd' && w.ref == id)
            return true;
    return false;
}
void WriteHeld()
{
    std::vector<WasHeld> out = g_wasHeld;  // the last load's, not put back yet: this save holds them as that one did
    const UInt32 id = g_b.refID ? g_b.refID : g_hold.active ? g_hold.refID : 0;
    if (id && (g_b.kind != kNone || g_hold.active))
    {
        const char kind = g_b.kind == kMove ? 'm' : g_b.fromStore ? 's' : 'n';
        out.push_back({kind, id, {g_b.ox, g_b.oy, g_b.oz, g_b.oyaw}});
        for (const Carried& k : g_carry)
            out.push_back({'m', k.id, {k.ox, k.oy, k.oz, k.oyaw}});
        for (UInt32 h : g_carryHidden)
            out.push_back({'h', h, {}});
    }
    else if (g_hold.active && g_hold.pendingCapture)
    {
        // the new piece is in the world, but its ref isn't captured yet (every drop starts the next copy, so a quicksave
        // right after placing one falls here): the ref of its base by the player that wasn't there before the hold
        float* pp = Player() ? RefPos(Player()) : nullptr;
        ForEachDynRef([&](void* r) {
            if (!pp || IsGone(r) || FormID(BaseForm(r)) != g_hold.pendingBaseID ||
                std::find(g_hold.before.begin(), g_hold.before.end(), FormID(r)) != g_hold.before.end())
                return;
            const float dx = RefPos(r)[0] - pp[0], dy = RefPos(r)[1] - pp[1];
            if (dx * dx + dy * dy < 1000.f * 1000.f)  // a piece elsewhere whose 3D never loaded isn't in `before`
                out.push_back({'n', FormID(r), {}});
        });
    }
    // deleted refs still waiting for their free (g_doorsDue) are in the save as disabled ones, which is what a stored
    // piece is: deleted after the load. Their base's low 24 bits go along, so another ref given the id isn't touched
    for (const DueFree& d : g_doorsDue)
        if (void* r = LookupForm(d.id))
            if (BaseForm(r))
                out.push_back({'d', d.id, {(float)(FormID(BaseForm(r)) & 0xFFFFFFu), 0.f, 0.f, 0.f}});
    if (out.empty())
        return;
    auto f = savefile::Begin("held");
    f.Put("NVWorkshop held 1\n");
    for (const WasHeld& w : out)
        f.Put("%c %08X %.3f %.3f %.3f %.4f\n", w.kind, w.ref, w.at[0], w.at[1], w.at[2], w.at[3]);
}
void ReadHeld()
{
    g_wasHeld.clear();
    auto f = savefile::Get("held");
    if (!f)
        return;
    char line[256];
    WasHeld w;
    while (f.Line(line, sizeof line))
        if (sscanf(line, "%c %x %f %f %f %f", &w.kind, &w.ref, &w.at[0], &w.at[1], &w.at[2], &w.at[3]) == 6)
            g_wasHeld.push_back(w);
    g_wasHeldAt = GetTickCount();
}
void PutBackHeld()
{
    // 51j's rule: nothing of the save's is deleted until its cells settle; nor under a hold (WriteHeld keeps the list)
    if (g_wasHeld.empty() || GetTickCount() - g_wasHeldAt < 500 || settle::LoadSettling() || g_hold.active)
        return;
    std::vector<WasHeld> v;
    v.swap(g_wasHeld);
    for (const WasHeld& w : v)
    {
        void* r = w.ref >> 24 == 0xFF ? LookupForm(w.ref) : nullptr;
        if (!r || !IsPieceRefType(FormType(r)) || !BaseForm(r))
            continue;
        if (w.kind == 'd')  // any ref of ours (a moved wire too), by its base
        {
            const UInt32 fl = FormFlags(r);
            if ((fl & kFlagDisabled) && !(fl & kFlagDeleted) && (float)(FormID(BaseForm(r)) & 0xFFFFFFu) == w.at[0])
            {
                Log("build: %08X was deleted and not yet freed when this was saved: deleted", w.ref);
                DeleteRef(r);
            }
            continue;
        }
        if (!IsPiece(r))
            continue;
        ++g_heldBack;
        Log("build: %08X was in hand when this was saved (%c): put back", w.ref, w.kind);
        if (w.kind == 'n')
            DeleteRef(r);
        else if (w.kind == 's')
            RunCmd(r, "Disable");
        else if (w.kind == 'h')
            RunCmd(r, "Enable"), RegisterObstacle(r);
        else if (IsActorRef(r))
            Placed(FreshActor(r, w.at));
        else
            MoveStaticRef(r, w.at[0], w.at[1], w.at[2], w.at[3]), RegisterObstacle(r);
    }
}

void OnMsg(NVSEMessage* msg)
{
    switch (msg->type)
    {
    case kMessage_SaveGame:
        WriteHeld();
        break;
    case kMessage_OnRefSet3D:
        if (msg->data && msg->dataLen >= 4)
            if (void* ref = ((void**)msg->data)[0])
            {
                UInt32 id = FormID(ref);
                if (IsPieceRefType(FormType(ref)) && (id & 0xFF000000u) == 0xFF000000u)
                {
                    std::lock_guard<std::mutex> lk(g_queueLock);
                    g_loaded.push_back(id);
                }
            }
        break;
    case kMessage_PreLoadGame:
    case kMessage_ExitToMainMenu:
    case kMessage_NewGame:
        UnlistAll();
        FightOff(false);
        g_b = BuildState{};
        g_benchID = 0;
        g_under.clear();  // review14 S1: the crate's FF id means nothing in the next save
        g_targetID = 0;
        g_sizesAt = 0;
        g_outline.clear();
        // a hold with pieces on it, and drops waiting: their FF ids are other refs in the next game, and the first Tick
        // would have moved or enabled those (the review, 21 Dec)
        g_carry.clear(), g_carryHidden.clear(), g_holdCarried.clear();
        g_dropQueue.clear(), g_doorsDue.clear(), g_storedAt = 0;
        g_cancelOnCapture = false;
        g_gHold = decltype(g_gHold){};
        g_eHold = EHold{};
        {
            std::lock_guard<std::mutex> lk(g_queueLock);
            g_loaded.clear();
        }
        ReadHeld();
        break;
    }
}

#ifdef NVWS_TESTBUS
// ws_build_* test verbs (PHASE1.md step 3; tools/build_test.py runs them all)
int Micros()  // (whole numbers: Direct3D 9 leaves the x87 at 24 bits)
{
    LARGE_INTEGER t, hz;
    QueryPerformanceFrequency(&hz), QueryPerformanceCounter(&t);
    return (int)(t.QuadPart / std::max(1LL, hz.QuadPart / 1000000) % 1000000000);
}
void PoseArg(const std::vector<std::string>& t, size_t at, void* ref, float pos[3], float* psi)  // [X Y Z YAWDEG]
{
    for (int k = 0; k < 3; ++k)
        pos[k] = t.size() >= at + 4 ? (float)atof(t[at + k].c_str()) : RefPos(ref)[k];
    *psi = t.size() >= at + 4 ? (float)atof(t[at + 3].c_str()) / 57.29578f : RefRot(ref)[2];
}
void OutMet(const char* what, const solid::Met& m)
{
    void* b = m.ref ? BaseForm(m.ref) : nullptr;
    modlab::Out("%s: ref %08X base %08X type %02X layer %d material %d shape %d depth %.2f at %.1f %.1f %.1f normal %.2f %.2f "
                "%.2f is %s", what, m.ref ? FormID(m.ref) : 0u, b ? FormID(b) : 0u, b ? (unsigned)FormType(b) : 0u, m.layer,
                m.material, m.col ? *(int*)(*(char**)m.col + 12) : -1, m.depth, m.at[0], m.at[1], m.at[2], m.normal[0],
                m.normal[1], m.normal[2], hold4::Name(m).c_str());
}
int Verb(const std::vector<std::string>& t, const std::string& line, void* a, DWORD now)
{
    (void)line;
    (void)a;
    (void)now;
    const std::string& c = t[0];
    if (c.compare(0, 9, "ws_build_") != 0 && c != "ws_ray_ref")  // 49h: 49d's verb is here too
        return 0;
    std::string arg = t.size() >= 2 ? t[1] : "";

    if (c == "ws_build_bench")  // find or place the stand-in workbench
    {
        void* b = BenchRef(true);
        void* bb = b ? BaseForm(b) : nullptr;
        // the id stays the line's second word (trade_test, clutter_test split on spaces)
        modlab::Out("ws_build_bench: %08X%s (base %08X, %d old crates migrated)", b ? FormID(b) : 0, b ? "" : " (none)",
                    bb ? FormID(bb) : 0, g_crateMigrated);
        modlab::Value("ws_build_bench", b ? 1.f : 0.f);
        modlab::Value("ws_build_bench_own", bb && FormID(bb) == ModID(kStoreCrate) ? 1.f : 0.f);  // review14 S1
        modlab::Value("ws_build_crate_migrated", (float)g_crateMigrated);
        return 1;
    }
    if (c == "ws_build_give" && t.size() >= 3)  // ws_build_give ITEM|all N: into the workbench
    {
        void* b = BenchRef(true);
        int n = atoi(t[2].c_str());
        LoadCosts();
        if (arg == "all")
            for (auto& it : g_itemName)
                RunCmd(b, "AddItem %08X %d 1", ModID(it.first), n);
        else
            RunCmd(b, "AddItem %08X %d 1", ModID(modlab::Hex(arg)), n);
        modlab::Out("ws_build_give: %s x%d into %08X", arg.c_str(), n, b ? FormID(b) : 0);
        return 1;
    }
    if (c == "ws_build_givebase" && t.size() >= 2)  // ws_build_givebase BASE: GiveComponents into the workbench
    {
        int n = GiveComponents(modlab::Hex(arg), BenchRef(true));
        modlab::Out("ws_build_givebase %s: %d items", arg.c_str(), n);
        modlab::Value("ws_build_given", (float)n);
        return 1;
    }
    if (c == "ws_build_clear")  // tests: drop the hold, delete every placed and stored piece (no components back)
    {
        if (g_b.kind != kNone || g_hold.active)
            Cancel();
        int n = 0;
        ForEachDynRef([&](void* f) {
            if (!IsPiece(f) || (FormFlags(f) & kFlagDeleted))
                return;
            {
                // 52g: what the obstacle manager holds of each piece before it goes (the turret crash: a disabled
                // turret, no obstacle flag, still on the new-reference list)
                void* b = BaseForm(f);
                const ObstacleState os = ObstacleOf(GetNavMeshObstacleManager(), f);
                Log("build: clear %08X (type %02X, base %08X): obstacle flag %d, 3D %d, disabled %d; new-reference list "
                    "%d, map %d, queued %d (52g)", FormID(f), (unsigned)FormType(f), b ? FormID(b) : 0,
                    b && (FormFlags(b) & 0x02000000u) ? 1 : 0, Get3D(f) ? 1 : 0, (FormFlags(f) & kFlagDisabled) ? 1 : 0,
                    os.listed, os.mapped ? 1 : 0, os.queued ? 1 : 0);
            }
            if (!(FormFlags(f) & kFlagDisabled))
                Removed(f);
            DeleteRef(f);
            ++n;
        });
        modlab::Out("ws_build_clear: %d pieces deleted", n);
        return 1;
    }
    // 52i: ws_build_ names, so build::Verb reaches them (it answers only ws_build_* and ws_ray_ref)
    if (c == "ws_build_obs_unlisted")  // 52g: removals UnlistObstacle made; actors RegisterObstacle left out
    {
        modlab::Out("ws_build_obs_unlisted: %d (actors not registered: %d)", g_obsUnlisted, g_obsActorsSkipped);
        modlab::Value("ws_build_obs_unlisted", (float)g_obsUnlisted);
        modlab::Value("ws_build_obs_actors_skipped", (float)g_obsActorsSkipped);
        return 1;
    }
    // 52g: register|skip: actor pieces registered as before (the repro's check of the unlist on its own), or left out
    // (the default)
    if (c == "ws_build_obs_actors" && t.size() >= 2)
    {
        g_obsRegisterActors = t[1] == "register";
        modlab::Out("ws_build_obs_actors: %s", g_obsRegisterActors ? "registered (as before 52g)" : "not registered");
        return 1;
    }
    if (c == "ws_build_empty")
    {
        void* b = BenchRef(true);
        RunCmd(b, "RemoveAllItems");
        modlab::Out("ws_build_empty: %08X", b ? FormID(b) : 0);
        return 1;
    }
    if (c == "ws_build_count" && t.size() >= 2)  // ws_build_count ITEM [REF]: in the workbench, or in that container
    {
        int n = ItemCount(t.size() >= 3 ? ResolveRefToken(t[2]) : BenchRef(false), modlab::Hex(t[1]));
        modlab::Out("ws_build_count %s: %d", t[1].c_str(), n);
        modlab::Value("ws_build_count", (float)n);
        return 1;
    }
    if (c == "ws_build_cost" && t.size() >= 2)  // ws_build_cost BASE: its cost and whether the workbench has it
    {
        UInt32 base = modlab::Hex(arg);
        const Items* ci = CostOf(base);
        std::string s = Shortfall(base, menu::Here());
        modlab::Out("ws_build_cost %08X: %s; %s", base, ci ? ItemsText(*ci).c_str() : "no table",
                    s.empty() ? "affordable" : ("short: " + s).c_str());
        modlab::Value("ws_build_afford", s.empty() ? 1.f : 0.f);
        modlab::Value("ws_build_costitems", ci ? (float)ci->size() : -1.f);
        return 1;
    }
    if (c == "ws_build_place" && t.size() >= 2)
    {
        bool ok = BeginPlace(modlab::Hex(t.size() >= 2 ? t[1] : arg), t.size() >= 3 && t[2] == "new");
        modlab::Out("ws_build_place %s: %s", arg.c_str(), ok ? "holding" : "refused");
        return 1;
    }
    if (c == "ws_build_drop")
    {
        g_dropped = 0;
        bool ok = Drop(t.size() >= 2 && t[1] == "repeat");
        modlab::Out("ws_build_drop: %s", ok ? "placed" : "refused");
        modlab::Out("ws_build_dropref: %08X", ok ? g_dropped : 0u);  // a turret's differs from the held one
        modlab::Value("ws_build_dropped", ok ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_build_dropref")  // the last drop's ref as it is now: one whose id NV Destruction knows as broken is made again a frame later
    {
        modlab::Out("ws_build_dropref: %08X", g_dropped);
        return 1;
    }
    if (c == "ws_build_cancel")
    {
        Cancel();
        modlab::Out("ws_build_cancel: done");
        return 1;
    }
    if (c == "ws_build_expand")  // the held move becomes the whole structure's (G held 1 s): group, held, carried
    {
        const bool ok = Expand();
        modlab::Out("ws_build_expand: %s, group %d, holding %08X, carrying %u, disabled %u", ok ? "expanded" : "refused",
                    g_expandGroup, g_expandHeld, (unsigned)g_carry.size(), (unsigned)g_carryHidden.size());
        modlab::Value("ws_build_expand_group", ok ? (float)g_expandGroup : 0.f);
        modlab::Value("ws_build_expand_carry", (float)g_carry.size());
        return 1;
    }
    if (c == "ws_build_grab" || c == "ws_build_store" || c == "ws_build_scrap")  // [REF|crosshair]
    {
        void* r = RefArg(arg);
        UInt32 id = r ? FormID(r) : 0;
        bool ok = c == "ws_build_grab" ? Grab(r) : c == "ws_build_store" ? Store(r) : Scrap(r);
        modlab::Out("%s: %08X %s", c.c_str(), id, ok ? "ok" : "refused");
        modlab::Value("ws_build_ok", ok ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_build_look" && t.size() >= 3)  // ws_build_look X Y [Z]: turn the player so the hold's look ray meets
    {                                            // (X, Y, Z), Z = the ground there (the held piece skipped)
        void* p = Player();
        float* pp = RefPos(p);
        float x = (float)atof(t[1].c_str()), y = (float)atof(t[2].c_str()), z = pp[2];
        if (t.size() >= 4)
            z = (float)atof(t[3].c_str());
        else
            GroundAtSkip(p, x, y, pp[2], &z, g_hold.active && g_hold.refID ? LookupForm(g_hold.refID) : nullptr);
        float eye[3];
        EyePos(p, eye);
        float dx = x - eye[0], dy = y - eye[1], dz = z - eye[2];
        float yaw = atan2f(dx, dy) * 57.29578f, pitch = atan2f(-dz, sqrtf(dx * dx + dy * dy)) * 57.29578f;
        if (yaw < 0.f)
            yaw += 360.f;
        RunCmd(p, "SetAngle Z %.3f", yaw);
        RunCmd(p, "SetAngle X %.3f", pitch);
        modlab::Out("ws_build_look: %.1f %.1f %.1f: yaw %.2f pitch %.2f", x, y, z, yaw, pitch);
        return 1;
    }
    if (c == "ws_build_sits")  // the ways the snapped piece in hand can sit on its point: yaw, and 1 where nothing of New Vegas's is in the way
    {
        void* r = g_hold.refID ? LookupForm(g_hold.refID) : nullptr;
        std::string all;
        for (const auto& sit : r && g_hold.snapTarget ? SnapYaws(r, g_hold.snapKeep) : std::vector<std::pair<float, int>>())
        {
            char b[48];
            snprintf(b, sizeof b, " %.0f:%d%s", sit.first, SitsThere(r, g_hold.snapKeep, sit), sit.second == g_hold.snapKeep.a ? "*" : "");
            all += b;
        }
        modlab::Out("ws_build_sits:%s", all.c_str());
        return 1;
    }
    if (c == "ws_build_holdyaw" && t.size() >= 2)  // ws_build_holdyaw DEG: the held piece's free yaw (Q and C turn it)
    {
        g_hold.yawDeg = fmodf((float)atof(t[1].c_str()) + 360.f, 360.f);
        modlab::Out("ws_build_holdyaw: %.1f", g_hold.yawDeg);
        return 1;
    }
    if (c == "ws_build_target")
    {
        void* r = CrosshairPiece();
        modlab::Out("ws_build_target: %08X (look ray hit %.1f %.1f %.1f)", r ? FormID(r) : 0, g_aimHit[0], g_aimHit[1],
                    g_aimHit[2]);
        modlab::Value("ws_build_hastarget", r ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_build_landslope" && t.size() >= 3)  // ws_build_landslope X Y: the ground's slope there (and its top
    {                                                   // z), under the held piece's footprint (its yaw) or a 96 x 96 square
        float pos[3] = {(float)atof(t[1].c_str()), (float)atof(t[2].c_str()), RefPos(Player())[2]};
        if (!TopZ(pos[0], pos[1], pos[2], &pos[2]))
        {
            modlab::Out("ws_build_landslope: no ground at %.1f %.1f", pos[0], pos[1]);
            modlab::Value("ws_build_landslope", -1.f);
            return 1;
        }
        Box2 b = {pos[0], pos[1], {1, 0}, {0, 1}, 0.f, 0.f, 0.f, 0.f};
        void* r = g_hold.active && g_hold.refID ? LookupForm(g_hold.refID) : nullptr;
        if (r)
            MakeBox(r, pos, g_hold.lastYaw / 57.29578f, 0.f, b);
        float sl = GroundSlope(b, pos[2], r, 300.f, 450.f);
        modlab::Out("ws_build_landslope: %.1f %.1f (ground z %.1f): %.1f degrees", pos[0], pos[1], pos[2], sl);
        modlab::Value("ws_build_landslope", sl);
        modlab::Value("ws_build_landz", pos[2]);
        return 1;
    }
    // 49d: ws_ray_ref X Y [Z0]: one ray straight down from Z0 (default: the top hit there, as ws_build_landslope reads
    // the ground, plus 500), 4000 long, nothing skipped but the player: the hit's z, the collidable and its layer, the
    // ref RefFromCollidable gives for it and that ref's base. Started under a canopy (the landing's z plus 64, as 42d's
    // goto casts) it reads the ground a roof hides from the top (the builder's round on a12c7d8fdd1: Poseidon's player
    // stood on the forecourt at 4258.3, ws_build_landslope read the canopy at 4606.3).
    if (c == "ws_ray_ref" && t.size() >= 3)
    {
        const float x = (float)atof(t[1].c_str()), y = (float)atof(t[2].c_str());
        float z0 = 0.f;
        if (t.size() >= 4)
            z0 = (float)atof(t[3].c_str());
        else if (TopZ(x, y, RefPos(Player())[2], &z0))
            z0 += 500.f;
        else
        {
            modlab::Out("ws_ray_ref: %.1f %.1f: no ground from the top for the default start (give Z0)", x, y);
            modlab::Value("ws_ray_ref_hit", 0.f);
            return 1;
        }
        float from[3] = {x, y, z0}, to[3] = {x, y, z0 - 4000.f}, hit[3] = {};
        if (t.size() >= 5)  // ws_ray_ref X Y Z0 Z1: from Z0 to Z1 (up too)
            to[2] = (float)atof(t[4].c_str());
        if (t.size() >= 7)  // ws_ray_ref X Y Z0 Z1 X1 Y1: to there, any way (collision_test.py's rays through the pieces)
            to[0] = (float)atof(t[5].c_str()), to[1] = (float)atof(t[6].c_str());
        int layer = -1;
        void* col = nullptr;
        if (!Raycast(Player(), from, to, hit, &layer, &col) || !std::isfinite(hit[2]))
        {
            modlab::Out("ws_ray_ref: %.1f %.1f from %.1f: nothing within 4000", x, y, z0);
            modlab::Value("ws_ray_ref_hit", 0.f);
            return 1;
        }
        void* r = col ? clutter::RefFromCollidable(col) : nullptr;
        void* base = r ? BaseForm(r) : nullptr;
        modlab::Out("ws_ray_ref: %.1f %.1f from %.1f: hit z %.1f, collidable %p layer %d, ref %08X base %08X", x, y, z0,
                    hit[2], col, layer, r ? FormID(r) : 0u, base ? FormID(base) : 0u);
        modlab::Value("ws_ray_ref_hit", 1.f);
        if (t.size() >= 7)
            modlab::Out("ws_ray_ref_at %.1f", std::hypot(hit[0] - from[0], hit[1] - from[1], hit[2] - from[2]));
        modlab::Value("ws_ray_ref_z", hit[2]);
        modlab::Value("ws_ray_ref_ref", r ? (float)FormID(r) : 0.f);  // as ws_lastref: the line has the exact ids
        modlab::Value("ws_ray_ref_base", base ? (float)FormID(base) : 0.f);
        return 1;
    }
    // ws_build_solid REF [X Y Z YAWDEG]: a ref's own shapes at a pose (default: where it stands) against the world: each
    // body met, how deep, its layer, material, ref and base; the time it took
    if (c == "ws_build_solid" && t.size() >= 2)
    {
        void *r = LookupForm(modlab::Hex(arg)), *w = solid::World(Player());
        if (!r || !w)
            return modlab::Out("ws_build_solid: no ref or no world"), 1;
        float pos[3], psi;
        PoseArg(t, 2, r, pos, &psi);
        const std::vector<solid::Part> parts = solid::PartsOf(r);
        const int t0 = Micros();
        std::vector<solid::Met> all;
        for (const solid::Part& p : parts)
        {
            const solid::Xf at = solid::Mul(solid::Pose(pos, psi), p.at);
            solid::Met m;
            for (const solid::Body& b : solid::Near(w, p.shape, at, solid::kStill, [&](const solid::Body& b) { return b.ref != r; }))
                if (solid::Meets(w, p.shape, at, 0.f, b, &m))
                    all.push_back(m);
        }
        const int took = Micros() - t0;
        for (const solid::Part& p : parts)
            modlab::Out("ws_build_solid part: type %d layer %d at %.2f %.2f %.2f", *(int*)((char*)p.shape + 12), p.layer,
                        p.at.t[0] * solid::kUnit, p.at.t[1] * solid::kUnit, p.at.t[2] * solid::kUnit);
        for (const solid::Met& m : all)
            OutMet("ws_build_solid met", m);
        modlab::Out("ws_build_solid: %08X %d parts, %d bodies met, %d us", FormID(r), (int)parts.size(), (int)all.size(), took);
        modlab::Value("ws_build_solid", (float)all.size());
        return 1;
    }
    // ws_build_inway REF|all [X Y Z YAWDEG]: what a piece (each standing piece) stands on and cuts into at a pose
    // (default: its own), as Evaluate asks it of a held one
    if (c == "ws_build_inway" && t.size() >= 2)
    {
        std::vector<void*> refs;
        if (arg != "all")
            refs.push_back(LookupForm(modlab::Hex(arg)));
        else
            ForEachPlaced([&](void* f) {
                if (Get3D(f) && ParentCell(f))
                    refs.push_back(f);
            });
        int refused = 0;
        for (void* r : refs)
        {
            if (!r || !Get3D(r))
                return modlab::Out("ws_build_inway: no ref or no 3D"), 1;
            float pos[3], psi;
            PoseArg(t, 2, r, pos, &psi);
            const int t0 = Micros();
            const hold4::GroundInfo g = hold4::Ground(r, pos, psi);
            const int t1 = Micros();
            const float own = pos[2] + BaseZ(r);
            solid::Met by;
            // (a standing piece's hold isn't known: one that may sink and is under its ground was put into it)
            const bool in = g.hit && own < g.z && g.z - own <= SinkLimitOf(r);
            const SnapProps* sp = SnapPropsOf(r);
            std::vector<UInt32> hungOn;
            if (sp && sp->clamp > 0.f && g.ceilRef)
                hungOn.push_back(FormID(g.ceilRef));
            const std::string why = hold4::InTheWay(r, pos, psi, in ? g.z : own, false, hungOn, &by);
            refused += !why.empty();
            if (arg == "all" && why.empty())
                continue;
            modlab::Out("ws_build_inway: %08X base %08X at %.1f %.1f %.1f yaw %.1f: ground %d z %.2f (%.2f over) layer %d ref "
                        "%08X rays %d ceil %d %.1f crosses %d why '%s' %d + %d us", FormID(r), FormID(BaseForm(r)), pos[0],
                        pos[1], pos[2], psi * 57.29578f, g.hit, g.z, own - g.z, g.layer, g.ref ? FormID(g.ref) : 0u, g.rays,
                        g.ceil, g.ceilZ, g.crosses, why.c_str(), t1 - t0, Micros() - t1);
            if (!why.empty())
                OutMet("ws_build_inway by", by);
        }
        modlab::Out("ws_build_inway: %d asked, %d refused", (int)refs.size(), refused);
        modlab::Value("ws_build_inway", (float)refused);
        return 1;
    }
    // ws_build_near R TEXT: New Vegas's own refs with a solid body within R of the player, TEXT in the model's path ("*": all)
    if (c == "ws_build_near" && t.size() >= 3)
    {
        const float r = (float)atof(arg.c_str());
        solid::BoxShape box;
        for (int k = 0; k < 4; ++k)
            box.half[k] = r * solid::kHk;
        std::map<void*, int> refs;
        for (const solid::Body& b : solid::Near(solid::World(Player()), &box, solid::Pose(RefPos(Player()), 0.f), solid::kStill,
                                                [](const solid::Body& b) { return b.ref && !IsPiece(b.ref); }))
            refs[b.ref] = b.layer;
        for (const auto& kv : refs)
        {
            void* base = BaseForm(kv.first);
            const char* m = IsActorRef(kv.first) ? nullptr : menu::ModelPath(base);
            std::string s = m ? m : "";
            std::transform(s.begin(), s.end(), s.begin(), ::tolower);
            if (t[2] != "*" && s.find(t[2]) == std::string::npos)
                continue;
            const char* n = (const char*)Get3D(kv.first);
            const float *p = RefPos(kv.first), *wb = n ? *(const float* const*)(n + 0x20) : nullptr;  // NiAVObject's bound
            modlab::Out("ws_build_near: %08X base %08X type %02X layer %d at %.1f %.1f %.1f yaw %.1f bound %.1f %.1f %.1f r %.1f %s",
                        FormID(kv.first), FormID(base), (unsigned)FormType(base), kv.second, p[0], p[1], p[2],
                        RefRot(kv.first)[2] * 57.29578f, wb ? wb[0] : 0.f, wb ? wb[1] : 0.f, wb ? wb[2] : 0.f,
                        wb ? wb[3] : 0.f, s.c_str());
        }
        return 1;
    }
    // ws_build_snaptaken: each standing piece with a point of its within 8 of another's, asked if that snap would be made now,
    // looked at from its own height (a roof over it isn't what it stands on)
    if (c == "ws_build_snaptaken")
    {
        std::vector<void*> refs;
        ForEachPlaced([&](void* f) {
            if (Get3D(f) && ParentCell(f) && SnapOf(f) && BoundsOf(f))
                refs.push_back(f);
        });
        auto joined = [](void* a, void* b) {
            for (const SnapPt& p : *SnapOf(a))
                for (const SnapPt& q : *SnapOf(b))
                {
                    float wa[3], wb[3];
                    SnapWorld(RefPos(a), RefRot(a)[2], p, wa), SnapWorld(RefPos(b), RefRot(b)[2], q, wb);
                    if (SnapMatch(q.name, p.name) && std::hypot(wa[0] - wb[0], wa[1] - wb[1], wa[2] - wb[2]) <= 8.f)
                        return true;
                }
            return false;
        };
        int asked = 0, taken = 0;
        for (void* r : refs)
            for (void* o : refs)
            {
                if (o == r || std::hypot(RefPos(r)[0] - RefPos(o)[0], RefPos(r)[1] - RefPos(o)[1]) > 900.f || !joined(r, o))
                    continue;
                solid::Met by;
                ++asked;
                const std::vector<float>& bb = *BoundsOf(r);
                const float from = RefPos(r)[2] + BaseZ(r) + std::min(bb[5] - bb[2], 128.f);
                const int is = hold4::SnapPlace(r, o, RefPos(r), RefRot(r)[2], &by, &from);
                if (!is)
                    continue;
                ++taken;
                modlab::Out("ws_build_snaptaken: %08X base %08X at %.1f %.1f %.1f yaw %.1f onto %08X base %08X%s", FormID(r), FormID(BaseForm(r)),
                            RefPos(r)[0], RefPos(r)[1], RefPos(r)[2], RefRot(r)[2] * 57.29578f, FormID(o), FormID(BaseForm(o)),
                            is == 2 ? ": under the ground" : "");
                if (is == 1)
                    OutMet("ws_build_snaptaken by", by);
            }
        modlab::Out("ws_build_snaptaken: %d asked, %d taken", asked, taken);
        return 1;
    }
    if (c == "ws_build_worldoverlap" && t.size() >= 2)  // ws_build_worldoverlap 0|1: [Build] bWorldOverlap
    {
        hold4::g_overlapOn = atoi(arg.c_str()) != 0;
        return modlab::Value("ws_build_worldoverlap", (float)hold4::g_overlapOn), 1;
    }
    // ws_build_solidbox X Y Z HX HY HZ DOWN [YAWDEG]: a box cast straight down through the world: the first body it meets
    if (c == "ws_build_solidbox" && t.size() >= 8)
    {
        void* w = solid::World(Player());
        if (!w)
            return modlab::Out("ws_build_solidbox: no world"), 1;
        float v[8] = {};
        for (size_t k = 0; k < 8 && k + 1 < t.size(); ++k)
            v[k] = (float)atof(t[k + 1].c_str());
        solid::BoxShape box;
        for (int k = 0; k < 3; ++k)
            box.half[k] = v[3 + k] * solid::kHk;
        box.half[3] = std::min(box.half[0], std::min(box.half[1], box.half[2]));
        const float way[3] = {0.f, 0.f, -v[6]};
        const solid::Xf at = solid::Pose(v, v[7] / 57.29578f);
        solid::Met m;
        const int t0 = Micros();
        const std::vector<solid::Body> bodies = solid::Near(w, &box, at, way, [](const solid::Body& b) {
            return hold4::In(b.layer, hold4::kStandOn); });
        const bool hit = solid::Cast(w, &box, at, way, bodies, [](const solid::Met&) { return true; }, &m);
        const int took = Micros() - t0;
        modlab::Out("ws_build_solidbox: hit %d fraction %.5f bottom %.2f of %d bodies, %d us", hit ? 1 : 0, m.depth,
                    v[2] - v[5] - v[6] * m.depth, (int)bodies.size(), took);
        if (hit)
            OutMet("ws_build_solidbox met", m);
        modlab::Value("ws_build_solidbox_z", hit ? m.at[2] : -1e9f);
        return 1;
    }
    if (c == "ws_build_steepest" && t.size() >= 4)  // ws_build_steepest RMIN RMAX MAXDEG [NTH [CX CY]]: the NTH steepest
    {                                                // ground round (CX, CY) or the player (96 x 96 footprints, every 32
        float* ppl = RefPos(Player());               // units, 10 degrees), at most MAXDEG, spots 150 units apart
        float pp[3] = {ppl[0], ppl[1], ppl[2]};
        if (t.size() >= 7)
            pp[0] = (float)atof(t[5].c_str()), pp[1] = (float)atof(t[6].c_str());
        float r0 = (float)atof(t[1].c_str()), r1 = (float)atof(t[2].c_str()), mx = (float)atof(t[3].c_str());
        int nth = t.size() >= 5 ? atoi(t[4].c_str()) : 0;
        struct Spot
        {
            float s, x, y, z;  // slope, where, ground z
        };
        std::vector<Spot> all;
        for (float r = r0; r <= r1; r += 32.f)
            for (int a = 0; a < 36; ++a)
            {
                float x = pp[0] + r * sinf(a * 0.1745329f), y = pp[1] + r * cosf(a * 0.1745329f), z = 0.f;
                if (!TopZ(x, y, pp[2], &z))
                    continue;
                Box2 b = {x, y, {1, 0}, {0, 1}, 0.f, 0.f, 0.f, 0.f};
                float sl = GroundSlope(b, z, nullptr);
                if (sl >= 0.f && sl <= mx)
                    all.push_back(Spot{sl, x, y, z});
            }
        std::sort(all.begin(), all.end(), [](const Spot& a, const Spot& b) { return a.s > b.s; });
        std::vector<Spot> picked;
        for (auto& c : all)
        {
            bool taken = false;
            for (auto& q : picked)
                taken = taken || (c.x - q.x) * (c.x - q.x) + (c.y - q.y) * (c.y - q.y) < 150.f * 150.f;
            if (!taken)
                picked.push_back(c);
        }
        if (nth < (int)picked.size())
        {
            auto& c = picked[nth];
            modlab::Out("ws_build_steepest: #%d of %u: %.1f %.1f z %.1f: %.1f degrees", nth, (unsigned)picked.size(), c.x, c.y, c.z, c.s);
            modlab::Value("ws_build_steepest", c.s);
            modlab::Value("ws_build_steepx", c.x);
            modlab::Value("ws_build_steepy", c.y);
        }
        else
        {
            modlab::Out("ws_build_steepest: no spot #%d (%u)", nth, (unsigned)picked.size());
            modlab::Value("ws_build_steepest", -1.f);
        }
        return 1;
    }
    if (c == "ws_build_formtype" && t.size() >= 2)  // BASE: the base form's type (containers_test.py)
    {
        void* f = LookupForm(modlab::Hex(t[1]));
        modlab::Out("ws_build_formtype %s: type %02X", t[1].c_str(), f ? FormType(f) : 0);
        return 1;
    }
    if (c == "ws_build_slot")  // NVWorkshop.esp's load slot (the files' FE)
    {
        modlab::Out("ws_build_slot: %02X", EspSlot());
        modlab::Value("ws_build_slot", (float)EspSlot());
        return 1;
    }
    if (c == "ws_build_slopelimit")  // ws_build_slopelimit [DEG|-1]: override the kinds' limits (tests); prints them
    {
        if (t.size() >= 2)
            g_slopeOverride = (float)atof(t[1].c_str());
        modlab::Out("ws_build_slopelimit: override %.0f (foundations %.0f, the rest %.0f)", g_slopeOverride,
                    kSlopeFoundation, kSlopeDefault);
        modlab::Value("ws_build_slopelimit", g_b.baseID ? SlopeLimit(g_b.baseID) : kSlopeDefault);
        return 1;
    }
    if (c == "ws_build_holdfree")  // ws_build_holdfree X Y | off: the hold's free pose pinned (snap_hold_test)
    {
        g_holdFree.on = t.size() >= 3;
        if (g_holdFree.on)
            g_holdFree.x = (float)atof(t[1].c_str()), g_holdFree.y = (float)atof(t[2].c_str());
        modlab::Out("ws_build_holdfree: %s %.1f %.1f", g_holdFree.on ? "on" : "off", g_holdFree.x, g_holdFree.y);
        return 1;
    }
    if (c == "ws_build_pms" && t.size() >= 3)  // ws_build_pms REF SHADER [off]: an effect shader on a ref, or off (tests:
    {                                         // outline_frames.py compares New Vegas's shaders for F4's outline)
        void* r = RefArg(t[1]);
        const UInt32 sh = ModID((UInt32)strtoul(t[2].c_str(), nullptr, 16));  // FE......: NVWorkshop.esp's own
        const bool off = t.size() >= 4 && t[3] == "off";
        if (r)
            RunCmd(r, off ? "sms %08X" : "pms %08X", sh);
        modlab::Out("ws_build_pms: %s %08X on %s", off ? "off" : "on", sh, r ? t[1].c_str() : "no ref");
        return 1;
    }
    if (c == "ws_build_stackof" && t.size() >= 2)  // ws_build_stackof REF: what it stands on and what stands on it
    {
        void* r = RefArg(t[1]);
        if (!r)
        {
            modlab::Out("ws_build_stackof: no ref %s", t[1].c_str());
            return 1;
        }
        void* on = StackParentOf(r);
        std::string ups;
        for (void* f : StackedOn(r, true))
        {
            char b[16];
            snprintf(b, sizeof b, " %08X", FormID(f));
            ups += b;
        }
        void* settled = SettledOn(r);
        modlab::Out("ws_build_stackof %08X: on %08X settled %08X carries%s; drops queued %u; carrying %u; radius %.1f",
                    FormID(r), on ? FormID(on) : 0, settled ? FormID(settled) : 0, ups.empty() ? " none" : ups.c_str(),
                    (unsigned)g_dropQueue.size(), (unsigned)g_carry.size(), RestrictedRadius(r));
        return 1;
    }
    if (c == "ws_build_state")
    {
        void* r = g_b.refID ? LookupForm(g_b.refID) : nullptr;
        auto it = r ? g_outline.find(FormID(r)) : g_outline.end();
        // 42c: the held piece's bottom (as Evaluate's) and its snap.txt z bounds at the end (the guard post's origin
        // stands 27.5 over its ground; the tests' patterns stop at `limit`)
        // 42d (review42 N2): both: `ground` is the ground the hold stood it on (Evaluate's `bottom`), `bottom` the
        // piece's own (its origin plus its bounds' z); the same while zOffset is 0, as it is today
        // 21 Dec: the ground the hold found, the piece's base (P-WS-Origin, else its bounds' bottom)
        const std::vector<float>* bb = r ? BoundsOf(r) : nullptr;
        char tail[160] = "";
        if (bb)
            snprintf(tail, sizeof tail, " ground %.1f, bottom %.1f (bounds z %.1f to %.1f)",
                     g_hold.groundOk ? g_hold.groundZ : g_hold.lastZ + BaseZ(r), g_hold.lastZ + BaseZ(r), (*bb)[2], (*bb)[5]);
        modlab::Out("ws_build_state: kind %d ref %08X base %08X store %d valid %d afford %d outline %d why '%s' at %.1f %.1f %.1f yaw %.1f slope %.1f limit %.0f%s snap %08X pair %d %d from %d gap %.1f free %.1f %.1f %.1f yaw %.1f",
                    (int)g_b.kind, g_b.refID, g_b.baseID, (int)g_b.fromStore, (int)g_b.valid, (int)g_b.affordable,
                    it == g_outline.end() ? 0 : ShownState(it->second), g_b.why.c_str(), g_hold.lastX, g_hold.lastY, g_hold.lastZ,
                    g_hold.lastYaw, g_slope, g_b.baseID ? SlopeLimit(g_b.baseID) : 0.f, tail, g_hold.snapTarget,
                    g_hold.snapKeep.a, g_hold.snapKeep.b, (int)g_hold.snapFrom, g_hold.snapGap, g_hold.freeX, g_hold.freeY,
                    g_hold.freeZ, g_hold.yawDeg);
        modlab::Value("ws_build_slope", g_slope);
        modlab::Value("ws_build_snapclicks", (float)g_snapClicks);
        return 1;
    }
    if (c == "ws_build_foot")  // tests: the held piece's bottom and the highest land under its footprint (FootLandMax)
    {
        void* r = g_b.refID ? LookupForm(g_b.refID) : nullptr;
        const std::vector<float>* bb = r ? BoundsOf(r) : nullptr;
        float land = 0.f;
        const bool ok = bb && FootLandMax(r, g_hold.lastX, g_hold.lastY, g_hold.lastYaw / 57.29578f, &land);
        const float bottom = bb ? g_hold.lastZ + BaseZ(r) : 0.f;
        modlab::Out("ws_build_foot: %s bottom %.1f land %.1f (%+.1f over it) snapped %d",
                    ok ? "ok" : "none", bottom, land, bottom - land, (int)(g_hold.snapTarget != 0));
        if (ok)
            modlab::Value("ws_build_foot", bottom - land);
        return 1;
    }
    if (c == "ws_build_latefree" && t.size() >= 2)
    {
        WatchQueue();
        modlab::Out("ws_build_latefree: %d queued moves, %d of them on an id that was no ref any more; %d refs freed late",
                    g_queueMoves, g_queueLost, g_freedLate);
        g_lateOff = t[1] == "0";
        g_queueMoves = g_queueLost = g_freedLate = 0;
        return 1;
    }
    if (c == "ws_build_list")  // placed, stored, registered as obstacles
    {
        int placed = 0, obs = 0, missing = 0, persist = 0, storedPersist = 0;
        ForEachDynRef([&](void* f) {
            if ((FormFlags(f) & kFlagDisabled) && !(FormFlags(f) & kFlagDeleted) && IsPiece(f) && RefPersists(f))
                ++storedPersist;
        });
        ForEachPlaced([&](void* f) {
            ++placed;
            if (RefPersists(f))
                ++persist;
            if (IsObstacle(f))
                ++obs;
            else if (++missing <= 5)
                modlab::Out("ws_build_list: %08X not an obstacle (3d %p)", FormID(f), Get3D(f));
        });
        int stored = CountStored();
        modlab::Out("ws_build_list: %d placed (%d obstacles, %d not), %d stored; obstacle adds %d (on load %d), removes %d",
                    placed, obs, missing, stored, g_obsAdds, g_obsOnLoad, g_obsRemoves);
        modlab::Value("ws_build_placed", (float)placed);
        modlab::Value("ws_build_obsok", (float)obs);
        modlab::Value("ws_build_obsmissing", (float)missing);
        modlab::Value("ws_build_stored", (float)stored);
        modlab::Out("ws_build_list: persistent %d of %d placed, %d of %d stored", persist, placed, storedPersist, stored);
        modlab::Value("ws_build_persist", (float)persist);
        modlab::Value("ws_build_storedpersist", (float)storedPersist);
        return 1;
    }
    if (c == "ws_build_size")  // ws_build_size [DRAWS TRIS | reset]: the current settlement's size (and set the limits)
    {
        if (t.size() >= 3)
            g_maxDraws = (float)atof(t[1].c_str()), g_maxTris = (float)atof(t[2].c_str());
        else if (arg == "reset")
            g_maxDraws = kMaxDraws, g_maxTris = kMaxTris;
        g_sizesAt = 0;
        int st = settle::Current();
        Size z = SizeOf(st);
        modlab::Out("ws_build_size: settlement %d: %s", st, SizeLine(st).c_str());
        modlab::Value("ws_build_size_draws", (float)z.draws);
        modlab::Value("ws_build_size_tris", (float)z.tris);
        modlab::Value("ws_build_size_pct", z.Frac() * 100.f);
        if (g_b.kind != kNone)
        {
            float pos[3] = {g_hold.lastX, g_hold.lastY, g_hold.lastZ};
            Size p = SizeOfBase(g_b.baseID);
            modlab::Out("ws_build_size: held %08X (%d draws, %.0f triangles) in settlement %d: '%s'", g_b.refID, p.draws,
                        p.tris, settle::At(pos), SizeRefusal(pos).c_str());
            modlab::Value("ws_build_size_heldat", (float)settle::At(pos));
        }
        return 1;
    }
    if (c == "ws_build_keydown")  // ws_build_keydown VK: is it down in the game's input this frame (hex VK)
    {
        int vk = (int)strtol(arg.c_str(), nullptr, 16);
        modlab::Value("ws_build_keydown", KeyDown(vk) ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_build_dihook")  // probe: xNVSE's DIHookControl (data interface 7, singleton 1) around DIK code ARG
    {
        struct DataIf { UInt32 version; void* (*GetSingleton)(UInt32); };
        DataIf* di = g_nvse && g_nvse->QueryInterface ? (DataIf*)g_nvse->QueryInterface(7) : nullptr;
        unsigned char* h = di && di->GetSingleton ? (unsigned char*)di->GetSingleton(1) : nullptr;
        int k = atoi(arg.c_str());
        modlab::Out("ws_build_dihook: if %p version %u ctl %p", (void*)di, di ? di->version : 0, (void*)h);
        if (h)
        {
            char line[256];
            int n = 0;
            for (int j = 0; j < 8; ++j)
                n += snprintf(line + n, sizeof line - n, "%02X ", h[j]);
            modlab::Out("ws_build_dihook: head %s", line);
            for (int base = 0; base <= 4; base += 4)
            {
                n = 0;
                for (int j = 0; j < 7; ++j)
                    n += snprintf(line + n, sizeof line - n, "%u", h[base + 7 * k + j]);
                modlab::Out("ws_build_dihook: base %d key %d: %s", base, k, line);
            }
        }
        return 1;
    }
    if (c == "ws_build_holdtrace")  // ws_build_holdtrace N: record the hold's next N frames (ws_build_holddump)
    {
        g_holdTrace.clear();
        g_holdTraceWant = (size_t)atoi(arg.c_str());
        modlab::Out("ws_build_holdtrace: %u frames", (unsigned)g_holdTraceWant);
        return 1;
    }
    if (c == "ws_build_holddump")  // the trace: one line per frame, and the largest frame-to-frame z step
    {
        float worst = 0.f, worstXY = 0.f, worstYaw = 0.f;
        int groundMiss = 0, snapChanges = 0, snappedFrames = 0;
        for (size_t i = 0; i < g_holdTrace.size(); ++i)
        {
            const HoldFrame& f = g_holdTrace[i];
            Log("holdtrace %u %lu aim %d %.1f ground %d %.1f snap %d out %.1f yaw %.1f layers %d %d first %.1f foot %.1f "
                "path %d at %.1f %.1f to %08X pair %d %d from %d gap %.1f", (unsigned)i, (unsigned long)f.t, f.aimHit,
                f.aimZ, f.groundHit, f.groundZ, f.snapped, f.outZ, f.yaw, f.aimLayer, f.groundLayer, f.firstZ, f.footZ,
                (int)f.path, f.outX, f.outY, f.snapRef, f.snapA, f.snapB, f.snapFrom, f.snapGap);
            if (i)
            {
                const HoldFrame& g = g_holdTrace[i - 1];
                worst = std::max(worst, fabsf(f.outZ - g.outZ));
                worstXY = std::max(worstXY, sqrtf((f.outX - g.outX) * (f.outX - g.outX) + (f.outY - g.outY) * (f.outY - g.outY)));
                worstYaw = std::max(worstYaw, fabsf(remainderf(f.yaw - g.yaw, 360.f)));
                snapChanges += f.snapRef != g.snapRef || f.snapA != g.snapA || f.snapB != g.snapB;
            }
            groundMiss += !f.groundHit;
            snappedFrames += f.snapped;
        }
        modlab::Out("ws_build_holddump: %u frames, largest z step %.2f, ground missed %d, snapped %d, snap changes %d, "
                    "largest xy step %.2f, largest turn %.1f", (unsigned)g_holdTrace.size(), worst, groundMiss,
                    snappedFrames, snapChanges, worstXY, worstYaw);
        modlab::Value("ws_build_snapchanges", (float)snapChanges);
        modlab::Value("ws_build_snappedframes", (float)snappedFrames);
        modlab::Value("ws_build_xystep", worstXY);
        modlab::Value("ws_build_holdframes", (float)g_holdTrace.size());
        modlab::Value("ws_build_holdstep", worst);
        modlab::Value("ws_build_holdmiss", (float)groundMiss);
        return 1;
    }
    if (c == "ws_build_eye")  // the aim's eye, the camera, the view's half width and height, the pieces put back after a load
    {
        void* p = Player();
        const float *pp = RefPos(p), *cam = (const float*)(WorldCamera() + 0x8C);
        float th = 0.f, tv = 0.f;
        ViewTangents(&th, &tv);
        modlab::Out("ws_build_eyex %.2f ws_build_eyey %.2f ws_build_eyez %.2f", g_eyeOff[0], g_eyeOff[1], g_eyeOff[2]);
        modlab::Out("ws_build_camx %.2f ws_build_camy %.2f ws_build_camz %.2f", cam[0] - pp[0], cam[1] - pp[1], cam[2] - pp[2]);
        modlab::Out("ws_build_tanh %.4f ws_build_tanv %.4f ws_build_heldback %d", th, tv, g_heldBack);
        return 1;
    }
    if (c == "ws_build_raise")  // ws_build_raise Z: the hold's piece Z units over the ground (tests: floating)
    {
        g_hold.zOffset = (float)atof(arg.c_str());
        g_hold.heightSet = arg != "off";
        modlab::Out("ws_build_raise: %.1f", g_hold.zOffset);
        return 1;
    }
    if (c == "ws_build_holdat" && t.size() >= 3)  // ws_build_holdat X Y: HoldAt; with nothing in hand, for the next piece
    {
        g_holdAtNext.x = (float)atof(t[1].c_str()), g_holdAtNext.y = (float)atof(t[2].c_str());
        g_holdAtNext.on = !g_hold.active || g_hold.pendingCapture || !g_hold.refID;
        const int ok = g_holdAtNext.on ? 2 : HoldAt(g_holdAtNext.x, g_holdAtNext.y);
        modlab::Out("ws_build_holdat: %s", ok == 2 ? "for the next piece in hand" : ok ? "ok"
                    : "not held Fallout 4's way (a wall or ceiling piece, a pinned pose)");
        modlab::Value("ws_build_holdat", (float)ok);
        return 1;
    }
    if (c == "ws_build_holdmode")  // ws_build_holdmode [0|1]: 1 Fallout 4's hold (the default), 0 at the crosshair's hit
    {
        if (!arg.empty())
            g_holdF4 = arg != "0";
        modlab::Value("ws_build_holdmode", g_holdF4 ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_build_surface")  // ws_build_surface [REF|held] [X Y Z]: its water/soil kind and what the point has there
    {
        void* r = RefArg(t.size() >= 2 ? t[1] : "held");
        float q[3] = {g_hold.lastX, g_hold.lastY, g_hold.lastZ}, w = 0.f;
        for (size_t i = 2; i < t.size() && i < 5; ++i)
            q[i - 2] = (float)atof(t[i].c_str());
        const int site = settle::At(q);
        const bool wet = surface::WaterHeight(q, &w);
        const int m = surface::MaterialUnder(q, r);
        modlab::Out("ws_build_surface: kind %d at %.1f %.1f %.1f material %d water %d %.1f site %d why '%s'",
                    r ? surface::KindOf(r) : -1, q[0], q[1], q[2], m, (int)wet, w, site,
                    r ? surface::Refusal(r, q).c_str() : "");
        modlab::Value("ws_build_material", (float)m);
        modlab::Value("ws_build_water", wet ? w : -1.0e9f);
        return 1;
    }
    if (c == "ws_build_sink")  // ws_build_sink [REF|held]: how deep it goes by the look and by hand; the held one's now
    {
        void* r = RefArg(arg.empty() ? "held" : arg);
        modlab::Out("ws_build_sink: look %.1f hand %.1f base %.1f; held: limit %.1f sunk %.1f height %d %.1f snapped %.1f "
                    "lift %.1f ground %d %.1f",
                    SinkDepthOf(r), SinkLimitOf(r), BaseZ(r), g_hold.sinkLimit, g_hold.sunk, (int)g_hold.heightSet,
                    g_hold.zOffset, g_hold.snapDrop, g_hold.lift, (int)g_hold.groundOk, g_hold.groundZ);
        modlab::Value("ws_build_sunk", g_hold.sunk);
        modlab::Value("ws_build_sinklimit", SinkLimitOf(r));
        return 1;
    }
    if (c == "ws_build_bodies" && t.size() >= 2)  // ws_build_bodies REF: its bodies' filter words (the held turret's)
    {
        void* r = RefArg(t[1]);
        std::string o;
        int n = 0, off = 0;
        auto body = [&](const char* what, char* wo) {
            char* hkp = wo ? *(char**)(wo + 8) : nullptr;
            char b[64];
            snprintf(b, sizeof b, " %s %08X/%08X", what, (UInt32)hkp, hkp ? *(UInt32*)(hkp + 0x2C) : 0);
            o += b;
            n += hkp != nullptr, off += hkp && (*(UInt32*)(hkp + 0x2C) & 0x4000u);
        };
        if (void* root = r ? Get3D(r) : nullptr)
            WalkNiTree((char*)root, 0, [&](char* node) {
                if (char* col = *(char**)(node + 0x1C))
                    body("body", *(char**)(col + 0x10));
            });
        if (r && IsActorRef(r))
            if (char* cc = (char*)((void*(__thiscall*)(void*))0x009306d0)(r))
                body("proxy", *(char**)(cc + 0x594));
        modlab::Out("ws_build_bodies %s: %d bodies, %d off:%s", t[1].c_str(), n, off, o.substr(0, 900).c_str());
        modlab::Value("ws_build_bodies", (float)n);
        modlab::Value("ws_build_bodiesoff", (float)off);
        return 1;
    }
    if (c == "ws_build_obs" && t.size() >= 2)  // ws_build_obs REF: in the obstacle map?
    {
        void* r = ResolveRefToken(arg);
        bool in = IsObstacle(r);
        modlab::Out("ws_build_obs %08X: %s", r ? FormID(r) : 0, in ? "obstacle" : "not an obstacle");
        modlab::Value("ws_build_isobs", in ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_build_flags" && t.size() >= 2)  // ws_build_flags REF: form flags, 3D, enabled
    {
        void* r = ResolveRefToken(arg);
        if (r)
            modlab::Out("ws_build_flags %08X: flags %08X 3d %p piece %d at %.1f %.1f %.1f yaw %.1f tilt %.1f %.1f", FormID(r),
                        FormFlags(r), Get3D(r), (int)IsPiece(r), RefPos(r)[0], RefPos(r)[1], RefPos(r)[2],
                        RefRot(r)[2] * 57.29578f, RefRot(r)[0] * 57.29578f, RefRot(r)[1] * 57.29578f);
        modlab::Value("ws_build_gone", r && !IsGone(r) ? 0.f : 1.f);
        return 1;
    }
    if (c == "ws_build_persist")  // tests: run the persistence sweep now
    {
        int n = PersistSweep();
        modlab::Out("ws_build_persist: %d", n);
        modlab::Value("ws_build_persist", (float)n);
        return 1;
    }
    if (c == "ws_build_baserefs" && t.size() >= 2)  // ws_build_baserefs BASE: its refs in the world (enabled, not deleted)
    {
        const UInt32 want = modlab::Hex(arg);
        int n = 0;
        std::string ids;
        ForEachDynRef([&](void* f) {
            void* b = BaseForm(f);
            char id[12];
            if (b && FormID(b) == want && !(FormFlags(f) & (kFlagDisabled | kFlagDeleted)) && ++n <= 40)
                snprintf(id, sizeof id, " %08X", (unsigned)FormID(f)), ids += id;
        });
        modlab::Out("ws_build_baserefs refs:%s", ids.c_str());
        modlab::Out("ws_build_baserefs %08X: %d; repeats %d, short %d, late put-backs %d, holding %d", want, n, g_repeats,
                    g_repeatShort, g_cancelLate, (int)g_hold.active);
        modlab::Value("ws_build_baserefs", (float)n);
        modlab::Value("ws_build_holding", g_hold.active ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_build_mode")
    {
        SetMode(arg != "0");
        modlab::Out("ws_build_mode: %d", (int)g_mode);
        return 1;
    }
    if (c == "ws_build_outline" && t.size() >= 3)  // ws_build_outline REF 0|1|2
    {
        void* r = ResolveRefToken(arg);
        Outline(r, atoi(t[2].c_str()));
        modlab::Out("ws_build_outline %08X: %s", r ? FormID(r) : 0, t[2].c_str());
        return 1;
    }
    // Snap batch test (snap_test.py): pieces put straight at a pose, no hold, no cost. ws_build_put BASE X Y Z YAW makes
    // a new ref there; ws_build_move REF X Y Z YAW sets the pose again (a new ref's first angle is lost: it has no 3D on
    // its first frame); ws_build_fit REF X Y Z YAW snaps REF from the free pose as the hold does (FindSnap) and
    // moves it to the snapped pose.
    if (c == "ws_build_put" && t.size() >= 6)
    {
        UInt32 baseID = modlab::Hex(arg);
        void* p = Player();
        void* found = nullptr;
        if (p && LookupForm(baseID))
        {
            std::vector<UInt32> before;
            ForEachDynRef([&](void* f) {
                if (BaseForm(f) && FormID(BaseForm(f)) == baseID)
                    before.push_back(FormID(f));
            });
            const float at[3] = {(float)atof(t[2].c_str()), (float)atof(t[3].c_str()), (float)atof(t[4].c_str())};
            placer::PlaceAtMe(baseID, at, (float)atof(t[5].c_str()) / 57.29578f);
            ForEachDynRef([&](void* f) {
                if (!found && BaseForm(f) && FormID(BaseForm(f)) == baseID && !IsGone(f) &&
                    std::find(before.begin(), before.end(), FormID(f)) == before.end())
                    found = f;
            });
        }
        if (found)
            MoveStaticRef(found, (float)atof(t[2].c_str()), (float)atof(t[3].c_str()), (float)atof(t[4].c_str()),
                          (float)atof(t[5].c_str()));
        modlab::Out("ws_build_put %08X: %08X", baseID, found ? FormID(found) : 0);
        modlab::Value("ws_build_put", found ? (float)(FormID(found) & 0xFFFFFFu) : 0.f);
        return 1;
    }
    // tests: ws_build_queuemove FORM Z puts a SetPos Z of FORM (any form, also one that is no reference) in the game's queue
    if (c == "ws_build_queuemove" && t.size() >= 3)
    {
        void* f = LookupForm(modlab::Hex(arg));
        if (f)
        {
            g_movedAt[FormID(f)] = g_frame;
            ((void(__cdecl*)(void*, UInt32, void*, int, double))0x0087A8B0)(*(void**)0x011DF1A8, 0x1007, f, 'Z', atof(t[2].c_str()));
        }
        modlab::Out("ws_build_queuemove %08X", f ? FormID(f) : 0);
        return 1;
    }
    if (c == "ws_build_move" && t.size() >= 6)
    {
        void* r = ResolveRefToken(arg);
        if (r)
            MoveStaticRef(r, (float)atof(t[2].c_str()), (float)atof(t[3].c_str()), (float)atof(t[4].c_str()),
                          (float)atof(t[5].c_str()));
        modlab::Out("ws_build_move %08X", r ? FormID(r) : 0);
        return 1;
    }
    if (c == "ws_build_fit" && t.size() >= 6)
    {
        void* r = ResolveRefToken(arg);
        float x = (float)atof(t[2].c_str()), y = (float)atof(t[3].c_str()), z = (float)atof(t[4].c_str());
        float yaw = (float)atof(t[5].c_str());
        float sx = x, sy = y, sz = z, syaw = yaw, d = 0.f;
        UInt32 to = r ? FindSnap(r, x, y, z, yaw, &sx, &sy, &sz, &syaw, &d) : 0;
        if (to)
            MoveStaticRef(r, sx, sy, sz, syaw);
        modlab::Out("ws_build_fit %08X: to %08X at %.3f %.3f %.3f yaw %.3f (%.1f from the free spot)", r ? FormID(r) : 0,
                    to, sx, sy, sz, syaw, to ? d : 0.f);
        modlab::Value("ws_build_fit", (float)(to & 0xFFFFFFu));
        return 1;
    }
    return 0;
}

bool Value(void* a, const std::string& prop, float& v)
{
    (void)a;
    if (prop == "ws_build_valid")
        v = g_b.valid ? 1.f : 0.f;
    else if (prop == "ws_build_afford")
        v = g_b.affordable ? 1.f : 0.f;
    else if (prop == "ws_build_kind")
        v = (float)g_b.kind;
    else if (prop == "ws_build_outline")
    {
        auto it = g_b.refID ? g_outline.find(g_b.refID) : g_outline.end();
        v = it == g_outline.end() ? 0.f : (float)ShownState(it->second);
    }
    else if (prop == "ws_build_storedfree")
        v = g_b.fromStore ? 1.f : 0.f;
    else
        return false;
    return true;
}
#endif
}  // namespace build
