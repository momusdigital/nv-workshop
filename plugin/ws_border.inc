// ws_border.inc: the settlement's border in free build mode, as Fallout 4's workshop border (11 Dec).
//
// Included into nvworkshop.cpp's anonymous namespace after ws_build.inc (it reads build::g_mode and uses build's
// DeleteRef / ForEachDynRef). Fallout 4 shows a green wall along the settlement's edge while the workshop's build mode
// is open and hides it otherwise; New Vegas gets the same wall, one static per settlement made by tools/border_esp.py
// (NVWS_Border_<id>, STAT 0xF400 + n, meshes\nvws\border\<id>.nif: the @area circle standing on the terrain, 256 units
// tall, green fading upward, additive, unlit, no collision). Data\NVWorkshop\border.txt says which static is whose:
//   <settlement id> <form id, low 24 bits> <origin z>
// - Shown while build mode is on (build::g_mode) and the player is in a settlement (settle::Current()): its static is
//   placed at the circle's centre (origin z from border.txt), level. Removed when build mode goes off or the player
//   leaves the settlement.
// - A border must not outlive the build mode it belongs to: one left over (a save made in build mode, a crash) is
//   removed on the next load and every time the shown one changes (any ref of a border base that isn't ours).
// - Placed through the placer (51g, 51m), and not while it is held (a goto's cells loading, 51d): it waits.
// - Pieces held outside the settlement are refused in build::Evaluate ("outside the settlement"); that check reads
//   settle::At and works with or without a border file.
namespace border
{
struct Border
{
    UInt32 base = 0;  // low 24 bits
    float z = 0.f;
};
std::map<std::string, Border> g_border;
bool g_loaded = false;
UInt32 g_ref = 0;    // the shown border's ref
int g_shown = -1;    // its settlement (an index into settle::All()), -1 none
int g_placed = 0;    // tests: borders placed and removed since the plugin loaded
int g_removed = 0;
// 51j: PostLoadGame's sweep of a save's border waits for the load to settle (Tick); nothing is shown before it
bool g_sweepDue = false;
DWORD g_sweepFrom = 0;  // the load's tick count, for the log line
enum { kSweepSettled, kSweepAtLoad, kSweepNever };
int g_sweepWhen = kSweepSettled;  // the test build's ws_border_sweep: the load crash, bisected in the lab

void Load()
{
    if (g_loaded)
        return;
    g_loaded = true;
    std::string path = g_dir + "Data\\NVWorkshop\\border.txt";
    FILE* f = fopen(path.c_str(), "r");
    if (!f)
    {
        Log("border: no %s (tools/border_esp.py): no settlement borders", path.c_str());
        return;
    }
    char line[256];
    while (fgets(line, sizeof line, f))
    {
        char id[64] = {};
        unsigned base = 0;
        float z = 0.f;
        if (line[0] != '#' && sscanf(line, "%63s %x %f", id, &base, &z) == 3)
            g_border[id] = Border{base, z};
    }
    fclose(f);
    Log("border: %u settlement borders", (unsigned)g_border.size());
}

bool IsBorderBase(UInt32 id)
{
    Load();
    for (auto& kv : g_border)
        if (ModID(0xFE000000u | kv.second.base) == id)
            return true;
    return false;
}

// Removes every border ref but `keep` (leftovers from a save made in build mode, or a crash). with3D: how many of them
// had their model already.
int Sweep(UInt32 keep, int* with3D = nullptr)
{
    int n = 0;
    std::vector<void*> gone;
    build::ForEachDynRef([&](void* f) {
        if (FormID(f) != keep && BaseForm(f) && IsBorderBase(FormID(BaseForm(f))) && !build::IsGone(f))
            gone.push_back(f);
    });
    for (void* f : gone)
    {
        if (with3D && Get3D(f))
            ++*with3D;
        build::DeleteRef(f);
        ++n;
    }
    return n;
}

void Hide()
{
    if (g_ref)
    {
        auto ours = [](void*, void* b) { return IsBorderBase(FormID(b)); };
        if (void* r = StoredRef(g_ref, "border: shown border", ours))  // 52d: still a border ref
            if (!build::IsGone(r))
            {
                build::DeleteRef(r);
                ++g_removed;
            }
        Log("border: removed %08X", g_ref);
    }
    g_ref = 0;
    g_shown = -1;
}

void Show(int i)
{
    const settle::Settlement* s = settle::Get(i);
    auto it = s ? g_border.find(s->id) : g_border.end();
    if (it == g_border.end())
        return;
    UInt32 base = ModID(0xFE000000u | it->second.base);  // FE: NVWorkshop.esp's slot, as ModID maps it
    void* p = Player();
    if (!p || !LookupForm(base))
    {
        static bool s_told = false;
        if (!s_told)
            Log("border: %s: no base %08X (NVWorkshop.esp from before border_esp.py?)", s->id.c_str(), base);
        s_told = true;
        return;
    }
    // PlaceAtMe through the placer at the centre (51i, review48 C1: clutter's LightOn lends a position of its own, the
    // shrub's), then the new ref found by base: the one that wasn't there before
    std::vector<UInt32> before;
    build::ForEachDynRef([&](void* f) {
        if (BaseForm(f) && FormID(BaseForm(f)) == base)
            before.push_back(FormID(f));
    });
    const float at[3] = {s->cx, s->cy, it->second.z};
    placer::PlaceAtMe(base, at, 0.f);
    void* found = nullptr;
    build::ForEachDynRef([&](void* f) {
        if (!found && BaseForm(f) && FormID(BaseForm(f)) == base && !build::IsGone(f) &&
            std::find(before.begin(), before.end(), FormID(f)) == before.end())
            found = f;
    });
    if (!found)
    {
        Log("border: %s: PlaceAtMe %08X gave no ref", s->id.c_str(), base);
        return;
    }
    MoveStaticRef(found, s->cx, s->cy, it->second.z, 0.f);  // exactly at the centre, level
    g_ref = FormID(found);
    g_shown = i;
    ++g_placed;
    Log("border: %s: %08X at (%.0f, %.0f, %.0f)", s->id.c_str(), g_ref, s->cx, s->cy, it->second.z);
}

// a save made in build mode keeps its border: not ours any more
void SweepSaved()
{
    g_sweepDue = false;
    int with3D = 0;
    if (int n = Sweep(0, &with3D))
        Log("border: removed %d border(s) saved in build mode (51j, %u ms after the load; %d had their model)", n,
            (unsigned)(GetTickCount() - g_sweepFrom), with3D);
}

void Tick()
{
    Load();
    if (g_border.empty())
        return;
    if (g_sweepDue)
    {
        if (settle::LoadSettling())
            return;  // 51j: the saved border goes first, once the load has settled
        SweepSaved();
    }
    int want = build::g_mode ? settle::Current() : -1;
    if (want >= 0)
    {
        const settle::Settlement* s = settle::Get(want);
        if (!s || !g_border.count(s->id))
            want = -1;
    }
    if (g_ref && (!LookupForm(g_ref) || build::IsGone(LookupForm(g_ref))))  // gone under us (a load, a cell reset)
        g_ref = 0, g_shown = -1;
    if (want == g_shown && (want < 0 || g_ref))
        return;
    Hide();
    unsigned heldMs = 0;
    DWORD heldKey = 0;
    const nvws::placer::Hold held = want >= 0 ? placer::Held(&heldMs, &heldKey) : nvws::placer::kFree;
    if (nvws::placer::AutoWaits(held))
    {
        // 51g: shown when the cells settle, as the menu's workbench waits (51d): settle::Current() changes in a goto's
        // frames, and a border ref gone with a cell reset comes back in the cell clock's window
        static DWORD loggedKey = 0;
        if (heldKey != loggedKey)
        {
            loggedKey = heldKey;
            Log("border: %s waits: %s (%u ms) (51g)", settle::Get(want) ? settle::Get(want)->id.c_str() : "?",
                nvws::placer::HoldName(held), heldMs);
            // 51i (review48 W2): the leftover sweep once when a wait starts (a ForEachDynRef, 65,536 ids), not every
            // frame of it: the frames a goto's cells load
            if (int n = Sweep(g_ref))
                Log("border: removed %d leftover border(s)", n);
        }
        return;
    }
    if (want >= 0)
        Show(want);
    if (int n = Sweep(g_ref))
        Log("border: removed %d leftover border(s)", n);
}

void OnMsg(NVSEMessage* msg)
{
    switch (msg->type)
    {
    case kMessage_PreLoadGame:
    case kMessage_ExitToMainMenu:
    case kMessage_NewGame:
        g_ref = 0;  // the old game's refs are gone with it
        g_shown = -1;
        g_sweepDue = false;
        break;
    case kMessage_PostLoadGame:
        // 51j: not here (Disable and MarkForDelete on a ref the load has just made): Tick does it
        g_sweepFrom = GetTickCount();
        g_sweepDue = g_sweepWhen == kSweepSettled;
        if (g_sweepWhen == kSweepAtLoad)
            SweepSaved();
        break;
    default:
        break;
    }
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string& line, void* a, DWORD now)
{
    const std::string& c = t[0];
    if (c == "ws_border_state")
    {
        Load();
        void* r = g_ref ? LookupForm(g_ref) : nullptr;
        const settle::Settlement* s = settle::Get(g_shown);
        modlab::Out("ws_border_state: %u borders; shown %s ref %08X 3d %p at %.0f %.0f %.0f; placed %d removed %d",
                    (unsigned)g_border.size(), s ? s->id.c_str() : "-", g_ref, r ? Get3D(r) : nullptr,
                    r ? RefPos(r)[0] : 0.f, r ? RefPos(r)[1] : 0.f, r ? RefPos(r)[2] : 0.f, g_placed, g_removed);
        return 1;
    }
    // 51j: ws_border_sweep settled|load|never: when a save's border goes after a load: once it has settled (51j), in
    // PostLoadGame (as before 51j), or not at all (until a border is shown). Kept across loads.
    if (c == "ws_border_sweep")
    {
        if (t.size() >= 2)
            g_sweepWhen = t[1] == "load" ? kSweepAtLoad : t[1] == "never" ? kSweepNever : kSweepSettled;
        const char* names[] = {"settled", "load", "never"};
        modlab::Out("ws_border_sweep: %s; due %d, load settling %d", names[g_sweepWhen], g_sweepDue ? 1 : 0,
                    settle::LoadSettling() ? 1 : 0);
        modlab::Value("ws_border_sweep", (float)g_sweepWhen);
        return 1;
    }
    return 0;
}

bool Value(void* a, const std::string& prop, float& v)
{
    if (prop == "ws_border_shown")  // the shown border's settlement index, -1 none
        v = (float)g_shown;
    else if (prop == "ws_border_3d")  // the shown border is drawn (has its 3D)
        v = g_ref && LookupForm(g_ref) && Get3D(LookupForm(g_ref)) ? 1.f : 0.f;
    else if (prop == "ws_border_count")  // border refs in the world, ours or not (1 while shown, else 0)
    {
        int n = 0;
        build::ForEachDynRef([&](void* f) {
            if (BaseForm(f) && IsBorderBase(FormID(BaseForm(f))) && !build::IsGone(f))
                ++n;
        });
        v = (float)n;
    }
    else
        return false;
    return true;
}
#endif
}  // namespace border
