// ws_search.inc: "tag for search" (24 Dec, the code review's row 15). Included after ws_tips.inc.
//
// Fallout 4: holding a piece you can't pay for, a key tags its missing components (WorkshopMenu, ShouldShowTagForSearch
// 0x140bf5b60: shown while one is short), and junk that holds a tagged one has a magnifier by its name, in the world and in lists.
// Here: T on the walking bar, and the names of the tagged materials after the thing's own under the crosshair.
// APPROX(search-mark): the name in brackets, no magnifier (New Vegas's font has none), and only in the world, not in lists.
// The game writes that name once for each new target (UpdateActivatePrompt 0x00775a00: HUDMainMenu's tile +0xA8, the string).
// <save>.nvws ("tags"): a material a line.
namespace search
{
std::set<UInt32> g_tags;
int g_marked = 0;     // tests
UInt32 g_seen = 0;    // the thing under the crosshair, and its mark
std::string g_mark;

std::vector<UInt32> Missing()  // what the held piece lacks
{
    std::vector<UInt32> v;
    if (const build::Items* c = build::CostOf(build::g_b.baseID))
        for (const auto& it : *c)
            if (stock::Have(it.first, menu::OpenSite()) < it.second)
                v.push_back(it.first);
    return v;
}
bool All(const std::vector<UInt32>& v)
{
    return std::all_of(v.begin(), v.end(), [](UInt32 id) { return g_tags.count(id) != 0; });
}
std::string Hint()  // for the walking bar's line
{
    const std::vector<UInt32> v = Missing();
    return v.empty() ? "" : All(v) ? "   T) UNTAG" : "   T) TAG FOR SEARCH";
}
bool Press()  // T on the walking bar; false: nothing is missing, and T is the wire's
{
    const std::vector<UInt32> v = Missing();
    if (v.empty())
        return false;
    const bool off = All(v);
    g_seen = 0;
    std::string s;
    for (UInt32 id : v)
    {
        if (off)
            g_tags.erase(id);
        else
            g_tags.insert(id);
        s += (s.empty() ? "" : ", ") + build::ItemName(id);
    }
    clutter::HudMessage(((off ? "No longer searching for: " : "Searching for: ") + s + ".").c_str(), false, 3.f);
    return true;
}
// the tagged materials this thing is or breaks down into
std::string TaggedIn(void* base)
{
    std::string s;
    if (!base)
        return s;
    const auto add = [&](UInt32 id) {
        if (g_tags.count(id))
            s += (s.empty() ? "" : ", ") + build::ItemName(id);
    };
    add(FormID(base));
    if (const stock::sm::Items* h = stock::Holds(FormID(base)))
        for (const auto& it : *h)
            if (it.first != FormID(base))
                add(it.first);
    return s;
}
void Tick()
{
    if (g_tags.empty() || menu::g.buildMode || page::MenuMode())
        return;
    char* hud = *(char**)0x011D96C0;
    void* r = hud ? *(void**)(hud + 0x1B8) : nullptr;  // m_pCrosshairReference
    page::Tile* name = hud ? *(page::Tile**)(hud + 0xA8) : nullptr;
    if (!r || !name || IsPieceRefType(FormType(r)) == false)
        return;
    if (UInt32 id = FormID(r); id != g_seen)
        g_seen = id, g_mark = TaggedIn(BaseForm(r));
    const char* now = page::GetString(name, page::kString);
    if (g_mark.empty() || !now || !*now || strstr(now, "  ["))
        return;
    page::SetString(name, page::kString, (std::string(now) + "  [" + g_mark + "]").c_str());
    ++g_marked;
}
void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_SaveGame && !g_tags.empty())
    {
        auto f = savefile::Begin("tags");
        for (UInt32 id : g_tags)
            f.Put("%08X\n", id);
    }
    if (msg->type != kMessage_PreLoadGame && msg->type != kMessage_NewGame && msg->type != kMessage_ExitToMainMenu)
        return;
    g_tags.clear(), g_seen = 0;
    auto f = savefile::Get("tags");
    char line[32];
    unsigned id;
    while (f.Line(line, sizeof line))
        if (sscanf(line, "%8x", &id) == 1)
            g_tags.insert(id);
}
#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t)  // ws_search [clear]: what is tagged, and names marked so far
{
    if (t[0] != "ws_search")
        return 0;
    if (t.size() > 1 && t[1] == "clear")
        g_tags.clear(), g_seen = 0;
    std::string s;
    for (UInt32 id : g_tags)
        s += (s.empty() ? "" : ", ") + build::ItemName(id);
    modlab::Out("ws_search: %u tagged (%s), %d marked, bar [%s]", (unsigned)g_tags.size(), s.c_str(), g_marked,
                menu::g_walk.up ? menu::F4Hint().c_str() : "");
    return 1;
}
#endif
}  // namespace search
