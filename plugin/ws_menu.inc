// ws_menu.inc: the settlements' workbenches and the build menu, Fallout 4's item bar drawn over the HUD.
//
// Included into nvworkshop.cpp's anonymous namespace (one translation unit), after the engine helpers, snapping and
// placement hold. One feature per file: this feature's code, state, verbs (prefix ws_) and values are in here.
//
// - Each settlement has a workbench (NVWS_Workbench). Activating it goes through TESObjectREFR::Activate (0x00573170),
//   which this file hooks: for our refs and the player it opens build mode instead.
// - Build mode is the walking bar (Walk: browse and place) or free build mode (WorldTick: G move, Z store, X scrap, R,
//   T wire). The world is never paused. E brings the bar up, Tab closes it, Tab again leaves.
// - The pieces: Data\NVWorkshop\menu.tsv (tools/menu_tsv.py: F4's own menus and pages). Without it there is no menu,
//   and a message says so (BarUp).
// - The bar's selected piece is in hand as the preview; E places it, and another stays in hand, as F4's.
// The build module's (ws_build.inc, included after this file): components, costs and the workbench's stock.
namespace build
{
void BlockPlaceKey();
void QueuePlaceKey();
int StoredHere(UInt32 baseID);  // stored pieces of this base in the open settlement
typedef std::vector<std::pair<UInt32, int>> Items;
const Items* CostOf(UInt32 baseID);
Items ScrapOf(UInt32 baseID);  // what scrapping a built one gives back
std::string ItemsText(const Items& items);
std::string Shortfall(UInt32 baseID, int site);  // "" = it can be paid for there (ws_stock.inc)
void* BenchRef(bool create);
void* BenchRef(int site, bool create);  // site's storage crate (BENCHES.md D8)
int ItemCount(void* cont, UInt32 itemID);
std::string ItemName(UInt32 id);
void SetMode(bool on);   // build mode's keys and highlight (G move, Z store, X scrap; power's T wire)
bool KeyPressed(int vk);  // edge: down now, up last frame
extern bool g_mode;       // build mode's keys are on
void Msg(const char* fmt, ...);
void DeleteRef(void* ref);  // Disable and MarkForDelete, the persistent flag (0x400) dropped first
void Cancel();              // the held piece put back: a new one into the workbench, a moved one where it was
void PlaceBeforeTab();      // E let go in the frame Tab goes down: its piece placed first
UInt32 HeldRef();           // build's held piece (0: none), defined in ws_menuinfo.inc (after ws_build.inc)
bool Store(void* ref);      // a placed piece into the workbench (ws_build.inc)
bool HeldCanPlace();        // the held piece can go where it is and is paid for (ws_menuinfo.inc)
extern UInt32 g_targetID;   // the placed piece under the crosshair (ws_build.inc)
// Fallout 4's build mode sounds (UIWorkshop*: 0x140bede90, 0x140befe80, 0x140207b10, 0x14020cda0), each with one of New
// Vegas's own interface sounds that does the same job. APPROX(cue): ours to choose, none is taken from Fallout 4
const char *const kCueEnter = "UIPipBoyAccessUp", *const kCueLeave = "UIPipBoyAccessDown", *const kCueStep = "UIPipBoyScroll",
                 *const kCueRow = "UIMenuPrevNext", *const kCuePick = "UIItemGenericUp", *const kCuePlace = "UIItemGenericDown",
                 *const kCueNo = "UIMenuCancel", *const kCueStore = "UIItemTakeAll", *const kCueScrap = "UIRepairWeapon",
                 *const kCueWire = "UIMenuOK";
void Cue(const char* sound);
bool Scrap(void* ref);      // a placed piece scrapped, its components into the workbench
int HeldKind();             // its kind: 0 none, 1 new (or stored), 2 a placed piece being moved (ws_menuinfo.inc)
UInt32 TargetRef();         // the placed piece under the crosshair in free build mode, nothing held (ws_menuinfo.inc)
}  // namespace build
namespace stock
{
int Have(UInt32 item, int site);  // how many can be paid with at a settlement, junk included
std::string Shortfall(const build::Items& cost, int site);
bool Take(const build::Items& cost, int site);
bool Free();  // god mode pays nothing
}  // namespace stock
namespace loose  // ws_loose.inc: a loose thing in build mode
{
UInt32 Target();
std::string Title();
std::string Hint();
std::string Name(void* r);
std::string YieldText(void* r);
bool Scrap(void* r);
}  // namespace loose

// ws_menuinfo.inc (after settlers and power): the bar's texts
namespace search
{
bool Press();
std::string Hint();  // ws_search.inc: T on the walking bar, while the held piece can't be paid
}
namespace menuinfo
{
std::string PieceHeader(UInt32 pieceBase);
std::string PieceLine(UInt32 pieceBase);
void FreeHud(const std::string& line);  // free build mode's keys on the HUD, every frame; "" takes them down
std::string HudText();                  // the HUD's corner message now (tests)
std::string HudOrLine();                // that, or free build mode's line when the corner is empty (tests)
int RepairState(void* ref);             // 0 not damaged, 1 repair affordable, 2 not (ws_daily's damage and quote)
int WireKind(void* ref);                // 0 no wires, 1 takes power (input), 2 makes it (output), 3 a conduit or switch
extern std::string g_freeWant;
extern int g_freeHudDraw;
std::string HoldHudLine();              // free build mode's line while a piece is held or a wire started; "" if not
extern std::string g_freeHud;
// the stat bar (F4's layout): PEOPLE, FOOD, WATER, POWER, DEFENSE, BEDS, HAPPINESS, SIZE
extern const char* const kStatNames[8];
struct StatLine
{
    std::string value[7];  // the first seven's values ("3", "2!" for a shortage, "-" for happiness without settlers)
    float size = 0.f;      // SIZE: the settlement's share of its budget (0-1)
    int trend = 0;         // happiness rising (> 0) or falling (< 0)
};
StatLine Stats();
}  // namespace menuinfo

namespace menu
{
const UInt32 kBenchBase = 0x00075005;   // FalloutNV.esm WorkBench (ACTI, "Workbench"): the bench before 12, and buildable
// NVWS_Workbench (settlers_esp.py WORKBENCH, ACTI 0xF2E2): a settlement's workbench, a copy of WorkBench with its script
// . Its own base, so a WorkBench the player builds (costs.txt N0202) is never taken for one
// (BENCHES.md D2; F4's settlement benches are never player-built).
const UInt32 kOwnBench = 0xFE00F2E2;
const UInt8 kFormTypeActivator = 0x15;  // TESObjectACTI (CONT is 0x1B, ws_build.inc)
int OpenSite();  // the site build mode is working for (below)
const float kRanch[2] = {-6816.f, -85920.f};  // the Wolfhorn Ranch map marker (0010C6C8)
// Wolfhorn's workbench spot: flat ground east of the farmhouse, between the house and the marker (checked in the lab).
// clutter.txt's wolfhorn @bench is the same; this one is for a game without clutter.txt (BENCHES.md D1).
float g_benchSpot[3] = {-6930.f, -85990.f, 0.f};  // x, y, yaw (deg)


struct Entry
{
    std::string menu, page, sub, label, needs;
    std::vector<UInt32> pieces;  // the plugin's form IDs, low 24 bits (manifest fid)
};
std::vector<Entry> g_entries;
bool g_loaded = false;
std::string g_source;  // which file the tree came from
int g_slot = -1;       // NVWorkshop.esp's load slot (-1: not found yet)

// F4's order of the top menu
const char* kMenuOrder[] = {"Structures", "Furniture", "Decorations", "Power", "Defense", "Resources", "Stores", "Crafting"};

struct State
{
    bool buildMode = false;
    bool wantShow = false;     // the walking bar goes up as soon as no message box or Pip-Boy is over the world
    bool placing = false;      // a pick started a hold; the menu comes back when it ends
    bool reopen = true;        // free build mode after a hold ends (ws_menu_reopen 0: leave build mode instead)
    bool full = false;         // the player was told the settlement is full (F4Stats)
    int openSite = -1;         // the settlement whose workbench opened build mode (-1: none; OpenSite() then: here)
    DWORD nextBenchCheck = 0;
    nvws::benches::ScanGate scan;  // ScanBenches after a miss: only when a bench may have appeared (23, R3)
    int leftBySite = 0;        // build mode left by leaving the open bench's settlement (review16 N3; ws_menu_benches)
    bool autoBench = true;     // place a settlement's workbench when the player is there and there is none (off: the
                               // tests' ws_menu_bench del; also lets build::BenchRef place its stand-in crate)
    UInt32 lastPickBase = 0;
    int hookOpens = 0;         // build mode opened by the game activating the bench (the E key), not ws_menu_activate
    bool testActivate = false; // inside ws_menu_activate
    bool world = false;        // free build mode: build mode with no menu up (F4's world view): G/Z/X/T/R, E menu, Tab leave
    DWORD worldAt = 0;
    int worldEnters = 0;       // tests
    int lastEntry = -1;        // the last pick (g_entries index): Return in free build mode places another (F4 keeps it)
    bool pipOff = false;       // the Pip-Boy is disabled (Tab leaves free build mode instead of opening it)
    int tabPutBacks = 0;       // Tab with a piece held in free build mode: put back (tests)
    int autoMoveStops = 0;     // Q's Auto-Move undone while a piece was held (tests)
} g;

// ---------------------------------------------------------------------------------------------------
// The tree

std::vector<std::string> SplitTab(const std::string& s)
{
    std::vector<std::string> out;
    size_t a = 0;
    for (;;)
    {
        size_t b = s.find('\t', a);
        out.push_back(s.substr(a, b == std::string::npos ? std::string::npos : b - a));
        if (b == std::string::npos)
            break;
        a = b + 1;
    }
    return out;
}

bool ReadLines(const std::string& path, std::vector<std::string>& lines)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f)
        return false;
    char buf[4096];
    while (fgets(buf, sizeof buf, f))
    {
        std::string l(buf);
        while (!l.empty() && (l.back() == '\n' || l.back() == '\r'))
            l.pop_back();
        lines.push_back(l);
    }
    fclose(f);
    return true;
}

void Load()
{
    if (g_loaded)
        return;
    g_loaded = true;
    g_entries.clear();
    std::vector<std::string> lines;
    // menu.tsv: menu page sub label pieces needs description (a header line first)
    std::string path = g_dir + "Data\\NVWorkshop\\menu.tsv";
    if (ReadLines(path, lines) && lines.size() > 1)
    {
        std::vector<std::string> cols = SplitTab(lines[0]);
        auto col = [&](const char* n) { return (int)(std::find(cols.begin(), cols.end(), n) - cols.begin()); };
        int cm = col("menu"), cp = col("page"), cs = col("sub"), cl = col("label"), cx = col("pieces"), cn = col("needs");
        for (size_t i = 1; i < lines.size(); ++i)
        {
            std::vector<std::string> v = SplitTab(lines[i]);
            if ((int)v.size() <= std::max(std::max(cm, cp), std::max(cl, cx)))
                continue;
            Entry e;
            e.menu = v[cm];
            e.page = v[cp];
            e.sub = cs < (int)v.size() ? v[cs] : "";
            e.label = v[cl];
            e.needs = cn < (int)v.size() ? v[cn] : "";
            size_t a = 0;
            const std::string& ps = v[cx];
            while (a < ps.size())
            {
                size_t b = ps.find(',', a);
                std::string one = ps.substr(a, b == std::string::npos ? std::string::npos : b - a);
                if (!one.empty())
                    e.pieces.push_back((UInt32)strtoul(one.c_str(), nullptr, 16) & 0xFFFFFFu);
                if (b == std::string::npos)
                    break;
                a = b + 1;
            }
            if (!e.menu.empty() && !e.pieces.empty())
                g_entries.push_back(e);
        }
        g_source = "menu.tsv";
    }
    Log("menu: %u entries from %s", (unsigned)g_entries.size(), g_source.empty() ? "nothing" : g_source.c_str());
}

// The model path of a base form, null for one without a model: the game's own cast from TESForm to TESModel (as in 0x0047c070), then
// its BSString's text. (Until 25 Dec +0x34 was read of every base: right for a static, but a creature has its flags there, so a piece
// held against a brahmin read address 2, and the game died where New Vegas Anti Crash wasn't there to catch it.)
const char* ModelPath(void* base)
{
    if (!base)
        return nullptr;
    void* model = ((void*(__cdecl*)(void*, int, void*, void*, int))0x00EC43FB)(base, 0, (void*)0x01183028, (void*)0x011831E8, 0);
    return model ? *(const char**)((char*)model + 4) : nullptr;
}

// NVWorkshop.esp's load slot, the game's way: the slot whose form 0x800 is one of our converted statics (model under
// nvws\). New Vegas orders plugins by file date, so the slot differs between installs (0D in the lab).
int Slot()
{
    if (g_slot >= 0)
        return g_slot;
    for (int i = 1; i < 0xFF; ++i)
    {
        void* f = LookupForm(((UInt32)i << 24) | 0x800u);
        if (!f || FormType(f) != kFormType_Static)
            continue;
        const char* m = ModelPath(f);
        if (m && _strnicmp(m, "nvws\\", 5) == 0)
        {
            g_slot = i;
            Log("menu: NVWorkshop.esp is slot %02X (form %08X model %s)", i, FormID(f), m);
            break;
        }
    }
    return g_slot;
}

UInt32 FullID(UInt32 low) { return Slot() >= 0 ? ((UInt32)Slot() << 24) | (low & 0xFFFFFFu) : 0; }

typedef bool(__cdecl* ShowButtonDialogFn)(const char* text, const char* icon, const char* title, void (*cb)(),
                                          int firstResult, int context, float opacity, float width, ...);

bool MessageBoxOpen() { return ((bool(__cdecl*)(UInt32))0x00702450)(1001); }

// ---------------------------------------------------------------------------------------------------
// Placement (as ws_hold: a new ref of the base form, captured by UpdatePlacementHold and held at the crosshair)

void StartPlacement(UInt32 baseID)
{
    void* p = Player();
    if (!p || !LookupForm(baseID))
    {
        Log("menu: can't place %08X (no player or no such form)", baseID);
        return;
    }
    g_hold = HoldState{};
    g_hold.active = true;
    g_hold.pendingCapture = true;
    g_hold.pendingBaseID = baseID;
    HoldBefore(baseID);  // the refs of the base already there (24)
    g_hold.lastTick = GetTickCount();
    float* pos = RefPos(p);
    float yaw = RefRot(p)[2];
    float x = pos[0] + sinf(yaw) * g_hold.dist, y = pos[1] + cosf(yaw) * g_hold.dist, z = pos[2];
    GroundAt(p, x, y, pos[2], &z);
    const float at[3] = {x, y, z};
    placer::PlaceAtMe(baseID, at, yaw);
    g.lastPickBase = baseID;
    Log("menu: placing %08X (hold started)", baseID);
}

// ---------------------------------------------------------------------------------------------------
// The workbench

bool Usable(void* r)
{
    if (!r)
        return false;
    UInt32 flags = *(UInt32*)((char*)r + 0x08);
    return !(flags & 0x20) && !(flags & 0x800);  // not deleted, not disabled
}

// ---- A workbench per settlement (BENCHES.md; F4: one hand-placed bench per workshop, ws 615-618)
// - Each settlement's bench stands at its clutter.txt @bench spot (settle::Settlement::bench; Wolfhorn's g_benchSpot
//   without the table), placed by Tick the first time the player is in its area, claimed or not: F4's bench is there
//   before the claim, and claiming is done at it (D1, D4).
// - Its base is NVWS_Workbench (D2). With an NVWorkshop.esp from before 12 the base stays WorkBench (logged once), and
//   a WorkBench within 1,500 units of a spot is that site's, as before.
// - An old save's bench (a WorkBench this file placed, within 64 units of its spot) counts as the site's bench until
//   AdoptOldBench swaps it for an NVWS_Workbench at the same place, when its cell is loaded (review15 S4).
// - Benches persist from the moment they are placed (SetRefPersists; PersistSweep too: review15 S2).
// - The position a bench was just placed at is kept until the next load and BenchPos returns it: the crate under it is looked
//   up from there (review15 S3; moves were the console's then, and showed a frame later).
struct Bench
{
    UInt32 id = 0;
    bool old = false;   // a WorkBench from before 12, not swapped yet
    bool hasAt = false;  // at: where it was just placed (until a load)
    float at[3] = {0.f, 0.f, 0.f};
};
std::vector<Bench> g_benches;                       // by settlement index (cleared at a load)
std::map<int, std::array<float, 3>> g_spotOverride;  // ws_menu_bench here (tests): a site's spot moved for the session

int NSites() { return std::max<int>((int)settle::All().size(), 1); }  // 1: no table, Wolfhorn alone as site 0
int WolfSite()
{
    int w = settle::Find("wolfhorn");
    return w >= 0 ? w : 0;
}
// the settlement the player is in, else Wolfhorn (APPROX(no-area), as wsdaily::HereSite)
int Here()
{
    int c = settle::Current();
    return c >= 0 && c < NSites() ? c : WolfSite();
}
// the site build mode is working for: the one whose bench opened it, else here
int OpenSite() { return g.openSite >= 0 && g.openSite < NSites() ? g.openSite : Here(); }
Bench& BenchAt(int site)
{
    if ((int)g_benches.size() < NSites())
        g_benches.resize(NSites());
    static Bench none;
    return site >= 0 && site < (int)g_benches.size() ? g_benches[site] : (none = Bench{});
}
// a site's workbench spot: x, y, yaw (deg)
bool Spot(int site, float out[3])
{
    auto o = g_spotOverride.find(site);
    if (o != g_spotOverride.end())
    {
        out[0] = o->second[0], out[1] = o->second[1], out[2] = o->second[2];
        return true;
    }
    if (const settle::Settlement* st = settle::Get(site))
    {
        if (!st->hasBench)
            return false;
        out[0] = st->bench[0], out[1] = st->bench[1], out[2] = st->bench[2];
        return true;
    }
    if (site != WolfSite())
        return false;
    out[0] = g_benchSpot[0], out[1] = g_benchSpot[1], out[2] = g_benchSpot[2];
    return true;
}

// The settlements' workbench base: NVWS_Workbench, or WorkBench with an NVWorkshop.esp from before 12.
UInt32 OwnBenchBase()
{
    const UInt32 own = ModID(kOwnBench);
    void* f = LookupForm(own);
    if (f && FormType(f) == kFormTypeActivator)
        return own;
    static bool s_told = false;
    if (!s_told)
    {
        s_told = true;
        Log("menu: NVWorkshop.esp has no ACTI 0xF2E2 (tools/settlers_esp.py): the workbenches stay WorkBench refs");
    }
    return kBenchBase;
}

// every settlement's spot, for nvws::benches (has false: a site without one)
std::vector<nvws::benches::SpotXY> Spots()
{
    std::vector<nvws::benches::SpotXY> v(NSites());
    float sp[3];
    for (int k = 0; k < NSites(); ++k)
        if (Spot(k, sp))
            v[k].has = true, v[k].x = sp[0], v[k].y = sp[1];
    return v;
}

// One pass over the placed (FF) refs: every settlement's workbench, by its base and the nearest spot
// (nvws::benches::PickBenches: ours within 7,000 of the nearest spot, so one placed at the anchor counts; an old
// WorkBench only within 64; lanes/port/benches_test.cpp).
void ScanBenches()
{
    nvws::benches::Scanned(g.scan, GetTickCount());
    BenchAt(0);
    std::vector<nvws::benches::BenchCand> refs;
    const UInt32 own = OwnBenchBase();
    refs::Walk(refs::kDyn, [&](void* f) {
        const UInt32 bid = FormID(BaseForm(f));
        if (FormType(f) != kFormType_Reference || (bid != own && bid != kBenchBase))
            return;
        nvws::benches::BenchCand c;
        c.id = FormID(f), c.base = bid, c.x = RefPos(f)[0], c.y = RefPos(f)[1], c.deleted = !Usable(f);
        refs.push_back(c);
    });
    const std::vector<nvws::benches::BenchPick> pk = nvws::benches::PickBenches(refs, Spots(), own, kBenchBase);
    for (int k = 0; k < NSites() && k < (int)pk.size(); ++k)
    {
        Bench& b = BenchAt(k);
        if (pk[k].id != b.id)
            b.hasAt = false;
        b.id = pk[k].id, b.old = pk[k].old;
    }
}

// Settlement site's workbench, or null (none placed yet, or none can be: no spot).
void* WorkbenchOf(int site)
{
    if (site < 0 || site >= NSites())
        return nullptr;
    Bench& b = BenchAt(site);
    if (b.id)
    {
        void* r = RefByID(b.id);  // a reference still (20)
        void* base = r ? BaseForm(r) : nullptr;
        const UInt32 bid = base ? FormID(base) : 0;
        if (Usable(r) && (bid == OwnBenchBase() || (b.old && bid == kBenchBase)))
            return r;
        b = Bench{};
    }
    if (!nvws::benches::ShouldScan(g.scan, GetTickCount()))
        return nullptr;
    ScanBenches();
    return BenchAt(site).id ? LookupForm(BenchAt(site).id) : nullptr;
}
// here's workbench (the menu's own use, the test verbs)
void* WorkbenchRef() { return WorkbenchOf(Here()); }
// where site's workbench is: its placing target until a load (review15 S3), else its position
bool BenchPos(int site, float out[3])
{
    void* r = WorkbenchOf(site);
    if (!r)
        return false;
    const Bench& b = BenchAt(site);
    const float* p = b.hasAt ? b.at : RefPos(r);
    out[0] = p[0], out[1] = p[1], out[2] = p[2];
    return true;
}
// the site whose workbench ref is r (-1: not a settlement's workbench)
int BenchSite(void* r)
{
    if (!r)
        return -1;
    void* base = BaseForm(r);
    const UInt32 bid = base ? FormID(base) : 0;
    if (bid != OwnBenchBase() && bid != kBenchBase)
        return -1;
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int k = 0; k < NSites(); ++k)
            if (BenchAt(k).id == FormID(r))
                return k;
        if (pass == 0)
            ScanBenches();  // activations are rare: look again now
    }
    return -1;
}
// no crate of a site's but its own: within 64 units in x and y of any site's workbench or spot (review15 S4;
// nvws::benches::NearAny)
bool NearAnyBench(float x, float y)
{
    std::vector<nvws::benches::SpotXY> at(NSites());
    float bp[3];
    for (int k = 0; k < NSites(); ++k)
        if (BenchPos(k, bp))
            at[k].has = true, at[k].x = bp[0], at[k].y = bp[1];
    return nvws::benches::NearAny(x, y, at, Spots());
}

// Places site's workbench at (x, y, z, yaw) (PlaceAtMe through the placer: 51m). It is
// found as the ref of its base that wasn't there before (nvws::refs::NewRef, 20), made persistent at once (review15
// S2), moved there, and its target kept for BenchPos.
void* PlaceBenchAt(int site, float x, float y, float z, float yawDeg)
{
    void* p = Player();
    if (!p)
        return nullptr;
    nvws::benches::MayHaveNew(g.scan);  // a miss may scan again (23, R3), placed or not: a scan finds what this missed
    const UInt32 base = OwnBenchBase();
    auto ids = [&]() {  // the base's live refs; the new one is the id that wasn't there before (FF ids are reused: 20)
        std::vector<unsigned> v;
        refs::Walk(refs::kDyn, [&](void* f) {
            if (FormType(f) == kFormType_Reference && FormID(BaseForm(f)) == base && !(*(UInt32*)((char*)f + 0x08) & 0x20))
                v.push_back(FormID(f));
        });
        return v;
    };
    const std::vector<unsigned> before = ids();
    const float at[3] = {x, y, z};
    placer::PlaceAtMe(base, at, yawDeg / 57.29578f);
    const UInt32 id = PickNewRef("menu: workbench", base, before, ids());
    void* r = id ? LookupForm(id) : nullptr;
    if (!r)
    {
        Log("menu: no workbench placed at %.0f %.0f %.0f (PlaceAtMe %08X made no new ref)", x, y, z, base);
        return nullptr;
    }
    ((void(__thiscall*)(void*, bool))0x00565480)(r, true);  // SetRefPersists (build::SetRefPersists)
    MoveStaticRef(r, x, y, z, yawDeg);
    Bench& b = BenchAt(site);
    b.id = id, b.old = false, b.hasAt = true;
    b.at[0] = x, b.at[1] = y, b.at[2] = z;
    const settle::Settlement* st = settle::Get(site);
    Log("menu: workbench %08X placed for %s at %.0f %.0f %.0f", id, st ? st->name.c_str() : "Wolfhorn Ranch", x, y, z);
    return r;
}

// Places site's workbench at its spot, on the ground there. The ray runs from 2,000 above to 4,000 below its start:
// from the player's height, else from the top of the settlement's height band (Wolfhorn without the table: its own
// height; its ground is about 10,320, and placed from Goodsprings the bench sat at the player's 6,363, 4,000 units
// underground). No ground: nothing placed (Tick tries again).
void* PlaceBench(int site)
{
    void* p = Player();
    float sp[3];
    if (!p || !Spot(site, sp))
        return nullptr;
    const settle::Settlement* st = settle::Get(site);
    float x = sp[0], y = sp[1], z = RefPos(p)[2];
    const float* pp = RefPos(p);
    const bool spotLoaded = fabsf(pp[0] - x) < 2000.f && fabsf(pp[1] - y) < 2000.f;  // the player is by the spot
    if (!GroundAt(p, x, y, RefPos(p)[2], &z) && !GroundAt(p, x, y, st ? st->z1 : 10400.f, &z))
    {
        // no ground at the spot with the player by it (its cell loaded): the site's anchor, its map marker (the
        // feeder's ruling 3; Raided Farmstead's spot gets a lab look first). Logged once.
        void* m = st && spotLoaded && st->marker ? LookupForm(st->marker) : nullptr;
        if (m && (GroundAt(p, RefPos(m)[0], RefPos(m)[1], RefPos(m)[2], &z)))
        {
            x = RefPos(m)[0], y = RefPos(m)[1];
            Log("menu: no ground at %s's workbench spot: placed at its map marker %08X", st->name.c_str(), st->marker);
            return PlaceBenchAt(site, x, y, z, sp[2]);
        }
        if (st)
        {
            static std::vector<bool> s_told;  // once per site per session: Tick tries every 2 s
            if ((int)s_told.size() <= site)
                s_told.resize(site + 1, false);
            if (!s_told[site] && (s_told[site] = true))
                Log("menu: no ground at %s's workbench spot %.0f %.0f: not placed yet", st->name.c_str(), x, y);
            return nullptr;
        }
        z = 10320.f;
    }
    return PlaceBenchAt(site, x, y, z, sp[2]);
}

// An old save's WorkBench at site's spot becomes an NVWS_Workbench at the same place and facing, then is deleted. Only
// while its 3D is loaded (the new one gets its cell and ground). The crate under it stays: same x, y (build::BenchRef
// finds it from the target position, review15 S3; 11 migrates an old crate).
bool AdoptOldBench(int site)
{
    Bench& b = BenchAt(site);
    void* o = b.old && b.id ? StoredRefOf(b.id, kBenchBase, "menu: old workbench") : nullptr;  // 52d: still a WorkBench
    if (!o || !Get3D(o) || OwnBenchBase() == kBenchBase)
        return false;
    const float* op = RefPos(o);
    float x = op[0], y = op[1], z = op[2], yaw = RefRot(o)[2] * 57.29578f;
    UInt32 oldID = b.id;
    if (!PlaceBenchAt(site, x, y, z, yaw))
        return false;
    build::DeleteRef(o);
    Log("menu: the old workbench %08X (WorkBench) is now %08X (NVWS_Workbench), at the same place", oldID, BenchAt(site).id);
    // the one-time ownership pass for the crate already under it (a save from 11; A's review15 nit): the swap runs
    // once per save, so this does too. A crate 11 migrates now is made by PlaceUnder, which sets it already.
    if (void* c = build::BenchRef(site, false))
        RunCmd(c, "SetOwnership");
    return true;
}

// The terrain's height at (x, y) (TES::GetLandHeight 0x004572e0, as GroundAt uses it): objects don't count, and it
// needs the cell loaded (the menu branch's, 10 Dec; ws_menu_landz)
bool LandZ(float x, float y, float z, float* out)
{
    void* tes = *(void**)0x011DEA10;
    float pos[3] = {x, y, z};
    return tes && ((bool(__thiscall*)(void*, const float*, float*))0x004572e0)(tes, pos, out);
}

// The menu branch's names for the per-site calls above (merged 10 Dec): its current settlement is the site build mode
// works for (OpenSite: the bench that opened it, else the one the player is in, else Wolfhorn).
int CurrentSettlement() { return OpenSite(); }
void* WorkbenchRef(int site) { return WorkbenchOf(site); }

void Open()
{
    Load();
    g.buildMode = true;
    // pinned to the settlement it opened for (F4's workshop is fixed once open): opened without a bench (ws_menu_open),
    // OpenSite followed the player, so a long move into another settlement measured the build area from that one's
    // bench and never left (edge_test travel, 20 Dec)
    if (g.openSite < 0)
        g.openSite = Here();
    g.wantShow = true;
    g.full = false;
    Log("menu: build mode on");
}

// leaving the build area (WorldLeaveCheck says how)
struct BuildArea
{
    DWORD outsideAt = 0;   // when the player went past it (0: inside)
    DWORD ms = 5000;       // fPlayerOutsideBuildAreaTimerDuration (ws_menu_area SECONDS for the tests)
    float dist = 0.f;      // the player's distance last frame
    int warns = 0, cancels = 0, exits = 0;  // tests
} g_area;

void PreviewEnd(const char* why);
void WalkClose(const char* why);
#ifdef NVWS_TESTBUS
bool g_leaveBar = false;
#endif
void FreeBarOff();  // free build mode's F4 bar down (below)

void Leave()
{
    g_area.outsideAt = 0;
    WalkClose("build mode off");
    PreviewEnd("build mode off");  // LeaveAll closes the menu without the close branch (menu_test 11 Dec: a held lamp)
    FreeBarOff();  // 13 Dec: free mode's bar stayed on screen after Tab ("cannot be tabbed out of"): WorldTick, which takes
                   // it down, stops running once g.world is off
    g.buildMode = false;
    g.openSite = -1;  // review15 M1
    g.wantShow = false;
    g.placing = false;
    if (g.world)
        build::SetMode(false);
    g.world = false;
    if (UInt8* p = (UInt8*)Player())
        p[0x652] = 0;  // Auto-Move, once more: a Q that opened a menu leaves NoAutoMove's flip waiting (kAutoMove)
    menuinfo::FreeHud("");  // the Pip-Boy comes back in WorldTick
    Log("menu: build mode off");
}

// ---------------------------------------------------------------------------------------------------
// Tab is ours in build mode: it never reaches the Pip-Boy (11 Dec)
//
// The game opens the Pip-Boy on the Pip-Boy control's release (control 14: Tab, a pad's B): the player's update
// (0x009673d0) reads the control and sets PlayerCharacter +0xD54 (or, held past a setting, turns the Pip-Boy light on),
// and InterfaceManager::Update opens it from that flag, or from F1-F3. So a Tab that closed our menu opened it whenever
// the release came after the menu was gone. The engine's own guard (Menu::~Menu drops the press if the control is down
// as the last menu goes) misses a release in the same frame. Those reads and both calls of the opener are patched: from
// build mode's start until the control is up and kTabGrace has passed since its end, the game sees no Pip-Boy control.

// ---- The live preview (12 Dec; F4: the highlighted piece stands in the world while the workshop menu is open)
// - The selected piece is held as a preview where the hold puts it (the crosshair, its nearest corner there:
//   from its bounds, no sizes of ours), swapped 150 ms after the selection settles. Never an obstacle (a held piece
//   isn't one), never saved (PersistSweep skips the held piece), never paid for (build pays on the drop). E places it;
//   Tab and browsing on take it away (build::Cancel).
const UInt32 kIdleTimer = 0x011E07C4;  // seconds without movement or look input (the vanity camera's, Tick)
const DWORD kTabGrace = 750;  // ms after build mode: more quick presses of Tab meant for us (a triple tap: 0.45 s)
struct TabGate
{
    bool ours = false;
    bool off = false;  // a test's: as before the gate (ws_menu_tabgate 0)
    DWORD until = 0;
    int opens = 0;   // the game's own openings (tests)
    int stops = 0;   // openings and reads refused (tests)
} g_tab;

// The Pip-Boy: 0 closed, 1-2 opening, 3 open, 4 closing (InterfaceManager + 0x4BC).
int PipState()
{
    char* im = *(char**)0x011d8a80;
    return im ? *(int*)(im + 0x4BC) : 0;
}

bool TabOurs()
{
    if (g_tab.off)
        return g_tab.ours = false;
    if (g.buildMode)
    {
        g_tab.ours = true;
        g_tab.until = GetTickCount() + kTabGrace;
    }
    return g_tab.ours;
}

typedef int(__thiscall* ControlFn)(void* in, int control, int state);  // state 0 down, 1 pressed, 2 released
ControlFn g_controlOrig[4] = {};  // what each patched call called
template <int kSite>
int __fastcall PipControlHook(void* in, void* /*edx*/, int control, int state)
{
    ControlFn orig = g_controlOrig[kSite];
    int r = orig(in, control, state);
    if (!TabOurs())
        return r;
    if (!r && !g.buildMode && (int)(GetTickCount() - g_tab.until) >= 0 && !orig(in, control, 0) && !orig(in, control, 2))
        g_tab.ours = false;  // up, its release read, and build mode over: the game's again
    if (r)
        g_tab.stops++;
    return 0;
}

// Escape (control 28) opens the pause menu over any menu. With a store or scrap box up it is the box's no (ConfirmTick);
// the game took the box down and put the pause menu up (21 Dec, scrap_confirm_test).
bool g_escape = false;
bool ConfirmBusy();
int __fastcall EscapeHook(void* in, void* /*edx*/, int control, int state)
{
    int r = g_controlOrig[3](in, control, state);
    if (!r || !g.buildMode || !ConfirmBusy())
        return r;
    g_escape = true;
    return 0;
}

typedef void(__thiscall* PipOpenFn)(void* im, void* callback, int page);
PipOpenFn g_pipOpenOrig[2] = {};
template <int kSite>
void __fastcall PipOpenHook(void* im, void* /*edx*/, void* callback, int page)
{
    if (TabOurs())
    {
        g_tab.stops++;
        return;
    }
    static int inside = 0;  // (another plugin's change here that calls ours, put behind ours since: patches::Keep)
    if (inside)
        return ((PipOpenFn)0x0070F4E0)(im, callback, page);
    int was = PipState();
    ++inside;
    g_pipOpenOrig[kSite](im, callback, page);
    --inside;
    if (!was && PipState())
        g_tab.opens++;
}

void InstallViewKey();  // ws_viewkey.inc
void ViewKeyReset();
void ViewKeyTick();
void ViewKeyValues();  // tests

void InstallLeaveHooks()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    static const char* const tab = "Tab can open the Pip-Boy as you leave build mode";
    // the player's reads of control 14
    patches::Call(0x00967418, 0x00A24660, (void*)&PipControlHook<0>, (void**)&g_controlOrig[0], tab);
    patches::Call(0x00967455, 0x00A24660, (void*)&PipControlHook<1>, (void**)&g_controlOrig[1], tab);
    patches::Call(0x00967465, 0x00A24660, (void*)&PipControlHook<2>, (void**)&g_controlOrig[2], tab);
    // InterfaceManager::Update: its read of control 28, and its two openings of the Pip-Boy (control 14; F1 to F3)
    patches::Call(0x0070E658, 0x00A24660, (void*)&EscapeHook, (void**)&g_controlOrig[3],
                  "Escape opens the pause menu instead of answering a store or scrap question");
    patches::Call(0x0070E913, 0x0070F4E0, (void*)&PipOpenHook<0>, (void**)&g_pipOpenOrig[0], tab);
    patches::Call(0x0070EA34, 0x0070F4E0, (void*)&PipOpenHook<1>, (void**)&g_pipOpenOrig[1], tab);
    patches::Keep(0x0070E913, (void*)&PipOpenHook<0>, (void**)&g_pipOpenOrig[0]);  // (lStewieAl's Tweaks, bNoPipBoyInCombat)
    patches::Keep(0x0070EA34, (void*)&PipOpenHook<1>, (void**)&g_pipOpenOrig[1]);
    InstallViewKey();
}

// The hook on TESObjectREFR::Activate (0x00573170, thiscall: ref, activator, bool, item, count)
typedef bool(__thiscall* ActivateFn)(void* ref, void* actor, char b, void* item, int count);
ActivateFn g_activateOrig = nullptr;
// another feature's activations, so TESObjectREFR::Activate is hooked once: called for the player's activations of any
// other ref; true = handled (the game's own activation is skipped). ws_trade.inc: a settler's dialog, barter.
bool (*g_activateHook)(void* ref) = nullptr;

bool __fastcall ActivateHook(void* ref, void* /*edx*/, void* actor, char b, void* item, int count)
{
    if (ref && actor && actor == Player() && g.world)
        return true;  // free build mode: E brings the menu back (WorldTick), it doesn't open doors or sit in chairs
    const int site = ref && actor && actor == Player() ? BenchSite(ref) : -1;
    if (site >= 0 && PipState() >= 1 && PipState() <= 3)
    {
        // a menu over an open Pip-Boy: one Tab then closed both, and the game died (11 Dec, a test's bus)
        Log("menu: the workbench with the Pip-Boy up: not opened");
        return true;
    }
    if (site >= 0)
    {
        // F4's OnActivate (ws 353-358): an unowned settlement's bench tries to claim it (CheckOwnership, ws 366-385:
        // settle::TryClaim, no hostiles left), and opens workshop mode only once it is owned. Wolfhorn is the starting
        // settlement (BENCHES.md D6): claimed on the way, hostiles or not.
        if (!settle::Owned(site))
        {
            if (site == WolfSite())
            {
                if (!settle::Hostiles(site))
                    settle::Claim(site);  // and opens even with hostiles about (D6)
            }
            else if (!settle::TryClaim(site))
                return true;  // blocked, as F4's BlockActivation(!OwnedByPlayer) (ws 318)
        }
        if (!g.buildMode && !g_hold.active)
        {
            if (!g.testActivate)
                g.hookOpens++;
            g.openSite = site;
            Open();
        }
        return true;
    }
    if (ref && actor && actor == Player() && g_activateHook && g_activateHook(ref))
        return true;
#ifdef NVWS_TESTBUS
    if (ref && BaseForm(ref) && FormType(BaseForm(ref)) == 0x1C)  // (25 Dec: a gate opened by itself in door_test, twice in 16)
        Log("menu: door %08X activated by %08X", FormID(ref), actor ? FormID(actor) : 0u);
#endif
    return g_activateOrig(ref, actor, b, item, count);
}

void InstallHook()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    static const UInt8 want[9] = {0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x38, 0x01, 0x00, 0x00};  // push ebp; mov ebp, esp; sub esp, 138h
    if (patches::Detour(0x00573170, want, sizeof want, (void*)ActivateHook, (void**)&g_activateOrig,
                        "using a workbench does not open build mode, and settlers and traders can't be talked to", true))
        Log("menu: workbench hook on TESObjectREFR::Activate installed");
}

// Calls the game's activation (through the hook, as the player's activate key does).
bool ActivateAsPlayer(void* ref) { return ((ActivateFn)0x00573170)(ref, Player(), 0, nullptr, 1); }

void EnterWorld();  // free build mode (below)

// A menu entry picked (either menu): place one of its pieces (a random one of F4's variants), as ws_hold does. The menu
// comes back when the hold ends.
bool PreviewAdopt(int entry);

void PickEntry(int entry)
{
    if (entry < 0 || entry >= (int)g_entries.size())
        return;
    if (PreviewAdopt(entry))
        return;  // the live preview's piece is already in hand
    const Entry& e = g_entries[entry];
    UInt32 low = e.pieces[e.pieces.size() > 1 ? GetTickCount() % e.pieces.size() : 0];
    UInt32 id = FullID(low);
    if (!id)
    {
        Log("menu: NVWorkshop.esp not loaded: can't place %06X", low);
        g.wantShow = true;
        return;
    }
    g.placing = true;
    g.lastEntry = entry;
    StartPlacement(id);
    // F4: the picked piece is held in workshop mode, so free build mode starts with the hold, not at its drop: the HUD
    // line lists the held piece's keys, Tab puts it back, Q's Auto-Move is kept off (WorldTick). Until 10 Dec free mode
    // began at the drop, and none of that worked for the first piece of a pick (menu_keys_test, the lab fullscreen).
    if (g.buildMode && !g.world)
        EnterWorld();
}

// ---------------------------------------------------------------------------------------------------
// The build menu's page, and what a piece costs
//
// g_sub: the page shown, by its place in the sorted menu and page pairs (StripIndex). (The crafting-menu build kept it
// in the game's own RecipeMenu globals, 0x0119FBF4 and 0x011D8E94, so an ordinary workbench opened on our page.)
int g_sub = -1;
struct MenuCount
{
    int opens = 0;  // tests
} g_count;

void MoveItems(void* from, void* to, UInt32 item, int n)
{
    if (!from || !to || n <= 0)
        return;
    RunCmd(from, "RemoveItem %08X %d 1", item, n);  // 1: no message
    RunCmd(to, "AddItem %08X %d 1", item, n);
}

// F4's layout's state (F4Layout, below)
const int kKeys = 6;   // the key bar's hints, each its own text (F4's button bar: one greyed where it can't be used)
const int kCards = 7;  // the strip's items, the selected one in the middle (F4's: 178 px apart in a 1275 px strip)
struct F4Menu
{
    void* root = nullptr;  // NVWS_F4 (null: not F4's layout)
    float W = 1706.f;      // the screen's width in menu units (960 high)
    int sub = -2;               // the subcategory the cards show
    std::vector<int> list;      // its entries
    std::map<int, int> selBySub;  // the card selected last in each (kept while the game runs, as F4 does)
    int sel = 0, first = 0;
    int shownSel = -1, shownFirst = -1, shownSub = -3, shownEntry = -2;
    DWORD totalsAt = 0, stressUntil = 0;
    int costLines = 0;          // the piece's box: component lines shown
    float sizeFrac = 0.f;       // the stat bar's SIZE meter (0-1)
    int fulls = 0;              // tests: times it said the settlement is full
    int trend = 0;              // its happiness arrow: > 0 rising, < 0 falling
    std::string crumb;          // the breadcrumb shown
    std::string hint;           // the keys shown (F4Hint: by the state)
    int icons = 0, noIcons = 0; // tests: the strip's icon files set, items drawn by their name
    std::string slotFile[kCards];  // each strip slot's icon file now
    bool statIcon[8] = {};      // the stat segments with an icon (F4Layout)
    int statIcons = 0;
    bool whatShown = false;     // and a line of what it makes or rates
    int steps = 0, layouts = 0;  // tests
} g_f4s;
void F4Refresh(bool force);
void TileText(void* t, const std::string& s)
{
    if (t)
        ((void(__thiscall*)(void*, UInt32, const char*, bool))0x00a01350)(t, 0xFC4, s.c_str(), true);
}
void TileFloat(void* t, UInt32 trait, float v)
{
    if (t)
        ((void(__thiscall*)(void*, UInt32, float, bool))0x00a012d0)(t, trait, v, true);
}
float TileGetFloat(void* t, UInt32 trait) { return t ? ((float(__thiscall*)(void*, UInt32))0x00a011b0)(t, trait) : 0.f; }

// ---------------------------------------------------------------------------------------------------
// The categories in F4's order (kMenuOrder) and each one's pages (Wood and Metal first, Misc last): StripIndex. The bar
// opens on Structures: Wood; each category's last page and each page's last card are kept.
const int kStripCats = 8;

// a file of ours loaded under a tile (written when it differs)
void* LoadXmlUnder(void* parent, const char* file, const std::string& xml)
{
    std::string path = g_dir + "Data\\NVWorkshop\\" + file, had;
    if (FILE* f = fopen(path.c_str(), "rb"))
    {
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0)
            had.append(buf, n);
        fclose(f);
    }
    if (had != xml)
        if (FILE* f = fopen(path.c_str(), "wb"))
            fwrite(xml.data(), 1, xml.size(), f), fclose(f);
    std::string rel = std::string("Data\\NVWorkshop\\") + file;
    return ((void*(__thiscall*)(void*, const char*))0x00a01b00)(parent, rel.c_str());
}

// Tile traits (by their ids, as the menu's own tiles list them): x, y, visible, alpha, height, width
const UInt32 kTrX = 0xFA1, kTrY = 0xFA2, kTrVisible = 0xFA3, kTrAlpha = 0xFA9, kTrH = 0xFB0, kTrW = 0xFB1;
// ---- Walking while browsing (Wave 14; the creator: "lets get this thing polished up"). F4's item bar is drawn over the
// HUD in workshop mode: the player walks with WASD and looks with the mouse while it is up, the arrows browse it, and
// with Shift held WASD browse instead (WorkshopMenu::HandleEvent 0x140befe80: Forward / Back / StrafeLeft / StrafeRight
// navigate only while AlternateControlsKey, Shift in the exe's control map, is down; when it goes down movement is
// switched off). So the bar is our F4 layout on HUDMainMenu's tile (menu 1004, as the settlements
// page is) in free build mode: E in free build mode (and the workbench) shows it, the selected piece is held in front of the player as the preview (build adopts it as a held new piece), and
// E, Return or the left button place it as F4's do (a copy stays in hand: build's HoldAnother). Tab hides the bar (F4's
// Cancel: free build mode's keys work again: G move, Z store, X scrap, R, T, which also hide it); Tab again leaves.
struct Walk
{
    bool up = false;        // the bar is up (free build mode)
    bool shown = false;     // its tiles visible (hidden while another menu or the console is up)
    bool moveOff = false;   // movement off: Shift held, WASD browse
    bool browse = false, shiftWas = false;  // Shift went down with no movement key down: it browses until let go
    int wantPlace = -1;     // the entry an E asked for while its preview was still loading
    DWORD wantPlaceAt = 0;
    bool povOff = false;    // POV switching off (HoldControls): the wheel pushes and pulls the held piece, not the camera
    bool povWant = false;   // the bar wants it off
    bool lookOff = false;   // looking off: adjust mode's mouse moves the piece, not the view
    bool rollOff = false;   // the crosshair's rollover text off while the bar is up (the bench's "E) Activate")
    int repeatVk = 0;       // an arrow held: it repeats (F4: fWorkshopRepeatTime)
    DWORD repeatAt = 0;
    int opens = 0, closes = 0, builds = 0, shiftSteps = 0, steps = 0;  // tests
} g_walk;
void* HudTile()
{
    void** tiles = *(void***)0x011F350C;  // the menus' tiles, by menu id - 1001 (ws_page.inc's MenuTile)
    return tiles ? tiles[1004 - 1001] : nullptr;
}
struct Strip
{
    std::vector<std::string> cats;               // the menus with pages, in F4's order
    std::vector<std::vector<int>> pages;         // each one's subcategory indexes, in menu.tsv's order
    std::vector<std::vector<std::string>> names; // and their names
    std::vector<int> last;                       // each one's page shown last
    std::vector<int> entrySub;                   // each entry's subcategory index
    int catSteps = 0, pageSteps = 0;             // tests
    std::string shown;                                       // "Structures: Wood", as the strip shows it
} g_strip;

void StripIndex()
{
    if (!g_strip.cats.empty() || g_entries.empty())
        return;
    std::map<std::pair<std::string, std::string>, int> subs;
    for (const Entry& e : g_entries)
        subs[{e.menu, e.page}] = 0;
    int n = 0;
    for (auto& sp : subs)
        sp.second = n++;
    g_strip.entrySub.resize(g_entries.size());
    for (size_t i = 0; i < g_entries.size(); ++i)
        g_strip.entrySub[i] = subs[{g_entries[i].menu, g_entries[i].page}];
    for (const char* m : kMenuOrder)
    {
        std::vector<int> idx;
        std::vector<std::string> nm;
        for (const Entry& e : g_entries)
            if (e.menu == m)
            {
                int i = subs[{e.menu, e.page}];
                if (std::find(idx.begin(), idx.end(), i) == idx.end())
                    idx.push_back(i), nm.push_back(e.page.empty() ? "Other" : e.page);
            }
        auto rank = [](const std::string& n) { return n == "Wood" ? 0 : n == "Metal" ? 1 : n == "Misc" ? 3 : 2; };
        for (size_t a = 0; a < idx.size(); ++a)  // (a stable insertion sort: a handful of pages)
            for (size_t b = a; b > 0 && rank(nm[b]) < rank(nm[b - 1]); --b)
                std::swap(idx[b], idx[b - 1]), std::swap(nm[b], nm[b - 1]);
        if (!idx.empty() && g_strip.cats.size() < (size_t)kStripCats)
        {
            g_strip.cats.push_back(m);
            g_strip.pages.push_back(idx);
            g_strip.names.push_back(nm);
            g_strip.last.push_back(0);
        }
    }
}

// The category and page of subcategory index sub (-1 / -1: not one of ours, or "all").
void StripWhere(int sub, int& c, int& p)
{
    c = p = -1;
    for (size_t i = 0; i < g_strip.pages.size(); ++i)
        for (size_t j = 0; j < g_strip.pages[i].size(); ++j)
            if (g_strip.pages[i][j] == sub)
                c = (int)i, p = (int)j;
}

// The subcategory the menu opens on the first time: Structures' first page (Wood).
int StripFirstSub()
{
    StripIndex();
    return g_strip.pages.empty() ? 0 : g_strip.pages[0][0];
}

std::string Upper(std::string s)
{
    for (char& ch : s)
        ch = (char)toupper((unsigned char)ch);
    return s;
}

// Page sub shown: the breadcrumb's name, and it is its category's last one
void StripGo(int sub)
{
    g_sub = sub;
    int c, p;
    StripWhere(sub, c, p);
    if (c >= 0)
        g_strip.last[c] = p;
    g_strip.shown = c >= 0 ? g_strip.cats[c] + ": " + g_strip.names[c][p] : "all";
}

// A category on or back (its last page)
void StripStep(int d)
{
    StripIndex();
    if (g_strip.cats.empty())
        return;
    int c, p;
    StripWhere(g_sub, c, p);
    const int n = (int)g_strip.cats.size();
    c = ((std::max(c, 0) + d) % n + n) % n;
    StripGo(g_strip.pages[c][std::min(g_strip.last[c], (int)g_strip.pages[c].size() - 1)]);
    g_strip.catSteps++;
}

// ---------------------------------------------------------------------------------------------------
// F4's layout (the creator's playtests, 12 Dec: "we should just copy the format that Fallout 4 uses"; then "what is
// this quality???" at 1920x1080, of a first pass that crowded everything into a block at the top: texts touching their
// borders, the keys over the game's HP / AP / compass bars, a gap above the block). Laid out from Fallout 4's own build
// mode at 1920x1080 (VG247's guide, f4_base_02.jpg), in menu units (960 high; a pixel there is 1.125 of ours):
// - the game's HUD hidden (HudHide below: no HP, AP, compass or crosshair), as F4's is in workshop mode;
// - one thin stat bar along the very top, full width less a small margin, in segments each with a label and a value:
//   PEOPLE, FOOD, WATER, POWER, DEFENSE, BEDS, HAPPINESS (its arrow when it is rising or falling), then a SIZE meter
//   (menuinfo::Stats; F4's red marker for a shortage is a "!" here, one colour for everything);
// - the selected piece's box at the top left under it: its name, what it makes or rates, its components have/need
//   (the short ones dimmed), as F4's requirements box;
// - at the bottom middle, F4's build menu: the breadcrumb ("STRUCTURES > WOOD") over one strip of kCards item cards
//   (APPROX(thumbnails): F4's strip shows each piece's thumbnail; we have none, so the card is the piece's name), the
//   selected card always in the middle with a bright frame and a pointer above and below it, "<" / ">" at the strip's
//   ends when there are more;
// - one line of keys in a bracketed bar under the strip ("TAB) CLOSE"), as F4's.
// The strip's own texts (the category tabs and pages, StripShow) are off the screen: the breadcrumb says where it is.
// One font (g_f4Font) and the HUD colour for every text; boxes a dark fill (g_f4Fill) with a thin outline, the big
// ones bracketed as F4's; at least kF4Pad between a text and its border. Nothing has a fixed height: F4Place reads each
// text's height and width from its tile (the engine lays a text out when its string is set) and stacks the texts and
// sizes the boxes from them, every frame, so a long name, a long component list or a wrapped line can't run into the
// next one, and ws_menu_f4check lists anything that does.
// The selection is ours: the card picked is written to the selected recipe (0x011D8E94) each frame and after the menu's
// own mouseovers (its hidden list still takes Up and Down), so Accept, the pane's code and the preview read it as before.
// Keys (F4's: the arrows browse): Left / Right the piece (they reach the click handler as the title's arrows, ids 0 and
// 2; the direction is the arrow key that is down), Up / Down the page, on into the next category past its last page
// (F4: "up and down to navigate to different types and construction materials"), Page Up / Page Down the category,
// Return builds, E free build mode, Tab leaves; a click on a card selects it, a click on the selected card builds it.
// (A / D and Z / C, the first layout's keys, still work here; they aren't on the hint.)
const int kCostLines = 6, kStats = 8;
const float kCardGap = 8.f, kF4Edge = 34.f, kF4ScreenH = 960.f, kF4Pad = 12.f;
// A text's letters aren't its tile's box: the font's capitals start kGlyphUp above the tile's y, and its last line's
// descenders end kGlyphDown above the tile's bottom (measured at 1920x1080, font 2: a line's tile 32 units high, its
// capitals 24 pixels from 6 above it). Everything is placed and checked by the letters.
const float kGlyphUp = 5.5f, kGlyphDown = 11.5f;
const float kInfoW = 520.f;
const int kF4Band = 150;  // F4's bars' fill: the world shows through
int g_f4Font = 2;    // ws_menu_f4font N: every text's font (the next menu)
int g_f4Fill = 200;  // ws_menu_f4fill A: the boxes' fill alpha (the next menu)

std::string F4Img(const std::string& name, const char* tex, bool hud, int alpha, int depth)
{
    char b[1024];
    snprintf(b, sizeof b,
             " <image name=\"%s\"> <filename> Interface\\Shared\\%s </filename> <zoom> -1 </zoom> <depth> %d </depth>"
             " <alpha> %d </alpha> <systemcolor> %s </systemcolor> <x> -4000 </x> <y> 0 </y> <width> 8 </width>"
             " <height> 8 </height> </image>\n",
             name.c_str(), tex, depth, alpha, hud ? "&hudmain;" : "&nosystemcolor;");
    return b;
}
std::string F4Text(const std::string& name, float wrap, bool centre)
{
    char b[600];
    snprintf(b, sizeof b,
             " <text name=\"%s\"> <font> %d </font> <depth> 5 </depth> <x> -4000 </x> <y> 0 </y> <wrapwidth> %.0f"
             " </wrapwidth>%s <systemcolor> &hudmain; </systemcolor> <string> </string> </text>\n",
             name.c_str(), g_f4Font, wrap, centre ? " <justify> &center; </justify>" : "");
    return b;
}
// a box's tiles: NAME_fill, NAME_hi (the HUD colour, unlit: a card's selection), the outline's four sides, and _t2 /
// _b2 (a bracketed box's right-hand ticks: F4BoxAt)
std::string F4Box(const std::string& n, bool hi = false, int fill = -1)
{
    std::string s = F4Img(n + "_fill", "solid_black.dds", false, fill >= 0 ? fill : g_f4Fill, 1);
    if (hi)
        s += F4Img(n + "_hi", "solid.dds", true, 0, 2);
    for (const char* side : {"_t", "_b", "_l", "_r", "_t2", "_b2"})
        s += F4Img(n + side, "solid.dds", true, 160, 3);
    return s;
}
void* F4Tile(const std::string& name)
{
    return g_f4s.root ? ((void*(__thiscall*)(void*, const char*))0x00a03da0)(g_f4s.root, name.c_str()) : nullptr;
}
// a trait set only when it changes (F4Place runs every frame)
void TileSet(void* t, UInt32 trait, float v)
{
    if (t && fabsf(TileGetFloat(t, trait) - v) > 0.25f)
        TileFloat(t, trait, v);
}
void TileRect(void* t, float x, float y, float w, float h)
{
    TileSet(t, kTrX, x), TileSet(t, kTrY, y), TileSet(t, kTrW, w), TileSet(t, kTrH, h);
}
// bracket: F4's bracketed bar ("[ ... ]"): the sides full height, the top and bottom only a tick at each end
void F4BoxAt(const std::string& n, float x, float y, float w, float h, bool bracket = false)
{
    for (const char* s : {"_fill", "_hi"})
        TileRect(F4Tile(n + s), x, y, w, h);
    const float l = 2.f, tick = bracket ? 10.f : w;  // the outline's width, a bracket's tick
    struct { const char* s; float x, y, w, h; } sides[] = {
        {"_t", x, y, tick, l}, {"_b", x, y + h - l, tick, l}, {"_l", x, y, l, h}, {"_r", x + w - l, y, l, h},
        {"_t2", x + w - tick, y, bracket ? tick : 0.f, l}, {"_b2", x + w - tick, y + h - l, bracket ? tick : 0.f, l}};
    for (auto& sd : sides)
        TileRect(F4Tile(n + sd.s), sd.x, sd.y, sd.w, sd.h);
}
// outline: the sides' alpha (0: none)
void F4BoxShow(const std::string& n, bool show, float outline, float hi = 0.f, float fill = -1.f)
{
    for (const char* s : {"_fill", "_hi", "_t", "_b", "_l", "_r", "_t2", "_b2"})
        TileSet(F4Tile(n + s), kTrVisible, show ? 1.f : 0.f);
    TileSet(F4Tile(n + "_hi"), kTrAlpha, hi);
    if (fill >= 0.f)
        TileSet(F4Tile(n + "_fill"), kTrAlpha, fill);
    for (const char* s : {"_t", "_b", "_l", "_r", "_t2", "_b2"})
        TileSet(F4Tile(n + s), kTrAlpha, outline);
}
float TextH(void* t) { return t ? TileGetFloat(t, kTrH) : 0.f; }
float TextW(void* t) { return t ? TileGetFloat(t, kTrW) : 0.f; }
void TextAt(void* t, float x, float y) { TileSet(t, kTrX, x), TileSet(t, kTrY, y); }
float GlyphH(void* t) { return t && TextH(t) > 1.f ? TextH(t) - kGlyphDown + kGlyphUp : 0.f; }  // the letters' height
void GlyphAt(void* t, float x, float top) { TextAt(t, x, top + kGlyphUp); }                        // letters from top
// a small triangle of 4 rows (F4's pointer at the selected card, the happiness arrow): NAME0..3, row 0 the widest;
// up: pointing up (row 0 at the bottom)
std::string F4Tri(const std::string& n)
{
    std::string s;
    for (int i = 0; i < 4; ++i)
        s += F4Img(n + std::to_string(i), "solid.dds", true, 255, 4);
    return s;
}
void F4TriAt(const std::string& n, float cx, float baseY, bool up, float size = 14.f, bool show = true)
{
    const float row = size / 7.f;  // 4 rows: widths size, size - 4 rows' step ...
    for (int i = 0; i < 4; ++i)
    {
        void* t = F4Tile(n + std::to_string(i));
        const float w = std::max(row, size - i * (size / 4.f)), y = up ? baseY - (i + 1) * row : baseY + i * row;
        TileRect(t, cx - w / 2.f, y, w, row);
        TileSet(t, kTrVisible, show ? 1.f : 0.f);
    }
}

// a small triangle pointing left or right (F4's Left_mc / Right_mc at the selection's sides): NAME0..3, columns;
// x: its base's x (the frame's side), right: pointing right
std::string F4TriSide(const std::string& n) { return F4Tri(n); }
void F4TriSideAt(const std::string& n, float x, float cy, bool right, float size = 14.f, bool show = true)
{
    const float col = size / 7.f;
    for (int i = 0; i < 4; ++i)
    {
        void* t = F4Tile(n + std::to_string(i));
        const float h = std::max(col, size - i * (size / 4.f)), cx = right ? x + i * col : x - (i + 1) * col;
        TileRect(t, cx, cy - h / 2.f, col, h);
        TileSet(t, kTrVisible, show ? 1.f : 0.f);
    }
}

// The strip's pictures: the converter's icon per piece (tools/icons.py,  textures\nvws\icons\
// <edid>.dds, 128x128, indexed by fid in Data\NVWorkshop\icons.txt). APPROX(live models): F4 draws each item's own
// model in the strip (WorkshopMenu's LoadDisplay3D, Item3DPositions); these are pre-rendered the same way.
UInt32 g_trFile = 0xFCC;  // ws_menu_trfile HEX: an image tile's filename trait (ws_menu_traitscan finds it)
std::map<UInt32, std::string> g_icons;  // the piece's low 24 bits: its icon, under textures\ (as a tile's filename)
bool g_iconsRead = false;
const std::string* IconOf(UInt32 piece)
{
    if (!g_iconsRead)
    {
        g_iconsRead = true;
        int lines = 0, parsed = 0;
        std::string missing;
        FILE* f = fopen((g_dir + "Data\\NVWorkshop\\icons.txt").c_str(), "r");
        if (f)
        {
            char line[512];
            while (fgets(line, sizeof line, f))
            {
                unsigned fid = 0;
                char edid[200], path[300];
                ++lines;
                if (line[0] == '#' || sscanf(line, "%x %199s %299s", &fid, edid, path) != 3)
                    continue;
                ++parsed;
                std::string pth = path;
                if (_strnicmp(pth.c_str(), "textures\\", 9) == 0)
                    pth = pth.substr(9);
                std::string full = g_dir + "Data\\" + path;  // (as written: the lab's drive keeps letter case)
                if (GetFileAttributesA(full.c_str()) != INVALID_FILE_ATTRIBUTES)
                    g_icons[fid & 0xFFFFFF] = pth;
                else if (missing.empty())
                    missing = full;
            }
            fclose(f);
        }
        Log("menu: %d build menu icons (Data\\NVWorkshop\\icons.txt: %s, %d lines, %d read; first missing '%s')",
            (int)g_icons.size(), f ? "opened" : "not found", lines, parsed, missing.c_str());
    }
    auto at = g_icons.find(piece & 0xFFFFFF);
    return at != g_icons.end() ? &at->second : nullptr;
}
void TileFile(void* t, const std::string& f)
{
    if (t)
        ((void(__thiscall*)(void*, UInt32, const char*, bool))0x00a01350)(t, g_trFile, f.c_str(), true);
}
int Have(UInt32 item);
// How many the player can build of a piece (F4's "(N)" after the held item's name); -1: free
int BuildCount(UInt32 piece)
{
    const build::Items* c = build::CostOf(piece);
    if (!c || c->empty())
        return -1;
    int n = 1 << 30;
    for (const auto& it : *c)
        if (it.second > 0)
            n = std::min(n, Have(it.first) / it.second);
    return n == (1 << 30) ? -1 : n + build::StoredHere(piece);  // (GetAvailableCount: the stored ones too)
}

// The card's name: the label without its kind ("Floor - Shack Mid-Floor Deck": "Shack Mid-Floor Deck").
std::string CardName(const Entry& e)
{
    size_t at = e.label.find(" - ");
    return at != std::string::npos && at < 14 ? e.label.substr(at + 3) : e.label;
}

// the keys, one line, F4's way: only those that act in the state, in F4's order (audit/HUD_F4.md's table), with our
// own keys where they differ ("Enter) BUILD  Tab) CANCEL  Q) TAG FOR SEARCH  ESC) EXIT" holding a new piece; ours:
// E builds; T tags, ws_search.inc)
bool CanPay(UInt32 piece);
bool FreeBarUp();      // free build mode's F4 bar is up (below)
void FreeName();       // its name: the held or aimed piece's
std::string FreeHint();  // its keys
// The key bar's line: hints three spaces apart, a hint starting with '~' greyed (F4's SetButtonText shows a hint that
// can't be used now greyed, not hidden: BUILD / PLACE where the piece can't go, audit/HUD_F4.md's button bar rules)
std::string F4Hint()
{
    if (FreeBarUp())
        return FreeHint();
    if (g_walk.up && g_hold.adjust)
        return "MOUSE) MOVE   C + MOUSE) LIFT   Q) RECENTER   RELEASE E) DONE";
    if (g_walk.up)  // holding a new piece on the walking bar (the wheel's push and pull isn't listed: F4 doesn't)
        return std::string(build::HeldCanPlace() ? "" : "~") + "E) BUILD   TAB) CANCEL   Q/C) ROTATE   HOLD E) ADJUST" + search::Hint();
    return "";
}
// the line onto the key bar's texts: each hint its own, a greyed one dim (F4's disabled button). 90 of 255 until 26 Dec, which
// couldn't be read over sand (the creator, before a broken maize: "there's no R prompt ... I don't see it on the bottom")
const float kGreyKey = 150.f;
void SetHint(const std::string& h)
{
    g_f4s.hint = h;
    TileText(F4Tile("NVWS_F4HintText"), "");
    std::vector<std::string> segs;
    for (size_t at = 0; at <= h.size();)
    {
        size_t e = h.find("   ", at);
        std::string seg = h.substr(at, e == std::string::npos ? std::string::npos : e - at);
        if (!seg.empty())
            segs.push_back(seg);
        if (e == std::string::npos)
            break;
        at = e + 3;
        while (at < h.size() && h[at] == ' ')
            ++at;
    }
    for (int i = 0; i < kKeys; ++i)
    {
        void* k = F4Tile("NVWS_F4Key" + std::to_string(i));
        const bool has = i < (int)segs.size();
        const bool grey = has && segs[i][0] == '~';
        TileText(k, has ? (grey ? segs[i].substr(1) : segs[i]) : "");
        TileFloat(k, kTrAlpha, grey ? kGreyKey : 255.f);
    }
}

// What the player can pay with: this workbench's stock, the linked ones' and their own, junk included (ws_stock.inc)
int Have(UInt32 item) { return stock::Have(item, OpenSite()); }
bool HaveAll(const build::Items& items) { return stock::Shortfall(items, OpenSite()).empty(); }
// Takes items that aren't a piece's recipe (a wire's), from the same places
void Pay(const build::Items& items) { stock::Take(items, OpenSite()); }
bool CanPay(UInt32 piece)
{
    const build::Items* c = build::CostOf(piece);
    return !c || build::StoredHere(piece) || HaveAll(*c);
}

void F4Layout(void* branch)
{
    typedef void*(__thiscall * ChildFn)(void*, const char*);
    ChildFn child = (ChildFn)0x00a03da0;
    float W = 1706.f;
    // loaded once, then found again (the HUD's tile lives as long as the game)
    void* have = child(branch, "NVWS_F4");
    g_f4s.W = W;
    std::string x = "<rect name=\"NVWS_F4\">\n <depth> 1 </depth>\n";
    // the stat bar: brackets around it, each segment its own dark panel
    x += F4Box("NVWS_F4Stat", false, kF4Band);
    for (int i = 0; i < kStats; ++i)
    {
        const std::string n = "NVWS_F4Seg" + std::to_string(i);
        x += F4Img(n, "solid_black.dds", false, 0, 1);  // (no panel of its own: F4's bar is one band)
        x += F4Text(n + "_label", 300.f, false);
        x += F4Text(n + "_value", 200.f, false);
        if (i < kStats - 1)  // its icon (stat_icons.py), the HUD colour; none drawn until its file is found
            x += F4Img(n + "_icon", "solid.dds", true, 0, 5);
    }
    x += F4Box("NVWS_F4Size", false, 0);
    x += F4Img("NVWS_F4SizeFill", "solid.dds", true, 200, 2);
    x += F4Tri("NVWS_F4Trend");
    // the aim's point: F4 keeps its dot in workshop mode, 4 px of the HUD colour at 1080 with a black shadow 2 px right
    // and down (frames f4_top_level, f4_after_build)
    x += F4Img("NVWS_F4DotShade", "solid_black.dds", false, 255, 1);
    x += F4Img("NVWS_F4Dot", "solid.dds", true, 255, 2);
    // the piece's box (top left)
    x += F4Box("NVWS_F4Info");
    x += F4Box("NVWS_F4NameBox");
    x += F4Text("NVWS_F4Name", kInfoW, true);
    x += F4Text("NVWS_F4Head", kInfoW - 2.f * kF4Pad, true);
    x += F4Text("NVWS_F4What", kInfoW - 2.f * kF4Pad, false);
    for (int i = 0; i < kCostLines; ++i)
    {
        x += F4Text("NVWS_F4Cost" + std::to_string(i), kInfoW - 140.f, false);
        x += F4Text("NVWS_F4CostN" + std::to_string(i), 120.f, false);
    }
    // the build menu (bottom middle): breadcrumb, strip, cards, pointer
    x += F4Box("NVWS_F4CrumbBox");
    x += F4Text("NVWS_F4Crumb", W - 2.f * kF4Edge, true);
    x += F4Box("NVWS_F4Bar", false, kF4Band);
    for (int i = 0; i < kCards; ++i)
    {
        const std::string n = "NVWS_F4Card" + std::to_string(i);
        // (no ids: a tile with one under the HUD's is registered as the HUD's own of that id, and its update drives it)
        x += F4Box(n, true, 0);
        x += F4Img(n + "_icon", "solid_black.dds", false, 0, 4);  // (its file: the piece's icon, F4Refresh)
        x += F4Text(n + "_text", 104.f, true);  // (the name, while a piece has no icon)
    }
    x += F4TriSide("NVWS_F4PtrL");
    x += F4TriSide("NVWS_F4PtrR");
    x += F4Text("NVWS_F4Prev", 40.f, false);
    x += F4Text("NVWS_F4Next", 40.f, false);
    x += F4Tri("NVWS_F4PtrU");
    x += F4Tri("NVWS_F4PtrD");
    x += F4Box("NVWS_F4Hint", false, kF4Band);
    x += F4Text("NVWS_F4HintText", W - 2.f * kF4Edge, false);  // (empty: the hints are NVWS_F4Key0..)
    for (int i = 0; i < kKeys; ++i)
        x += F4Text("NVWS_F4Key" + std::to_string(i), 700.f, false);
    // the screen's width in menu units (960 high): read back after loading
    x += " <rect name=\"NVWS_F4Screen\"> <x> -4000 </x> <width> <copy src=\"screen()\" trait=\"width\"/> </width> </rect>\n";
    x += "</rect>\n";
    g_f4s.root = have ? have : LoadXmlUnder(branch, "hud_f4.xml", x);
    if (void* scr = F4Tile("NVWS_F4Screen"))
        if (TileGetFloat(scr, kTrW) > 900.f)
            g_f4s.W = W = TileGetFloat(scr, kTrW);
    g_f4s.shownSel = g_f4s.shownFirst = -1, g_f4s.shownSub = -3, g_f4s.shownEntry = -2, g_f4s.totalsAt = 0;
    g_f4s.sub = -2;
    g_f4s.crumb.clear(), g_f4s.hint.clear();
    for (auto& f : g_f4s.slotFile)
        f.clear();
    g_f4s.layouts++;
    for (int i = 0; i < kStats; ++i)
        TileText(F4Tile("NVWS_F4Seg" + std::to_string(i) + "_label"), menuinfo::kStatNames[i]);
    // the stat icons: F4's own glyphs (stat_icons.py, cut from the f4w lab's frames: game-derived, out of git), white
    // with alpha, drawn in the HUD colour. A missing file leaves the segment without one (the game's own "File Not
    // Found" otherwise)
    g_f4s.statIcons = 0;
    for (int i = 0; i < kStats - 1; ++i)
    {
        static const char* const kStatIcon[] = {"people", "food", "water", "power", "defense", "beds", "happiness"};
        const std::string rel = std::string("nvws\\stats\\") + kStatIcon[i] + ".dds";
        void* ic = F4Tile("NVWS_F4Seg" + std::to_string(i) + "_icon");
        const bool have = ic && GetFileAttributesA((g_dir + "Data\\textures\\" + rel).c_str()) != INVALID_FILE_ATTRIBUTES;
        g_f4s.statIcon[i] = have;
        if (have)
            TileFile(ic, rel), TileFloat(ic, kTrAlpha, 255.f), g_f4s.statIcons++;
    }
    SetHint(F4Hint());
    Log("menu: F4's layout (screen %.0f wide; root %p; font %d, fill %d)", W, g_f4s.root, g_f4Font, g_f4Fill);
}

// Everything placed from the texts' measured sizes (each frame; TileSet changes only what moved), by their letters
// (GlyphH, GlyphAt): kF4Pad or more between letters and a border at the sides, 8 above and below in the boxes.
void HudMessagesAt(float x, float top);  // the game's messages under the piece's box while its HUD is hidden (below)
void F4Place()
{
    const float W = g_f4s.W, P = kF4Pad, V = 8.f;
    // F4's places, measured in its own frames at 1920x1080 (nvws-data/f4_workshop_ui, the lead's
    // audit/HUD_F4.md: Workshop.swf's 1280x720 stage x1.5), in menu units (1080 px = 960 units) about the screen's
    // middle so a wider screen keeps them centred: px(v) is 1920x1080 pixels, ax(v) a pixel x as ours
    const float kU = 960.f / 1080.f, mid = W / 2.f;
    auto ax = [&](float px) { return mid + (px - 960.f) * kU; };
    auto px = [&](float p) { return p * kU; };
    TileRect(F4Tile("NVWS_F4Dot"), mid - px(2.f), 480.f - px(2.f), px(4.f), px(4.f));  // the screen's middle
    TileRect(F4Tile("NVWS_F4DotShade"), mid, 480.f, px(4.f), px(4.f));
    // the stat bar: one bracketed bar, x 37-1870, y 44-86; each segment an upper-case label and its value
    const float statY = px(44.f), statH = px(42.f), statX = ax(37.f), statW = ax(1870.f) - statX, inset = 6.f;
    float glyph = 15.f, need[kStats], sum = 0.f;
    const float statIc = px(28.f);  // F4's stat icons: about 28 px tall in a 42 px bar
    for (int i = 0; i < kStats; ++i)
    {
        const std::string n = "NVWS_F4Seg" + std::to_string(i);
        void* lb = F4Tile(n + "_label");
        void* vl = F4Tile(n + "_value");
        glyph = std::max(glyph, GlyphH(lb));
        need[i] = TextW(lb) + 3.f * P + (g_f4s.statIcon[i] ? statIc + 0.7f * P : 0.f) + (i == kStats - 1 ? 110.f : std::max(TextW(vl), 24.f) + (i == 6 ? 16.f : 0.f));
        sum += need[i];
    }
    const float inner = statW - 2.f * inset, extra = std::max(0.f, (inner - sum) / kStats);
    const float textTop = statY + (statH - glyph) / 2.f;
    F4BoxAt("NVWS_F4Stat", statX, statY, statW, statH, true);
    float sx = statX + inset;
    for (int i = 0; i < kStats; ++i)
    {
        const std::string n = "NVWS_F4Seg" + std::to_string(i);
        const float w = need[i] + extra, sy = statY, sh = statH;  // (no panel drawn: the bar's height, for the check)
        TileRect(F4Tile(n), sx, sy, w, sh);
        void* lb = F4Tile(n + "_label");
        void* vl = F4Tile(n + "_value");
        float lx = sx + P;
        if (g_f4s.statIcon[i])  // the icon first, then the label (F4: icon, label, value)
        {
            TileRect(F4Tile(n + "_icon"), lx, statY + (statH - statIc) / 2.f, statIc, statIc);
            lx += statIc + 0.7f * P;
        }
        GlyphAt(lb, lx, textTop);
        if (i == kStats - 1)  // SIZE: the meter, from the label to the segment's end
        {
            const float mx = sx + P + TextW(lb) + P, mw = sx + w - P - mx, mh = 14.f, my = statY + (statH - mh) / 2.f;
            F4BoxAt("NVWS_F4Size", mx, my, mw, mh);
            TileRect(F4Tile("NVWS_F4SizeFill"), mx + 3.f, my + 3.f, std::max(0.f, (mw - 6.f) * g_f4s.sizeFrac), mh - 6.f);
        }
        else
        {
            const float tw = i == 6 && g_f4s.trend ? 16.f : 0.f;  // HAPPINESS: room for its arrow
            GlyphAt(vl, sx + w - P - tw - TextW(vl), textTop);
            if (i == 6)
                F4TriAt("NVWS_F4Trend", sx + w - P - 6.f, g_f4s.trend > 0 ? statY + statH / 2.f + 5.f : statY + statH / 2.f - 5.f,
                        g_f4s.trend > 0, 12.f, g_f4s.trend != 0);
        }
        sx += w;
    }
    HudMessagesAt(statX + P, statY + statH + 12.f);  // (the game's messages at the left under the stat bar)
    // the item's name centred at x 1385 (its letters about y 214-231), "(N)" while it can be built; under it the
    // BUILD WITH box, x 1200-1568 from y 248: its header centred, then a row a component, have/need at the right
    const float ix = ax(1385.f), bx = ax(1200.f), bw = ax(1568.f) - bx, by = px(248.f), rowStep = px(38.f);
    void* name = F4Tile("NVWS_F4Name");
    GlyphAt(name, ix, px(222.f) - GlyphH(name) / 2.f);
    void* head = F4Tile("NVWS_F4Head");
    GlyphAt(head, bx + bw / 2.f, by + px(274.f - 248.f) - GlyphH(head) / 2.f);
    float y = by + px(311.f - 248.f) - glyph / 2.f, last = by + px(274.f - 248.f) + GlyphH(head) / 2.f;
    const float floorY = px(795.f) - 40.f;  // (the rows stop above the breadcrumb)
    void* what = F4Tile("NVWS_F4What");
    TileSet(what, 0xFBA, bw - 2.f * P);  // (wrapwidth: the box keeps F4's width, long texts wrap in it)
    const float whatH = TextH(what) > 1.f && g_f4s.whatShown ? 6.f + GlyphH(what) : 0.f;
    float vw = 0.f;  // the have/need column's width: the names wrap before it
    for (int i = 0; i < g_f4s.costLines && i < kCostLines; ++i)
        vw = std::max(vw, TextW(F4Tile("NVWS_F4CostN" + std::to_string(i))));
    int rows = 0;
    for (int i = 0; i < kCostLines; ++i)
    {
        void* t = F4Tile("NVWS_F4Cost" + std::to_string(i));
        void* v = F4Tile("NVWS_F4CostN" + std::to_string(i));
        TileSet(t, 0xFBA, bw - 3.f * P - vw - 12.f);
        const bool fits = i < g_f4s.costLines && i == rows && y + GlyphH(t) + whatH + V <= floorY;
        TileSet(t, kTrVisible, fits ? 1.f : 0.f), TileSet(v, kTrVisible, fits ? 1.f : 0.f);
        GlyphAt(t, bx + 2.f * P, y);
        GlyphAt(v, bx + bw - P - TextW(v), y);
        if (fits)
            last = y + GlyphH(t), y += std::max(rowStep, GlyphH(t) + 8.f), ++rows;
    }
    if (whatH > 0.f)
    {
        y = last + 10.f;
        GlyphAt(what, bx + P, y);
        last = y + GlyphH(what);
    }
    else
        GlyphAt(what, bx + P, last);
    const bool info = g_f4s.shownEntry >= 0;
    const float infoH = std::max(px(382.f - 248.f), last + V + 2.f - by);
    F4BoxAt("NVWS_F4Info", bx, by, bw, infoH, true);
    F4BoxShow("NVWS_F4Info", info, 160.f, 0.f, (float)g_f4Fill);
    F4BoxShow("NVWS_F4NameBox", false, 0.f);
    // the breadcrumb, bare and centred, its letters about y 787-804
    void* crumb = F4Tile("NVWS_F4Crumb");
    GlyphAt(crumb, mid, px(795.f) - GlyphH(crumb) / 2.f);
    F4BoxShow("NVWS_F4CrumbBox", false, 0.f);
    // the strip: x 322-1597, y 828-936, bracketed; the items 178 apart, the selected one in a frame x 889-1031,
    // y 826-938, always at the middle; nothing left of the first item
    const float barX = ax(322.f), barW = ax(1597.f) - barX, barY = px(828.f), barH = px(108.f);
    const float fw = px(142.f), fh = px(112.f), fy = px(826.f), step = px(178.f), icon = px(100.f);
    F4BoxAt("NVWS_F4Bar", barX, barY, barW, barH, true);
    for (int i = 0; i < kCards; ++i)
    {
        const std::string n = "NVWS_F4Card" + std::to_string(i);
        const float cx = mid + (i - kCards / 2) * step;
        F4BoxAt(n, cx - fw / 2.f, fy, fw, fh);
        TileRect(F4Tile(n + "_icon"), cx - icon / 2.f, fy + (fh - icon) / 2.f, icon, icon);
        void* t = F4Tile(n + "_text");
        GlyphAt(t, cx, fy + (fh - GlyphH(t)) / 2.f);
    }
    // the ways the selection can move: arrows at the frame's sides, a pointer under it (F4's Left/Right/Down_mc)
    const int n = (int)g_f4s.list.size();
    const bool sel = g_f4s.shownEntry >= 0;
    F4TriSideAt("NVWS_F4PtrL", mid - fw / 2.f - 2.f, fy + fh / 2.f, false, 14.f, sel && g_f4s.sel > 0);
    F4TriSideAt("NVWS_F4PtrR", mid + fw / 2.f + 2.f, fy + fh / 2.f, true, 14.f, sel && g_f4s.sel + 1 < n);
    F4TriAt("NVWS_F4PtrD", mid, fy + fh, false, 16.f, sel);
    F4TriAt("NVWS_F4PtrU", mid, fy, true, 16.f, false);
    TileText(F4Tile("NVWS_F4Prev"), ""), TileText(F4Tile("NVWS_F4Next"), "");
    // the keys: one bracketed line centred at x 960, y 980-1025
    // (each hint its own text, kHintGap apart: a greyed one keeps its place, F4's SetButtonText)
    const float kHintGap = 26.f;
    float tw = 0.f, gh = 0.f;
    int nk = 0;
    for (int i = 0; i < kKeys; ++i)
        if (void* k = F4Tile("NVWS_F4Key" + std::to_string(i)))
            if (TextW(k) > 1.f)
                tw += TextW(k), gh = std::max(gh, GlyphH(k)), nk++;
    tw += kHintGap * std::max(0, nk - 1);
    const float hh = px(45.f), hy = px(980.f), hw = tw + 2.f * 18.f, hx = mid - hw / 2.f;
    F4BoxAt("NVWS_F4Hint", hx, hy, hw, hh, true);
    float kx = hx + 18.f;
    for (int i = 0; i < kKeys; ++i)
        if (void* k = F4Tile("NVWS_F4Key" + std::to_string(i)))
            if (TextW(k) > 1.f)
                GlyphAt(k, kx, hy + (hh - gh) / 2.f), kx += TextW(k) + kHintGap;
}

// The selected piece's box: name, what it makes or rates, components (have/need: the player holds the bench's stock
// while the menu is open). F4Place stacks them.
// A BUILD WITH row's name as F4 writes it (Workshop.swf, RequirementsListEntry.SetEntryText): past MAX_TEXT_LENGTH
// 18 characters, the first 15 and "..." ("Ceramic Dinner ..."). Its list is "Shrink To Fit" too (the field's font
// shrinks until the row is one line); ours wraps only if the cut name were still too wide, which none is.
std::string ReqName(const std::string& n)
{
    const size_t kMax = 18;
    return n.size() > kMax ? n.substr(0, kMax - 3) + "..." : n;
}
void F4Info(int e)
{
    void* tn = F4Tile("NVWS_F4Name");
    void* tw = F4Tile("NVWS_F4What");
    TileText(F4Tile("NVWS_F4Head"), e >= 0 && e < (int)g_entries.size() ? "BUILD WITH" : "");
    if (e < 0 || e >= (int)g_entries.size())
    {
        TileText(tn, "");
        TileText(tw, "");
        for (int i = 0; i < kCostLines; ++i)
            TileText(F4Tile("NVWS_F4Cost" + std::to_string(i)), ""), TileText(F4Tile("NVWS_F4CostN" + std::to_string(i)), "");
        g_f4s.costLines = 0, g_f4s.whatShown = false;
        return;
    }
    const Entry& en = g_entries[e];
    UInt32 piece = en.pieces.empty() ? 0 : FullID(en.pieces[0]);
    std::string head = menuinfo::PieceHeader(piece), line = menuinfo::PieceLine(piece);
    std::string what = line.empty() ? head : head.empty() ? line : head + ": " + line;
    if (en.needs == "looks")  // its Fallout 4 job isn't done here (menu_tsv.py LOOKS_ONLY)
        what = "For looks only: it does nothing in New Vegas";
    const int can = piece ? BuildCount(piece) : -1;  // F4's "SHACK FLOOR (999)": how many can be built
    TileText(tn, Upper(CardName(en)) + (can > 0 ? " (" + std::to_string(can) + ")" : ""));
    TileText(tw, what);
    g_f4s.whatShown = !what.empty();
    const build::Items* c = piece ? build::CostOf(piece) : nullptr;
    int n = 0;
    for (int i = 0; i < kCostLines; ++i)
    {
        void* t = F4Tile("NVWS_F4Cost" + std::to_string(i));
        void* v = F4Tile("NVWS_F4CostN" + std::to_string(i));
        std::string s, hn;
        bool short_ = false;
        if (c && i < (int)c->size())
        {
            const auto& it = (*c)[i];
            int have = Have(it.first);
            char b[64];
            snprintf(b, sizeof b, "%d/%d", have, it.second);  // F4's have/need
            s = ReqName(build::ItemName(it.first)), hn = b, short_ = have < it.second, n = i + 1;
        }
        else if (i == 0 && (!c || c->empty()))
            s = "Free", n = 1;
        TileText(t, s);
        TileText(v, hn);
        TileFloat(t, kTrAlpha, short_ ? 110.f : 230.f);
        TileFloat(v, kTrAlpha, short_ ? 110.f : 230.f);
    }
    g_f4s.costLines = n;
}

// the stat bar's values (menuinfo::Stats), every half second
void F4Stats()
{
    menuinfo::StatLine s = menuinfo::Stats();
    for (int i = 0; i < kStats - 1; ++i)
        TileText(F4Tile("NVWS_F4Seg" + std::to_string(i) + "_value"), s.value[i]);
    g_f4s.trend = s.trend;
    // the SIZE meter (WorkshopMenu::UpdateHappinessBar 0x140bf5ef0): in the warning colour from 0.9 on, and one message each
    // time it gets to 1 (its sWorkshopCanBuildNoMore; the count starts over with workshop mode, as its menu)
    g_f4s.sizeFrac = std::max(0.f, std::min(1.f, s.size));
    static const UInt32 color = ((UInt32(__cdecl*)(const char*))0x00a01860)("systemcolor");  // Tile::TextToTrait
    TileSet(F4Tile("NVWS_F4SizeFill"), color, g_f4s.sizeFrac >= 0.9f ? 2.f : 1.f);  // &hudalt;, the HUD's red, or &hudmain;
    if (g_f4s.sizeFrac >= 1.f && !g.full)
        build::Msg("This settlement is full: nothing more can be built here."), ++g_f4s.fulls;
    g.full = g_f4s.sizeFrac >= 1.f;
}

// The cards and the selected recipe, kept up each frame while F4's layout is up (force: the tiles again).
void F4Refresh(bool force)
{
    if (!g_f4s.root)
        return;
    StripIndex();
    const int sub = g_sub;
    if (sub != g_f4s.sub)
    {
        g_f4s.sub = sub;
        g_f4s.list.clear();
        for (int i = 0; i < (int)g_entries.size(); ++i)
            if (sub < 0 || (i < (int)g_strip.entrySub.size() && g_strip.entrySub[i] == sub))
                g_f4s.list.push_back(i);
        auto at = g_f4s.selBySub.find(sub);
        g_f4s.sel = at != g_f4s.selBySub.end() ? at->second : 0;
    }
    const int n = (int)g_f4s.list.size();
    g_f4s.sel = std::max(0, std::min(g_f4s.sel, n - 1));
    g_f4s.first = g_f4s.sel - kCards / 2;  // the selected card in the middle (F4's strip scrolls under its frame)
    const int e = n > 0 ? g_f4s.list[g_f4s.sel] : -1;
    if (force || g_f4s.shownSel != g_f4s.sel || g_f4s.shownFirst != g_f4s.first || g_f4s.shownSub != sub)
    {
        for (int i = 0; i < kCards; ++i)
        {
            const int k = g_f4s.first + i;
            const std::string nm = "NVWS_F4Card" + std::to_string(i);
            const bool has = k >= 0 && k < n;
            bool dim = false;
            if (has)
            {
                const Entry& en = g_entries[g_f4s.list[k]];
                UInt32 piece = en.pieces.empty() ? 0 : FullID(en.pieces[0]);
                dim = !piece || !CanPay(piece);
            }
            const bool lit = has && k == g_f4s.sel;
            // only the selected item framed (F4's SelectionBracket_mc); the others are its picture alone
            F4BoxShow(nm, has, lit ? 255.f : 0.f, lit ? 40.f : 0.f, 0.f);
            const std::string* ic = nullptr;
            if (has)
            {
                const Entry& en = g_entries[g_f4s.list[k]];
                ic = en.pieces.empty() ? nullptr : IconOf(en.pieces[0]);
            }
            void* im = F4Tile(nm + "_icon");
            if (ic && g_f4s.slotFile[i] != *ic)  // (a new file only when the slot's piece changed: each is a load)
                TileFile(im, *ic), g_f4s.slotFile[i] = *ic, g_f4s.icons++;
            else if (has)
                g_f4s.noIcons++;
            TileFloat(im, kTrAlpha, ic ? (dim && !lit ? 120.f : 255.f) : 0.f);
            TileFloat(im, kTrVisible, ic ? 1.f : 0.f);
            void* t = F4Tile(nm + "_text");
            TileText(t, has && !ic ? CardName(g_entries[g_f4s.list[k]]) : "");
            TileFloat(t, kTrAlpha, !has || ic ? 0.f : lit ? 255.f : dim ? 100.f : 190.f);
        }
        g_f4s.shownSel = g_f4s.sel, g_f4s.shownFirst = g_f4s.first, g_f4s.shownSub = sub;
    }
    // the breadcrumb from the strip's name, whenever that changes (a page step can refresh the cards before
    // StripShow names the new page: menu_keys_test's "DEFENSE > TRAPS" on Turrets)
    const size_t at = g_strip.shown.find(": ");
    const std::string crumb = Upper(at != std::string::npos ? g_strip.shown.substr(0, at) + " > " + g_strip.shown.substr(at + 2)
                                                            : g_strip.shown);
    if (force || crumb != g_f4s.crumb)
        TileText(F4Tile("NVWS_F4Crumb"), crumb), g_f4s.crumb = crumb;
    const std::string hint = F4Hint();  // the keys by the state
    if (force || hint != g_f4s.hint)
        SetHint(hint);
    if (FreeBarUp())
        FreeName();  // free build mode: the held or aimed piece's name alone (no BUILD WITH box)
    else if (force || e != g_f4s.shownEntry)
    {
        F4Info(e);
        g_f4s.shownEntry = e;
    }
    DWORD now = GetTickCount();
    if ((force || g_f4s.totalsAt == 0 || now - g_f4s.totalsAt > 500) && (int)(now - g_f4s.stressUntil) > 0)
    {
        F4Stats();
        g_f4s.totalsAt = now;
    }
    F4Place();
}

// The game's HUD hidden while F4's layout is up (F4 hides its own in workshop mode): HUDMainMenu's visibility override
// mask (+0x1C0, HUDMainMenu::UpdateVisibilityState 0x00771700 ANDs it into the mode's mask and shows the HUD's parts,
// tiles 59-78 and 86, by its bits) cleared but for g_hudKeep, put back as it was after. Our own tiles are the HUD's
// root's children, not any of those parts, so they stay.
int g_hudHide = 1;          // ws_menu_hudhide 0|1
UInt32 g_hudKeep = 0x100;   // ws_menu_hudhide 1 KEEP: the parts' bits left on (0x100: Messages, moved: HudMessagesAt).
                            // Not the crosshair (0x40), though F4 keeps its dot: with it shown, a test froze
                            // twice in a row in Havok (removeReference's lock) as free build mode began, just after the
                            // menu's preview was deleted; with it hidden, it passed
bool g_hudHidden = false;
UInt32 g_hudSaved = 0;
float g_hudMsgX = 0.f, g_hudMsgY = 0.f;  // the messages' place before (put back with the HUD)
bool g_hudMsgMoved = false;
int g_hudHides = 0;         // tests
void HudHide(bool hide)
{
    hide = hide && g_hudHide;
    char* hud = *(char**)0x011D96C0;  // HUDMainMenu (clutter::HudMenu)
    if (!hud || hide == g_hudHidden)
        return;
    UInt32& mask = *(UInt32*)(hud + 0x1C0);
    void* msgs = ((void**)(hud + 0x28))[67];  // Messages (the part bit 0x100 shows)
    if (hide)
    {
        g_hudSaved = mask, mask &= g_hudKeep, g_hudHides++;
        g_hudMsgX = TileGetFloat(msgs, kTrX), g_hudMsgY = TileGetFloat(msgs, kTrY);
    }
    else
    {
        mask = g_hudSaved;
        if (msgs && g_hudMsgMoved)
            TileFloat(msgs, kTrX, g_hudMsgX), TileFloat(msgs, kTrY, g_hudMsgY);
        g_hudMsgMoved = false;
    }
    g_hudHidden = hide;
    ((void(__cdecl*)(int))0x00771700)(1);
    Log("menu: the game's HUD %s (mask %08X)", hide ? "hidden" : "back", mask);
}
// the game's messages (F4Place, each frame while its HUD is hidden): at the left under the piece's box, clear of the
// stat bar where New Vegas shows them
void HudMessagesAt(float x, float top)
{
    char* hud = *(char**)0x011D96C0;
    if (!hud || !g_hudHidden)
        return;
    if (void* msgs = ((void**)(hud + 0x28))[67])
        TileSet(msgs, kTrX, x), TileSet(msgs, kTrY, top), g_hudMsgMoved = true;
}

void CardStep(int d)
{
    if (g_f4s.list.empty())
        return;
    g_f4s.sel = std::max(0, std::min(g_f4s.sel + d, (int)g_f4s.list.size() - 1));
    g_f4s.selBySub[g_f4s.sub] = g_f4s.sel;
    g_f4s.steps++;
    F4Refresh(false);
}

// entry e selected (its subcategory shown first if it isn't): the tests' ws_menu_rselect
bool F4Select(int e)
{
    if (!g_f4s.root || e < 0 || e >= (int)g_entries.size())
        return false;
    StripIndex();
    int sub = e < (int)g_strip.entrySub.size() ? g_strip.entrySub[e] : -1;
    if (sub >= 0 && sub != g_sub)
        StripGo(sub);
    F4Refresh(false);
    auto at = std::find(g_f4s.list.begin(), g_f4s.list.end(), e);
    if (at == g_f4s.list.end())
        return false;
    g_f4s.sel = (int)(at - g_f4s.list.begin());
    g_f4s.selBySub[g_f4s.sub] = g_f4s.sel;
    F4Refresh(false);
    return true;
}

// Up / Down: the page before or after, on into the category before or after past the first or last page (F4's "types
// and construction materials")
void StripFlow(int d)
{
    StripIndex();
    if (g_strip.cats.empty())
        return;
    int c, p;
    StripWhere(g_sub, c, p);
    if (c < 0)
        c = 0, p = 0;
    const int nc = (int)g_strip.cats.size();
    p += d;
    if (p < 0)
        c = (c + nc - 1) % nc, p = (int)g_strip.pages[c].size() - 1;
    else if (p >= (int)g_strip.pages[c].size())
        c = (c + 1) % nc, p = 0;
    StripGo(g_strip.pages[c][p]);
    g_strip.pageSteps++;
}

// the entry the bar has selected (-1: none)
int Selected() { return g_f4s.list.empty() ? -1 : g_f4s.list[g_f4s.sel]; }

// ---------------------------------------------------------------------------------------------------
// Free build mode: build mode with the bar down, where build's keys act on placed pieces (G move, Z store, X scrap),
// power's T (wire) and clutter's R (scrap). E brings the bar up (on the last page), Return places another of the last
// pick (F4 keeps it), and Tab leaves build mode, as does walking away from the workbench. Any activation by the player
// is swallowed meanwhile (E doesn't open doors or sit in chairs), and the Pip-Boy is disabled so Tab is ours
// (DisablePlayerControls 0 1: the Pip-Boy alone;
// a save made meanwhile is remembered, and loading it enables the Pip-Boy again). The keys stay on the HUD
// (menuinfo::FreeHud). Keys go through build::KeyPressed.
// Leaving the build area, as F4's CheckPlayerPosition (0x140217400, the lead's audit): past fItemPlacementRadius (5000)
// from the workshop a HUD message (sWorkshopOutsideBuildableAreaMessage) starts a fPlayerOutsideBuildAreaTimerDuration
// (5 s) countdown; back inside, it is cancelled with a message (sWorkshopAutExitCanceledMessage); run out, a message
// (sWorkshopLeaveWorkshopModeMessage) and workshop mode ends. The messages are ours, not the game's text. Until Wave 14
// ours left at once at 4000. Measured from the open workbench, as before (F4 measures from its workshop ref).
const float kWorldLeaveDist = 5000.f;  // fItemPlacementRadius
const UInt32 kStartMenuID = 1013;
const char* kPipOffList = "Data\\NVWorkshop\\pipoff_saves.txt";  // saves made with the Pip-Boy disabled by us
std::string g_enablePipAfterLoad;  // the save being loaded is one of them

void SetPip(bool off)
{
    if (off == g.pipOff)
        return;
    g.pipOff = off;
    RunCmd(nullptr, off ? "DisablePlayerControls 0 1 0 0 0 0 0" : "EnablePlayerControls 0 1 0 0 0 0 0");
    Log("menu: Pip-Boy %s", off ? "disabled (free build mode: Tab leaves)" : "enabled");
}

bool PipOffSave(const std::string& save, bool add)
{
    std::string path = g_dir + kPipOffList;
    std::vector<std::string> lines;
    ReadLines(path, lines);
    for (const std::string& l : lines)
        if (_stricmp(l.c_str(), save.c_str()) == 0)
            return true;
    if (add)
        if (FILE* f = fopen(path.c_str(), "a"))
        {
            fprintf(f, "%s\n", save.c_str());
            fclose(f);
        }
    return false;
}

// a save written over one of those with the controls on: off the list, or every later load of that name (quicksave,
// autosave) would turn on controls a quest had turned off
void PipOffForget(const std::string& save)
{
    std::string path = g_dir + kPipOffList;
    std::vector<std::string> lines;
    ReadLines(path, lines);
    const size_t n = lines.size();
    lines.erase(std::remove_if(lines.begin(), lines.end(),
                               [&](const std::string& l) { return _stricmp(l.c_str(), save.c_str()) == 0; }),
                lines.end());
    if (lines.size() == n)
        return;
    if (FILE* f = SideOpen(path))
    {
        for (const std::string& l : lines)
            fprintf(f, "%s\n", l.c_str());
        SideClose(f, path);
    }
}

std::string FreeHudLine()
{
    std::string s = "Build mode: E menu, G move, Z store, X scrap, R scrap clutter, T wire, Tab exit";
    if (g.lastEntry >= 0 && g.lastEntry < (int)g_entries.size())
        s += ", Return another " + g_entries[g.lastEntry].label;
    return s;
}

void EnterWorld()
{
    g.world = true;
    g.worldAt = GetTickCount();
    g.worldEnters++;
    build::SetMode(true);
    const int keys[] = {'G', 'Z', 'X', 'T', 'E', VK_TAB, VK_BACK, VK_RETURN};
    for (int vk : keys)
        build::KeyPressed(vk);  // a key still down from the drop or from closing the menu isn't a press here
    Log("menu: free build mode");
}

void LeaveWorld()  // to the menu: build mode stays on
{
    WalkClose("free build mode left");
    g.world = false;
    build::SetMode(false);
    menuinfo::FreeHud("");
}

// Return in free build mode: another of the last pick, paid as any piece (ws_stock.inc)
void Again()
{
    int e = g.lastEntry;
    if (e < 0 || e >= (int)g_entries.size())
        return;
    UInt32 piece = FullID(g_entries[e].pieces[0]);
    std::string why = build::Shortfall(piece, OpenSite());
    if (!why.empty() && !build::StoredHere(piece))
    {
        build::Msg("Can't build %s: short of %s", g_entries[e].label.c_str(), why.c_str());
        return;
    }
    Log("menu: Return in free build mode: another %s", g_entries[e].label.c_str());
    PickEntry(e);  // held in free build mode (PickEntry)
}

// ---- The live preview's piece (see g_liveBG above)
struct Preview
{
    int on = 1;             // ws_menu_preview 0|1
    int entry = -1;         // the entry held as the preview (-1: none)
    UInt32 base = 0;        // its piece
    UInt32 ref = 0;         // its ref, once captured
    int want = -1;          // the selection's entry
    DWORD wantAt = 0;       // when the selection last moved
    bool discard = false;   // gone while its ref wasn't captured yet: put back once it is
    DWORD discardAt = 0;
    DWORD endedAt = 0;      // the last one put back: the next waits kSwapGap (a freed ref id is given out again)
    int shows = 0, adopts = 0, ends = 0, orphans = 0;
} g_prev;

// the hold is the preview's and build has taken its ref (build::Cancel deletes it then; before, it can't)
bool PreviewReady() { return g_hold.active && !g_hold.pendingCapture && g_hold.refID && build::HeldRef() == g_hold.refID; }

void PreviewEnd(const char* why)
{
    if (g_prev.entry < 0)
        return;
    if (PreviewReady())
        build::Cancel();
    else if (g_hold.active)
        g_prev.discard = true, g_prev.discardAt = GetTickCount();
    Log("menu: the preview of %s put back (%s)", g_entries[g_prev.entry].label.c_str(), why);
    g_prev.endedAt = GetTickCount();
    g_prev.entry = -1, g_prev.base = 0, g_prev.ref = 0;
    g_prev.ends++;
}

// Accept on the entry being previewed: its piece is the hold, in free build mode as a pick's
bool PreviewAdopt(int entry)
{
    if (g_prev.entry < 0)
        return false;
    if (g_prev.entry != entry || !g_hold.active)
    {
        PreviewEnd("another piece picked");
        return false;
    }
    g.placing = true;
    g.lastEntry = entry;
    g.lastPickBase = g_prev.base;
    Log("menu: picked the preview's %s (%08X): in hand", g_entries[entry].label.c_str(), g_prev.base);
    g_prev.entry = -1, g_prev.base = 0, g_prev.ref = 0;
    g_prev.adopts++;
    if (g.buildMode && !g.world)
        EnterWorld();
    return true;
}

// the bar up: the selected entry's piece held where the hold puts it, swapped once the selection settles
void PreviewTick()
{
    DWORD now = GetTickCount();
    int e = Selected();
    if (e != g_prev.want)
        g_prev.want = e, g_prev.wantAt = now;
    if (g_prev.entry >= 0)
    {
        if (PreviewReady())
            g_prev.ref = g_hold.refID;
    }
    if (!g_prev.on || g.placing || g_prev.discard || e == g_prev.entry || now - g_prev.wantAt < 150)
        return;
    if (g_hold.active && (g_prev.entry < 0 || !PreviewReady()))
        return;  // another hold, or the preview's ref not captured yet: the swap waits
    if (g_prev.entry >= 0)
        PreviewEnd("the selection moved");
    if (e < 0 || g_entries[e].pieces.empty() || now - g_prev.endedAt < 250)
        return;  // the next one a few frames after the last went
    const Entry& en = g_entries[e];
    UInt32 id = FullID(en.pieces[en.pieces.size() > 1 ? now % en.pieces.size() : 0]);
    if (!id || !LookupForm(id))
        return;
    StartPlacement(id);
    g_prev.entry = e, g_prev.base = id, g_prev.ref = 0;
    g_prev.shows++;
    Log("menu: the preview: %s (%08X)", en.label.c_str(), id);
}

// a preview that went while its ref wasn't captured: put back as soon as it is (or given up after 3 s)
void PreviewDiscardTick()
{
    if (!g_prev.discard)
        return;
    if (!g_hold.active)
        g_prev.discard = false;
    else if (PreviewReady())
    {
        build::Cancel();
        g_prev.discard = false;
    }
    else if (GetTickCount() - g_prev.discardAt > 3000)
    {
        Log("menu: a preview's piece was never captured: its hold given up");
        build::Cancel();
        g_prev.discard = false;
        g_prev.orphans++;
    }
}

// E in build mode, read twice: the game's input (the core's KeyPressed) and the keyboard as xNVSE's DIHook has it
// before any DisableKey (the core's RawKeyDown). Either edge is a press, once. And a press that nothing took (free build
// mode, the bar, or build's hold) is logged with the state: the creator's playtest (11 Dec) twice placed
// a large piece and then no "E in free build mode" came at all, which the lab didn't reproduce (menu_inside_test).
struct EWatch
{
    bool rawPrev = false;
    bool edge = false;      // pressed this frame (either source)
    bool rawOnly = false;   // this frame's edge was the keyboard's alone
    bool skipGame = false;  // a raw-only press taken: the game's late edge for the same press is not another
    bool taken = false;     // something took this frame's press
    bool holdAtStart = false;
    int rawOnlyPresses = 0, lost = 0;
} g_ew;

void EWatchFrame()
{
    const bool raw = ::RawKeyDown('E');
    const bool rawEdge = raw && !g_ew.rawPrev;
    g_ew.rawPrev = raw;
    bool game = build::KeyPressed('E');
    if (game && !rawEdge && g_ew.skipGame)
        game = false;  // the same press, seen a frame late through the game's input
    g_ew.skipGame = false;
    g_ew.edge = rawEdge || game;
    g_ew.rawOnly = rawEdge && !game;
    if (g_ew.rawOnly)
        g_ew.skipGame = true, g_ew.rawOnlyPresses++;
    g_ew.taken = false;
    g_ew.holdAtStart = g_hold.active;
}

bool EPressed()
{
    if (g_ew.edge && g_ew.rawOnly)
        Log("menu: E on the keyboard but not in the game's input this frame (taken anyway)");
    return g_ew.edge;
}

void ETaken() { g_ew.taken = true; }

// ---- The walking bar (g_walk above): shown, hidden, its keys
// another menu or the console up (the Pip-Boy, the pause menu, a dialog): the bar hides and its keys rest
bool WalkOtherMenu()
{
    void* im = *(void**)0x011D8A80;
    const int top = im ? ((int(__thiscall*)(void*))0x00714f00)(im) : 0;  // InterfaceManager::GetTopEnterStackEntry
    return (top != 0 && top != 1004) || ((bool(__cdecl*)())0x00703d50)();  // (ws_page.inc's MenuMode)
}
// Build mode's keys belong to something else this frame: the console, or a menu that isn't one of ours (the pause menu,
// the level-up menu, a message box). The review, 21 Dec: a click in the level-up menu placed and paid for the next copy,
// and typing in the console stored, moved and scrapped pieces.
bool KeysElsewhere()
{
    if (((bool(__cdecl*)())0x00703d50)())
        return true;
    return WalkOtherMenu();
}
void WalkTiles(bool show)
{
    g_walk.shown = show;
    if (g_f4s.root)
        TileFloat(g_f4s.root, kTrVisible, show ? 1.f : 0.f);
}
// POV switching (the wheel's zoom) off while the bar is up; movement off while Shift is held (WASD browse)
void WalkControls(bool pov, bool move)
{
    g_walk.povWant = pov;  // (HoldControls switches it: a piece held in free build mode wants it off too)
    if (move != g_walk.moveOff)
        RunCmd(nullptr, move ? "DisablePlayerControls 1 0 0 0 0 0 0" : "EnablePlayerControls 1 0 0 0 0 0 0"), g_walk.moveOff = move;
}
bool WalkOpen()
{
    if (g_walk.up || !g.buildMode)
        return false;
    if (!g.world)
        EnterWorld();
    StripIndex();
    if (g_strip.cats.empty())
        return false;
    FreeBarOff();  // (the same tiles: the walking bar shows them all again)
    g_walk.up = true;
    g_f4s.root = nullptr;
    StripGo(g_sub >= 0 ? g_sub : StripFirstSub());
    if (void* hud = HudTile())
        F4Layout(hud);  // (finds the HUD's tiles again, or loads them the first time)
    if (!g_f4s.root)
    {
        Log("menu: the walking bar didn't load (HUD tile %p)", HudTile());
        g_walk.up = false;
        return false;
    }
    SetHint(F4Hint());
    WalkTiles(true);
    WalkControls(true, false);
    F4Refresh(true);
    menuinfo::FreeHud("");
    for (int vk : {VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_PRIOR, VK_NEXT, VK_RETURN, VK_TAB, (int)'E'})
        build::KeyPressed(vk);  // a key still down from opening it isn't a press in it
    g_walk.opens++;
    g_count.opens++;
    Log("menu: the walking bar up (on %s; screen %.0f wide)", g_strip.shown.c_str(), g_f4s.W);
    return true;
}
void WalkClose(const char* why)
{
    if (!g_walk.up)
        return;
    PreviewEnd(why);
    if (g.placing && g_hold.active)  // the copy in hand after a placing goes back too
        build::Cancel();
    WalkTiles(false);
    WalkControls(false, false);
    g_walk.up = false;
    g_f4s.root = nullptr;  // (the tiles stay on the HUD, hidden; WalkOpen finds them again)
    g_walk.closes++;
    Log("menu: the walking bar closed (%s)", why);
}
// Once a frame: POV switching off while the bar is up or a piece is held in free build mode (the wheel pushes and pulls
// the piece, as F4's ZoomIn / ZoomOut do in workshop mode, instead of zooming the camera); looking off in adjust mode
// (E held: the mouse moves the piece). Both back on as soon as neither holds, or another menu is up.
const UInt32 kAutoMove = 0x652;  // PlayerCharacter::autoMove (bool), Auto-Move's toggle (Q)
int g_autoMoveCleared = 0, g_autoMoveQ = 0;  // NoAutoMove's counts (ws_menu_automove)
void NoAutoMove();
void HoldControls()
{
    const bool other = WalkOtherMenu();
    const bool pov = !other && g.buildMode && g.world && (g_walk.povWant || g_hold.active);
    const bool look = !other && g_hold.active && g_hold.adjust;
    const bool roll = !other && g_walk.up;
    if (pov != g_walk.povOff)
        RunCmd(nullptr, pov ? "DisablePlayerControls 0 0 0 1 0 0 0" : "EnablePlayerControls 0 0 0 1 0 0 0"), g_walk.povOff = pov;
    if (look != g_walk.lookOff)
        RunCmd(nullptr, look ? "DisablePlayerControls 0 0 0 0 1 0 0" : "EnablePlayerControls 0 0 0 0 1 0 0"), g_walk.lookOff = look;
    if (roll != g_walk.rollOff)
        RunCmd(nullptr, roll ? "DisablePlayerControls 0 0 0 0 0 1 0" : "EnablePlayerControls 0 0 0 0 0 1 0"), g_walk.rollOff = roll;
    if (!g_hold.active)
        g_hold.adjust = false;
    NoAutoMove();
}

// New Vegas's auto-move is off in build mode. Its key is Q by default (FalloutPrefs.ini "Auto Move=0010FFFF", DIK_Q),
// the key build mode uses to turn a held piece, recentre in adjust mode and start a supply line. The player's input
// (InputPlayer 0x009466d0, playercharacter.cpp: `if (input->FUN_00a24660(11, 1)) autoMove = !autoMove;`, the byte
// PlayerCharacter+0x652: 0x946acf..0x946ae3) flipped it on every such Q, and the player walked on by itself until a
// movement key was pressed (the creator's playtest, 21 Dec: "my character moves constantly when really they
// shouldn't"). Our frame handler runs before the game reads its input (the 10 Dec cleared-W test), so a Q pressed
// in build mode flips the byte first and the game's own toggle flips it back; and the byte is held at 0 every frame
// in build mode in case the two ever see the press in different frames (one frame of auto-move at most).
void NoAutoMove()
{
    UInt8* p = (UInt8*)Player();
    if (!p || !g.buildMode)
        return;
    if (p[kAutoMove])
    {
        p[kAutoMove] = 0;
        ++g_autoMoveCleared, ++g.autoMoveStops;
    }
    if (::KeyPressed('Q') && !WalkOtherMenu())
        p[kAutoMove] = 1, ++g_autoMoveQ, ++g.autoMoveStops;  // the game's toggle on this Q brings it back to 0
}

// Fallout 4's store and scrap confirm boxes (f4_store_confirm, f4_scrap_confirm): free build mode's Z and X ask
// first, in the game's own message box (ShowButtonDialog, as the fallback menu). Store: "Store <piece> in the
// workbench?" Yes / No. Scrap: "Scrap <piece>?" with the components that come back, Scrap / Cancel. E or Return
// answers yes and Tab no (F4: Enter, Tab), or a click on a button. ws_menu_confirm 0: Z and X act at once again.
// The world's own clutter asks too (3; the creator, 21 Dec): Fallout 4 has one box for both (RequestScrapRef 0x140213350:
// "Scrap <the ref's name>?", what comes back, SCRAP), and a scrapped tree or car can't be built again.
struct Confirm
{
    int what = 0;     // 0 none, 1 store, 2 scrap, 3 scrap the world's own clutter, 4 a loose thing, 5 only told (Tell)
    UInt32 ref = 0;
    int answer = -1;  // the button pressed (OnConfirm, or our keys), acted on in ConfirmTick
    bool seen = false;  // the box has been up
    DWORD at = 0;
    std::string text;
    int asks = 0, yes = 0, no = 0;  // tests
} g_confirm;
int g_confirmOn = 1;
DWORD g_confirmDoneAt = 0;
// a box up, or answered in the last 0.3 s: build's keys and clicks wait (a click on Cancel isn't a place)
bool ConfirmBusy() { return g_confirm.what != 0 || GetTickCount() - g_confirmDoneAt < 300; }
void __cdecl OnConfirm()
{
    char* im = *(char**)0x011d8a80;  // InterfaceManager: the pressed button at +0xE4 (OnButton)
    if (g_confirm.what && g_confirm.answer < 0)
        g_confirm.answer = im ? *(UInt8*)(im + 0xE4) : 1;
}
// the menu's entry a piece is of, or -1: the one it leads, else one it is a variant in (the menu places any of them at random)
int EntryOf(UInt32 base)
{
    int as = -1;
    for (int i = 0; i < (int)g_entries.size(); ++i)
        for (size_t k = 0; k < g_entries[i].pieces.size(); ++k)
            if (FullID(g_entries[i].pieces[k]) == base)
            {
                if (k == 0)
                    return i;
                if (as < 0)
                    as = i;
            }
    return as;
}
// the piece's name as its card has it ("Machine Gun Turret"), else the base's own
std::string PieceTitle(UInt32 base)
{
    const int e = EntryOf(base);
    return e >= 0 ? CardName(g_entries[e]) : build::ItemName(base);
}
// build's Z (1) and X (2) on the piece under the crosshair: true if the box took the key
bool ConfirmAsk(int what, void* ref)
{
    if (!g_confirmOn || !ref || !g.buildMode || !(g.world || what >= 3))
        return false;
    if (g_confirm.what)
        return true;  // one box at a time
    void* b = BaseForm(ref);
    const UInt32 base = b ? FormID(b) : 0;
    const std::string name = PieceTitle(base);
    std::string text;
    if (what == 4)
        text = "Scrap " + loose::Name(ref) + "?" + loose::YieldText(ref);
    else if (what == 1)
        text = "Store " + name + " in the workbench?";
    else if (what == 3)
        text = clutter::ScrapQuestion(base);
    else
    {
        text = "Scrap " + name + "?";
        for (const auto& it : build::ScrapOf(base))
            if (it.second > 0)
                text += "\n" + build::ItemName(it.first) + " (" + std::to_string(it.second) + ")";
    }
    g_confirm = Confirm{what, FormID(ref), -1, false, GetTickCount(), text, g_confirm.asks + 1, g_confirm.yes,
                        g_confirm.no};
    const char* yes = what == 1 ? "Yes" : "Scrap";
    const char* no = what == 1 ? "No" : "Cancel";
    bool ok = ((ShowButtonDialogFn)0x00703e80)(text.c_str(), nullptr, nullptr, OnConfirm, 0, 0x17, 0.f, 0.f, yes, no,
                                               nullptr);
    std::string t = text;
    std::replace(t.begin(), t.end(), '\n', ' ');
    Log("menu: confirm %s %08X [%s]%s", what == 1 ? "store" : "scrap", g_confirm.ref, t.c_str(), ok ? "" : ": no box");
    if (!ok)
        g_confirm.what = 0;
    return ok;
}
// something to read while build mode is on (ws_tips.inc): one button, the same keys. False: not now
bool Tell(const char* text)
{
    if (!g.buildMode || g_confirm.what || MessageBoxOpen())
        return false;
    g_confirm = Confirm{5, 0, -1, false, GetTickCount(), text, g_confirm.asks, g_confirm.yes, g_confirm.no};
    if (!((ShowButtonDialogFn)0x00703e80)(text, nullptr, nullptr, OnConfirm, 0, 0x17, 0.f, 0.f, "OK", nullptr))
        g_confirm.what = 0;
    return g_confirm.what != 0;
}
// once a frame: the answer acted on. True while the box is up (Tick does nothing else that frame: E, Return and Tab
// are the box's)
bool ConfirmTick()
{
    if (!g_confirm.what)
        return false;
    const bool box = MessageBoxOpen();
    if (box)
        g_confirm.seen = true;
    if (g_confirm.answer < 0 && box)
    {
        if (build::KeyPressed(VK_RETURN) || build::KeyPressed('E'))
            g_confirm.answer = 0;
        else if (build::KeyPressed(VK_TAB) || g_escape)
            g_confirm.answer = 1;
        if (g_confirm.answer >= 0)
            RunCmd(nullptr, "CloseActiveMenu");
    }
    if (g_confirm.answer < 0)
    {
        if (box || (!g_confirm.seen && GetTickCount() - g_confirm.at < 1500))
            return true;
        g_confirm.answer = 1;  // closed some other way: no
    }
    g_escape = false;
    const bool yes = g_confirm.answer == 0;
    void* r = LookupForm(g_confirm.ref);
    Log("menu: confirm %s %08X: %s", g_confirm.what == 1 ? "store" : "scrap", g_confirm.ref, yes ? "yes" : "no");
    if (yes && r)
    {
        build::g_targetID = 0;
        if (g_confirm.what == 1)
            build::Store(r);
        else if (g_confirm.what == 3)
            clutter::ScrapByKey(g_confirm.ref);
        else if (g_confirm.what == 4)
            loose::Scrap(r);
        else
            build::Scrap(r);
    }
    if (g_confirm.what != 5)
        (yes ? g_confirm.yes : g_confirm.no)++;
    g_confirm.what = 0;
    g_confirmDoneAt = GetTickCount();
    for (int vk : {VK_RETURN, VK_TAB, (int)'E'})
        build::KeyPressed(vk);  // the answer's key isn't also a press in free build mode
    return true;
}

// Free build mode's F4 bar (F4 keeps its stat bar and button bar up in workshop mode whatever the state): the HUD's
// F4 tiles (the walking bar's, hud_f4.xml) with the stat bar, the name of the piece aimed at or held, and the keys for
// the state; the strip, breadcrumb and BUILD WITH box hidden (F4 shows the name alone when aiming at or moving a built
// piece). Free mode's own HUD line stays, under the stat bar with the game's messages (tests read it).
struct FreeBar
{
    bool up = false;
    std::string name, hint;
    bool info = false;  // the BUILD WITH box up (a new piece in hand)
    DWORD statsAt = 0;
    int shows = 0;  // tests
} g_free;
void* FreeRoot()
{
    void* hud = HudTile();
    return hud ? ((void*(__thiscall*)(void*, const char*))0x00a03da0)(hud, "NVWS_F4") : nullptr;
}
// the walking bar's part free mode doesn't show: the BUILD WITH box (free: hidden; else visible again, F4Info and
// F4Place set it as they need). The strip, its frame and arrows and the breadcrumb stay, as F4's (f4_move_mode,
// f4_store_confirm, f4_after_build)
void FreeBarParts(bool free)
{
    const float v = free ? 0.f : 1.f;
    for (const char* sfx : {"_fill", "_hi", "_t", "_b", "_l", "_r", "_t2", "_b2"})
        TileSet(F4Tile(std::string("NVWS_F4Info") + sfx), kTrVisible, v);
    for (const char* n : {"NVWS_F4Head", "NVWS_F4What"})
        TileSet(F4Tile(n), kTrVisible, v);
    for (int i = 0; i < kCostLines; ++i)
        TileSet(F4Tile("NVWS_F4Cost" + std::to_string(i)), kTrVisible, v),
            TileSet(F4Tile("NVWS_F4CostN" + std::to_string(i)), kTrVisible, v);
}
bool FreeBarUp() { return g_free.up && !g_walk.up; }
void FreeBarOff()
{
    if (!g_free.up)
        return;
    g_free.up = false;
    if (void* root = FreeRoot())
    {
        void* keep = g_f4s.root;
        g_f4s.root = root;
        FreeBarParts(false);
        TileText(F4Tile("NVWS_F4Name"), "");
        g_f4s.root = keep;
        if (!g_walk.up)
            TileFloat(root, kTrVisible, 0.f);
    }
    g_f4s.shownEntry = -2, g_f4s.hint.clear();  // the walking bar or the menu writes its own again
    g_free.info = false;
    g_free.name.clear(), g_free.hint.clear();
}
// the piece's name as the strip has it ("" for one that isn't on the menu)
std::string PieceName(UInt32 base)
{
    if (g_entries.empty())  // (asked before the menu was ever opened: "Destroyed: A PIECE.", 24 Dec)
        Load();
    const int e = EntryOf(base);
    return e >= 0 ? Upper(CardName(g_entries[e])) : "";
}
void FreeName()
{
    UInt32 base = 0, ref = build::HeldRef() ? build::HeldRef() : build::TargetRef();
    if (void* r = ref ? LookupForm(ref) : nullptr)
        if (void* b = BaseForm(r))
            base = FormID(b);
    // a new piece in hand: "NAME (N)" and the BUILD WITH box, as the walking bar's (F4: f4_placing_new,
    // f4_after_build); aiming at or moving a built piece: the name alone
    if (build::HeldKind() == 1 && base)
    {
        int e = -1;
        if (g.lastEntry >= 0 && g.lastEntry < (int)g_entries.size())
            for (UInt32 p : g_entries[g.lastEntry].pieces)
                if (FullID(p) == base)
                    e = g.lastEntry;
        if (e < 0)
            e = EntryOf(base);
        if (e >= 0)
        {
            if (!g_free.info || e != g_f4s.shownEntry)
                F4Info(e), g_f4s.shownEntry = e;
            if (!g_free.info)
                FreeBarParts(false);  // (shown again: F4Info and F4Place size it)
            g_free.info = true;
            g_free.name = "\x01";
            return;
        }
    }
    if (g_free.info)
        FreeBarParts(true), g_free.info = false, g_f4s.shownEntry = -1;
    const std::string name = base ? PieceName(base) : Upper(loose::Title());
    if (name != g_free.name)
        TileText(F4Tile("NVWS_F4Name"), name), g_free.name = name;
    g_f4s.shownEntry = -1, g_f4s.costLines = 0, g_f4s.whatShown = false;
}
std::string FreeHint()
{
    if (g_hold.adjust)  // E held: adjust mode (the mouse moves the piece)
        return "MOUSE) MOVE   C + MOUSE) LIFT   Q) RECENTER   RELEASE E) DONE";
    if (menuinfo::HoldHudLine().rfind("Wiring", 0) == 0)  // a wire started (power's T)
        return "T) CONNECT   T AT NOTHING) CANCEL   TAB) LEAVE";
    if (g_confirm.what)  // the box's keys (F4: Enter) SCRAP   Tab) CANCEL)
        return g_confirm.what == 1 ? "E) STORE   TAB) CANCEL" : "E) SCRAP   TAB) CANCEL";
    const int kind = build::HeldKind();
    if (kind == 0 && !g_hold.active)  // D3: a settler aimed at, or one commanded (ws_command.inc)
    {
        const std::string c = command::Hint();
        if (!c.empty())
            return c;
    }
    if (const std::string g = kind == 0 && !g_hold.active ? ghost::Hint() : ""; !g.empty())  // where a piece was destroyed
        return g;
    const std::string place = build::HeldCanPlace() ? "" : "~";  // greyed where it can't go (F4: a8, CanPlaceItem)
    if (kind == 2)  // moving a built piece: E drops it, Tab puts it back where it was, X scraps it (F4's R)
        return place + "E) PLACE   TAB) CANCEL   X) SCRAP   Q/C) ROTATE";
    if (kind == 1 || g_hold.active)  // a new piece in hand (Return's another): E builds it, Tab puts it back
        return place + "E) BUILD   TAB) CANCEL   Q/C) ROTATE   HOLD E) ADJUST";
    if (void* t = build::TargetRef() ? LookupForm(build::TargetRef()) : nullptr)
    {
        // aiming at a built piece (F4's a3): REPAIR in SELECT's place on a damaged one, greyed when it can't be paid
        // for (a6, a16); STORE, greyed too; SCRAP; a power item's wire hint, by its connection (a11, a23). Our keys: G picks it up,
        // R repairs (ws_daily), Z stores, X scraps, T wires. Looked up again only when the target changes or each 0.5 s.
        static UInt32 at = 0;
        static DWORD when = 0;
        static int rep = 0, wire = 0;
        const DWORD now = GetTickCount();
        if (FormID(t) != at || now - when > 500)
            at = FormID(t), when = now, rep = menuinfo::RepairState(t), wire = menuinfo::WireKind(t);
        std::string s = rep == 0 ? "G) SELECT" : rep == 1 ? "R) REPAIR" : "~R) REPAIR";
        s += rep == 0 ? "   Z) STORE   X) SCRAP" : "   ~Z) STORE   X) SCRAP";  // (Workshop::CanStoreRef: not a damaged one)
        if (wire)
            s += wire == 1 ? "   T) CONNECT INPUT" : wire == 2 ? "   T) CONNECT OUTPUT" : "   T) ATTACH WIRE";
        return s + "   TAB) LEAVE";
    }
    const std::string l = loose::Hint();
    return l.empty() ? "E) BUILD MENU   TAB) LEAVE" : l;
}
void FreeBarTick()
{
    if (g_walk.up || (WalkOtherMenu() && !g_confirm.what) || PipState())
    {
        FreeBarOff();
        return;
    }
    void* root = FreeRoot();
    if (!root && HudTile())  // the HUD's F4 tiles load with the walking bar's first opening, or here
    {
        F4Layout(HudTile());
        root = FreeRoot();
        g_f4s.root = nullptr;
    }
    if (!root)
        return;
    void* keep = g_f4s.root;
    g_f4s.root = root;
    bool force = false;
    if (!g_free.up)
        g_free.up = true, g_free.shows++, force = true, g_free.name = "\x01";
    TileSet(root, kTrVisible, 1.f);
    if (force)
        g_free.info = false, FreeBarParts(true);
    F4Refresh(force);  // the strip as it was left, the breadcrumb, the stats, the keys (F4Hint: FreeHint), F4Place
    if (!g_free.info)
        FreeBarParts(true);  // (after F4Place, which sizes the box whatever it holds)
    g_f4s.root = keep;
}

// the bar's keys and the preview, once a frame in free build mode while it is up
void WalkTick()
{
    if (WalkOtherMenu() || PipState())
    {
        if (g_walk.shown)
            WalkTiles(false), WalkControls(false, false);
        return;
    }
    if (!g_walk.shown)
        WalkTiles(true);
    // Shift browses the bar (F4's AlternateControlsKey), with movement off meanwhile, only when it goes down with no
    // movement key down, and until it is let go: it is New Vegas's Run key too, and pressed while walking it stopped
    // the player on the spot (the creator's playtest, 21 Dec: movement "bugged", "like my keys were sticky"). Running
    // stays running, whatever is pressed next.
    const bool shiftDown = ::KeyDown(VK_SHIFT);
    if (!shiftDown)
        g_walk.browse = false;
    else if (!g_walk.shiftWas)
        g_walk.browse = !::KeyDown('W') && !::KeyDown('A') && !::KeyDown('S') && !::KeyDown('D');
    g_walk.shiftWas = shiftDown;
    const bool shift = shiftDown && g_walk.browse;
    WalkControls(true, shift);
    F4Refresh(false);
    // the copy in hand after a placing is the selected piece's: browsing to another puts it back (the preview takes over)
    // (a hold that isn't the preview's is that copy: build started it, the drop's frame may have cleared g.placing)
    const int sel = Selected();
    const bool copy = g_hold.active && g_prev.entry < 0;
    if (copy && sel != g.lastEntry)
    {
        Log("menu: browsing away from the piece in hand: put back");
        build::Cancel();
        g.placing = false;
    }
    else if (copy)
        g.placing = true;
    PreviewTick();
    menuinfo::FreeHud(g.placing ? menuinfo::HoldHudLine() : "");
    // an arrow held repeats after 0.4 s, every 0.1 s (F4's Left / Right repeat; Up / Down too here)
    DWORD now = GetTickCount();
    int vk = 0;
    for (int k : {VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN})
        if (build::KeyPressed(k))
            vk = k, g_walk.repeatVk = k, g_walk.repeatAt = now + 400;
    if (!vk && g_walk.repeatVk)
    {
        if (!::KeyDown(g_walk.repeatVk))
            g_walk.repeatVk = 0;
        else if (now >= g_walk.repeatAt)
            vk = g_walk.repeatVk, g_walk.repeatAt = now + 100;
    }
    if (!vk && shift)  // Shift + W / S / A / D: browse (F4's AlternateControlsKey)
    {
        const int wasd[][2] = {{'W', VK_UP}, {'S', VK_DOWN}, {'A', VK_LEFT}, {'D', VK_RIGHT}};
        for (auto& k : wasd)
            if (build::KeyPressed(k[0]))
                vk = k[1], g_walk.shiftSteps++;
    }
    // (the wheel pushes and pulls the held piece, as F4's: HoldTick; it no longer steps the row here)
    if (vk == VK_LEFT || vk == VK_RIGHT)
        CardStep(vk == VK_LEFT ? -1 : 1), g_walk.steps++, build::Cue(build::kCueStep);
    else if (vk == VK_UP || vk == VK_DOWN)
        StripFlow(vk == VK_UP ? -1 : 1), F4Refresh(false), g_walk.steps++, build::Cue(build::kCueRow);
    else if (build::KeyPressed(VK_PRIOR) || build::KeyPressed(VK_NEXT))
        StripStep(::KeyDown(VK_PRIOR) ? -1 : 1), F4Refresh(false), g_walk.steps++, build::Cue(build::kCueRow);
    // Tab is F4's Cancel (WorkshopMenu::HandleEvent 0x140befe80: the new piece goes away into edit mode, ToggleEditMode):
    // the bar hides, the piece goes back, and free mode's keys (G move, Z store, X scrap, R repair, T wire) act on the
    // piece aimed at; Tab again leaves build mode. (13 Dec: one Tab leaving cost the creator the way to scrap; the
    // "can't tab out" was the bar left on screen after leaving, fixed in Leave.) G / Z / X / T / R on the bar do the same
    // as Tab and act at once.
    if (build::KeyPressed(VK_TAB))
    {
        Log("menu: Tab on the walking bar: closed (free build mode)");
        WalkClose("Tab");
        return;
    }
    for (int k : {'G', 'Z', 'X', 'T', 'R'})
        if (build::KeyPressed(k) && !(k == 'T' && search::Press()))  // (T tags what the held piece lacks, while it lacks some)
        {
            Log("menu: %c on the walking bar: bar hidden, the key acts on the aimed piece", k);
            WalkClose("edit key");
            return;
        }
    // E, Return or the left button: place (build's own keys: it places the held piece this frame, menu::Tick runs first).
    // The preview becomes a pick first: paid when it is placed.
    const bool place = EPressed() || ::KeyPressed(VK_RETURN) || ::KeyPressed(VK_LBUTTON);
    if (place)
    {
        ETaken();  // (build's own read of the key places; the menu takes nothing more from it)
        if (!copy && !(g_prev.entry == sel && PreviewReady()))
        {
            build::BlockPlaceKey();  // (the piece before is still in hand: not that one)
            g_walk.wantPlace = sel, g_walk.wantPlaceAt = now;
        }
        else if (g_prev.entry >= 0 && g_prev.entry == sel && PreviewReady())
        {
            PreviewAdopt(sel);
            g_walk.builds++;
            Log("menu: placing from the walking bar: %s", g_entries[sel].label.c_str());
        }
    }
    else if (g_walk.wantPlace >= 0)
    {
        if (g_walk.wantPlace != sel || now - g_walk.wantPlaceAt > 2000)
            g_walk.wantPlace = -1;  // browsed on, or it never came
        else if (g_prev.entry == sel && PreviewReady())
        {
            g_walk.wantPlace = -1;
            PreviewAdopt(sel);
            build::QueuePlaceKey();
            g_walk.builds++;
            Log("menu: placing from the walking bar: %s (E came before it was in hand)", g_entries[sel].label.c_str());
        }
    }
}


// a piece of the Structures menu (the hold's sinking by hand, SinkLimitOf)
bool InStructures(UInt32 baseID)
{
    static std::map<UInt32, bool> of;  // low 24 bits
    Load();
    if (of.empty())
        for (const Entry& e : g_entries)
            for (UInt32 id : e.pieces)
                of[id & 0xFFFFFFu] = of[id & 0xFFFFFFu] || e.menu == "Structures";
    auto it = of.find(baseID & 0xFFFFFFu);
    return it != of.end() && it->second;
}

// Adjust mode's steps (HoldTick): F4's IsLocationWithinBuildableArea (0x1401f47c0) checks the workshop's own build area;
// ours is the settlement's circle, as placing's and WorldLeaveCheck's (25 Dec: it was 5,000 from the bench).
bool InBuildArea(float x, float y)
{
    const settle::Settlement* s = settle::Get(OpenSite());
    return !s || !g.buildMode || (s->cx - x) * (s->cx - x) + (s->cy - y) * (s->cy - y) <= s->r * s->r;
}

// free build mode left by walking away from the bench
void WorldLeaveCheck()
{
    // the open bench (review34 R1): WorkbenchRef() is here's, and outside every area here is Wolfhorn, so a step over
    // the area's border measured from Wolfhorn's bench and left at once, before Tick's grace (review16 N3)
    void* b = WorkbenchOf(OpenSite());
    void* p = Player();
    if (!b || !p)
        return;
    const settle::Settlement* s = settle::Get(OpenSite());
    float *q = RefPos(b), *r = RefPos(p);
    float dx = (s ? s->cx : q[0]) - r[0], dy = (s ? s->cy : q[1]) - r[1];
    g_area.dist = sqrtf(dx * dx + dy * dy);
    const DWORD now = GetTickCount();
    if (s ? settle::Inside(*s, r) : g_area.dist <= kWorldLeaveDist)  // (5,000: fItemPlacementRadius, where a workshop has no area)
    {
        if (g_area.outsideAt)
        {
            g_area.outsideAt = 0, g_area.cancels++;
            build::Msg("Back in the build area: staying in workshop mode.");
            Log("menu: back in the build area (%.0f from its middle): the countdown cancelled", g_area.dist);
        }
        return;
    }
    if (!g_area.outsideAt)
    {
        g_area.outsideAt = now ? now : 1, g_area.warns++;
        build::Msg("Outside the build area: leaving workshop mode in %u seconds.", (unsigned)((g_area.ms + 500) / 1000));
        Log("menu: outside the build area (%.0f from its middle): leaving in %u ms", g_area.dist, (unsigned)g_area.ms);
    }
    else if (now - g_area.outsideAt >= g_area.ms)
    {
        g_area.outsideAt = 0, g_area.exits++;
        build::Msg("Left workshop mode.");
        Log("menu: outside the build area for %u ms: build mode off", (unsigned)g_area.ms);
        if (g_hold.active)  // a piece in hand goes back first (a new one unbuilt, a moved one where it was), as F4's exit
            build::Cancel();
        Leave();
    }
}

// The bar up, or what is missing said: without its files there is no other menu
void BarUp()
{
    g.wantShow = false;
    if (g_walk.up || (!g_entries.empty() && Slot() >= 0 && WalkOpen()))
        return;
    const char* why = g_entries.empty() ? "Data\\NVWorkshop\\menu.tsv is missing: run the NV Workshop setup again"
                      : Slot() < 0      ? "NVWorkshop.esp isn't loaded: turn it on in your plugin list"
                                        : "the HUD isn't ready: try again";
    Log("menu: no build menu: %s", why);
    build::Msg("NV Workshop: %s", why);
    Leave();
}

void WorldTick()
{
    // the Pip-Boy off in free build mode, and for a moment after it (the Tab that left reaches the game this frame or
    // the next: enabled at once, it opened the Pip-Boy, 10 Dec); the start menu (saving) gets it back meanwhile
    static DWORD pipUntil = 0;
    DWORD now = GetTickCount();
    bool menuUp = ((bool(__cdecl*)(UInt32))0x00702450)(kStartMenuID);
    if (g.world && g.buildMode)
        pipUntil = now + 500;
    bool tabDown = ::KeyDown(VK_TAB);  // the game's own input (the core's KeyDown): GetAsyncKeyState sees nothing fullscreen
    SetPip(!menuUp && (now < pipUntil || (g.pipOff && tabDown)));
    if (!g.world)
        return;
    if (!g.buildMode)
    {
        LeaveWorld();
        return;
    }
    // the build area's edge, whatever is in hand or up (F4's CheckPlayerPosition runs every frame in workshop mode)
    WorldLeaveCheck();
    if (!g.world || !g.buildMode)
    {
        FreeBarOff();
        return;
    }
    FreeBarTick();
    if (!g_walk.up && KeysElsewhere())
        return;
    // a held piece (G, Return, a pick): build's keys. Build places it with E too (since 10 Dec), and one E must not also
    // open the menu: menu::Tick runs before build::Tick and stops here while the hold is active, and the key edge
    // (the core's KeyPressed, one per frame) is gone by the next frame
    // the HUD line follows: a held piece's keys (place, rotate, put back), a started wire's, or free mode's own
    std::string held = menuinfo::HoldHudLine();
    // (Q's Auto-Move: NoAutoMove, in all of build mode since 21 Dec; it was cleared here only while a piece was held,
    // 10 Dec, and with no piece held Q still set the player walking)
    if (g_walk.up)  // the walking bar: its keys (WalkTick)
    {
        WalkTick();
        return;
    }
    if (g_hold.active || !held.empty())
    {
        menuinfo::FreeHud(held);
        // Tab with a piece held puts it back and stays in build mode, as Fallout 4's workshop does; a second Tab leaves
        if (g_hold.active && build::KeyPressed(VK_TAB))
        {
            build::PlaceBeforeTab();
            Log("menu: Tab holding a piece: put back");
            build::Cancel();
            g.tabPutBacks++;
            return;  // this frame's Tab edge is spent: free mode's own Tab (below) would leave build mode too
        }
        if (g_hold.active)
            return;
    }
    else
        menuinfo::FreeHud(FreeHudLine());
    if (EPressed() && command::TakeE())  // D3: E on a settler commands it; commanded, E gives the command
    {
        ETaken();
        return;
    }
    if (build::KeyPressed(VK_TAB) && command::TakeKey(VK_TAB))  // D3: Tab lets the commanded settler go, build mode stays
        return;
    if (EPressed())
    {
        ETaken();
        Log("menu: E in free build mode: the walking bar");
        BarUp();
        return;
    }
    if (build::KeyPressed(VK_TAB))
    {
        Log("menu: Tab in free build mode: leaving build mode");
        Leave();
        return;
    }
    if (build::KeyPressed(VK_RETURN))
    {
        Again();
        return;
    }
}

// every frame in the world (kMessage_MainGameLoop), after the placement hold's update
bool WorkshopOpen() { return g.buildMode; }

nvws::benches::LeaveGrace g_leaveGrace;  // review16 N3's grace (reset when build mode is left or a game loads)

#ifdef NVWS_TESTBUS
// 49d: ws_menu_goto's yaw, read a frame after its SetAngle. The set takes effect on the next frame, so the read in
// ws_menu_goto itself gave the previous call's set (the builder's round on a12c7d8fdd1, the Drive-in's four corners:
// the aim was right, each line's yaw lagged one call). Tick reads it two frames on (the bus runs at the frame's start,
// before Tick, so one frame on could still be the set's own); ws_menu_yaw prints it.
struct GotoYaw
{
    int frames = -1;    // Ticks since the set; -1: nothing pending
    float set = -1.f;   // the last set (-1: none)
    float read = -1.f;  // the yaw read after it (-1: not yet)
    int readAfter = 0;  // ... that many Ticks after the set
} g_gotoYaw;

float PlayerYawDeg()
{
    float yaw = fmodf(RefRot(Player())[2] * 57.29578f, 360.f);
    return yaw < 0.f ? yaw + 360.f : yaw;
}

void GotoYawTick()
{
    if (g_gotoYaw.frames < 0 || ++g_gotoYaw.frames < 2)
        return;
    g_gotoYaw.read = PlayerYawDeg(), g_gotoYaw.readAfter = g_gotoYaw.frames, g_gotoYaw.frames = -1;
}
#endif

void Tick()
{
#ifdef NVWS_TESTBUS
    GotoYawTick();
#endif
    ViewKeyTick();
    TabOurs();  // before anything here can end build mode
    EWatchFrame();
    HudHide(g.buildMode && ((g_walk.up && g_walk.shown) || g_free.up));
    if (ConfirmTick())  // a store or scrap box up, or answered this frame
    {
        FreeBarTick();
        return;
    }
    if (g_prev.entry >= 0 && !g_walk.up)
        PreviewEnd("the menu is gone");  // however it went
    PreviewDiscardTick();
    // New Vegas's idle vanity camera: after fAutoVanityModeDelay (120 s) without movement or look input the player's
    // update (0x00950340) swings the camera to third person, and until the player moves the game opens no Pip-Boy and
    // activates nothing (PlayerCharacter +0x64D). The creator stands still in build mode a lot, so its idle timer
    // (0x011E07C4, counted in the same update) stays at 0 in build mode, as F4's workshop has no vanity view.
    if (g.buildMode || g_hold.active)
        *(float*)kIdleTimer = 0.f;
    DWORD now = GetTickCount();
    const int here = settle::Current();
    const bool away = nvws::benches::LeaveBuild(g.buildMode, g_hold.active, g.openSite, here, !settle::All().empty());
    if (nvws::benches::LeaveDue(g_leaveGrace, away, now))
    {
        const settle::Settlement* from = settle::Get(g.openSite);
        const settle::Settlement* to = settle::Get(here);
        Log("menu: build mode left: the player left %s for %s (review16 N3)",
            from ? from->name.c_str() : "the settlement", to ? to->name.c_str() : "outside every settlement");
        ++g.leftBySite;
        g_leaveGrace = nvws::benches::LeaveGrace();
        Leave();
    }
    if (now >= g.nextBenchCheck)
    {
        g.nextBenchCheck = now + 2000;
        // the settlement the player is in gets its workbench (BENCHES.md D1), and an old save's is swapped for ours;
        // in an exterior cell only (review16 N1: Current() is by position alone)
        void* p = Player();
        float* pp = p ? RefPos(p) : nullptr;
        int c = settle::Current();
        if (c < 0 && settle::All().empty() && pp && fabsf(pp[0] - kRanch[0]) < 3000.f && fabsf(pp[1] - kRanch[1]) < 3000.f)
            c = 0;  // no clutter.txt: Wolfhorn alone, by its marker, as before
        void* pc = p ? ParentCell(p) : nullptr;
        const bool exterior = pc && !((bool(__thiscall*)(void*))0x00425fd0)(pc);  // TESObjectCELL::IsCellInterior
        const bool has = c >= 0 && exterior && g.autoBench && WorkbenchOf(c);
        const nvws::benches::BenchAct step = nvws::benches::PlanBench(c, exterior, g.autoBench, has,
                                                                       c >= 0 && BenchAt(c).old);
        unsigned heldMs = 0;
        DWORD heldKey = 0;
        const nvws::placer::Hold held = step == nvws::benches::kBenchPlace || step == nvws::benches::kBenchAdopt
                                            ? placer::Held(&heldMs, &heldKey)
                                            : nvws::placer::kFree;
        if (nvws::placer::AutoWaits(held))
        {
            // 51d: the workbench waits until the cells settle (round 51: Spring Mt's bench in the goto's snap frame)
            static DWORD loggedKey = 0;
            if (heldKey != loggedKey)
            {
                loggedKey = heldKey;
                const settle::Settlement* st = settle::Get(c);
                Log("menu: %s's workbench waits: %s (%u ms)", st ? st->name.c_str() : "the settlement",
                    nvws::placer::HoldName(held), heldMs);
            }
            g.nextBenchCheck = now + 250;
        }
        else if (step == nvws::benches::kBenchPlace)
            PlaceBench(c);
        else if (step == nvws::benches::kBenchAdopt)
            AdoptOldBench(c);
    }
    if (g.placing && !g_hold.active)
    {
        g.placing = false;
        if (g.buildMode && g.reopen)
        {
            if (!g.world)
                EnterWorld();  // F4: after a drop or cancel, free build mode (E brings the menu back, Return another)
        }
        else if (!g.reopen)
            Leave();
    }
    g_escape = false;
    HoldControls();
    WorldTick();
    if (g.buildMode && g.wantShow && !g_hold.active && !MessageBoxOpen() && !PipState())
        BarUp();
    // an E in build mode that nothing took (build's hold takes its own and logs it)
    if (g_ew.edge && !g_ew.taken && !g_ew.holdAtStart && !g_hold.active && g.buildMode)
    {
        g_ew.lost++;
        Log("menu: E in build mode, nothing took it: free %d bar %d wantShow %d pip %d pause %d placing %d raw-only %d",
            g.world, g_walk.up, g.wantShow, PipState(), ((bool(__cdecl*)(UInt32))0x00702450)(1013), g.placing, g_ew.rawOnly);
    }
}

// every NVSE message nvworkshop.cpp gets (PostLoad, PreLoadGame, OnRefSet3D, ...)
void OnMsg(NVSEMessage* msg)
{
    if (!msg)
        return;
    if (msg->type == kMessage_PostLoad)
    {
        InstallHook();
        InstallLeaveHooks();
        settle::BenchHook = WorkbenchOf;  // claiming's bench (ws_settlements.inc)
    }
    else if (msg->type == kMessage_SaveGame && msg->data)
    {
        // saved in build mode: controls it turned off are off in it
        if (g.pipOff || g.buildMode || g_walk.up || g_walk.povOff || g_walk.moveOff || g_walk.lookOff || g_walk.rollOff)
            PipOffSave((const char*)msg->data, true);
        else
            PipOffForget((const char*)msg->data);
    }
    else if (msg->type == kMessage_PostLoadGame && !g_enablePipAfterLoad.empty())
    {
        g_enablePipAfterLoad.clear();
        // the game saves the disabled controls (PlayerCharacter +0x680), and build mode turns off movement (Shift), the
        // Pip-Boy, fighting, sneaking, POV switching, looking (adjust mode) and the rollover text: all on again.
        // Only the Pip-Boy was until 21 Dec: a save with the bar up loaded with a player who couldn't fight (the review)
        RunCmd(nullptr, "EnablePlayerControls 1 1 1 1 1 1 1");
        Log("menu: a save made in build mode: the controls enabled again");
    }
    else if (msg->type == kMessage_PreLoadGame || msg->type == kMessage_ExitToMainMenu || msg->type == kMessage_NewGame)
    {
        if (msg->type == kMessage_PreLoadGame && msg->data && PipOffSave((const char*)msg->data, false))
            g_enablePipAfterLoad = (const char*)msg->data;
        g.pipOff = false;  // the loaded game's own state
        ViewKeyReset();
        g.buildMode = g.wantShow = g.placing = false;
        g_prev = Preview{};  // the hold went with the game (the core resets it)
        if (g_walk.up || g_walk.povOff || g_walk.moveOff || g_walk.lookOff || g_walk.rollOff)
            RunCmd(nullptr, "EnablePlayerControls 1 0 0 1 1 1 0");
        // the bars hidden first: the HUD lives on, and a load made in build mode left the bar up with the old game's numbers (26 Dec)
#ifdef NVWS_TESTBUS
        if (!g_leaveBar)
#endif
        {
            if (g_walk.up)
                WalkTiles(false), g_walk.up = false;
            FreeBarOff();
        }
        g_walk = Walk{};  // the bar's tiles: found again on the HUD (or loaded) next time
        g_f4s.root = nullptr;
        g_benches.clear();  // FF ids mean nothing in the next save; targets are only for the frame after placing
        g_leaveGrace = nvws::benches::LeaveGrace();
        g.openSite = -1;
        g.autoBench = true;  // 49f (review46 T1): a test's `ws_menu_bench del` doesn't carry into the next game
        g.scan = nvws::benches::ScanGate();
        if (g.world)
            build::SetMode(false);
        g.world = false;
        menuinfo::FreeHud("");
    }
}

#ifdef NVWS_TESTBUS
// a bus line: return 0 if not this feature's (the next feature, then the core verbs, get it), else as MyVerb does
int Verb(const std::vector<std::string>& t, const std::string& line, void* a, DWORD now)
{
    (void)line, (void)a, (void)now;
    const std::string& c = t[0];
    if (c.rfind("ws_menu", 0) != 0)
        return 0;
    if (c == "ws_menu_keys")  // ws_menu_keys [from] [n]: nonzero bytes of the game's input globals (*0x011F35CC), to see key states
    {
        UInt8* ig = *(UInt8**)0x011F35CC;
        int from = t.size() >= 2 ? (int)strtoul(t[1].c_str(), nullptr, 16) : 0;
        int n = t.size() >= 3 ? (int)strtoul(t[2].c_str(), nullptr, 16) : 0x300;
        std::string out;
        for (int i = from; ig && i < from + n; ++i)
            if (ig[i])
            {
                char b[24];
                snprintf(b, sizeof b, "%X=%02X ", i, ig[i]);
                out += b;
            }
        modlab::Out("ws_menu_keys %p: %s", ig, out.c_str());
        return 1;
    }
    if (c == "ws_menu_viewkey")  // tests: build modes opened, and views switched, by the view key in a settlement
    {
        ViewKeyValues();
        return 1;
    }
    if (c == "ws_menu_tabgate")  // ws_menu_tabgate 0|1: Tab kept from the Pip-Boy in build mode (1, the default)
    {
        g_tab.off = t.size() > 1 && t[1] == "0";
        modlab::Out("ws_menu_tabgate: %d", g_tab.off ? 0 : 1);
        return 1;
    }
    if (c == "ws_menu_tabdbg")  // the gate's state and the player's Pip-Boy key state (0x009673d0's fields)
    {
        char* pc = (char*)Player();
        modlab::Out("ws_menu_tabdbg: ours %d off %d until-now %d pip %d elapsed %.3f pressed %d ctlflags %02X lit %d e0780 %d world %d hold %d", g_tab.ours,
                    g_tab.off, (int)(g_tab.until - GetTickCount()), PipState(), pc ? *(float*)(pc + 0xD4C) : -1.f,
                    pc ? pc[0xD54] : -1, pc ? (UInt8)pc[0x680] : 0, *(UInt8*)0x011E0D70,
                    *(UInt8*)0x011E0780, g.world, g_hold.active);
        return 1;
    }
    if (c == "ws_menu_pipwhy")  // the Pip-Boy opener's conditions (0x0070F4E0), each 1 when it blocks
    {
        void* pc = Player();
        char* im = *(char**)0x011d8a80;
        if (!pc || !im)
            return 1;
        void** vt = *(void***)pc;
        int b1 = ((bool(__thiscall*)(void*, UInt32))0x005A03F0)(pc, 4);
        int b2 = ((bool(__thiscall*)(void*, int))vt[0x22C / 4])(pc, 0);
        int b3 = ((bool(__thiscall*)(void*))0x005737E0)(pc) != ((bool(__thiscall*)(void*))0x004EAF60)(pc);
        int b4 = ((bool(__thiscall*)(void*))0x0093A740)(pc);
        int b5 = ((bool(__thiscall*)(void*))0x005721E0)(pc);
        void* hud = *(void**)0x011D96C0;
        int b6 = hud ? ((bool(__thiscall*)(void*))0x0070F670)(hud) : 0;
        int b7 = !((bool(__thiscall*)(void*, void*))0x00716910)(im, nullptr);
        int b8 = ((bool(__thiscall*)(void*))vt[0x230 / 4])(pc);
        modlab::Out("ws_menu_pipwhy: ctlflag4 %d v22c %d cells %d ai %d 5721e0 %d hud %d topmenu %d v230 %d vats %08X e0780 %d time %.3f",
                    b1, b2, b3, b4, b5, b6, b7, b8, *(UInt32*)0x011F2250, *(UInt8*)0x011E0780,
                    ((float(__cdecl*)())0x008D1CF0)());
        return 1;
    }
    if (c == "ws_menu_preview")  // ws_menu_preview [0|1]: the live preview's piece on or off; its state
    {
        if (t.size() >= 2)
            g_prev.on = atoi(t[1].c_str());
        modlab::Out("ws_menu_preview %d: entry %d (%s) base %08X ref %08X held %08X; shows %d adopts %d ends %d orphans %d"
                    " discard %d", g_prev.on, g_prev.entry,
                    g_prev.entry >= 0 ? g_entries[g_prev.entry].label.c_str() : "-", g_prev.base, g_prev.ref,
                    g_hold.active ? g_hold.refID : 0, g_prev.shows, g_prev.adopts, g_prev.ends, g_prev.orphans,
                    g_prev.discard);
        return 1;
    }
    if (c == "ws_menu_f4")  // the cards' state
    {
        int e = g_f4s.root ? Selected() : -1;
        void* cr = F4Tile("NVWS_F4Crumb");
        const char* crumb = cr ? ((const char*(__thiscall*)(void*, UInt32))0x00a011f0)(cr, 0xFC4) : nullptr;
        modlab::Out("ws_menu_f4: up %d sub %d cards %d sel %d first %d entry %d (%s) steps %d layouts %d "
                    "crumb '%s' keys '%s'",
                    g_f4s.root ? 1 : 0, g_f4s.sub, (int)g_f4s.list.size(), g_f4s.sel, g_f4s.first, e,
                    e >= 0 ? g_entries[e].label.c_str() : "-", g_f4s.steps, g_f4s.layouts,
                    crumb ? crumb : "", F4Hint().c_str());
        const menuinfo::StatLine s = menuinfo::Stats();
        std::string st;
        for (int i = 0; i < kStats - 1; ++i)
            st += (i ? ", " : "") + std::string(menuinfo::kStatNames[i]) + " " + s.value[i];
        modlab::Out("ws_menu_f4 stats: %s", st.c_str());
        void* const root = g_f4s.root;
        g_f4s.root = root ? root : FreeRoot();
        modlab::Out("ws_menu_f4 size: %.2f shown, colour %.0f, said full %d times", g_f4s.sizeFrac,
                    TileGetFloat(F4Tile("NVWS_F4SizeFill"), ((UInt32(__cdecl*)(const char*))0x00a01860)("systemcolor")), g_f4s.fulls);
        g_f4s.root = root;
        return 1;
    }
    if (c == "ws_menu_area")  // ws_menu_area [SECONDS]: leaving the build area (its countdown's length for the tests)
    {
        if (t.size() >= 2)
            g_area.ms = (DWORD)(atof(t[1].c_str()) * 1000.f);
        const settle::Settlement* s = settle::Get(OpenSite());
        modlab::Out("ws_menu_area: radius %.0f, countdown %u ms, distance %.0f, outside %u ms; warns %d cancels %d exits %d",
                    s ? s->r : kWorldLeaveDist, (unsigned)g_area.ms, g_area.dist,
                    g_area.outsideAt ? (unsigned)(GetTickCount() - g_area.outsideAt) : 0u, g_area.warns, g_area.cancels,
                    g_area.exits);
        modlab::Out("ws_menu_area at: %.0f %.0f", s ? s->cx : 0.f, s ? s->cy : 0.f);
        return 1;
    }
    if (c == "ws_menu_adjust")  // F4's adjust mode and the wheel's push (HoldTick, build::PlaceKeyPressed): their state
    {
        void* b = WorkbenchOf(OpenSite());
        float* bp = b ? RefPos(b) : nullptr;
        modlab::Out("ws_menu_adjust: holding %d adjust %d push %.1f pan %.1f lift %.1f adjusts %d look-off %d pov-off %d "
                    "refused %d roll-off %d bench %.1f %.1f",
                    (int)g_hold.active, (int)g_hold.adjust, g_hold.push, g_hold.pan, g_hold.zOffset, g_hold.adjusts,
                    (int)g_walk.lookOff, (int)g_walk.povOff, g_hold.refusedSteps, (int)g_walk.rollOff,
                    bp ? bp[0] : 0.f, bp ? bp[1] : 0.f);
        return 1;
    }
    if (c == "ws_menu_walk")  // the walking bar's state
    {
        void* p = Player();
        float* pp = p ? RefPos(p) : nullptr;
        modlab::Out("ws_menu_walk: up %d shown %d pov-off %d move-off %d opens %d closes %d steps %d shift %d builds %d "
                    "player %.1f %.1f",
                    g_walk.up, g_walk.shown, g_walk.povOff, g_walk.moveOff, g_walk.opens, g_walk.closes,
                    g_walk.steps, g_walk.shiftSteps, g_walk.builds, pp ? pp[0] : 0.f, pp ? pp[1] : 0.f);
        return 1;
    }
    if (c == "ws_menu_f4font" || c == "ws_menu_f4fill")  // the next menu's font for every text / the boxes' fill alpha
    {
        int& v = c == "ws_menu_f4font" ? g_f4Font : g_f4Fill;
        if (t.size() >= 2)
            v = atoi(t[1].c_str());
        modlab::Out("%s %d", c.c_str(), v);
        return 1;
    }
    // ws_menu_f4stress: the longest texts the boxes can be given (a 3-line card name, a long piece name and line, six
    // long components, five rating lines), to check that nothing overlaps; the menu's own texts come back with the next
    // selection
    if (c == "ws_menu_f4stress")
    {
        if (!g_f4s.root)
        {
            modlab::Out("ws_menu_f4stress: F4's layout isn't up");
            return 1;
        }
        TileText(F4Tile("NVWS_F4Card0_text"), "Shack Mid-Floor Deck Corner Piece Long");
        TileText(F4Tile("NVWS_F4Card1_text"), "Supermutant-Proof Reinforced Concrete Wall");
        TileText(F4Tile("NVWS_F4Name"), "WAREHOUSE CONCRETE FOUNDATION CORNER STAIRS LONG PIECE");
        TileText(F4Tile("NVWS_F4What"), "Settlement: Defense 2, needs a settler assigned, power 3 from a generator");
        for (int i = 0; i < kCostLines; ++i)
            TileText(F4Tile("NVWS_F4Cost" + std::to_string(i)), ReqName("Anti-Ballistic Fiber Weave Component")),
                TileText(F4Tile("NVWS_F4CostN" + std::to_string(i)), "1234/1000");
        g_f4s.costLines = kCostLines, g_f4s.whatShown = true;
        for (int i = 0; i < kStats - 1; ++i)
            TileText(F4Tile("NVWS_F4Seg" + std::to_string(i) + "_value"), i == 6 ? "100" : "888!");
        TileText(F4Tile("NVWS_F4Crumb"), "DECORATIONS > PAINTINGS AND POSTERS");
        g_f4s.trend = 1, g_f4s.sizeFrac = 1.f;
        g_f4s.stressUntil = GetTickCount() + 20000;  // left as they are for 20 s
        modlab::Out("ws_menu_f4stress: set");
        return 1;
    }
    // ws_menu_f4check: every text shown and every box, in screen units; "overlap" for two texts that cross, "outside"
    // for a text past its box or a box past the screen
    // ws_menu_traitscan TILE: a tile of F4's layout's string traits, by id (finds an image's filename trait);
    // ws_menu_trfile HEX: the one TileFile writes
    if (c == "ws_menu_traitscan" && t.size() >= 2)
    {
        void* tl = F4Tile(t[1]);
        for (UInt32 id = 0xFA0; tl && id < 0x1010; ++id)
        {
            const char* str = ((const char*(__thiscall*)(void*, UInt32))0x00a011f0)(tl, id);
            if (str && *str)
                modlab::Out("ws_menu_traitscan %s %03X '%s'", t[1].c_str(), id, str);
        }
        modlab::Out("ws_menu_traitscan %s: %s (trfile %03X)", t[1].c_str(), tl ? "done" : "no such tile", g_trFile);
        return 1;
    }
    if (c == "ws_menu_confirm")  // ws_menu_confirm [0|1|yes|no]: the store and scrap boxes on or off, or answer the box
    {
        if (t.size() >= 2 && (t[1] == "yes" || t[1] == "no"))
            g_confirm.answer = g_confirm.what ? (t[1] == "yes" ? 0 : 1) : -1, RunCmd(nullptr, "CloseActiveMenu");
        else if (t.size() >= 2)
            g_confirmOn = atoi(t[1].c_str());
        std::string tx = g_confirm.text;
        std::replace(tx.begin(), tx.end(), '\n', '|');
        modlab::Out("ws_menu_confirm: on %d what %d ref %08X box %d asks %d yes %d no %d text '%s'", g_confirmOn,
                    g_confirm.what, g_confirm.ref, MessageBoxOpen() ? 1 : 0, g_confirm.asks, g_confirm.yes, g_confirm.no,
                    tx.c_str());
        modlab::Value("ws_menu_confirmwhat", (float)g_confirm.what);
        modlab::Value("ws_menu_confirmasks", (float)g_confirm.asks);
        return 1;
    }
    if (c == "ws_menu_freehud" && t.size() >= 2)  // ws_menu_freehud 0|1: free build mode's line in the corner (default 0)
    {
        menuinfo::g_freeHudDraw = atoi(t[1].c_str());
        modlab::Out("ws_menu_freehud %d", menuinfo::g_freeHudDraw);
        return 1;
    }
    if (c == "ws_menu_leavebar")  // as before 26 Dec: a load leaves the bar up, to see the fault
    {
        g_leaveBar = t.size() > 1 && t[1] == "1";
        return 1;
    }
    if (c == "ws_menu_freebar")  // free build mode's F4 bar: up, the name and keys shown
    {
        modlab::Out("ws_menu_freebar: up %d shows %d held %08X (kind %d) target %08X name '%s' keys '%s'", g_free.up ? 1 : 0,
                    g_free.shows, build::HeldRef(), build::HeldKind(), build::TargetRef(), g_free.name.c_str(),
                    g_free.up ? g_f4s.hint.c_str() : "");
        // the Info box as drawn: whose entry, its name and heading texts, the box shown (tests read the BUILD WITH box)
        auto str = [](const char* n) {
            void* tl = F4Tile(n);
            const char* v = tl ? ((const char*(__thiscall*)(void*, UInt32))0x00a011f0)(tl, 0xFC4) : nullptr;
            return std::string(v ? v : "");
        };
        void* keep = g_f4s.root;
        if (g_free.up || g_walk.up)
            if (void* hr = FreeRoot())
                g_f4s.root = hr;  // the HUD's copy (free mode, the walking bar)
        void* fill = F4Tile("NVWS_F4Info_fill");
        const std::string nm = str("NVWS_F4Name"), hd = str("NVWS_F4Head"), c0 = str("NVWS_F4Cost0"), wh = str("NVWS_F4What");
        const float bv = fill ? TileGetFloat(fill, kTrVisible) : -1.f;
        g_f4s.root = keep;
        modlab::Out("ws_menu_freebar info: on %d entry %d walk %d box %.0f name '%s' head '%s' cost0 '%s' what '%s'", g_free.info ? 1 : 0,
                    g_f4s.shownEntry, g_walk.up ? 1 : 0, bv, nm.c_str(), hd.c_str(), c0.c_str(), wh.c_str());
        modlab::Value("ws_menu_freebar", g_free.up ? 1.f : 0.f);
        modlab::Value("ws_menu_barseen", FreeRoot() ? TileGetFloat(FreeRoot(), kTrVisible) : 0.f);  // the HUD draws it
        if (FreeRoot())
            g_f4s.root = FreeRoot();
        float grey = 0.f;
        for (int i = 0; i < kKeys; ++i)  // the dimmest key there is a text on
        {
            void* k = F4Tile("NVWS_F4Key" + std::to_string(i));
            const char* v = k ? ((const char*(__thiscall*)(void*, UInt32))0x00a011f0)(k, 0xFC4) : nullptr;
            if (v && *v)
                grey = grey ? std::min(grey, TileGetFloat(k, kTrAlpha)) : TileGetFloat(k, kTrAlpha);
        }
        g_f4s.root = keep;
        modlab::Value("ws_menu_greykey", grey);
        return 1;
    }
    if (c == "ws_menu_trfile")
    {
        if (t.size() >= 2)
            g_trFile = strtoul(t[1].c_str(), nullptr, 16), g_f4s.shownSel = -1;
        modlab::Out("ws_menu_trfile %03X icons %d (%d drawn, %d by name)", g_trFile, (int)g_icons.size(), g_f4s.icons, g_f4s.noIcons);
        return 1;
    }
    if (c == "ws_menu_f4check")
    {
        if (!g_f4s.root)
        {
            modlab::Out("ws_menu_f4check: F4's layout isn't up");
            return 1;
        }
        struct R { std::string n, box; float x, y, w, h; };
        auto text = [&](const std::string& n, const std::string& box, bool centred = false) {
            R r{n, box, 0, 0, 0, 0};
            void* tl = F4Tile(n);
            const char* str = tl ? ((const char*(__thiscall*)(void*, UInt32))0x00a011f0)(tl, 0xFC4) : nullptr;
            if (!tl || !str || !*str || TileGetFloat(tl, kTrAlpha) < 1.f || TileGetFloat(tl, kTrVisible) == 0.f)
                return R{"", "", 0, 0, 0, 0};
            r.x = TileGetFloat(tl, kTrX), r.y = TileGetFloat(tl, kTrY) - kGlyphUp, r.w = TextW(tl), r.h = GlyphH(tl);
            if (centred)
                r.x -= r.w / 2.f;
            return r;
        };
        auto box = [&](const std::string& n) {
            void* f = F4Tile(n + "_fill");
            if (!f)
                f = F4Tile(n);
            return R{n, "", TileGetFloat(f, kTrX), TileGetFloat(f, kTrY), TileGetFloat(f, kTrW), TileGetFloat(f, kTrH)};
        };
        std::vector<R> texts;
        auto add = [&](R r) { if (!r.n.empty()) texts.push_back(r); };
        for (int i = 0; i < kCards; ++i)
            add(text("NVWS_F4Card" + std::to_string(i) + "_text", "NVWS_F4Card" + std::to_string(i), true));
        add(text("NVWS_F4Name", "", true));
        add(text("NVWS_F4Head", "NVWS_F4Info", true));
        add(text("NVWS_F4What", "NVWS_F4Info"));
        for (int i = 0; i < kCostLines; ++i)
            add(text("NVWS_F4Cost" + std::to_string(i), "NVWS_F4Info")), add(text("NVWS_F4CostN" + std::to_string(i), "NVWS_F4Info"));
        for (int i = 0; i < kStats; ++i)
        {
            const std::string n = "NVWS_F4Seg" + std::to_string(i);
            add(text(n + "_label", n));
            add(text(n + "_value", n));
        }
        add(text("NVWS_F4Crumb", "", true));
        add(text("NVWS_F4HintText", "NVWS_F4Hint"));
        for (int i = 0; i < kKeys; ++i)
            add(text("NVWS_F4Key" + std::to_string(i), "NVWS_F4Hint"));
        int bad = 0;
        std::vector<std::string> boxes = {"NVWS_F4Stat", "NVWS_F4Info", "NVWS_F4Bar", "NVWS_F4Hint"};
        for (int i = 0; i < kCards; ++i)
            boxes.push_back("NVWS_F4Card" + std::to_string(i));
        for (int i = 0; i < kStats; ++i)
            boxes.push_back("NVWS_F4Seg" + std::to_string(i));
        boxes.push_back("NVWS_F4Size");
        auto inside = [](const std::string& a, const std::string& b) {  // b sits inside a by design
            return (a == "NVWS_F4Bar" && b.find("Card") != std::string::npos) ||
                   (a == "NVWS_F4Stat" && (b.find("Seg") != std::string::npos || b == "NVWS_F4Size")) ||
                   (a == "NVWS_F4Seg7" && b == "NVWS_F4Size");
        };
        std::vector<R> bs;
        for (const std::string& b : boxes)
        {
            R r = box(b);
            if (r.w < 1.f || r.h < 1.f || TileGetFloat(F4Tile(b + "_fill") ? F4Tile(b + "_fill") : F4Tile(b), kTrVisible) == 0.f)
                continue;
            bs.push_back(r);
            modlab::Out("ws_menu_f4check box %s: %.0f %.0f %.0f %.0f", b.c_str(), r.x, r.y, r.w, r.h);
            if (r.x < 0 || r.y < 0 || r.x + r.w > g_f4s.W + 0.5f || r.y + r.h > kF4ScreenH + 0.5f)
                modlab::Out("ws_menu_f4check outside: box %s past the screen", b.c_str()), ++bad;
        }
        for (size_t i = 0; i < bs.size(); ++i)  // boxes mustn't cross unless one holds the other
            for (size_t j = i + 1; j < bs.size(); ++j)
            {
                const R &a = bs[i], &b = bs[j];
                if (inside(a.n, b.n) || inside(b.n, a.n))
                    continue;
                if (a.x < b.x + b.w - 1 && b.x < a.x + a.w - 1 && a.y < b.y + b.h - 1 && b.y < a.y + a.h - 1)
                    modlab::Out("ws_menu_f4check overlap: box %s and box %s", a.n.c_str(), b.n.c_str()), ++bad;
            }
        // a text's letters in its box with room to spare (the creator, 12 Dec: text "nearly touches its borders"):
        // kTight units (8 pixels at 1080) at the sides, kTightV (6 pixels) above and below
        const float kTight = 7.f, kTightV = 5.f;
        for (const R& r : texts)
        {
            modlab::Out("ws_menu_f4check text %s: %.0f %.0f %.0f %.0f", r.n.c_str(), r.x, r.y, r.w, r.h);
            if (r.x < 0 || r.y < 0 || r.x + r.w > g_f4s.W + 0.5f || r.y + r.h > kF4ScreenH + 0.5f)
                modlab::Out("ws_menu_f4check outside: %s past the screen", r.n.c_str()), ++bad;
            if (!r.box.empty())
            {
                R b = box(r.box);
                if (r.x < b.x + 2 || r.y < b.y + 1 || r.x + r.w > b.x + b.w - 2 || r.y + r.h > b.y + b.h - 1)
                    modlab::Out("ws_menu_f4check outside: %s past %s", r.n.c_str(), r.box.c_str()), ++bad;
                else if (r.x < b.x + kTight || r.x + r.w > b.x + b.w - kTight || r.y < b.y + kTightV ||
                         r.y + r.h > b.y + b.h - kTightV)
                    modlab::Out("ws_menu_f4check tight: %s within %.0f of %s's border", r.n.c_str(), kTight, r.box.c_str()), ++bad;
            }
        }
        for (size_t i = 0; i < texts.size(); ++i)
            for (size_t j = i + 1; j < texts.size(); ++j)
            {
                const R &a = texts[i], &b = texts[j];
                if (a.x < b.x + b.w - 1 && b.x < a.x + a.w - 1 && a.y < b.y + b.h - 1 && b.y < a.y + a.h - 1)
                    modlab::Out("ws_menu_f4check overlap: %s and %s", a.n.c_str(), b.n.c_str()), ++bad;
            }
        // and nothing of ours over the game's HUD: it is hidden (HudHide) while the layout is up
        if (g_hudHide && !g_hudHidden && g_walk.up && g_walk.shown)
            modlab::Out("ws_menu_f4check hud: the game's HUD is still up"), ++bad;
        modlab::Out("ws_menu_f4check: %d texts, %d problems", (int)texts.size(), bad);
        return 1;
    }
    // ws_menu_hudhide [0|1 [KEEP]]: the game's HUD hidden while F4's layout is up (KEEP: its parts' bits left on, hex);
    // lists the HUD's parts (tiles 59-78, 86: UpdateVisibilityState's) with their names and the masks
    if (c == "ws_menu_hudhide")
    {
        if (t.size() >= 2)
            g_hudHide = atoi(t[1].c_str());
        if (t.size() >= 3)
            g_hudKeep = strtoul(t[2].c_str(), nullptr, 16);
        char* hud = *(char**)0x011D96C0;
        modlab::Out("ws_menu_hudhide %d keep %08X hidden %d hides %d mask %08X mode %08X state %d", g_hudHide, g_hudKeep,
                    (int)g_hudHidden, g_hudHides, hud ? *(UInt32*)(hud + 0x1C0) : 0, hud ? *(UInt32*)(hud + 0x1BC) : 0,
                    hud ? *(int*)(hud + 0x1C4) : 0);
        for (int i = 0; hud && i < 87; ++i)
        {
            void* tl = ((void**)(hud + 0x28))[i];
            const char* nm = tl ? *(const char**)((char*)tl + 0x20) : nullptr;
            if (tl && (i >= 59 || t.size() >= 4))
                modlab::Out("ws_menu_hudhide tile %d: %s visible %.0f", i, nm ? nm : "?", TileGetFloat(tl, kTrVisible));
        }
        return 1;
    }
    if (c == "ws_menu_keyboard")  // ws_menu_keyboard [0|1]: keyboard controls even when XInput reports a pad
    {
        // Under Proton XInput reports controller 0 connected, so the input poller (0x00A23010) sets "gamepad in use"
        // (0x011F35C8) and every control (0x00A24660) reads the pad's bindings: the lab's keyboard moved nothing,
        // E activated nothing. The poller skips the pad when the input globals' first byte is set. bGamepadEnable=0 in
        // FalloutPrefs.ini [Controls] does NOT set it: the lab with that line (the play copy's), fullscreen at 1920x1080,
        // 10 Dec: the byte 0, "gamepad in use" 1, a held E in DirectInput's array and Activate (control 5) never down.
        // The creator's game on the monitor has no pad reported, so the labs set this byte to be like it.
        UInt8* ig = *(UInt8**)0x011F35CC;
        if (ig)
            ig[0] = t.size() >= 2 ? (UInt8)atoi(t[1].c_str()) : 1;
        modlab::Out("ws_menu_keyboard: pad off %d", ig ? ig[0] : -1);
        return 1;
    }
    if (c == "ws_menu_automove")  // the player's auto-move byte (+0x652) and NoAutoMove's counts
    {
        UInt8* p = (UInt8*)Player();
        modlab::Out("ws_menu_automove: %d (build mode %d; cleared %d, Q flips %d)", p ? p[0x652] : -1, g.buildMode ? 1 : 0,
                    g_autoMoveCleared, g_autoMoveQ);
        modlab::Value("ws_menu_automove", p ? (float)p[0x652] : -1.f);
        return 1;
    }
    if (c == "ws_menu_ctl")  // ws_menu_ctl [code]: the game's control state (0x00A24660; 5 = Activate) held / pressed / released
    {
        void* ig = *(void**)0x011F35CC;
        int code = t.size() >= 2 ? atoi(t[1].c_str()) : 5;
        auto st = [&](int s) { return ig ? ((int(__thiscall*)(void*, int, int))0x00A24660)(ig, code, s) : -1; };
        modlab::Out("ws_menu_ctl %d: %d %d %d gamepad=%d key190A=%02X", code, st(0), st(1), st(2), *(UInt8*)0x011F35C8,
                    ig ? ((UInt8*)ig)[0x18F8 + 0x12] : 0);
        return 1;
    }
    if (c == "ws_menu_info")
    {
        Load();
        void* r = WorkbenchRef();
        void* f = Slot() >= 0 ? LookupForm(FullID(0x800)) : nullptr;
        modlab::Out("ws_menu_info: %u entries from %s, slot %02X (800: %s), bench %08X%s, hook %s", (unsigned)g_entries.size(),
                    g_source.c_str(), g_slot & 0xFF, f ? ModelPath(f) : "-", r ? FormID(r) : 0,
                    r ? "" : " (none)", g_activateOrig ? "on" : "off");
        for (const std::string m : kMenuOrder)
        {
            int n = 0;
            for (const Entry& e : g_entries)
                n += e.menu == m;
            modlab::Out("ws_menu_info:   %s: %d entries", m.c_str(), n);
        }
        return 1;
    }
    // ws_menu_bench [place|here|home|del]: here's bench: find (default), place if there is none, a new one 150 ahead
    // (that site's spot moved for the session), a new one back on the site's own spot (here undone), delete (auto
    // placing off)
    if (c == "ws_menu_bench")
    {
        const int site = Here();
        std::string how = t.size() >= 2 ? t[1] : "";
        static bool s_wolfSaved = false;  // Wolfhorn's own spot, kept by the first here for home
        static float s_wolfSpot[3];
        if (how == "here")
        {
            void* p = Player();
            float* pp = RefPos(p);
            float yaw = RefRot(p)[2];
            g_spotOverride[site] = {pp[0] + sinf(yaw) * 150.f, pp[1] + cosf(yaw) * 150.f,
                                    fmodf(yaw * 57.29578f + 180.f, 360.f)};  // facing the player
            if (site == WolfSite())
            {
                if (!s_wolfSaved)
                    s_wolfSaved = true, memcpy(s_wolfSpot, g_benchSpot, sizeof s_wolfSpot);
                for (int k = 0; k < 3; ++k)
                    g_benchSpot[k] = g_spotOverride[site][k];
            }
        }
        if (how == "home")
        {
            g_spotOverride.erase(site);
            if (site == WolfSite() && s_wolfSaved)
                memcpy(g_benchSpot, s_wolfSpot, sizeof s_wolfSpot);
            if (void* r = WorkbenchOf(site))
                build::DeleteRef(r);
            BenchAt(site) = Bench{};
            how = "place";
        }
        if (how == "del")
        {
            if (void* r = WorkbenchOf(site))
                build::DeleteRef(r);  // persistent (PersistSweep): out of the persistent cell first, as for pieces
            BenchAt(site) = Bench{};
            g.autoBench = false;
            modlab::Out("ws_menu_bench: deleted; auto placing off");
            return 1;
        }
        void* r = WorkbenchOf(site);
        if (how == "here" && r)
        {
            // a new one at the new spot (grounding the old one where it stands, the ray hit its own top: 48 units up a run)
            build::DeleteRef(r);
            BenchAt(site) = Bench{};
            r = nullptr;
        }
        if ((how == "place" || how == "here") && !r)
            r = PlaceBench(site);
        g.autoBench = true;
        float rp[3] = {0.f, 0.f, 0.f};
        BenchPos(site, rp);
        modlab::Out("ws_menu_bench: %08X%s at %.0f %.0f %.0f (site %d%s)", BenchAt(site).id, r ? "" : " (none)", rp[0],
                    rp[1], rp[2], site, BenchAt(site).old ? ", an old WorkBench" : "");
        modlab::Value("ws_menu_bench", r ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_menu_landz" && t.size() >= 3)  // ws_menu_landz X Y: the terrain's height there (the bench levelling's)
    {
        float z = 0.f;
        bool ok = LandZ((float)atof(t[1].c_str()), (float)atof(t[2].c_str()), RefPos(Player())[2] + 2000.f, &z);
        modlab::Out("ws_menu_landz: %s %.1f", ok ? "ok" : "none", z);
        if (ok)
            modlab::Value("ws_menu_landz", z);
        return 1;
    }
    if (c == "ws_menu_benchat" && t.size() >= 2)  // ws_menu_benchat ID: that settlement's bench, placed now if it has none
    {
        int i = settle::Find(t[1]);
        void* r = i >= 0 ? (WorkbenchOf(i) ? WorkbenchOf(i) : PlaceBench(i)) : nullptr;
        float* rp = r ? RefPos(r) : nullptr;
        modlab::Out("ws_menu_benchat %s: settlement %d bench %08X at %.0f %.0f %.0f", t[1].c_str(), i, r ? FormID(r) : 0,
                    rp ? rp[0] : 0.f, rp ? rp[1] : 0.f, rp ? rp[2] : 0.f);
        modlab::Value("ws_menu_bench", r ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_menu_cratefor" && t.size() >= 2)  // ws_menu_cratefor ID: that settlement's crate (BenchRef(site))
    {
        int i = settle::Find(t[1]);
        void* b = nullptr;
        void* cr = nullptr;
        if (i >= 0)
        {
            b = WorkbenchOf(i);
            cr = b ? build::BenchRef(i, false) : nullptr;
        }
        float* cp = cr ? RefPos(cr) : nullptr;
        modlab::Out("ws_menu_cratefor %s: settlement %d bench %08X crate %08X at %.0f %.0f %.0f; current %d", t[1].c_str(),
                    i, b ? FormID(b) : 0, cr ? FormID(cr) : 0, cp ? cp[0] : 0.f, cp ? cp[1] : 0.f, cp ? cp[2] : 0.f,
                    CurrentSettlement());
        return 1;
    }
    if (c == "ws_menu_benches")  // every settlement's workbench: site, id, base kind, position (BENCHES.md)
    {
        int n = 0;
        for (int k = 0; k < NSites(); ++k)
        {
            void* r = WorkbenchOf(k);
            float rp[3] = {0.f, 0.f, 0.f};
            BenchPos(k, rp);
            const settle::Settlement* st = settle::Get(k);
            modlab::Out("ws_menu_benches: %d %s %08X %s %.0f %.0f %.0f", k, st ? st->id.c_str() : "wolfhorn",
                        r ? FormID(r) : 0, !r ? "none" : BenchAt(k).old ? "WorkBench" : "NVWS_Workbench", rp[0], rp[1], rp[2]);
            n += r != nullptr;
        }
        modlab::Value("ws_menu_benches", (float)n);
        modlab::Value("ws_menu_benchbase_own", OwnBenchBase() != kBenchBase ? 1.f : 0.f);
        modlab::Value("ws_menu_leftbysite", (float)g.leftBySite);
        return 1;
    }
    if (c == "ws_menu_model" && t.size() > 1)  // REF: its base's model (a creature's is at another place than a static's)
    {
        void* r = LookupForm(modlab::Hex(t[1]));
        const char* m = r ? ModelPath(BaseForm(r)) : nullptr;
        modlab::Out("ws_menu_model: '%s'", m ? m : "");
        return 1;
    }
    if (c == "ws_menu_goto")  // [N] the player 92 units off the bench (corner N quarter turns on from the south-west), facing it
    {
        // (the crosshair pick, 0x0070bc20, is a ray from the eye about 150 units long: from 130 units out, looking 30 degrees
        // down, it reached the bench top at about 142 and missed it as often as not)
        // 47 (review34 N1): the corners are fixed to the world, not turned with the bench: corner 0 is 42's spot
        // (GotoBesideBench, south-west), and each N is a further quarter turn round it. The menu branch's comment here
        // said "the same corner of the bench whatever way it faces" (from a fixed south-west corner, a bench turned 270
        // degrees was picked at one pitch in five); the merge kept 42's code, so that holds only for a bench facing 0
        // (Wolfhorn's; the other 11 face 120-330). menu_settle_test steps through all four corners instead.
        void* p = Player();
        float sp[3] = {g_benchSpot[0], g_benchSpot[1], g_benchSpot[2]};
        Spot(Here(), sp);
        float at[2];
        nvws::benches::GotoBesideBench(sp[0], sp[1], at);  // 42: the same spot as ws_settlement_goto's
        const int corner = t.size() >= 2 ? atoi(t[1].c_str()) & 3 : 0;  // menu_settle_test steps round the bench
        if (corner)
        {
            const float h = (225.f + 90.f * corner) / 57.29578f, r = 1.41421f * nvws::benches::kGotoBeside;
            at[0] = sp[0] + sinf(h) * r, at[1] = sp[1] + cosf(h) * r;
        }
        float x = at[0], y = at[1];
        // 26, review21 F4: the settlement goto's ray, hold and interior MoveTo (it cast from the old z in the frame
        // of the SetPos, round 11's fault, from anywhere but a loaded settlement); with no table, the old ray's height
        float z = 0.f;
        const char* note = "";
        const float want = fmodf(nvws::benches::kGotoBesideYaw + 90.f * corner, 360.f);
        const bool started = settle::StartGoto(Here(), x, y, RefPos(p)[2], &z, &note);
        if (started)
            RunCmd(p, "SetAngle Z %.1f", want);
        // 42c: the player's yaw as the game has it (`con player.getangle z` answers only "-> ok" over the bus).
        // 49d: read here it is still the yaw before this call's SetAngle; ws_menu_yaw has the read a frame on
        const float yaw = PlayerYawDeg();
        char set[32] = "not set";  // 42d (review42 N1): a refused goto runs no SetAngle
        if (started)
        {
            snprintf(set, sizeof set, "set %.1f", want);
            g_gotoYaw.set = want, g_gotoYaw.read = -1.f, g_gotoYaw.frames = 0;
        }
        modlab::Out("ws_menu_goto: %.0f %.0f %.0f%s; yaw before %.1f (%s; ws_menu_yaw reads it a frame on)", x, y, z,
                    note, yaw, set);
        return 1;
    }
    if (c == "ws_menu_yaw")  // 49d: the yaw a frame after ws_menu_goto's set, and how far off the set it is
    {
        const float now = PlayerYawDeg();
        if (g_gotoYaw.set < 0.f)
            modlab::Out("ws_menu_yaw: no ws_menu_goto set yet; yaw now %.1f", now);
        else if (g_gotoYaw.read < 0.f)
            modlab::Out("ws_menu_yaw: not read yet (%d frames since the set %.1f); yaw now %.1f", g_gotoYaw.frames,
                        g_gotoYaw.set, now);
        else
        {
            const float off = fabsf(fmodf(g_gotoYaw.read - g_gotoYaw.set + 540.f, 360.f) - 180.f);
            modlab::Out("ws_menu_yaw: yaw %.1f %d frames after the set %.1f (off by %.1f); yaw now %.1f",
                        g_gotoYaw.read, g_gotoYaw.readAfter, g_gotoYaw.set, off, now);
            modlab::Value("ws_menu_goto_yaw", g_gotoYaw.read);
            modlab::Value("ws_menu_goto_yawoff", off);
        }
        modlab::Value("ws_menu_yaw_now", now);
        return 1;
    }
    if (c == "ws_menu_activate")  // ws_menu_activate [ID]: activate a settlement's workbench (default: here's) as the
    {                             // player (the game's Activate, through the hook: claims an unowned one, BENCHES.md D4)
        const int site = t.size() >= 2 ? settle::Find(t[1]) : Here();
        void* r = WorkbenchOf(site);
        g.testActivate = true;
        bool ok = r && ActivateAsPlayer(r);
        g.testActivate = false;
        modlab::Out("ws_menu_activate: %s", r ? (ok ? "activated" : "activation returned false") : "no workbench");
        return 1;
    }
    if (c == "ws_menu_open")  // build mode on without the workbench
    {
        Open();
        modlab::Out("ws_menu_open");
        return 1;
    }
    if (c == "ws_menu_rreset")  // a test's clean start: the first subcategory, no picks counted, no last pick
    {
        g_sub = -1, g.lastEntry = -1;
        modlab::Out("ws_menu_rreset");
        return 1;
    }
    if (c == "ws_menu_rselect" && t.size() >= 2)  // ws_menu_rselect LABEL: that entry selected (_ = space)
    {
        std::string want = line.substr(line.find(' ') + 1);
        std::replace(want.begin(), want.end(), '_', ' ');
        for (size_t i = 0; i < g_entries.size(); ++i)
            if (_strnicmp(g_entries[i].label.c_str(), want.c_str(), want.size()) == 0)
            {
                const bool ok = F4Select((int)i);
                modlab::Out("ws_menu_rselect: entry %u %s%s", (unsigned)i, g_entries[i].label.c_str(),
                            ok ? "" : " (the bar isn't up)");
                return 1;
            }
        modlab::Out("ws_menu_rselect: no entry \"%s\"", want.c_str());
        return 1;
    }
    if (c == "ws_menu_hud")  // the HUD's corner message now
    {
        modlab::Out("ws_menu_hud: %s", menuinfo::HudOrLine().c_str());  // (free build mode's line isn't drawn: F4)
        modlab::Out("ws_menu_hud corner: %s", menuinfo::HudText().c_str());
        modlab::Out("ws_menu_hud wants: %s", g.world ? (menuinfo::HoldHudLine().empty() ? "free" : menuinfo::HoldHudLine().c_str()) : "-");
        return 1;
    }
    if (c == "ws_menu_reopen" && t.size() >= 2)
    {
        g.reopen = atoi(t[1].c_str()) != 0;
        modlab::Out("ws_menu_reopen %d", (int)g.reopen);
        return 1;
    }
    if (c == "ws_menu_leave")
    {
        Leave();
        modlab::Out("ws_menu_leave");
        return 1;
    }
    if (c == "ws_menu_av" && t.size() >= 3)  // ws_menu_av REF CODE: an actor value now and its base (ActorValueOwner
    {                                        // +0xA4: GetActorValue, GetBaseActorValue); tests (DR 18, DT 76, health 16)
        void* r = ResolveRefToken(t[1]);
        const UInt32 av = (UInt32)atoi(t[2].c_str());
        float cur = 0.f, base = 0.f;
        if (r && IsActorRef(r))
        {
            void* o = (char*)r + 0xA4;
            cur = ((float(__thiscall*)(void*, UInt32))(*(void***)o)[3])(o, av);
            base = ((float(__thiscall*)(void*, UInt32))(*(void***)o)[1])(o, av);
        }
        modlab::Out("ws_menu_av %s %u: %.2f base %.2f%s", t[1].c_str(), av, cur, base, r && IsActorRef(r) ? "" : " (no actor)");
        modlab::Value("ws_menu_av", cur);
        return 1;
    }
    if (c == "ws_menu_rot" && t.size() >= 2)  // ws_menu_rot REF: a ref's turn (+0x24 x y z, degrees), its root node's
    {                                         // world tilt from upright and world z (NiAVObject world rotate +0x68,
        void* r = ResolveRefToken(t[1]);      // translate +0x8C); tests (a held or placed turret's pitch and roll)
        float rx = 0.f, ry = 0.f, rz = 0.f, tilt = -1.f, nz = 0.f, pz = 0.f;
        if (r)
        {
            const float* rot = RefRot(r);
            rx = rot[0] * 57.29578f, ry = rot[1] * 57.29578f, rz = rot[2] * 57.29578f, pz = RefPos(r)[2];
            void* rs = *(void**)((char*)r + 0x64);
            char* node = rs ? *(char**)((char*)rs + 0x14) : nullptr;
            if (node)
            {
                const float m22 = std::max(-1.f, std::min(1.f, *(float*)(node + 0x68 + 8 * 4)));
                tilt = acosf(m22) * 57.29578f, nz = *(float*)(node + 0x94);
            }
        }
        modlab::Out("ws_menu_rot %s: x %.2f y %.2f z %.2f tilt %.2f pos z %.2f node z %.2f%s | hold lift %.1f push %.1f "
                    "pan %.1f adjust %d snap %08X from %d", t[1].c_str(), rx, ry, rz, tilt, pz, nz, r ? "" : " (no ref)",
                    g_hold.zOffset, g_hold.push, g_hold.pan, (int)g_hold.adjust, g_hold.snapTarget, (int)g_hold.snapFrom);
        modlab::Value("ws_menu_rot", tilt);
        return 1;
    }
    if (c == "ws_menu_world" && t.size() >= 2)  // ws_menu_world 1: free build mode now (build mode on), 0: the menu (E's way)
    {
        if (atoi(t[1].c_str()))
        {
            if (!g.buildMode)
                Open(), g.wantShow = false;
            EnterWorld();
        }
        else if (g.world)
        {
            LeaveWorld();
            g.wantShow = true;
        }
        modlab::Out("ws_menu_world: %d", (int)g.world);
        return 1;
    }
    if (c == "ws_menu_reload")
    {
        g_loaded = false;
        g_slot = -1;
        Load();
        modlab::Out("ws_menu_reload: %u entries from %s", (unsigned)g_entries.size(), g_source.c_str());
        return 1;
    }
    return 0;
}

// a bus "get" value: return false if not this feature's
bool Value(void* a, const std::string& prop, float& v)
{
    (void)a;
    if (prop.rfind("ws_menu", 0) != 0 && prop != "ws_buildmode")
        return false;
    if (prop == "ws_buildmode")
        v = g.buildMode ? 1.f : 0.f;
    else if (prop == "ws_menu_entries")
        v = (float)g_entries.size();
    else if (prop == "ws_menu_cat")  // the page shown (-1: none yet)
        v = (float)g_sub;
    else if (prop == "ws_menu_stripcat" || prop == "ws_menu_strippage")  // the strip's category / page (-1: none)
    {
        int c, pg;
        StripWhere(g_sub, c, pg);
        v = (float)(prop == "ws_menu_stripcat" ? c : pg);
    }
    else if (prop == "ws_menu_stripsteps")  // category steps * 1000 + page steps
        v = (float)(g_strip.catSteps * 1000 + g_strip.pageSteps);
    else if (prop == "ws_menu_f4up")  // 1: F4's layout is up
        v = g_f4s.root ? 1.f : 0.f;
    else if (prop == "ws_menu_hudhidden")  // 1: the game's HUD hidden for F4's layout (HudHide)
        v = g_hudHidden ? 1.f : 0.f;
    else if (prop == "ws_menu_card")  // F4's layout: the selected card's entry (-1: none)
        v = (float)(g_f4s.root && !g_f4s.list.empty() ? g_f4s.list[g_f4s.sel] : -1);
    else if (prop == "ws_menu_cardsel")  // its index in the row
        v = (float)g_f4s.sel;
    else if (prop == "ws_menu_cardsteps")
        v = (float)g_f4s.steps;
    else if (prop == "ws_menu_walkup")  // the walking bar is up
        v = g_walk.up ? 1.f : 0.f;
    else if (prop == "ws_menu_walkshown")
        v = g_walk.shown ? 1.f : 0.f;
    else if (prop == "ws_menu_walksteps")  // its browse steps (arrows, Shift+WASD, PgUp/PgDn)
        v = (float)g_walk.steps;
    else if (prop == "ws_menu_walkshift")  // of those, Shift+WASD's
        v = (float)g_walk.shiftSteps;
    else if (prop == "ws_menu_walkbuilds")  // placings from the bar
        v = (float)g_walk.builds;
    else if (prop == "ws_menu_walkmoveoff")  // movement off (Shift held)
        v = g_walk.moveOff ? 1.f : 0.f;
    else if (prop == "ws_menu_rsel")  // the selected entry (-1: none)
        v = (float)Selected();
    else if (prop == "ws_menu_ropens")
        v = (float)g_count.opens;
    else if (prop == "ws_menu_world")  // 1: free build mode (build mode, no menu)
        v = g.world ? 1.f : 0.f;
    else if (prop == "ws_menu_buildkeys")  // build's keys and highlight on (build::g_mode)
        v = build::g_mode ? 1.f : 0.f;
    else if (prop == "ws_menu_worldenters")
        v = (float)g.worldEnters;
    else if (prop == "ws_menu_pipoff")  // 1: the Pip-Boy disabled by free build mode
        v = g.pipOff ? 1.f : 0.f;
    else if (prop == "ws_menu_idle")  // the vanity camera's idle timer, seconds (0 in build mode)
        v = *(float*)kIdleTimer;
    else if (prop == "ws_menu_vanity")  // 1: third person forced (the idle vanity view among others: PlayerCharacter +0x64D / +0x64F)
        v = Player() && (((UInt8*)Player())[0x64D] || ((UInt8*)Player())[0x64F]) ? 1.f : 0.f;
    else if (prop == "ws_menu_pipstate")  // the Pip-Boy: 0 closed, 1-2 opening, 3 open, 4 closing
        v = (float)PipState();
    else if (prop == "ws_menu_pipopens")  // times the game opened it
        v = (float)g_tab.opens;
    else if (prop == "ws_menu_elost")  // E presses in build mode nothing took (logged)
        v = (float)g_ew.lost;
    else if (prop == "ws_menu_erawonly")  // E presses seen on the keyboard alone (xNVSE's raw state)
        v = (float)g_ew.rawOnlyPresses;
    else if (prop == "ws_menu_pipstops")  // times it was kept from it
        v = (float)g_tab.stops;
    else if (prop == "ws_menu_freehud")  // 1: free build mode's line is what the corner says (or would, empty)
        v = !menuinfo::g_freeWant.empty() && menuinfo::HudOrLine() == menuinfo::g_freeWant ? 1.f : 0.f;
    else if (prop == "ws_menu_lastentry")
        v = (float)g.lastEntry;
    else if (prop == "ws_menu_tabputbacks")  // Tab with a piece held in free build mode (put back)
        v = (float)g.tabPutBacks;
    else if (prop == "ws_menu_automovestops")  // Q's Auto-Move undone while a piece was held
        v = (float)g.autoMoveStops;
    else if (prop == "ws_menu_menumode")  // the game's menu mode (0x011DEA2B: any menu up, Wait and the Pip-Boy included)
        v = *(bool*)0x011DEA2B ? 1.f : 0.f;
    else if (prop == "ws_menu_automove")  // the player's Auto-Move now (PlayerCharacter +0x652)
        v = Player() && *((UInt8*)Player() + kAutoMove) ? 1.f : 0.f;
    else if (prop == "ws_menu_hookopens")  // build mode opened by the game's own activation of the bench (the E key)
        v = (float)g.hookOpens;
    else if (prop == "ws_menu_bench")
        v = WorkbenchRef() ? 1.f : 0.f;
    else if (prop == "ws_menu_settlement")  // the current settlement (settle::All() index; -1 none)
        v = (float)CurrentSettlement();
    else if (prop == "ws_menu_benchid")  // the current settlement's workbench ref (low 24 bits)
    {
        // 47b (review36 N1): the open site's, as ws_menu_settlement, not here's (WorkbenchRef()): with build mode open
        // outside that site's area the two named different settlements. With build mode closed, OpenSite is here.
        void* r = WorkbenchOf(CurrentSettlement());
        v = r ? (float)(FormID(r) & 0xFFFFFFu) : 0.f;
    }
    else if (prop == "ws_menu_slot")
        v = (float)Slot();
    else if (prop == "ws_menu_pickbase")  // the low 24 bits of the last picked base form
        v = (float)(g.lastPickBase & 0xFFFFFFu);
    else if (prop == "ws_menu_heldok")  // 1: the hold has a ref of the piece the menu picked
    {
        void* r = g_hold.active && g_hold.refID ? LookupForm(g_hold.refID) : nullptr;
        v = r && BaseForm(r) && FormID(BaseForm(r)) == g.lastPickBase ? 1.f : 0.f;
    }
    else if (prop == "ws_menu_heldbase")  // the low 24 bits of the held ref's base (0 if none captured)
    {
        void* r = g_hold.active && g_hold.refID ? LookupForm(g_hold.refID) : nullptr;
        v = r && BaseForm(r) ? (float)(FormID(BaseForm(r)) & 0xFFFFFFu) : 0.f;
    }
    else
        return false;
    return true;
}
#endif
}  // namespace menu
