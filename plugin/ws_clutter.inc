// ws_clutter.inc: Scrapping New Vegas's own clutter at Wolfhorn Ranch (phase 1 step 4), from the scrap survey's classes.
//
// Included into nvworkshop.cpp's anonymous namespace (one translation unit), after the engine helpers, snapping and
// placement hold, so everything above MyVerb there is usable here. One feature per file so parallel sessions don't edit
// the same file: keep this feature's code, state, verbs (prefix ws_) and values in here; change nvworkshop.cpp itself
// only for a helper every feature needs, and say so in the commit.
//
// How it works (PHASE1.md, step 4):
// - Data\NVWorkshop\clutter.txt (tools/clutterfile.py, from the scrap survey; game-derived, never git) holds the
//   settlement's area (a circle round the map marker plus a height band), the scrappable New Vegas references in it with
//   their class, and what each class gives.
// - In build mode (the menu's, or ws_clutter_mode for tests), with the player inside the area, the crosshair's target is
//   found every frame: the game's own ray
//   (the hit's Havok body to its reference, 0x00c7fa90 then 0x0056f930), or, for plants with no collision (the ray goes
//   through them), the table reference whose bound sphere the ray crosses before it hits anything (a plant in front of
//   a scrappable plank pile wins over the pile behind it). A target in
//   the table is highlighted (the Spotter perk's red shader, `pms`; a shrub, which SpeedTree draws without effect
//   shaders, gets a red light instead) and a HUD message offers scrap: R. The offer is written over our previous message
//   on screen, so it changes the frame the target does.
// - Components go to the workbench's storage crate (build::BenchRef) when the menu's workbench exists, else the player.
// - Scrap disables the reference (base-game references can't be deleted) and gives its class's components. The game's
//   own save keeps the disabled flag (tested: save/load and the cells unloading and loading again). The reference is
//   also recorded in <save>.nvws next to the save: after a load, and whenever a cell's references load again, any
//   recorded one that is enabled is disabled again (a sweep each second, sooner when a 3D loads), in case the game
//   ever resets the cell.
namespace clutter
{
// Scrap keys: X, as build mode scraps a placed piece (the workshop view says "X scrap"), and R, Fallout 4's own.
const int kScrapKeys[] = {'X', 'R'};
const float kReach = 800.f;                 // how far the crosshair looks for clutter

struct Yield
{
    UInt32 item;
    int count;
};

struct Entry
{
    UInt32 base;
    std::string cls;
    float x, y, z;
    int st;  // its settlement (settle::All() index)
};

std::map<UInt32, Entry> g_refs;                  // scrappable reference -> its table row
std::map<UInt32, std::string> g_baseClass;       // base form -> class
std::map<UInt32, int> g_baseMult;                // base form -> count multiplier (big objects give more)
std::map<UInt32, std::vector<Yield>> g_baseYield; // base form -> its own yield (an F4 twin's: wins over the class)
std::map<UInt32, std::string> g_baseLabel;       // base form -> what the prompt calls it (a bucket, a car wreck)
std::map<UInt32, std::string> g_noscrap;         // base form -> its survey class, in an area but not scrappable (@noscrap)
std::map<UInt32, std::string> g_keep;            // reference -> why a scrappable base's reference is left out (@keep)
std::map<UInt32, std::vector<UInt32>> g_with;   // reference -> what goes with it when it is scrapped (@with: its lid, valve, sound)
std::map<std::string, std::vector<Yield>> g_yields;
std::map<std::string, std::string> g_label;      // class -> what the prompt calls it
std::map<UInt32, std::string> g_itemName;
bool g_tableLoaded = false;

std::vector<UInt32> g_scrapped;                  // in scrap order; saved in <save>.nvws
std::mutex g_scrapLock;
volatile bool g_sweepNow = false;
bool g_lightSweepDue = false;  // 51j: LightSweep after a load, once it has settled (Tick)

bool g_mode = false;            // build mode for tests (ws_clutter_mode); the menu's build mode counts as well
UInt32 g_target = 0;            // the scrappable reference under the crosshair (0 = none)
bool g_yield = false;  // a damaged piece is under build's crosshair: R is its repair (ws_daily.inc RepairKeys sets it
                       // each frame before this Tick; Tick clears it, so it can't outlive build mode)
int g_here = -1;                // the settlement the player is in (settle::All() index), -1 none
int g_targetHow = 0;            // 1 the game's ray hit it, 2 its bound sphere (no collision)
UInt32 g_highlit = 0;           // the reference wearing the highlight
UInt32 g_prompted = 0;          // the last target offered in a HUD message
DWORD g_lastSweep = 0;
DWORD g_reportUntil = 0;        // a "Scrapped ..." report is on screen until then: the next offer waits
bool g_buildHadTarget = false;  // build mode had a placed piece under the crosshair last frame (X is build's then)
int g_keyScraps = 0;            // scraps by the key (or ws_clutter_key, which takes the same path)
int g_refusals = 0;             // X or R on something that isn't scrappable (said in the HUD, logged)
std::string g_lastRefusal;      // its HUD text
UInt32 g_containerID = 0;       // tests: components go here (0: ComponentsContainer's own choice)
std::map<UInt32, bool> g_hasCol;  // cached: does the reference's 3D have collision
int g_scrapCount = 0;
int g_prompts = 0;              // offers shown (tests)
bool g_sweepOff = false;        // test only (ws_clutter_sweepoff): see what the game's own save keeps

// ---- engine bits used only here
inline bool IsDisabled(void* ref) { return (*(UInt32*)((char*)ref + 0x08) & 0x800u) != 0; }

// NiAVObject+0x20: the world bound (NiSphere*: centre x y z, radius)
inline const float* WorldBound(void* node) { return node ? *(const float**)((char*)node + 0x20) : nullptr; }

int g_goneNodes = 0;  // tests: rays that met the body of a ref already freed
void* RefFromCollidable(void* col)
{
    if (!col)
        return nullptr;
    void* obj = ((void*(__cdecl*)(void*))0x00c7fa90)(col);                // hkpCollidable -> its NiAVObject
    // A deleted ref's body stays in the world for some frames, and its fade node (+0xCC) still names it. The game's own walk
    // (0x0056f930) then reads the freed ref's base and that base's type. So the ref the walk will find is looked at first:
    // only one the game still has by its form id is asked for (24 Dec: a repaired wall is deleted under the crosshair).
    char* n = (char*)obj;
    for (int d = 0; n && d < 64; ++d, n = *(char**)(n + 0x18))
    {
        char* fade = (char*)((void*(__thiscall*)(void*))(*(void***)n)[4])(n);  // GetAsBSFadeNode, as 0x0056f987
        void* ref = fade ? *(void**)(fade + 0xCC) : nullptr;
        if (!ref)
            continue;
        if (!ffguard::Readable((uintptr_t)ref, 0x48) || EngineLookupForm(FormID(ref)) != ref)
        {
            ++g_goneNodes;
            return nullptr;
        }
        break;
    }
    return obj ? ((void*(__cdecl*)(void*))0x0056f930)(obj) : nullptr;    // TESObjectREFR::GetReferenceFromNiAVObject
}

// The HUD's corner messages. HUDMainMenu (*0x011D96C0) keeps a queue of {char text[0x104], icon[0x104], sound[0x104],
// float seconds} at +0x18C (BSSimpleList: item, next) and shows one at a time: the head is on screen in tile 26 (its text
// is trait 0xFC4), the time it went up at +0x194 (0: restart from the next frame). QueueUIMessage (0x007052f0) only
// appends, so a new offer waited for the old one's 1.5 s to run out (the prompt lag). While our own message is the one
// on screen, a new one is written over it instead: the text and the tile change the same frame.
std::string g_hudOurs;       // the text of our last message (ours while the head of the queue still reads this)
bool g_hudIsPrompt = false;  // ... and the caller called it a prompt (other features' lines too: the menu's key line)
std::string g_offer;         // the scrap offer clutter put up itself: keeping and dropping it touches only that text

inline char* HudMenu() { return *(char**)0x011D96C0; }
char* HudHead()
{
    char* hud = HudMenu();
    return hud ? *(char**)(hud + 0x18C) : nullptr;
}
bool HudOursShowing()
{
    char* h = HudHead();
    return h && !g_hudOurs.empty() && !strncmp(h, g_hudOurs.c_str(), 0x103);
}
bool HudOfferShowing()
{
    char* h = HudHead();
    return h && !g_offer.empty() && !strncmp(h, g_offer.c_str(), 0x103);
}

void HudMessage(const char* text, bool prompt = false, float secs = 1.5f)
{
    char* hud = HudMenu();
    void* tile = hud ? *(void**)(hud + 0x28 + 26 * 4) : nullptr;
    if (tile && HudOursShowing())
    {
        char* head = HudHead();
        strncpy(head, text, 0x103);
        head[0x103] = 0;
        *(float*)(head + 0x30C) = secs;
        ((void(__thiscall*)(void*, int, const char*, bool))0x00a01350)(tile, 0xFC4, head, true);  // Tile::SetString
        *(UInt32*)(hud + 0x194) = 0;
    }
    else
    {
        ((bool(__cdecl*)(const char*, int, const char*, const char*, float, unsigned char))0x007052f0)(text, 0, nullptr,
                                                                                                        nullptr, secs, 0);
        // Ours goes to the front: behind the game's own messages (items added, map markers, build's "Placed ...") an
        // offer came seconds late, after the crosshair had moved on (10 Dec playtest). The queue's nodes keep their
        // places and the items move one along (no allocation); the one that was showing comes back after ours.
        std::vector<void**> nodes;
        for (void** nd = hud ? (void**)(hud + 0x18C) : nullptr; nd && nodes.size() < 200; nd = (void**)nd[1])
            if (nd[0])
                nodes.push_back(nd);
        if (tile && nodes.size() >= 2 && !strncmp((char*)nodes.back()[0], text, 0x103))
        {
            void* ours = nodes.back()[0];
            for (size_t i = nodes.size() - 1; i > 0; --i)
                nodes[i][0] = nodes[i - 1][0];
            nodes[0][0] = ours;
            ((void(__thiscall*)(void*, int, const char*, bool))0x00a01350)(tile, 0xFC4, (char*)ours, true);  // Tile::SetString
            *(UInt32*)(hud + 0x194) = 0;
        }
    }
    g_hudOurs.assign(text, strnlen(text, 0x103));
    g_hudIsPrompt = prompt;
}

// the offer stays up while the crosshair stays on its target; goes the frame it leaves. Only clutter's own offer: the
// menu's free build mode puts its key line up through HudMessage too (menuinfo::FreeHud) and keeps it up itself.
void HudKeepPrompt()
{
    if (HudOfferShowing())
        *(UInt32*)(HudMenu() + 0x194) = 0;
}
void HudDropPrompt()
{
    if (HudOfferShowing())
        *(UInt32*)(HudMenu() + 0x194) = 1;  // long past: the HUD takes it down next frame (its usual fade)
    g_offer.clear();
}

// ---- the table
int g_fileLines = 0, g_fileMissing = 0, g_dropped = 0;  // D9 (tests: ws_clutter_files, _filesmissing, _dropped)
void LoadTable(bool force = false)
{
    if (g_tableLoaded && !force)
        return;
    g_tableLoaded = true;
    g_refs.clear();
    g_baseClass.clear();
    g_baseMult.clear();
    g_baseYield.clear();
    g_baseLabel.clear();
    g_noscrap.clear();
    g_keep.clear();
    g_with.clear();
    g_yields.clear();
    g_label.clear();
    g_itemName.clear();
    settle::Load(true);
    int st = -1;  // the settlement whose references follow (its @settlement line); refs before any: the first
    std::string path = g_dir + "Data\\NVWorkshop\\clutter.txt";
    FILE* f = fopen(path.c_str(), "r");
    if (!f)
    {
        Log("clutter: no %s", path.c_str());
        return;
    }
    FileMap fm;
    int dropped = 0;
    char line[512];
    while (fgets(line, sizeof line, f))
    {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
            s.pop_back();
        if (s.empty() || s[0] == '#')
            continue;
        if (fm.Line(s))  // D9: which file each slot named where the table was built
            continue;
        std::vector<std::string> t;
        {
            size_t i = 0;
            while (i < s.size())
            {
                while (i < s.size() && s[i] == ' ')
                    ++i;
                size_t j = i;
                while (j < s.size() && s[j] != ' ')
                    ++j;
                if (j > i)
                    t.push_back(s.substr(i, j - i));
                i = j;
            }
        }
        if (t.empty())
            continue;
        auto rest = [&](size_t from) {
            std::string r;
            for (size_t k = from; k < t.size(); ++k)
                r += (k > from ? " " : "") + t[k];
            return r;
        };
        if (t[0] == "@settlement")  // @area and @bench belong to settle::Load
            ++st;
        else if (t[0] == "@item" && t.size() >= 3)
            g_itemName[fm.Hex(t[1])] = rest(2);  // FE: the mod's own items (ModID)
        else if (t[0] == "@label" && t.size() >= 3)
            g_label[t[1]] = rest(2);
        else if (t[0] == "@yield" && t.size() >= 4)
            for (size_t k = 2; k + 1 < t.size(); k += 2)
            {
                if (UInt32 it = fm.Hex(t[k]))
                    g_yields[t[1]].push_back(Yield{it, atoi(t[k + 1].c_str())});
            }
        else if ((t[0] == "@mult" || t[0] == "@baseyield" || t[0] == "@baselabel" || t[0] == "@noscrap" ||
                  t[0] == "@keep" || t[0] == "@with") && t.size() >= 2 && !fm.Hex(t[1]))
            ++dropped;  // D9: a base of a file this game doesn't load
        else if (t[0] == "@mult" && t.size() >= 3)
            g_baseMult[fm.Hex(t[1])] = atoi(t[2].c_str());
        else if (t[0] == "@baseyield" && t.size() >= 4)
            for (size_t k = 2; k + 1 < t.size(); k += 2)
            {
                if (UInt32 it = fm.Hex(t[k]))
                    g_baseYield[fm.Hex(t[1])].push_back(Yield{it, atoi(t[k + 1].c_str())});
            }
        else if (t[0] == "@baselabel" && t.size() >= 3)
            g_baseLabel[fm.Hex(t[1])] = rest(2);
        else if (t[0] == "@noscrap" && t.size() >= 3)
            g_noscrap[fm.Hex(t[1])] = t[2];
        else if (t[0] == "@keep" && t.size() >= 3)
            g_keep[fm.Hex(t[1])] = t[2];
        else if (t[0] == "@with" && t.size() >= 3)
            for (size_t k = 2; k < t.size(); ++k)
            {
                if (UInt32 w = fm.Hex(t[k]))
                    g_with[fm.Hex(t[1])].push_back(w);
            }
        else if (t[0][0] != '@' && t.size() >= 6 && (!fm.Hex(t[0]) || !fm.Hex(t[1])))
            ++dropped;  // D9: a reference, or its base, from a file this game doesn't load (a patch the player lacks)
        else if (t[0][0] != '@' && t.size() >= 6)
        {
            UInt32 id = fm.Hex(t[0]);
            Entry e{fm.Hex(t[1]), t[2], (float)atof(t[3].c_str()),
                    (float)atof(t[4].c_str()), (float)atof(t[5].c_str()), st < 0 ? 0 : st};
            g_refs[id] = e;
            g_baseClass[e.base] = e.cls;
        }
    }
    fclose(f);
    g_fileLines = fm.files, g_fileMissing = fm.missing, g_dropped = dropped;
    if (fm.files)
        Log("clutter: %d files named (%d not loaded here), %d rows of them dropped", fm.files, fm.missing, dropped);
    Log("clutter: %u scrappable references (%u bases, %u classes with yields, %u bases with their own) in %u settlements",
        (unsigned)g_refs.size(), (unsigned)g_baseClass.size(), (unsigned)g_yields.size(), (unsigned)g_baseYield.size(),
        (unsigned)settle::All().size());
}

// What one reference of a base gives: its own yield (an F4 twin), else its class's times its @mult. Null: nothing.
const std::vector<Yield>* YieldsOf(UInt32 base, int* mult)
{
    *mult = 1;
    auto b = g_baseYield.find(base);
    if (b != g_baseYield.end())
        return &b->second;
    auto c = g_baseClass.find(base);
    auto y = c == g_baseClass.end() ? g_yields.end() : g_yields.find(c->second);
    if (y == g_yields.end())
        return nullptr;
    if (g_baseMult.count(base))
        *mult = g_baseMult[base];
    return &y->second;
}

// What the prompt and the report call a base: its own label (a bucket), else its class's
std::string LabelOf(UInt32 base)
{
    auto b = g_baseLabel.find(base);
    if (b != g_baseLabel.end())
        return b->second;
    auto c = g_baseClass.find(base);
    if (c == g_baseClass.end())
        return "clutter";
    auto l = g_label.find(c->second);
    return l != g_label.end() ? l->second : c->second;
}

// "2 Scrap Metal, 1 Duct Tape"
std::string YieldText(UInt32 base)
{
    int mult = 1;
    const std::vector<Yield>* ys = YieldsOf(base, &mult);
    std::string what;
    for (size_t i = 0; ys && i < ys->size(); ++i)
    {
        char b[96];
        auto nm = g_itemName.find((*ys)[i].item);
        snprintf(b, sizeof b, "%s%d %s", what.empty() ? "" : ", ", (*ys)[i].count * mult,
                 nm == g_itemName.end() ? "items" : nm->second.c_str());
        what += b;
    }
    return what;
}

// inside some settlement's area
inline bool InArea(const float* p) { return settle::At(p) >= 0; }

bool IsScrapped(UInt32 id)
{
    std::lock_guard<std::mutex> lk(g_scrapLock);
    return std::find(g_scrapped.begin(), g_scrapped.end(), id) != g_scrapped.end();
}

// Is this the table row's object? The same base; or what a mod put in its place: SandyRoads gives 86 rubble references
// at California Sunset its own rubble, a Base Object Swapper mod two cars (23 Dec), and none of it could be scrapped.
// Then the base has the same form type, stands where the row says and is no more than 1.5 times its size (OBND, +0x24),
// so an id that names another object (review A7) still doesn't count
bool IsRows(void* r, const Entry& e)
{
    void* b = r ? BaseForm(r) : nullptr;
    if (!b)
        return false;
    if (FormID(b) == e.base)
        return true;
    void* own = LookupForm(e.base);
    if (!own || FormType(own) != FormType(b))
        return false;
    const float* p = RefPos(r);
    const float tol = e.cls == "junk" ? 300.f : 50.f;  // as ws_clutter_audit
    if (fabsf(p[0] - e.x) > tol || fabsf(p[1] - e.y) > tol || fabsf(p[2] - e.z) > tol)
        return false;
    auto longest = [](void* form) {
        const short* o = (const short*)((char*)form + 0x24);
        int m = 0;
        for (int i = 0; i < 3; ++i)
            m = std::max(m, o[i + 3] - o[i]);
        return m;
    };
    const int was = longest(own), now = longest(b);
    return was <= 0 || now <= 0 || now <= was * 3 / 2 + 16;
}

// A loaded, enabled, unscrapped table reference inside its settlement's area, or null.
void* Scrappable(UInt32 id)
{
    auto e = id ? g_refs.find(id) : g_refs.end();
    if (e == g_refs.end() || IsScrapped(id))
        return nullptr;
    void* r = LookupForm(id);
    const settle::Settlement* s = settle::Get(e->second.st);
    if (!r || FormType(r) != kFormType_Reference || IsDisabled(r) || !Get3D(r) || !s || !settle::Inside(*s, RefPos(r)))
        return nullptr;
    // the table row's object, not another with that id (a load order unlike the table's, a mod replacing the ref):
    // review A7, 20 Dec. Logged once per ref
    if (!IsRows(r, e->second))
    {
        static std::set<UInt32> told;
        if (told.insert(id).second)
            Log("clutter: %08X has base %08X, the table's row says %08X: not scrappable", id,
                BaseForm(r) ? FormID(BaseForm(r)) : 0u, e->second.base);
        return nullptr;
    }
    if (!settle::Owned(e->second.st))  // only an owned settlement's clutter can be scrapped (ws_settlements.inc)
        return nullptr;
    return r;
}

// Where components go: the storage crate of the settlement the player is in (build::BenchRef(site): the crate hidden
// under that settlement's workbench, as build mode's costs use) when its workbench stands and it is Wolfhorn or claimed
// (BENCHES.md), else the player. A container set by the tests wins.
void* ComponentsContainer()
{
    if (g_containerID)
        if (void* c = LookupForm(g_containerID))
            return c;
    void* p = Player();
    const int s = settle::Current();
    if (p && s >= 0 && build::MayHaveCrate(s) && menu::WorkbenchOf(s))
        if (void* b = build::BenchRef(s, true))
            return b;
    return p;
}

// Stand-in until build::GiveComponents(baseFormID, containerRef) lands: gives a New Vegas base form's components by
// its scrap class (table @yield lines, times its @mult). Returns how many items it gave.
int GiveComponents(UInt32 baseFormID, void* containerRef, std::string* what = nullptr)
{
    LoadTable();
    int mult = 1, n = 0;
    const std::vector<Yield>* ys = containerRef ? YieldsOf(baseFormID, &mult) : nullptr;
    if (!ys)
        return 0;
    for (const Yield& it : *ys)
    {
        int k = it.count * mult;
        if (k <= 0 || !LookupForm(it.item))
            continue;
        RunCmd(containerRef, "AddItem %08X %d 1", it.item, k);
        n += k;
        if (what)
        {
            char buf[96];
            auto nm = g_itemName.find(it.item);
            snprintf(buf, sizeof buf, "%s%d %s", what->empty() ? "" : ", ", k,
                     nm == g_itemName.end() ? "items" : nm->second.c_str());
            *what += buf;
        }
    }
    return n;
}

// Items of one form in a container: its inventory changes (extra data 0x15), plus an NPC's own base inventory.
int ItemCount(void* ref, UInt32 item)
{
    item = ModID(item);  // the mod's own items are named FE... (nvworkshop.cpp)
    if (!ref)
        return 0;
    struct Node
    {
        void* data;
        Node* next;
    };
    int n = 0;
    void* base = BaseForm(ref);
    if (base && (FormType(base) == 0x2A || FormType(base) == 0x2B))
        for (Node* x = (Node*)((char*)base + 0x68); x; x = x->next)
            if (x->data && *(void**)((char*)x->data + 0x04) && FormID(*(void**)((char*)x->data + 0x04)) == item)
                n += *(SInt32*)x->data;
    char* xd = *(char**)((char*)ref + 0x44 + 0x04);
    for (int guard = 0; xd && guard < 256; ++guard, xd = *(char**)(xd + 0x08))
        if (*(UInt8*)(xd + 0x04) == 0x15)
        {
            char* data = *(char**)(xd + 0x0C);
            for (Node* x = data ? *(Node**)data : nullptr; x; x = x->next)
                if (x->data && *(void**)((char*)x->data + 0x08) && FormID(*(void**)((char*)x->data + 0x08)) == item)
                    n += *(SInt32*)((char*)x->data + 0x04);
            break;
        }
    return n;
}

// Shrubs are TREE forms (SpeedTree): effect shaders don't draw on them (pms takes, nothing shows, 10 Dec). They get a
// red light at the middle of the shrub's bound instead, sized to the shrub: a red pool on the ground round it, the
// shrub itself lit red (faintly in full sun). The light's radius and colour are set on its base form before each
// placement (the new ref's light reads them): EnclaveLightKickerRed has no references in FalloutNV.esm, so nothing else
// uses it.
const UInt32 kShrubLight = 0x000908C0;  // LIGH EnclaveLightKickerRed: red-orange (made pure red), strong (fade 3)
UInt32 g_light = 0;                     // the placed light (0 none)
int g_lights = 0;                       // lights placed (tests)

inline bool IsTree(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    return b && FormType(b) == 37;  // TESObjectTREE
}

void LightOff()
{
    if (!g_light)
        return;
    if (void* l = StoredRefOf(g_light, kShrubLight, "clutter: light"))  // 52d: still a light of ours
    {
        RunCmd(l, "Disable");
        UnlistScripted(l);  // 52b
        RunCmd(l, "MarkForDelete");
    }
    g_light = 0;
}

// lights left by a save made while one was on (or a crash): any dynamic ref of the light's base other than ours
int LightSweep()
{
    int n = 0;
    build::ForEachDynRef([&](void* f) {
        void* b = BaseForm(f);
        if (b && FormID(b) == kShrubLight && FormID(f) != g_light && !(build::FormFlags(f) & build::kFlagDeleted))
        {
            RunCmd(f, "Disable");
            UnlistScripted(f);  // 52b
            RunCmd(f, "MarkForDelete");
            ++n;
        }
    });
    return n;
}

void LightOn(void* r)
{
    LightOff();
    // 51g: the new light is the live one that wasn't there before (FF ids are reused: 20), not the highest id
    std::vector<UInt32> before;
    build::ForEachDynRef([&](void* f) {
        void* b = BaseForm(f);
        if (b && FormID(b) == kShrubLight)
            before.push_back(FormID(f));
    });
    // PlaceAtMe puts the new ref at the placer: lend the shrub the bound's middle for the call (its 3D doesn't move)
    float* pos = RefPos(r);
    float keep[3] = {pos[0], pos[1], pos[2]};
    if (const float* b = WorldBound(Get3D(r)))
        pos[0] = b[0], pos[1] = b[1], pos[2] = b[2] + b[3] * 0.25f;
    // TESObjectLIGH +0xA0 radius, +0xA4 colour (RGBA; read in game 10 Dec): checked against the record's colour before writing
    if (const float* b = WorldBound(Get3D(r)))
        if (char* lf = (char*)LookupForm(kShrubLight))
        {
            UInt32& colour = *(UInt32*)(lf + 0xA4);
            if (colour == 0x000039FDu || colour == 0x000000FFu || colour == 0x0000D7FFu)  // the record's 253,57,0, or ours
            {
                colour = 0x0000D7FFu;  // 255, 215, 0: the scrap outline's yellow
                *(UInt32*)(lf + 0xA0) = (UInt32)std::max(100.f, b[3] * 2.5f);
            }
            else
                Log("clutter: light %08X colour %08X, not as expected: left alone", kShrubLight, colour);
        }
    RunCmd(r, "PlaceAtMe %08X 1", kShrubLight);
    pos[0] = keep[0], pos[1] = keep[1], pos[2] = keep[2];
    UInt32 newest = 0;
    build::ForEachDynRef([&](void* f) {
        void* b = BaseForm(f);
        if (!newest && b && FormID(b) == kShrubLight && !(build::FormFlags(f) & build::kFlagDeleted) &&
            !IsDisabled(f) && std::find(before.begin(), before.end(), FormID(f)) == before.end())
            newest = FormID(f);
    });
    g_light = newest;
    g_lights += newest != 0;
}

void Highlight(UInt32 id)
{
    if (id == g_highlit)
        return;
    if (g_highlit)
    {
        if (g_light)
            LightOff();
        else if (void* old = LookupForm(g_highlit))
            build::Outline(old, 0);
    }
    g_highlit = 0;
    if (id)
        if (void* r = LookupForm(id))
        {
            if (IsTree(r))
                LightOn(r);
            else
                build::Outline(r, 4);  // Fallout 4's yellow for the world's scrap; a placed piece is green
            g_highlit = id;
        }
}

// The crosshair's scrappable target: the eye and look direction as the placement hold uses them.
UInt32 FindTarget(int* how)
{
    *how = 0;
    void* p = Player();
    if (!p || g_refs.empty() || build::g_targetID || wirehand::g_aimed)  // a placed piece or a wire under the crosshair is build mode's
        return 0;
    float* pp = RefPos(p);
    int here = settle::At(pp);
    float* pr = RefRot(p);
    float cp = cosf(pr[0]);
    float d[3] = {sinf(pr[2]) * cp, cosf(pr[2]) * cp, -sinf(pr[0])};
    float eye[3];
    EyePos(p, eye);
    float farPt[3] = {eye[0] + d[0] * kReach, eye[1] + d[1] * kReach, eye[2] + d[2] * kReach};
    float hit[3] = {};
    void* col = nullptr;
    float tHit = kReach;
    UInt32 rayHit = 0;  // a scrappable reference the ray hit; a plant (no collision) crossed before it still wins
    if (Raycast(p, eye, farPt, hit, nullptr, &col))
    {
        tHit = sqrtf((hit[0] - eye[0]) * (hit[0] - eye[0]) + (hit[1] - eye[1]) * (hit[1] - eye[1]) +
                     (hit[2] - eye[2]) * (hit[2] - eye[2]));
        void* r = RefFromCollidable(col);
        if (r && Scrappable(FormID(r)))
            rayHit = FormID(r);
    }
    // no collision (most plants): the bound sphere, crossed before the ray hit anything
    UInt32 best = 0;
    float bestScore = 1e9f;
    for (const auto& kv : g_refs)
    {
        if (kv.second.st != here)
            continue;
        float ex = kv.second.x - pp[0], ey = kv.second.y - pp[1];
        if (ex * ex + ey * ey > (kReach + 300.f) * (kReach + 300.f))
            continue;
        void* r = Scrappable(kv.first);
        if (!r)
            continue;
        auto hc = g_hasCol.find(kv.first);
        bool has = hc != g_hasCol.end() ? hc->second : (g_hasCol[kv.first] = InspectOrSetLayers(r).pickable > 0);  // a ray meets it
        if (has)
            continue;
        const float* b = WorldBound(Get3D(r));
        if (!b || b[3] <= 1.f)
            continue;
        float c[3] = {b[0] - eye[0], b[1] - eye[1], b[2] - eye[2]};
        float tc = c[0] * d[0] + c[1] * d[1] + c[2] * d[2];
        if (tc <= 0.f)
            continue;
        float q[3] = {c[0] - d[0] * tc, c[1] - d[1] * tc, c[2] - d[2] * tc};
        float perp = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
        float rad = b[3] * 0.8f;
        if (perp >= rad)
            continue;
        float tIn = tc - sqrtf(rad * rad - perp * perp);
        if (tIn > tHit + (rayHit ? -8.f : 16.f) || tIn > kReach)
            continue;
        float score = perp / rad + tIn / kReach;
        if (score < bestScore)
        {
            bestScore = score;
            best = kv.first;
        }
    }
    if (best)
    {
        *how = 2;
        return best;
    }
    if (rayHit)
        *how = 1;
    return rayHit;
}

// Scrap one reference: disable it, record it, give its components. Returns false if it isn't scrappable now.
// F4's FinishDestroyItem (0x140207eb0) wakes every body in the scrapped item's box (hknpWorld::activateBodiesInAabb),
// so what rested on it falls: here every Havok entity of the refs in the scrapped ref's cell within its bound sphere
// (plus 64) is activated (hkpEntity::activate through its queueing wrapper 0x00c9c300; fixed bodies, motion type 5,
// are left as they are). Review A2, 20 Dec: loose things on a scrapped car or table hung in the air. Only entities
// (broad-phase type 1 at hkpWorldObject+0x28), never phantoms. Statics on a support don't fall: clutterfile.py keeps
// such supports (@keep support)
int WakeAbove(void* r)
{
    void* cell = r ? ParentCell(r) : nullptr;
    const float* b = r ? WorldBound(Get3D(r)) : nullptr;
    if (!cell || !b)
        return 0;
    const float reach = b[3] + 64.f;
    int woke = 0, refs = 0;
    void* node = (char*)cell + 0xAC;  // the cell's references (BSSimpleList, the head in place)
    for (int n = 0; node && n < 20000; ++n, node = ((void**)node)[1])
    {
        void* it = ((void**)node)[0];
        if (!it || it == r || IsActorRef(it) || IsDisabled(it) || !Get3D(it))
            continue;
        const float* q = RefPos(it);
        const float dx = q[0] - b[0], dy = q[1] - b[1], dz = q[2] - b[2];
        if (dx * dx + dy * dy + dz * dz > reach * reach)
            continue;
        ++refs;
        WalkNiTree((char*)Get3D(it), 0, [&](char* nd) {
            char* col = *(char**)(nd + 0x1C);
            char* bwo = col ? *(char**)(col + 0x10) : nullptr;
            char* hwo = bwo ? *(char**)(bwo + 0x08) : nullptr;
            if (!hwo || *(signed char*)(hwo + 0x28) != 1)
                return;
            ((void(__fastcall*)(void*, int))0x00C9C300)(hwo, 0);
            ++woke;
        });
    }
    if (woke)
        Log("clutter: woke %d bodies of %d references over %08X", woke, refs, FormID(r));
    return woke;
}

bool Scrap(UInt32 id, std::string* report)
{
    void* r = Scrappable(id);
    if (!r)
        return false;
    UInt32 base = g_refs[id].base;  // the row's: what it gives stays the same when a mod swapped the object
    std::string cls = g_refs[id].cls;
    if (g_highlit == id)
        Highlight(0);
    // a container's contents go where its components go (F4 moves them to the workbench)
    bool cont = FormType(BaseForm(r)) == 0x1B;  // TESObjectCONT
    void* into = ComponentsContainer();
    if (cont && into)
        RunCmd(r, "RemoveAllItems %08X", FormID(into));
    RunCmd(r, "Disable");
    {
        std::lock_guard<std::mutex> lk(g_scrapLock);
        g_scrapped.push_back(id);
    }
    std::string what;
    int n = GiveComponents(base, into, &what);
    // what goes with it (@with, review A9, 20 Dec: the Wolfhorn water tank's lid hung in the air and its sound played
    // on): disabled and recorded with it; a table row among them gives its components too
    auto wi = g_with.find(id);
    for (UInt32 w : wi != g_with.end() ? wi->second : std::vector<UInt32>())
    {
        void* wr = LookupForm(w);
        if (!wr || IsScrapped(w) || IsDisabled(wr))
            continue;
        RunCmd(wr, "Disable");
        {
            std::lock_guard<std::mutex> lk(g_scrapLock);
            g_scrapped.push_back(w);
        }
        if (g_refs.count(w) && BaseForm(wr))
        {
            std::string more;
            n += GiveComponents(g_refs[w].base, into, &more);
            if (!more.empty())
                what += (what.empty() ? "" : ", ") + more;
        }
        Log("clutter: %08X goes with %08X", w, id);
    }
    WakeAbove(r);
    ++g_scrapCount;
    char buf[240];
    snprintf(buf, sizeof buf, "Scrapped %s: %s%s", LabelOf(base).c_str(), what.empty() ? "nothing" : what.c_str(),
             cont ? (into == Player() ? "; its contents to you" : "; its contents to the workbench") : "");
    HudMessage(buf);
    g_reportUntil = GetTickCount() + 1200;  // the report stays readable before the next offer replaces it
    {
        const settle::Settlement* s = into ? settle::Get(settle::At(RefPos(into))) : nullptr;
        Log("clutter: scrapped %08X (base %08X, %s): %d items, %s -> %s %08X%s%s", id, base, cls.c_str(), n,
            what.c_str(), into == Player() ? "the player" : "container", into ? FormID(into) : 0, s ? " in " : "",
            s ? s->id.c_str() : "");
    }
    if (report)
        *report = buf;
    if (g_target == id)
        g_target = 0;
    return true;
}

// Every recorded reference that is loaded and enabled is disabled again (after a load, when its cell loads again), and
// every loaded table reference that is disabled but not recorded is recorded (a save made before its record existed:
// none of the 173 is ever disabled by the base game; no enable parent, no script).
// A recorded id that still names what was scrapped: a row of the table with that base, or what goes with one (@with).
// Records from before 21 Dec carry no file names, so an id can name another file's object after a load order change:
// that one is left alone
bool Recorded(UInt32 id, void* r)
{
    if (!g_tableLoaded)
        return true;
    auto e = g_refs.find(id);
    if (e != g_refs.end())
        return IsRows(r, e->second);
    for (const auto& w : g_with)
        if (std::find(w.second.begin(), w.second.end(), id) != w.second.end())
            return true;
    return false;
}

int Sweep()
{
    std::vector<UInt32> ids;
    {
        std::lock_guard<std::mutex> lk(g_scrapLock);
        ids = g_scrapped;
    }
    int n = 0, adopted = 0;
    for (UInt32 id : ids)
        if (void* r = LookupForm(id))
            if (FormType(r) == kFormType_Reference && !IsDisabled(r) && Recorded(id, r))
            {
                RunCmd(r, "Disable");
                ++n;
            }
    for (const auto& kv : g_refs)
        if (void* r = LookupForm(kv.first))
            if (FormType(r) == kFormType_Reference && IsDisabled(r) && !IsScrapped(kv.first))
            {
                std::lock_guard<std::mutex> lk(g_scrapLock);
                g_scrapped.push_back(kv.first);
                ++adopted;
            }
    if (n || adopted)
        Log("clutter: sweep disabled %d recorded references again, recorded %d found disabled", n, adopted);
    return n;
}

void WriteRecord()
{
    std::lock_guard<std::mutex> lk(g_scrapLock);
    auto f = savefile::Begin("scrapped");
    f.Put("NVWorkshop clutter 1\n");
    {
        // which file each load slot is (FileMap's lines): the slots move when plugins are added, removed or re-dated, and
        // the ids would then name another file's objects (the review, 21 Dec)
        std::set<UInt32> slots;
        for (UInt32 id : g_scrapped)
            slots.insert(id >> 24);
        void* dh = *(void**)0x011C3F2C;
        const UInt32 n = dh ? ((UInt32(__thiscall*)(void*))0x0051f550)(dh) : 0;
        for (UInt32 s : slots)
            if (s < n)
                if (const char* tf = (const char*)((void*(__thiscall*)(void*, int))0x00465010)(dh, (int)s))
                    f.Put("@file %02X %s\n", s, tf + 0x20);
    }
    for (UInt32 id : g_scrapped)
        f.Put("%08X\n", id);
    Log("clutter: wrote %u scrapped references", (unsigned)g_scrapped.size());
}

void ReadRecord()
{
    std::lock_guard<std::mutex> lk(g_scrapLock);
    g_scrapped.clear();
    auto f = savefile::Get("scrapped");
    if (!f)
        return;
    char line[320];
    unsigned id;
    FileMap map;
    int gone = 0;
    while (f.Line(line, sizeof line))
    {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
            s.pop_back();
        if (map.Line(s))
            continue;
        if (line[0] == 'N' || sscanf(line, "%8x", &id) != 1)
            continue;
        if (const UInt32 now = map(id))
            g_scrapped.push_back(now);
        else
            ++gone;  // its file isn't loaded now
    }
    if (gone)
        Log("clutter: %d recorded references belong to files that aren't loaded", gone);
    g_sweepNow = true;
    Log("clutter: read %u scrapped references", (unsigned)g_scrapped.size());
}

// ---- keys
// The core's KeyPressed (nvworkshop.cpp): the game's own DirectInput state, snapshotted once at the frame's start, so a
// press is "down this frame, up the last" and build and clutter agree on it. GetAsyncKeyState saw no key at all in the
// 10 Dec playtest, fullscreen on the monitor. A key already held when build mode comes on isn't a press.
bool ScrapKeyPressed()
{
    if (menu::KeysElsewhere())  // the console or another menu: not our X and R
        return false;
    for (int vk : kScrapKeys)
        if (::KeyPressed(vk))
            return true;
    return false;
}

// a scrap key pressed in build mode: the target under the crosshair, unless X was build's (a placed piece under the
// crosshair last frame: build's Tick, which runs first, has scrapped it). Returns whether something was scrapped.
// The reference the crosshair's ray meets (within reach), or null (the ground, the sky). *dist: how far.
void* AimedRef(float* dist = nullptr)
{
    void* p = Player();
    if (!p)
        return nullptr;
    float* pp = RefPos(p);
    float* pr = RefRot(p);
    float cp = cosf(pr[0]);
    float d[3] = {sinf(pr[2]) * cp, cosf(pr[2]) * cp, -sinf(pr[0])};
    float eye[3];
    EyePos(p, eye);
    float farPt[3] = {eye[0] + d[0] * kReach, eye[1] + d[1] * kReach, eye[2] + d[2] * kReach};
    float hit[3] = {};
    void* col = nullptr;
    if (!Raycast(p, eye, farPt, hit, nullptr, &col))
        return nullptr;
    if (dist)
        *dist = sqrtf((hit[0] - eye[0]) * (hit[0] - eye[0]) + (hit[1] - eye[1]) * (hit[1] - eye[1]) +
                      (hit[2] - eye[2]) * (hit[2] - eye[2]));
    return RefFromCollidable(col);
}

// Why reference r can't be scrapped, for the HUD ("" if it can). *cls: its class for the log (the table's, the
// survey's from @noscrap, else its base's form type).
std::string WhyNot(void* r, std::string* cls)
{
    *cls = "-";
    if (!r || FormType(r) < kFormType_Reference || FormType(r) > kFormType_Creature)
        return "nothing to scrap there";
    UInt32 id = FormID(r);
    void* b = BaseForm(r);
    UInt32 base = b ? FormID(b) : 0;
    UInt32 bt = b ? FormType(b) : 0;
    auto e = g_refs.find(id);
    if (e != g_refs.end())
    {
        *cls = e->second.cls;
        const settle::Settlement* s = settle::Get(e->second.st);
        if (IsScrapped(id) || IsDisabled(r))
            return "already scrapped";
        if (s && !settle::Owned(e->second.st))
            return s->name + " isn't your settlement yet: claim its workbench first";
        if (s && !settle::Inside(*s, RefPos(r)))
            return "it's outside " + s->name + "'s border";
        return Scrappable(id) ? "" : "it isn't loaded";
    }
    static const char* const kKeep[][2] = {
        {"quest", "a quest needs it"}, {"persistent", "the game keeps track of it"}, {"script", "it runs a script"},
        {"owner", "it belongs to someone"}, {"parent", "the game turns it on and off"}, {"disabled", "it's switched off"},
        {"support", "it holds up what stands on it"}, {"marker", "the map marker stands on it"}};
    auto k = g_keep.find(id);
    if (k != g_keep.end())
    {
        *cls = "kept:" + k->second;
        for (const auto& kv : kKeep)
            if (k->second == kv[0])
                return kv[1];
        return "it stays";
    }
    // by class (the scrap surveys) or by form type
    static const char* const kClass[][2] = {
        {"natural_rock", "rock and landscape stay"}, {"building", "buildings stay"},
        {"machine", "machinery stays"}, {"live_crop", "a living crop: harvest it instead"},
        {"live_plant", "a living plant"}, {"marker_or_effect", "nothing to scrap there"}};
    auto n = g_noscrap.find(base);
    if (n != g_noscrap.end())
    {
        *cls = n->second;
        for (const auto& kv : kClass)
            if (n->second == kv[0])
                return kv[1];
    }
    char tn[8];
    snprintf(tn, sizeof tn, "%02X", bt);
    if (*cls == "-")
        *cls = std::string("type:") + tn;
    if (FormType(r) != kFormType_Reference || bt == 0x2A || bt == 0x2B)  // NPC_, CREA
        return "it's alive";
    switch (bt)
    {
    case 0x1C: return "doors stay";
    case 0x18: case 0x19: case 0x1A: case 0x1D: case 0x1F: case 0x28: case 0x29: case 0x2E: case 0x2F: case 0x31:
        return "pick it up instead";  // ARMO BOOK CLOT INGR MISC WEAP AMMO KEYM ALCH NOTE
    case 0x15: case 0x16: case 0x17: return "it works: it can be used";  // ACTI TACT TERM
    case 0x1B: return "a container New Vegas uses";
    case 0x27: return "furniture New Vegas uses";
    case 0x25: case 0x26: return "a living plant";  // TREE FLOR
    }
    if (settle::At(RefPos(r)) < 0)
        return "it's outside the settlement";
    return "it isn't on the scrap list";
}

// X or R found nothing to scrap: say why in the HUD and log it, so a playtest log shows what was tried
void Refuse()
{
    g_lastRefusal.clear();
    float dist = 0.f;
    void* r = AimedRef(&dist);
    std::string cls;
    std::string why = WhyNot(r, &cls);
    if (why.empty())
        return;
    void* b = r ? BaseForm(r) : nullptr;
    Log("clutter: not scrappable: ref %08X base %08X class %s at %.0f: %s", r ? FormID(r) : 0, b ? FormID(b) : 0,
        cls.c_str(), dist, why.c_str());
    ++g_refusals;
    if (!r)  // the ground or the sky: logged only
        return;
    g_lastRefusal = "Can't scrap this: " + why;
    HudMessage(g_lastRefusal.c_str());
    g_reportUntil = GetTickCount() + 1200;
}

// "Scrap Wooden Crate?" and what comes back, one a line, as a placed piece's box has it (menu::ConfirmAsk)
std::string ScrapQuestion(UInt32 base)
{
    std::string name = LabelOf(base);  // "metal bucket": as a name here ("Scrap Metal Bucket?"), as the pieces' are
    for (size_t i = 0; i < name.size(); ++i)
        if (!i || name[i - 1] == ' ')
            name[i] = (char)toupper((unsigned char)name[i]);
    std::string text = "Scrap " + name + "?";
    int mult = 1;
    if (const std::vector<Yield>* ys = YieldsOf(base, &mult))
        for (const Yield& y : *ys)
        {
            auto nm = g_itemName.find(y.item);
            text += "\n" + (nm == g_itemName.end() ? std::string("items") : nm->second) + " (" +
                    std::to_string(y.count * mult) + ")";
        }
    return text;
}
bool ScrapByKey(UInt32 id)
{
    if (!Scrap(id, nullptr))
        return false;
    ++g_keyScraps;
    return true;
}

// true: scrapped, or Fallout 4's confirm box is up for it (in the player's build mode; its yes scraps it)
bool OnScrapKey()
{
    if (!g_target || g_buildHadTarget || build::g_targetID)
        return false;
    return menu::ConfirmAsk(3, Scrappable(g_target)) || ScrapByKey(g_target);
}

// ---- build mode for tests (ws_clutter_mode); the menu's own build mode (menu::g.buildMode) turns this feature on too
void SetBuildMode(bool on)
{
    g_mode = on;
    if (!on)
    {
        Highlight(0);
        g_target = 0;
        g_prompted = 0;
        HudDropPrompt();
    }
}

// This feature is on: build mode of some kind (clutter's test mode; build's key mode, the menu's workshop view or
// ws_build_mode, where X scraps placed pieces: 10 Dec playtest, build's X worked and clutter never came on; the menu's
// build mode with its dialog closed), nothing held, the player in an owned settlement.
bool On()
{
    return (g_mode || build::g_mode || menu::g.buildMode) && !g_hold.active && g_here >= 0 &&
           settle::Owned(g_here);
}

// every frame in the world (kMessage_MainGameLoop), after the placement hold's update
void Tick()
{
    const bool yield = g_yield;
    g_yield = false;
    DWORD now = GetTickCount();
    if (!g_sweepOff && (g_sweepNow || now - g_lastSweep > 1000))
    {
        g_sweepNow = false;
        g_lastSweep = now;
        Sweep();
    }
    if (g_lightSweepDue && !settle::LoadSettling())
    {
        g_lightSweepDue = false;
        if (int n = LightSweep())
            Log("clutter: removed %d shrub highlight light(s) a save had kept (51j)", n);
    }
    void* p = Player();
    g_here = p ? settle::At(RefPos(p)) : -1;
    // build mode: the menu's (its dialog closed, so the keys are the player's) or ws_clutter_mode's
    bool on = On();
    if (!on)
    {
        if (g_highlit || g_target)
        {
            Highlight(0);
            g_target = g_prompted = 0;
            HudDropPrompt();
        }
        g_buildHadTarget = build::g_targetID != 0;
        return;
    }
    if (yield)  // R repairs the damaged piece in front: no target, no highlight; its prompt is the repair's
    {
        if (g_highlit || g_target)
        {
            Highlight(0);
            g_target = g_prompted = 0;
            HudDropPrompt();  // the offer goes with the target, or it stays up over the repair's prompt
        }
        // (no key state to keep: the core's KeyPressed is an edge, so the R that repaired doesn't scrap next frame; the
        // damaged piece is build's target, so X on it mustn't also scrap clutter behind it the frame it goes)
        g_buildHadTarget = build::g_targetID != 0;
        return;
    }
    LoadTable();
    int how = 0;
    UInt32 t = FindTarget(&how);
    if (t != g_target)
    {
        g_target = t;
        g_targetHow = how;
        Highlight(t);
        if (!t)
        {
            g_prompted = 0;
            HudDropPrompt();
        }
    }
    if (g_target == g_prompted)
        HudKeepPrompt();
    else if (g_target && now >= g_reportUntil)
    {
        g_prompted = g_target;
        const Entry& e = g_refs[g_target];
        char buf[240];
        snprintf(buf, sizeof buf, "X) Scrap %s (%s)", LabelOf(e.base).c_str(), YieldText(e.base).c_str());
        HudMessage(buf, true);
        g_offer.assign(buf, strnlen(buf, 0x103));
        ++g_prompts;
    }
    if (ScrapKeyPressed() && !OnScrapKey() && !g_target && !g_buildHadTarget && !build::g_targetID && !wirehand::g_aimed && !loose::Target())
        Refuse();
    g_buildHadTarget = build::g_targetID != 0;
}

// every NVSE message nvworkshop.cpp gets (PostLoad, PreLoadGame, OnRefSet3D, ...)
void OnMsg(NVSEMessage* msg)
{
    switch (msg->type)
    {
    case kMessage_SaveGame:
        WriteRecord();
        break;
    case kMessage_PreLoadGame:
        g_target = g_highlit = g_prompted = g_light = 0;
        g_hudOurs.clear(), g_hudIsPrompt = false, g_offer.clear();
        g_hasCol.clear();
        g_lightSweepDue = false;
        ReadRecord();
        break;
    case kMessage_ExitToMainMenu:
    case kMessage_NewGame:
        g_target = g_highlit = g_prompted = g_light = 0;
        g_hudOurs.clear(), g_hudIsPrompt = false, g_offer.clear();
        g_hasCol.clear();
        g_lightSweepDue = false;
        ReadRecord();
        break;
    case kMessage_PostLoadGame:
        g_sweepNow = true;
        g_lightSweepDue = true;  // 51j: was done here, inside the load
        break;
    case kMessage_OnRefSet3D:  // any thread: a recorded reference got its 3D back (its cell loaded): sweep next frame
        if (msg->data && msg->dataLen >= 4)
            if (void* ref = ((void**)msg->data)[0])
                if (FormID(ref) >> 24 != 0xFF && IsScrapped(FormID(ref)))
                    g_sweepNow = true;
        break;
    }
}

#ifdef NVWS_TESTBUS
// Point the player's view at a reference from `dist` away. Tries 16 directions (the side towards the area's centre
// first) at 1x and 1.5x the distance (within reach), and three aim points (the bound's middle, the origin a little up,
// half way between), and takes the first with a clear line: the game's ray from the eye hits this reference (open
// scaffolding and thin poles let a ray at the middle through), or, with no collision (most plants), nothing before its
// bound sphere. Returns false if none is clear (then it looks at the middle from the first direction).
bool LookAt(void* r, float dist)
{
    void* p = Player();
    const float* b = WorldBound(Get3D(r));
    float* o = RefPos(r);
    float c[3] = {o[0], o[1], o[2]};
    float rad = b ? b[3] : 32.f;
    if (b)
        c[0] = b[0], c[1] = b[1], c[2] = b[2];
    float aims[3][3] = {{c[0], c[1], c[2]}, {o[0], o[1], o[2] + 20.f},
                        {(c[0] + o[0]) / 2, (c[1] + o[1]) / 2, (c[2] + o[2] + 20.f) / 2}};
    bool hasCol = InspectOrSetLayers(r).pickable > 0;
    const settle::Settlement* st = g_refs.count(FormID(r)) ? settle::Get(g_refs[FormID(r)].st) : nullptr;
    float a0 = st ? atan2f(st->cx - c[0], st->cy - c[1]) : 0.f;  // the side towards the settlement's middle first
    float pos[3] = {0, 0, 0}, aim[3] = {c[0], c[1], c[2]};
    bool found = false, first = true;
    for (int k = 0; k < 2 && !found; ++k)
        for (int i = 0; i < 16 && !found; ++i)
        {
            float a = a0 + ((i & 1) ? -1.f : 1.f) * ((i + 1) / 2) * (6.2831853f / 16.f);
            float d = std::min(dist * (k ? 1.5f : 1.f), std::max(dist, kReach - 100.f));
            float px = c[0] + sinf(a) * d, py = c[1] + cosf(a) * d, pz = o[2];
            if (!GroundAt(p, px, py, c[2], &pz))
                continue;
            // inside its settlement's border: build mode is off outside (the windmill at Wolfhorn's edge, 11 Dec)
            float sp[3] = {px, py, pz};
            if (st && !settle::Inside(*st, sp))
                continue;
            if (first)
                pos[0] = px, pos[1] = py, pos[2] = pz, first = false;
            float eye[3] = {px, py, pz + 4.f + g_eyeOff[2]};
            for (int j = 0; j < (hasCol ? 3 : 1) && !found; ++j)
            {
                const float* t = aims[j];
                float hit[3];
                void* col = nullptr;
                // past the aim point, so a ray that grazes it still ends in the object
                float far2[3] = {eye[0] + (t[0] - eye[0]) * 1.3f, eye[1] + (t[1] - eye[1]) * 1.3f, eye[2] + (t[2] - eye[2]) * 1.3f};
                bool h = Raycast(p, eye, far2, hit, nullptr, &col);
                bool clear;
                float th = h ? sqrtf((hit[0] - eye[0]) * (hit[0] - eye[0]) + (hit[1] - eye[1]) * (hit[1] - eye[1]) + (hit[2] - eye[2]) * (hit[2] - eye[2])) : 1e9f;
                if (hasCol)
                    clear = h && RefFromCollidable(col) == r && th < kReach - 40.f;
                else
                {
                    float toC = sqrtf((t[0] - eye[0]) * (t[0] - eye[0]) + (t[1] - eye[1]) * (t[1] - eye[1]) + (t[2] - eye[2]) * (t[2] - eye[2]));
                    clear = th >= toC - rad * 0.5f && toC - rad * 0.5f < kReach - 40.f;
                }
                if (clear)
                {
                    pos[0] = px, pos[1] = py, pos[2] = pz;
                    aim[0] = t[0], aim[1] = t[1], aim[2] = t[2];
                    found = true;
                }
            }
        }
    RunCmd(p, "SetPos X %.1f", pos[0]);
    RunCmd(p, "SetPos Y %.1f", pos[1]);
    RunCmd(p, "SetPos Z %.1f", pos[2] + 4.f);
    float dx = aim[0] - pos[0], dy = aim[1] - pos[1], dz = aim[2] - (pos[2] + 4.f + g_eyeOff[2]);
    float yaw = atan2f(dx, dy) * 57.29578f;
    float pitch = -atan2f(dz, sqrtf(dx * dx + dy * dy)) * 57.29578f;
    RunCmd(p, "SetAngle Z %.2f", yaw < 0.f ? yaw + 360.f : yaw);
    RunCmd(p, "SetAngle X %.2f", pitch);
    return found;
}

// a bus line: return 0 if not this feature's (the next feature, then the core verbs, get it), else as MyVerb does
int Verb(const std::vector<std::string>& t, const std::string& line, void* a, DWORD now)
{
    (void)line;
    (void)a;
    (void)now;
    const std::string& c = t[0];
    if (c.rfind("ws_clutter_", 0) != 0)
        return 0;
    LoadTable();
    // ws_clutter_reload: read clutter.txt again
    if (c == "ws_clutter_filelist")  // D9: the game's loaded files by slot (TESDataHandler's compiled list)
    {
        void* dh = *(void**)0x011C3F2C;
        const int n = dh ? (int)((UInt32(__thiscall*)(void*))0x0051f550)(dh) : 0;
        for (int i = 0; i < n && i < 255; ++i)
            if (const char* f = (const char*)((void*(__thiscall*)(void*, int))0x00465010)(dh, i))
                modlab::Out("ws_clutter_filelist %02X %s (compile index %02X)", i, f + 0x20, *(UInt8*)(f + 0x40C));
        return 1;
    }
    if (c == "ws_clutter_table" && t.size() >= 2)  // D9: an id as the table holds it (after FileMap): ref, base yield, noscrap
    {
        const UInt32 id = strtoul(t[1].c_str(), nullptr, 16);
        auto by = g_baseYield.find(id);
        modlab::Out("ws_clutter_table %08X: ref %d baseyield %d noscrap %d", id, g_refs.count(id) ? 1 : 0,
                    by == g_baseYield.end() ? 0 : (int)by->second.size(), g_noscrap.count(id) ? 1 : 0);
        modlab::Value("ws_clutter_table_ref", g_refs.count(id) ? 1.f : 0.f);
        modlab::Value("ws_clutter_table_baseyield", by == g_baseYield.end() ? 0.f : (float)by->second.size());
        modlab::Value("ws_clutter_table_noscrap", g_noscrap.count(id) ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_clutter_reload")
    {
        LoadTable(true);
        g_hasCol.clear();
        modlab::Out("ws_clutter_reload: %u references in %u settlements", (unsigned)g_refs.size(),
                    (unsigned)settle::All().size());
        modlab::Value("ws_clutter_refs", (float)g_refs.size());
        return 1;
    }
    // ws_clutter_list [class|all] [max] [SETTLEMENT|all]: the table's references by class: loaded, with 3D, scrapped,
    // disabled, in their area. The settlement the player is in by default (all of them when in none).
    // ws_clutter_audit ID: the settlement's table references as the game has them: loaded, the table's base, not
    // persistent (flag 0x400: what a quest or script can name), not disabled unless scrapped, where the table says.
    // clutterfile.py already left out persistent, scripted, enable-parented and quest-named references (FalloutNV.esm);
    // this checks the running game agrees.
    if (c == "ws_clutter_audit" && t.size() >= 2)
    {
        int only = settle::Find(t[1]);
        int n = 0, loaded = 0, badBase = 0, persistent = 0, disabled = 0, moved = 0;
        std::string bad;
        for (const auto& kv : g_refs)
        {
            const Entry& e = kv.second;
            if (e.st != only)
                continue;
            ++n;
            void* r = LookupForm(kv.first);
            if (!r || FormType(r) != kFormType_Reference)
                continue;
            ++loaded;
            char why[64] = "";
            if (!IsRows(r, e))
                ++badBase, strcat(why, " base");
            if (build::FormFlags(r) & 0x400)
                ++persistent, strcat(why, " persistent");
            if (IsDisabled(r) && !IsScrapped(kv.first))
                ++disabled, strcat(why, " disabled");
            float* rp = RefPos(r);
            float tol = e.cls == "junk" ? 300.f : 50.f;  // loose items settle under physics, or get kicked
            if (fabsf(rp[0] - e.x) > tol || fabsf(rp[1] - e.y) > tol || fabsf(rp[2] - e.z) > tol)
                ++moved, strcat(why, " moved");
            if (*why && bad.size() < 300)
            {
                char b[96];
                snprintf(b, sizeof b, " %08X:%s", kv.first, why);
                bad += b;
            }
        }
        modlab::Out("ws_clutter_audit %s: %d references, %d loaded; base differs %d, persistent %d, disabled %d, moved %d%s",
                    t[1].c_str(), n, loaded, badBase, persistent, disabled, moved, bad.c_str());
        modlab::Value("ws_clutter_audit_n", (float)n);
        modlab::Value("ws_clutter_audit_loaded", (float)loaded);
        modlab::Value("ws_clutter_audit_bad", (float)(badBase + persistent + disabled + moved));
        return 1;
    }
    if (c == "ws_clutter_list")
    {
        std::string want = t.size() >= 2 ? t[1] : "";
        int maxShow = t.size() >= 3 ? atoi(t[2].c_str()) : 0;
        void* p = Player();
        int only = t.size() >= 4 ? (t[3] == "all" ? -1 : settle::Find(t[3])) : (p ? settle::At(RefPos(p)) : -1);
        const settle::Settlement* os = settle::Get(only);
        modlab::Out("ws_clutter_list: %s", os ? os->name.c_str() : "every settlement");
        modlab::Value("ws_clutter_settlement", (float)only);
        std::map<std::string, std::vector<int>> cnt;  // total, loaded, 3d, scrapped, disabled, in area
        int shown = 0;
        for (const auto& kv : g_refs)
        {
            const Entry& e = kv.second;
            if (only >= 0 && e.st != only)
                continue;
            if (!want.empty() && want != "all" && e.cls != want)
                continue;
            std::vector<int>& k = cnt[e.cls];
            if (k.empty())
                k.assign(6, 0);
            void* r = LookupForm(kv.first);
            k[0]++;
            if (r)
                k[1]++;
            if (r && Get3D(r))
                k[2]++;
            if (IsScrapped(kv.first))
                k[3]++;
            if (r && IsDisabled(r))
                k[4]++;
            float pos[3] = {e.x, e.y, e.z};
            if (InArea(r ? RefPos(r) : pos))
                k[5]++;
            if (shown < maxShow)
            {
                ++shown;
                float dist = p ? sqrtf((e.x - RefPos(p)[0]) * (e.x - RefPos(p)[0]) + (e.y - RefPos(p)[1]) * (e.y - RefPos(p)[1])) : 0.f;
                modlab::Out("  %08X base %08X %-12s (%.0f, %.0f, %.0f) %.0f away%s%s%s%s", kv.first, e.base, e.cls.c_str(),
                            e.x, e.y, e.z, dist, r ? "" : " not loaded", r && Get3D(r) ? " 3d" : "",
                            r && IsDisabled(r) ? " disabled" : "", IsScrapped(kv.first) ? " scrapped" : "");
            }
        }
        int tot[6] = {};
        for (const auto& kv : cnt)
        {
            modlab::Out("ws_clutter_list %-12s %3d refs, %3d loaded, %3d with 3D, %3d scrapped, %3d disabled, %3d in area",
                        kv.first.c_str(), kv.second[0], kv.second[1], kv.second[2], kv.second[3], kv.second[4], kv.second[5]);
            for (int i = 0; i < 6; ++i)
                tot[i] += kv.second[i];
        }
        modlab::Out("ws_clutter_list total %d refs, %d loaded, %d with 3D, %d scrapped, %d disabled, %d in area", tot[0],
                    tot[1], tot[2], tot[3], tot[4], tot[5]);
        modlab::Value("ws_clutter_total", (float)tot[0]);
        modlab::Value("ws_clutter_loaded", (float)tot[1]);
        modlab::Value("ws_clutter_with3d", (float)tot[2]);
        modlab::Value("ws_clutter_scrapped", (float)tot[3]);
        modlab::Value("ws_clutter_disabled", (float)tot[4]);
        modlab::Value("ws_clutter_inarea", (float)tot[5]);
        return 1;
    }
    // ws_clutter_pick CLASS [n]: the n-th loaded, unscrapped reference of a class, nearest its settlement's middle first,
    // in the settlement the player is in (any, when in none) (prints its id; value ws_clutter_pick)
    if (c == "ws_clutter_pick" && t.size() >= 2)
    {
        int nth = t.size() >= 3 ? atoi(t[2].c_str()) : 0;
        void* p = Player();
        int only = p ? settle::At(RefPos(p)) : -1;
        std::vector<std::pair<float, UInt32>> v;
        for (const auto& kv : g_refs)
            if (kv.second.cls == t[1] && (only < 0 || kv.second.st == only) && Scrappable(kv.first))
            {
                const settle::Settlement* st = settle::Get(kv.second.st);
                float dx = kv.second.x - (st ? st->cx : 0.f), dy = kv.second.y - (st ? st->cy : 0.f);
                v.push_back({dx * dx + dy * dy, kv.first});
            }
        std::sort(v.begin(), v.end());
        UInt32 id = nth < (int)v.size() ? v[nth].second : 0;
        modlab::Out("ws_clutter_pick %s #%d: %08X (%u candidates)", t[1].c_str(), nth, id, (unsigned)v.size());
        modlab::Value("ws_clutter_pick", (float)id);
        return 1;
    }
    // ws_clutter_settlements: the settlements (clutter.txt), their references, and the one the player is in
    if (c == "ws_clutter_settlements")
    {
        void* p = Player();
        int here = p ? settle::At(RefPos(p)) : -1;
        const auto& all = settle::All();
        for (size_t i = 0; i < all.size(); ++i)
        {
            const settle::Settlement& s = all[i];
            int n = 0;
            for (const auto& kv : g_refs)
                n += kv.second.st == (int)i;
            modlab::Out("ws_clutter_settlements %d %s: %s, marker %08X, area (%.0f, %.0f) r %.0f z %.0f-%.0f, bench %.0f %.0f "
                        "yaw %.0f, %d references%s", (int)i, s.id.c_str(), s.name.c_str(), s.marker, s.cx, s.cy, s.r, s.z0,
                        s.z1, s.bench[0], s.bench[1], s.bench[2], n, (int)i == here ? " (the player is here)" : "");
        }
        modlab::Value("ws_clutter_settlements", (float)all.size());
        modlab::Value("ws_clutter_here", (float)here);
        return 1;
    }
    // ws_clutter_hud: the corner message on screen now (the head of the HUD's queue), and whether it is ours
    if (c == "ws_clutter_hud")
    {
        char* h = HudHead();
        bool ours = HudOursShowing(), offer = HudOfferShowing();
        int queued = 0;
        for (char* n = HudMenu() ? *(char**)(HudMenu() + 0x190) : nullptr; n && queued < 99; n = *(char**)(n + 4))
            ++queued;
        modlab::Out("ws_clutter_hud: %s%s (queue: %s; %d behind, up at %u, now %u, for %.1f s)", h ? h : "(none)",
                    offer ? " [our offer]" : ours ? " [ours]" : "",
                    h && *(void**)(HudMenu() + 0x190) ? "more behind it" : "just this", queued,
                    HudMenu() ? *(UInt32*)(HudMenu() + 0x194) : 0, GetTickCount(), h ? *(float*)(h + 0x30C) : 0.f);
        modlab::Value("ws_clutter_hud_queued", (float)queued);
        modlab::Value("ws_clutter_hud_ours", offer ? 2.f : ours ? 1.f : 0.f);
        modlab::Value("ws_clutter_hud_target", offer ? (float)g_prompted : 0.f);
        return 1;
    }
    // ws_clutter_mode 0|1: build mode off/on without the menu (the menu's own build mode turns it on as well)
    if (c == "ws_clutter_mode" && t.size() >= 2)
    {
        SetBuildMode(atoi(t[1].c_str()) != 0);
        modlab::Out("ws_clutter_mode: %d", (int)g_mode);
        return 1;
    }
    // ws_clutter_look REF [dist]: stand the player `dist` from a reference, looking at its middle
    if (c == "ws_clutter_look" && t.size() >= 2)
    {
        void* r = ResolveRefToken(t[1]);
        if (!r)
        {
            modlab::Out("ws_clutter_look: %s not found (not loaded?)", t[1].c_str());
            return 1;
        }
        float dist = t.size() >= 3 ? (float)atof(t[2].c_str()) : 0.f;
        const float* b = WorldBound(Get3D(r));
        if (dist <= 0.f)
            dist = std::max(160.f, (b ? b[3] : 64.f) * 2.2f);
        if (dist > kReach - 150.f)  // big objects: stay within reach (their surface is nearer than their middle)
            dist = std::max(kReach - 150.f, (b ? b[3] : 0.f) + 60.f);
        if (dist > kReach - 40.f)  // huge ones (the windmill, bound 1280): from 500, aiming at its foot
            dist = kReach - 300.f;
        bool clear = LookAt(r, dist);
        modlab::Value("ws_clutter_clear", clear ? 1.f : 0.f);
        modlab::Out("ws_clutter_look: %08X from %.0f (bound r %.0f)%s", FormID(r), dist, b ? b[3] : 0.f,
                    clear ? "" : ": no clear line found");
        modlab::Wait(400);
        return 2;
    }
    // ws_clutter_target: what the crosshair targets now (and how)
    if (c == "ws_clutter_target")
    {
        int how = 0;
        UInt32 id = FindTarget(&how);
        const Entry* e = id && g_refs.count(id) ? &g_refs[id] : nullptr;
        modlab::Out("ws_clutter_target: %08X %s (frame target %08X, highlit %08X, mode %d, build mode %d, build target %08X)%s%s",
                    id, how == 1 ? "by the game's ray" : how == 2 ? "by its bound sphere" : "-", g_target, g_highlit,
                    (int)g_mode, (int)build::g_mode, build::g_targetID, e ? ": " : "",
                    e ? (LabelOf(e->base) + " (" + e->cls + "), " + YieldText(e->base)).c_str() : "");
        modlab::Value("ws_clutter_target", (float)id);
        modlab::Value("ws_clutter_how", (float)how);
        return 1;
    }
    // ws_clutter_count REF ITEM: one item's count in a reference's inventory (a container before and after scrapping)
    if (c == "ws_clutter_count" && t.size() >= 3)
    {
        void* r = ResolveRefToken(t[1]);
        UInt32 item = strtoul(t[2].c_str(), nullptr, 16);
        int n = r ? ItemCount(r, item) : -1;
        modlab::Out("ws_clutter_count %s %08X: %d", t[1].c_str(), item, n);
        modlab::Value("ws_clutter_count", (float)n);
        return 1;
    }
    // ws_clutter_key: a scrap key press as the player's X or R gives it (OnScrapKey: the frame's target, unless it's
    // build mode's piece). The bus can't press game keys (xdotool doesn't reach them in the labs).
    if (c == "ws_clutter_key")
    {
        UInt32 was = g_target;
        bool buildHad = g_buildHadTarget;
        bool ok = OnScrapKey();
        modlab::Out("ws_clutter_key: %s %08X%s (on %d: mode %d, build mode %d, menu %d, hold %d, here %d owned %d)",
                    ok ? "scrapped" : "nothing scrapped; target", was,
                    ok ? "" : buildHad ? " (build mode had a placed piece under the crosshair)" : !was ? " (none this frame)" : "",
                    (int)On(), (int)g_mode, (int)build::g_mode, (int)menu::g.buildMode,
                    (int)g_hold.active, g_here, g_here >= 0 ? (int)settle::Owned(g_here) : -1);
        if (!ok)
        {
            // what the crosshair's ray meets now (a diagnosis for the tests): the reference, its base, how far
            void* p = Player();
            float* pp = RefPos(p);
            float* pr = RefRot(p);
            float cp = cosf(pr[0]);
            float d[3] = {sinf(pr[2]) * cp, cosf(pr[2]) * cp, -sinf(pr[0])};
            float eye[3];
            EyePos(p, eye);
            float farPt[3] = {eye[0] + d[0] * kReach, eye[1] + d[1] * kReach, eye[2] + d[2] * kReach};
            float hit[3] = {};
            void* col = nullptr;
            bool h = Raycast(p, eye, farPt, hit, nullptr, &col);
            void* r = h ? RefFromCollidable(col) : nullptr;
            int how = 0;
            UInt32 now = FindTarget(&how);
            modlab::Out("ws_clutter_key: the ray %s %08X (base %08X) at %.0f; FindTarget now %08X (how %d); build target %08X; player %.0f %.0f %.0f",
                        h ? "hits" : "hits nothing", r ? FormID(r) : 0, r ? FormID(BaseForm(r)) : 0,
                        h ? sqrtf((hit[0] - eye[0]) * (hit[0] - eye[0]) + (hit[1] - eye[1]) * (hit[1] - eye[1]) + (hit[2] - eye[2]) * (hit[2] - eye[2])) : 0.f,
                        now, how, build::g_targetID, pp[0], pp[1], pp[2]);
        }
        if (!ok && !was && !buildHad && !build::g_targetID)
        {
            Refuse();  // as the key: the HUD says why, the log has it
            modlab::Out("ws_clutter_key: refused: %s", g_lastRefusal.c_str());
        }
        modlab::Value("ws_clutter_ok", ok ? 1.f : 0.f);
        return 1;
    }
    // ws_clutter_why [REF]: why that reference (or the crosshair's) can or can't be scrapped
    if (c == "ws_clutter_why")
    {
        LoadTable();
        void* r = t.size() >= 2 ? ResolveRefToken(t[1]) : AimedRef();
        std::string cls;
        std::string why = WhyNot(r, &cls);
        void* b = r ? BaseForm(r) : nullptr;
        modlab::Out("ws_clutter_why %08X (base %08X, class %s): %s", r ? FormID(r) : 0, b ? FormID(b) : 0, cls.c_str(),
                    why.empty() ? "scrappable" : why.c_str());
        modlab::Value("clutter_why_ok", why.empty() ? 1.f : 0.f);
        return 1;
    }
    // ws_clutter_scrap [REF]: scrap the crosshair's target (as the key does) or the given reference
    if (c == "ws_clutter_scrap")
    {
        UInt32 id = g_target;
        if (t.size() >= 2)
        {
            void* r = ResolveRefToken(t[1]);
            id = r ? FormID(r) : 0;
        }
        std::string rep;
        bool ok = Scrap(id, &rep);
        modlab::Out("ws_clutter_scrap %08X: %s", id, ok ? rep.c_str() : "not scrappable (not in the table, not loaded, outside the area, already scrapped, or the settlement not owned)");
        modlab::Value("ws_clutter_ok", ok ? 1.f : 0.f);
        return 1;
    }
    // ws_clutter_unscrap REF|all: undo (test cleanup): enable again and forget
    if (c == "ws_clutter_unscrap" && t.size() >= 2)
    {
        std::vector<UInt32> ids;
        {
            std::lock_guard<std::mutex> lk(g_scrapLock);
            if (t[1] == "all")
                ids.swap(g_scrapped);
            else if (void* r = ResolveRefToken(t[1]))
            {
                UInt32 id = FormID(r);
                auto it = std::find(g_scrapped.begin(), g_scrapped.end(), id);
                if (it != g_scrapped.end())
                {
                    g_scrapped.erase(it);
                    ids.push_back(id);
                }
            }
        }
        int n = 0;
        for (UInt32 id : ids)
            if (void* r = LookupForm(id))
            {
                RunCmd(r, "Enable");
                // Enable doesn't take on a reference whose cell isn't loaded (the player in another settlement): the
                // flag is cleared here, so the cell loads it enabled (else the sweep took it for one scrapped before
                // its record existed and recorded it again)
                if (IsDisabled(r))
                    *(UInt32*)((char*)r + 0x08) &= ~0x800u;
                ++n;
            }
        modlab::Out("ws_clutter_unscrap: %u forgotten, %d enabled again", (unsigned)ids.size(), n);
        return 1;
    }
    // ws_clutter_into REF|player|auto: where components go (auto, the default: the current settlement's workbench
    // crate if it has a workbench, else the player). Also says which settlement the container is in.
    if (c == "ws_clutter_into" && t.size() >= 2)
    {
        void* r = t[1] == "auto" ? nullptr : t[1] == "player" ? Player() : ResolveRefToken(t[1]);
        g_containerID = r ? FormID(r) : 0;
        void* now = ComponentsContainer();
        int at = now ? settle::At(RefPos(now)) : -1;
        const settle::Settlement* s = settle::Get(at);
        // the id after "now" stays the line's fourth word (clutter_test splits on spaces)
        modlab::Out("ws_clutter_into: %08X (now %08X) %s, in %s", g_containerID, now ? FormID(now) : 0,
                    now == Player() ? "the player" : "a container", s ? s->id.c_str() : "no settlement");
        modlab::Value("clutter_into_at", (float)at);
        modlab::Value("clutter_into_player", now && now == Player() ? 1.f : 0.f);
        return 1;
    }
    // ws_clutter_ref REF: one reference's state
    if (c == "ws_clutter_ref" && t.size() >= 2)
    {
        void* r = ResolveRefToken(t[1]);
        UInt32 id = r ? FormID(r) : modlab::Hex(t[1]);
        auto e = g_refs.find(id);
        const float* b = r ? WorldBound(Get3D(r)) : nullptr;
        modlab::Out("ws_clutter_ref %08X: %s, %s, %s, 3d %s, %s, bound r %.0f, %s", id,
                    e == g_refs.end() ? "not in the table" : e->second.cls.c_str(), r ? "loaded" : "not loaded",
                    r && IsDisabled(r) ? "disabled" : "enabled", r && Get3D(r) ? "yes" : "no",
                    IsScrapped(id) ? "scrapped" : "not scrapped", b ? b[3] : 0.f,
                    r && InArea(RefPos(r)) ? "in the area" : "outside the area");
        modlab::Value("ws_clutter_disabled1", r && IsDisabled(r) ? 1.f : 0.f);
        modlab::Value("ws_clutter_has3d", r && Get3D(r) ? 1.f : 0.f);
        modlab::Value("ws_clutter_isscrapped", IsScrapped(id) ? 1.f : 0.f);
        modlab::Value("ws_clutter_tree", r && IsTree(r) ? 1.f : 0.f);
        return 1;
    }
    // ws_clutter_sweep: run the re-disable sweep now
    if (c == "ws_clutter_sweep")
    {
        int n = Sweep();
        modlab::Out("ws_clutter_sweep: %d disabled again", n);
        modlab::Value("ws_clutter_swept", (float)n);
        return 1;
    }
    // ws_clutter_sweepoff 1|0: stop/start the sweep (to see what the game's own save keeps)
    if (c == "ws_clutter_sweepoff" && t.size() >= 2)
    {
        g_sweepOff = atoi(t[1].c_str()) != 0;
        modlab::Out("ws_clutter_sweepoff: %d", (int)g_sweepOff);
        return 1;
    }
    return 0;
}

// a bus "get" value: return false if not this feature's
//   ws_clutter_items:<item hex>  that item's count in the components container (ComponentsContainer)
//   ws_clutter_pitems:<item hex> that item's count on the player
//   ws_clutter_scrapped          references recorded as scrapped;  ws_clutter_target  the frame's target (form ID)
//   ws_clutter_mode, ws_clutter_highlit, ws_clutter_light (the shrub light), ws_clutter_prompts (offers shown)
bool Value(void* a, const std::string& prop, float& v)
{
    (void)a;
    if (prop.rfind("ws_clutter_items:", 0) == 0)
    {
        v = (float)ItemCount(ComponentsContainer(), modlab::Hex(prop.substr(17)));
        return true;
    }
    if (prop.rfind("ws_clutter_pitems:", 0) == 0)  // the player's own count (none should arrive there with a workbench)
    {
        v = (float)ItemCount(Player(), modlab::Hex(prop.substr(18)));
        return true;
    }
    if (prop == "ws_clutter_files")  // D9: @file lines in clutter.txt
    {
        v = (float)g_fileLines;
        return true;
    }
    if (prop == "ws_clutter_filesmissing")
    {
        v = (float)g_fileMissing;
        return true;
    }
    if (prop == "ws_clutter_dropped")
    {
        v = (float)g_dropped;
        return true;
    }
    if (prop == "ws_clutter_scrapped")
    {
        std::lock_guard<std::mutex> lk(g_scrapLock);
        v = (float)g_scrapped.size();
        return true;
    }
    if (prop == "ws_clutter_target")
    {
        v = (float)g_target;
        return true;
    }
    if (prop == "ws_clutter_highlit")
    {
        v = (float)g_highlit;
        return true;
    }
    if (prop == "ws_clutter_here")  // the settlement the player is in (index, -1 none)
    {
        void* p = Player();
        v = p ? (float)settle::At(RefPos(p)) : -1.f;
        return true;
    }
    if (prop == "ws_clutter_light")  // the shrub highlight's light ref (0 none)
    {
        v = (float)g_light;
        return true;
    }
    if (prop == "ws_clutter_prompts")  // scrap offers shown so far
    {
        v = (float)g_prompts;
        return true;
    }
    if (prop == "ws_clutter_mode")
    {
        v = g_mode ? 1.f : 0.f;
        return true;
    }
    if (prop == "ws_clutter_outline")  // the highlit reference's outline (build's: 1 green, 2 red, 4 yellow, 0 none)
    {
        auto it = g_highlit ? build::g_outline.find(g_highlit) : build::g_outline.end();
        v = it == build::g_outline.end() ? 0.f : (float)build::ShownState(it->second);
        return true;
    }
    if (prop == "ws_clutter_keyscraps")  // scraps by the key (or ws_clutter_key)
    {
        v = (float)g_keyScraps;
        return true;
    }
    if (prop == "ws_clutter_refusals")  // X or R on something not scrappable (said in the HUD, logged)
    {
        v = (float)g_refusals;
        return true;
    }
    return false;
}
#endif
}  // namespace clutter
