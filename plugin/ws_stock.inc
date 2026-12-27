// ws_stock.inc: what a settlement can pay with, as Fallout 4 counts it (24 Dec, the creator: "if someone can use it in the
// Fallout 4 settlement mechanic, we should be able to use it in FNV"). The rules, with their addresses, are in
// ws_stock_map.h (tests: lanes/port/stock_test.cpp); this file reads and moves the real items.
//
// - Building, repairs and the menu's have/need draw on this settlement's workbench, then every settlement joined to it by
//   supply lines (supply::Network), then the player's own bag. Nothing moves until it is paid.
// - Junk counts as what it breaks down into (clutter.txt's @baseyield). What is left of a broken-down item goes into this
//   settlement's workbench.
// - Never used: quest items (F4's rule), and scripted misc items (a toy with a quest's script on it). Only misc items hold
//   components, so nothing worn or on a hotkey can be taken, in F4 as here.
// - "Store All Junk", T in the workbench's own container menu: every misc item that breaks down, and the scrap itself.
//   F4's ContainerMenuBase::UpdatePlayerHasJunk 0x140b0c110 greys it without junk; here the line isn't shown.
namespace stock
{
namespace sm = nvws::stock;

const UInt32 kQuestItem = 0x400;  // TESForm's flag, a base's "Quest Item" (on a reference 0x400 means persistent)

bool Junk(void* base)  // may be broken down
{
    if (!base || FormType(base) != 0x1F || (build::FormFlags(base) & kQuestItem))
        return false;
    return *(void**)((char*)base + 0x6C) == nullptr;  // TESObjectMISC's TESScriptableForm (+0x68): its script
}
std::map<UInt32, sm::Items> g_holds;  // an item -> what it breaks down into (empty: it doesn't)
const sm::Items* Holds(UInt32 id)
{
    auto at = g_holds.find(id);
    if (at == g_holds.end())
    {
        sm::Items v;
        clutter::LoadTable();
        auto y = clutter::g_baseYield.find(id);
        if (y != clutter::g_baseYield.end() && Junk(LookupForm(id)))
            for (const auto& c : y->second)
                sm::Add(v, c.item, c.count);
        at = g_holds.emplace(id, v).first;
    }
    return at->second.empty() ? nullptr : &at->second;
}

// the containers that pay at a settlement, in F4's order
std::vector<void*> Sources(int site)
{
    std::vector<void*> v;
    if (site >= 0)
        for (int s : supply::Network(site))
            if (void* c = build::BenchRef(s, false))
                v.push_back(c);
    v.push_back(Player());
    return v;
}
std::vector<sm::Items> Read(const std::vector<void*>& from)
{
    std::vector<sm::Items> out;
    build::LoadCosts();
    for (void* c : from)
    {
        sm::Items v;
        for (const trade::StockLine& l : trade::Stock(c))
            if (l.type == 0x1F || build::g_itemName.count(l.id))  // misc items, and whatever a recipe names (a carrot)
                sm::Add(v, l.id, std::max(0, build::ItemCount(c, l.id)));
        out.push_back(v);
    }
    return out;
}

// the pool, read again after a quarter of a second (the menu asks for each card and each cost line)
struct Pooled
{
    int site = -2;
    DWORD at = 0;
    sm::Items all;
} g_pool;
void Changed() { g_pool.site = -2; }
const sm::Items& Pool(int site)
{
    if (g_pool.site != site || GetTickCount() - g_pool.at > 250)
        g_pool.all = sm::Pool(Read(Sources(site))), g_pool.site = site, g_pool.at = GetTickCount();
    return g_pool.all;
}

int Have(UInt32 item, int site) { return sm::Have(Pool(site), item, Holds); }

// God mode (tgm) builds, repairs and wires for nothing, as Fallout 4's (PlayerCharacter::IsGodMode asked in
// PlaceCurrentReference 0x14020cda0 and the repair's callback 0x14023cd40). The labs play in god mode: there it is asked
// only after ws_build_god 1.
#ifdef NVWS_TESTBUS
bool g_askGod = false;
#else
const bool g_askGod = true;
#endif
bool Free() { return g_askGod && *(UInt8*)0x011E07BA; }

// "" = it can be paid here
std::string Shortfall(const build::Items& cost, int site)
{
    if (Free())
        return "";
    std::string s;
    for (const auto& it : cost)
    {
        const int have = Have(it.first, site);
        if (have >= it.second)
            continue;
        char b[160];
        snprintf(b, sizeof b, "%s%d %s (have %d)", s.empty() ? "" : ", ", it.second, build::ItemName(it.first).c_str(), have);
        s += b;
    }
    return s;
}

int g_broken = 0;  // tests: junk items broken down
bool Take(const build::Items& cost, int site)
{
    if (Free())
        return true;
    const std::vector<void*> from = Sources(site);
    const std::vector<sm::Items> have = Read(from);
    const sm::Plan p = sm::Make(cost, sm::Pool(have), Holds);
    Changed();
    if (!p.ok)
        return false;
    const std::vector<sm::Items> out = sm::Split(p.use, have);
    for (size_t i = 0; i < from.size(); ++i)
        for (const auto& x : out[i])
            RunCmd(from[i], "RemoveItem %08X %d 1", x.first, x.second);
    for (const auto& u : p.use)
        if (!sm::CountOf(cost, u.first))
        {
            g_broken += u.second;
            Log("stock: %d x %08X broken down", u.second, u.first);
        }
    void* into = p.change.empty() ? nullptr : build::BenchRef(site, true);
    for (const auto& x : p.change)
        RunCmd(into ? into : Player(), "AddItem %08X %d 1", x.first, x.second);
    return true;
}

// ---- Store All Junk
const char* kXmlPath = "Data\\Menus\\nvws\\store_junk.xml";
// a line of the container menu's button column, over Take All (text_box.xml is the game's own prefab for them)
const char* kXml = R"XML(<!-- NVWorkshop: the workbench's "Store All Junk" (written by NVWorkshop.dll, ws_stock.inc) -->
<image name="NVWS_StoreJunk">
	<include src="text_box.xml"/>
	<_y> -45 </_y>
	<_verbuf> 15 </_verbuf>
	<justify> &right; </justify>
	<_PCButtonText> T) </_PCButtonText>
	<string> Store All Junk </string>
</image>
)XML";
bool g_storeDown = false, g_xmlFailed = false;
int g_stored = 0;  // tests: items the last press moved

bool ForStore(const trade::StockLine& l)
{
    void* b = l.type == 0x1F && l.id != trade::kCaps ? LookupForm(l.id) : nullptr;
    return b && !(build::FormFlags(b) & kQuestItem) && (Holds(l.id) || build::g_itemName.count(l.id));
}
bool HasJunk()
{
    build::LoadCosts();
    for (const trade::StockLine& l : trade::Stock(Player()))
        if (ForStore(l))
            return true;
    return false;
}
int StoreJunk(void* crate)
{
    int n = 0;
    for (const trade::StockLine& l : trade::Stock(Player()))
        if (ForStore(l))
        {
            const int k = build::ItemCount(Player(), l.id);
            menu::MoveItems(Player(), crate, l.id, k);
            n += std::max(0, k);
        }
    Changed();
    Log("stock: %d pieces of junk stored in %08X", n, FormID(crate));
    return n;
}
// the container menu's ref when it shows a workbench's stock
void* CrateShown()
{
    char* m = page::TopMenu() == 1008 ? *(char**)0x011D93F8 : nullptr;  // ContainerMenu; m_pContainer +0x74
    void* c = m ? *(void**)(m + 0x74) : nullptr;
    return c && c == build::BenchRef(menu::Here(), false) ? c : nullptr;
}
void Tick()
{
    const bool down = RawKeyDown('T');
    const bool press = down && !g_storeDown;
    g_storeDown = down;
    void* c = CrateShown();
    if (!c)
        return;
    page::Tile* menu = page::MenuTile(1008);
    page::Tile* line = page::Child(menu, "NVWS_StoreJunk");
    if (!line && !g_xmlFailed)  // (the menu's tiles go when it closes)
    {
        if (page::Tile* col = page::Child(menu, "CM_ButtonRect"))
            if (page::WriteFile(kXmlPath, kXml))
                page::ReadXML(col, kXmlPath);
        line = page::Child(menu, "NVWS_StoreJunk");
        g_xmlFailed = !line;
        if (!line)
            Log("stock: no Store All Junk line: %s didn't load", kXmlPath);
    }
    static const UInt32 visible = page::TraitID("visible");
    const bool any = HasJunk();
    if (line && (page::GetFloat(line, visible) != 0.f) != any)
        page::SetFloat(line, visible, any ? 1.f : 0.f);
    if (!press || !any)
        return;
    g_stored = StoreJunk(c);
    RunCmd(Player(), "PlaySound UIItemTakeAll");
    char* m = *(char**)0x011D93F8;
    ((void(__thiscall*)(void*, void*))0x0075c280)(m, nullptr);  // both lists again, as after Take All
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t)
{
    if (t[0] == "ws_build_god" && t.size() >= 2)  // tests: ask for god mode when a piece is paid for, as the players' DLL does
    {
        g_askGod = t[1] == "1";
        modlab::Out("ws_build_god: %d", (int)g_askGod);
        return 1;
    }
    if (t[0] == "ws_build_cues")  // tests: build mode's sounds played so far
    {
        for (const auto& k : build::g_cues)
            modlab::Out("ws_build_cues: %s %d", k.first.c_str(), k.second);
        return 1;
    }
    const int site = menu::Here();
    if (t[0] == "ws_stock_have" && t.size() > 1)  // ITEM: how many can be paid with here
    {
        Changed();
        modlab::Out("ws_stock_have %s: %d", t[1].c_str(), Have(modlab::Hex(t[1]), site));
        return 1;
    }
    if (t[0] == "ws_stock_pay" && t.size() > 2)  // ITEM N: paid here
    {
        const bool ok = Take({{(UInt32)modlab::Hex(t[1]), atoi(t[2].c_str())}}, site);
        modlab::Out("ws_stock_pay: %d", (int)ok);
        return 1;
    }
    if (t[0] == "ws_stock")
    {
        std::string s;
        for (void* c : Sources(site))
        {
            char b[16];
            snprintf(b, sizeof b, " %08X", FormID(c));
            s += b;
        }
        modlab::Out("ws_stock: broken %d stored %d sources%s", g_broken, g_stored, s.c_str());
        return 1;
    }
    return 0;
}
#endif
}  // namespace stock
