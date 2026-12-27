// ws_racks.inc: the bobblehead stand and the magazine racks show what is on them (24 Dec, the parity review's row 17).
// Included after ws_items.inc, inside nvworkshop.cpp's anonymous namespace.
//
// Fallout 4 (BobbleheadStandContainerScript, MagazineRackContainerScript): a container that keeps only its own kind and
// gives anything else back with a message, as it does one too many (20); when its menu closes the things stand on it, each
// at a node of the mesh, and one can be taken off by hand. The bobbleheads' quest items count: RemoveQuestObjectStatus.
// Ours: tools/racks_esp.py's records and Data\NVWorkshop\racks.txt; without that file they stay plain containers.
//
// - New Vegas's quest items (its bobbleheads and snow globes are) don't go into a container by hand. So the flag is off
//   their bases while a stand's menu is up, and on again when it closes: carried, they are what they were.
// - APPROX(refuse-at-close): F4 gives a wrong thing back at once, ours when the menu closes.
// - APPROX(snow-globes): the stand takes New Vegas's own collectables too.
// - What is shown isn't saved by name: after a load the shown refs are taken away and made again, one a pass.
namespace racks
{
namespace rm = nvws::racks;
struct Rack
{
    std::string kind;
    std::vector<rm::Place> at;
    std::vector<std::array<float, 9>> turn;
};
struct Item
{
    std::string master, kind;
    UInt32 low, record;
    float width;
};
struct Shown
{
    UInt32 ref, item;  // its base
    rm::Thing thing;
};
struct State
{
    float pos[3] = {}, yaw = 0;  // where it stood when they were put on it
    std::vector<Shown> on;
};
std::map<UInt32, Rack> g_rack;  // piece, 24 bits
std::vector<Item> g_item;
std::map<UInt32, State> g_state;  // rack ref ->
std::vector<UInt32> g_flagOff;    // bases without their quest flag while a menu is up
UInt32 g_open = 0;                // the rack in use
bool g_openSeen = false, g_loaded = false, g_clean = false;
DWORD g_openAt = 0;
int g_refused = 0;  // tests

void LoadTable()
{
    if (g_loaded)
        return;
    g_loaded = true;
    std::vector<std::string> lines;
    if (!menu::ReadLines(g_dir + "Data\\NVWorkshop\\racks.txt", lines))
    {
        Log("racks: no racks.txt (tools/racks_esp.py): plain containers");
        return;
    }
    for (const std::string& l : lines)
    {
        std::istringstream s(l);
        std::string what, id;
        s >> what >> id;
        if (what == "node")
        {
            Rack& r = g_rack[(UInt32)strtoul(id.c_str(), nullptr, 16)];
            rm::Place p;
            std::array<float, 9> m;
            s >> r.kind >> p.x >> p.y >> p.z;
            for (float& v : m)
                s >> v;
            if (s)
                r.at.push_back(p), r.turn.push_back(m);
        }
        else if (what == "item")
        {
            Item i;
            i.master = id;
            std::replace(i.master.begin(), i.master.end(), '?', ' ');
            s >> std::hex >> i.low >> i.record >> std::dec >> i.kind >> i.width;
            if (s)
                g_item.push_back(i);
        }
    }
    Log("racks: %u racks, %u things to show", (unsigned)g_rack.size(), (unsigned)g_item.size());
}
const Rack* RackOf(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    if (!b || !build::IsPieceBase(b))
        return nullptr;
    LoadTable();
    auto it = g_rack.find(FormID(b) & 0xFFFFFFu);
    return it == g_rack.end() ? nullptr : &it->second;
}
const Item* ItemOf(UInt32 id)
{
    static std::map<UInt32, int> known;
    auto it = known.find(id);
    if (it == known.end())
    {
        int at = -1;
        void* f = LookupForm(id);
        const char* file = f ? *(const char**)((char*)f + 0x10) : nullptr;  // TESFile, its name +0x20
        for (size_t i = 0; file && i < g_item.size(); ++i)
            if (g_item[i].low == (id & 0xFFFFFFu) && _stricmp(file + 0x20, g_item[i].master.c_str()) == 0)
                at = (int)i;
        it = known.emplace(id, at).first;
    }
    return it->second < 0 ? nullptr : &g_item[it->second];
}
bool IsShown(void* base)
{
    const UInt32 low = FormID(base) & 0xFFFFFFu;
    const char* file = *(const char**)((char*)base + 0x10);
    return low >= 0xFA00 && low < 0xFAE0 && file && _stricmp(file + 0x20, "NVWorkshop.esp") == 0;
}

void TakeOff(Shown& s)
{
    if (void* r = StoredRef(s.ref, "racks: shown", [](void*, void* b) { return IsShown(b); }))
        if (!build::IsGone(r))
            build::DeleteRef(r);
    s.ref = 0;
}
void Clear(UInt32 rack)
{
    auto it = g_state.find(rack);
    if (it == g_state.end())
        return;
    State st = std::move(it->second);
    g_state.erase(it);  // (DeleteRef calls Deleted)
    for (Shown& s : st.on)
        TakeOff(s);
}

void QuestFlags(void* rack, bool off)
{
    if (!off)
    {
        for (UInt32 id : g_flagOff)
            if (void* f = LookupForm(id))
                *(UInt32*)((char*)f + 8) |= stock::kQuestItem;
        g_flagOff.clear();
        return;
    }
    const Rack* r = RackOf(rack);
    for (void* c : {rack, Player()})
        for (const trade::StockLine& l : trade::Stock(c))
            if (const Item* i = ItemOf(l.id))
                if (void* f = i->kind == r->kind ? LookupForm(l.id) : nullptr)
                    if (build::FormFlags(f) & stock::kQuestItem)
                        *(UInt32*)((char*)f + 8) &= ~stock::kQuestItem, g_flagOff.push_back(l.id);
}

// what doesn't belong on it, or has no room, back to the player
void Refuse(void* rack, const Rack& r)
{
    std::vector<rm::Thing> on;
    bool wrong = false, full = false;
    for (const trade::StockLine& l : trade::Stock(rack))
    {
        const Item* i = ItemOf(l.id);
        const int have = build::ItemCount(rack, l.id);
        int keep = 0;
        if (i && i->kind == r.kind)
            for (int at; keep < have && (at = rm::Next(r.at, on, i->width)) >= 0; ++keep)
                on.push_back({i->width, at});
        if (keep >= have)
            continue;
        (i && i->kind == r.kind ? full : wrong) = true;
        menu::MoveItems(rack, Player(), l.id, have - keep);
        g_refused += have - keep;
    }
    if (wrong || full)
        clutter::HudMessage(wrong ? r.kind == "mag" ? "Only magazines go on this rack." : "Only bobbleheads and snow globes go on this stand."
                                  : "There is no more room on it.", false, 3.f);
}

// one step towards what is in it: the things gone off it, or one more put on. false: nothing left to do
bool Step(void* rack, const Rack& r)
{
    const UInt32 id = FormID(rack);
    const float *p = RefPos(rack), yaw = RefRot(rack)[2];
    auto have = g_state.find(id);
    if (have != g_state.end() && (power::Dist(p, have->second.pos) > 0.5f || fabsf(yaw - have->second.yaw) > 0.005f))
        Clear(id);  // moved: put on again where it stands now
    State& st = g_state[id];
    memcpy(st.pos, p, sizeof st.pos), st.yaw = yaw;
    std::map<UInt32, int> want;
    for (const trade::StockLine& l : trade::Stock(rack))
        if (const Item* i = ItemOf(l.id))
            if (i->kind == r.kind)
                want[l.id] = build::ItemCount(rack, l.id);
    std::vector<rm::Thing> on;
    for (size_t k = 0; k < st.on.size();)
    {
        Shown& s = st.on[k];
        void* f = s.ref ? LookupForm(s.ref) : nullptr;
        if (f && !build::IsGone(f) && BaseForm(f) && IsShown(BaseForm(f)) && want[s.item]-- > 0)
        {
            on.push_back(s.thing), ++k;
            continue;
        }
        TakeOff(s);
        st.on.erase(st.on.begin() + k);
    }
    for (const auto& w : want)
    {
        const Item* i = w.second > 0 ? ItemOf(w.first) : nullptr;
        const int at = i ? rm::Next(r.at, on, i->width) : -1;
        if (at < 0)
            continue;
        const float c = cosf(yaw), s = sinf(yaw);
        const rm::Place& n = r.at[at];
        const float to[3] = {p[0] + n.x * c + n.y * s, p[1] - n.x * s + n.y * c, p[2] + n.z};
        void* f = power::PlaceAt(ModID(0xFE000000u | i->record), to);
        if (!f)
            return false;
        float a[3];
        rm::Angles(r.turn[at].data(), yaw, a);
        power::SetAngles(f, a[0] * 57.29578f, a[1] * 57.29578f, a[2] * 57.29578f);
        RunCmd(f, "SetPos X %.3f", to[0]);
        RunCmd(f, "SetPos Y %.3f", to[1]);
        RunCmd(f, "SetPos Z %.3f", to[2]);
        g_state[id].on.push_back({FormID(f), w.first, {i->width, at}});
        return true;
    }
    return false;
}

// the player used it: true when nothing is left for the game to do
bool OnActivate(void* ref)
{
    if (!ref || g_hold.active || build::g_mode || !BaseForm(ref))
        return false;
    if (IsShown(BaseForm(ref)))
    {
        for (auto& kv : g_state)
            for (Shown& s : kv.second.on)
                if (s.ref == FormID(ref))
                {
                    void* rack = LookupForm(kv.first);
                    if (rack && build::ItemCount(rack, s.item) > 0)
                    {
                        RunCmd(rack, "RemoveItem %08X 1 1", s.item);
                        RunCmd(Player(), "AddItem %08X 1", s.item);
                    }
                    Log("racks: %08X taken off %08X", s.item, kv.first);
                    g_clean = false;  // (Step takes it away)
                    return true;
                }
        return true;
    }
    if (const Rack* r = RackOf(ref))
    {
        (void)r;
        g_open = FormID(ref), g_openSeen = false, g_openAt = GetTickCount();
        QuestFlags(ref, true);
    }
    return false;
}

void Deleted(UInt32 id)
{
    if (g_state.count(id))
        Clear(id);
}

void Tick()
{
    static bool hooked = false;
    if (!hooked)
        hooked = true, build::AddDeletedHook(Deleted);
    if (g_open)
    {
        const bool up = page::TopMenu() == 1008;
        g_openSeen = g_openSeen || up;
        if (up || (!g_openSeen && GetTickCount() - g_openAt < 3000))
            return;
        void* rack = LookupForm(g_open);
        g_open = 0;
        QuestFlags(rack, false);
        if (g_openSeen && rack && !build::IsGone(rack))
            if (const Rack* r = RackOf(rack))
                Refuse(rack, *r);
        g_clean = false;
    }
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    if (now - last < (g_clean ? 2000u : 60u) || settle::LoadSettling() || page::MenuMode())
        return;
    last = now;
    LoadTable();
    if (g_rack.empty())
        return;
    static UInt32 swept = 0;
    if (swept != settle::g_loadedAt)  // a load: what the save shows is made again
    {
        swept = settle::g_loadedAt;
        std::vector<void*> old;
        build::ForEachDynRef([&](void* f) {
            if (IsShown(BaseForm(f)) && !build::IsGone(f))
                old.push_back(f);
        });
        for (void* f : old)
            build::DeleteRef(f);
        g_state.clear();
    }
    std::vector<void*> all;
    build::ForEachPlaced([&](void* f) {
        if (!build::IsGone(f) && Get3D(f) && RackOf(f))
            all.push_back(f);
    });
    g_clean = true;
    for (void* f : all)
        if (g_hold.active && build::g_b.refID == FormID(f))
            Clear(FormID(f));  // in hand: put on again where it is set down
        else if (Step(f, *RackOf(f)))
        {
            g_clean = false;
            break;
        }
}

void OnMsg(NVSEMessage* msg)
{
    if (msg->type != kMessage_PreLoadGame && msg->type != kMessage_NewGame && msg->type != kMessage_ExitToMainMenu)
        return;
    QuestFlags(nullptr, false);
    g_state.clear(), g_open = 0, g_clean = false;
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t)
{
    if (t[0] != "ws_rack" || t.size() < 2)  // ws_rack REF: what stands on it
        return 0;
    void* r = ResolveRefToken(t[1]);
    auto it = r ? g_state.find(FormID(r)) : g_state.end();
    int n = 0;
    if (it != g_state.end())
        for (const Shown& s : it->second.on)
        {
            void* f = LookupForm(s.ref);
            const float* p = f ? RefPos(f) : nullptr;
            modlab::Out("ws_rack_on: %08X item %08X place %d 3d %d at %.1f %.1f %.1f", s.ref, s.item, s.thing.at, f && Get3D(f),
                        p ? p[0] : 0.f, p ? p[1] : 0.f, p ? p[2] : 0.f);
            ++n;
        }
    int world = 0;
    build::ForEachDynRef([&](void* f) { world += IsShown(BaseForm(f)) && !build::IsGone(f); });
    modlab::Value("ws_rack_world", (float)world);
    modlab::Out("ws_rack: %d shown, %d refused, flags off %u", n, g_refused, (unsigned)g_flagOff.size());
    return 1;
}
#endif
}  // namespace racks
