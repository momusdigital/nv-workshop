// ws_items.inc: the workbench's second key, and what the sweep of the usable pieces (tools/items_test.py) reads from the
// game. Included after ws_use.inc, inside nvworkshop.cpp's anonymous namespace.
//
// R at a settlement's workbench opens what is in it (23 Dec, the sweep: only the settlements page, F7 then Enter twice,
// opened it). Fallout 4's workbench is a container with two prompts, the workshop on E and "Transfer" on R; ours is an
// activator with its crate under it (build::BenchRef), and says both in its prompt (settlers_esp.py, XATO). R is New
// Vegas's reload key, so it is taken from the game (DisableKey) while the crosshair is on the bench, and given back once
// it is let go. An unowned settlement's bench is claimed first, or refused, as E does.
//
// Crafting with what is in the workbench (23 Dec, the sweep): Fallout 4's stations use the settlement's own stock, New
// Vegas's crafting menu only what the player carries. APPROX(craft-stock): E at one of our stations moves the workbench's
// crafting goods (misc items but caps, food and chems, ammunition) to the player for as long as the crafting menu is up,
// and what isn't used goes back when it closes, so the menu's counts are right and the game takes them itself. The
// difference: the workbenches' are used first (this settlement's, then the linked ones').
// A save made meanwhile (another mod's autosave) has the goods on the player: what is lent goes into <save>.nvws ("loan") (only
// then is there one) and is given back once that save's cells have settled. In a game that ends before (death, a new game,
// the main menu) the loan ends with it: the save it came from never had it, or has its file. With the workbench gone the
// player keeps the goods.
namespace items
{
struct Loan
{
    std::string site;  // whose workbench (the settlement's id)
    UInt32 id;
    int lent, had;     // out of it, and what the player had of the item before any was lent
};
std::vector<Loan> g_loans;  // this settlement's workbench first, then the linked ones'
bool g_menuSeen = false, g_fromSave = false;
DWORD g_lentAt = 0;

void* CrateOf(const std::string& id)
{
    const int site = settle::Find(id);
    return site >= 0 ? build::BenchRef(site, false) : nullptr;
}

void Lend(void* station)
{
    const int here = settle::At(RefPos(station));
    if (here < 0 || !settle::Owned(here) || !g_loans.empty())
        return;
    std::map<UInt32, int> had;
    for (int site : supply::Network(here))
    {
        void* crate = build::BenchRef(site, false);
        if (!crate)
            continue;
        const size_t was = g_loans.size();
        for (const trade::StockLine& l : trade::Stock(crate))
        {
            const bool goods = l.type == 0x1F || l.type == 0x2F || l.type == 0x1D || l.type == 0x29;  // MISC ALCH INGR AMMO
            if (!goods || l.id == trade::kCaps)
                continue;
            const int own = had.emplace(l.id, build::ItemCount(Player(), l.id)).first->second;
            RunCmd(crate, "RemoveItem %08X %d 1", l.id, l.count);
            RunCmd(Player(), "AddItem %08X %d 1", l.id, l.count);
            g_loans.push_back({settle::Get(site)->id, l.id, l.count, own});
        }
        Log("items: %u kinds of goods from the workbench %08X at hand", (unsigned)(g_loans.size() - was), FormID(crate));
    }
    g_menuSeen = g_fromSave = false, g_lentAt = GetTickCount();
}

// each workbench its own again, what was used taken off this settlement's first (ws_stock_map.h GiveBack). One that is
// gone meanwhile: the player keeps its goods.
void GiveBack()
{
    std::vector<Loan> v;
    v.swap(g_loans);
    g_fromSave = false;
    int used = 0, kept = 0;
    std::set<UInt32> done;
    for (const Loan& first : v)
    {
        if (!done.insert(first.id).second)
            continue;
        std::vector<const Loan*> of;
        std::vector<int> lent;
        for (const Loan& l : v)
            if (l.id == first.id)
                of.push_back(&l), lent.push_back(l.lent);
        const std::vector<int> back = nvws::stock::GiveBack(lent, std::max(0, build::ItemCount(Player(), first.id) - first.had));
        for (size_t i = 0; i < of.size(); ++i)
        {
            used += lent[i] - back[i];
            void* crate = back[i] > 0 ? CrateOf(of[i]->site) : nullptr;
            if (!crate)
            {
                kept += back[i];
                continue;
            }
            RunCmd(Player(), "RemoveItem %08X %d 1", first.id, back[i]);
            RunCmd(crate, "AddItem %08X %d 1", first.id, back[i]);
        }
    }
    stock::Changed();
    Log("items: the goods back in the workbench, %d used, %d without a workbench to go to", used, kept);
}

// the save's section "loan": per workbench "site ID", then a line per kind, "item lent had"
void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_SaveGame && !g_loans.empty())
    {
        auto f = savefile::Begin("loan");
        std::string at;
        for (const Loan& l : g_loans)
        {
            if (l.site != at)
                f.Put("site %s\n", l.site.c_str()), at = l.site;
            f.Put("%08X %d %d\n", l.id, l.lent, l.had);
        }
    }
    if (msg->type != kMessage_PreLoadGame && msg->type != kMessage_NewGame && msg->type != kMessage_ExitToMainMenu)
        return;
    g_loans.clear(), g_fromSave = false;
    if (auto f = savefile::Get("loan"))
    {
        char line[128], id[64] = "";
        Loan l;
        while (f.Line(line, sizeof line))
            if (sscanf(line, "site %63s", id) == 1)
                l.site = id;
            else if (!l.site.empty() && sscanf(line, "%x %d %d", &l.id, &l.lent, &l.had) == 3 && l.lent > 0)
                g_loans.push_back(l);
        g_fromSave = !g_loans.empty();
        Log("items: this save has %u kinds of workbenches' goods on the player", (unsigned)g_loans.size());
    }
}

bool g_taken = false, g_down = false;
int g_transfers = 0, g_benchAsks = 0;  // tests

void Transfer(int site)
{
    if (!settle::Owned(site) && !settle::TryClaim(site))
        return;  // TryClaim says why
    if (stores::OpenCrate(site))
        ++g_transfers;
}

void Tick()
{
    if (!g_loans.empty() && g_fromSave)
    {
        // (the workbenches may come a little later than the player's own cell)
        const unsigned ms = settle::MsSinceLoad();
        bool all = true;
        for (const Loan& l : g_loans)
            all &= CrateOf(l.site) != nullptr;
        if (!settle::LoadSettling() && ms > 2000 && !page::MenuMode() && (ms > 30000 || all))
            GiveBack();
    }
    else if (!g_loans.empty())
    {
        // until no menu is up: MenuOpen knows only the topmost, and "How many?" comes over the crafting menu (given back
        // then, the crafting cost nothing)
        const bool up = page::MenuMode();
        g_menuSeen |= up;
        if (!up && (g_menuSeen || GetTickCount() - g_lentAt > 3000))
            GiveBack();
    }
    char* im = *(char**)0x011D8A80;  // InterfaceManager; +0xFC the ref under the crosshair
    void* r = im && !page::MenuMode() && !menu::g.buildMode && !build::g_mode && !g_hold.active ? *(void**)(im + 0xFC) : nullptr;
    // (nothing takes that pointer back when a load frees its ref: only one the game still has by its form id is asked)
    if (r && (!ffguard::Readable((uintptr_t)r, 0x48) || EngineLookupForm(FormID(r)) != r))
        r = nullptr;
    // asked once for each look at something: one of New Vegas's own workbenches had every created id searched each frame
    static UInt32 seen = 0;
    static int seenSite = -1;
    const UInt32 at = r ? FormID(r) : 0;
    if (at != seen)
        seen = at, seenSite = r ? menu::BenchSite(r) : -1, ++g_benchAsks;
    const int site = seenSite;
    const bool down = RawKeyDown('R');
    if (site >= 0 && !g_taken && !down)
        g_taken = true, RunCmd(nullptr, "DisableKey %d", InputIndex('R'));
    else if (g_taken && down && !g_down && site >= 0)
        Transfer(site);
    else if (g_taken && site < 0 && !down)
        g_taken = false, RunCmd(nullptr, "EnableKey %d", InputIndex('R'));
    g_down = down;
}

#ifdef NVWS_TESTBUS
// every text on the HUD now, its tiles and theirs above it all visible: what the player reads ("E) Open Shack Door")
void HudTexts(page::Tile* t, UInt32 vis, int depth)
{
    if (!t || depth > 8)
        return;
    int n = 0;
    for (char** e = *(char***)(t + 0x04); e && n < 600; e = (char**)e[0], ++n)
    {
        page::Tile* c = (page::Tile*)e[2];
        if (!c || page::GetFloat(c, vis) == 0.f)
            continue;
        const char* s = page::GetString(c, page::kString);
        const char* name = page::NameOf(c);
        if (s && *s)
        {
            std::string one(s);
            for (char& ch : one)
                if (ch == '\n' || ch == '\r')
                    ch = '~';
            modlab::Out("ws_hudtext: %s '%s'", name ? name : "-", one.c_str());
        }
        HudTexts(c, vis, depth + 1);
    }
}

int Verb(const std::vector<std::string>& t)
{
    if (t[0] == "ws_items_state")  // the workbench's R: taken from the game now or not, times it opened the crate
    {
        modlab::Out("ws_items_state: taken %d transfers %d bench asks %d", (int)g_taken, g_transfers, g_benchAsks);
        return 1;
    }
    if (t[0] == "ws_items_lend" && t.size() > 1)  // REF: the loan of E on that station, its menu never coming
    {
        if (void* r = ResolveRefToken(t[1]))
            Lend(r);
        return 1;
    }
    if (t[0] == "ws_items_at" && t.size() > 1)  // where a ref is
    {
        void* r = ResolveRefToken(t[1]);
        const float none[3] = {}, *p = r ? RefPos(r) : none;
        modlab::Out("ws_items_at: %s at %.1f %.1f %.1f", t[1].c_str(), p[0], p[1], p[2]);
        return 1;
    }
    if (t[0] == "ws_items_placed")  // every placed piece: ref, base, place, heading
    {
        build::ForEachPlaced([](void* f) {
            const float* p = RefPos(f);
            modlab::Out("ws_items_placed: %08X %06X %.1f %.1f %.1f %.1f", FormID(f), FormID(BaseForm(f)) & 0xFFFFFFu, p[0], p[1],
                        p[2], RefRot(f)[2] * 57.29578f);
        });
        return 1;
    }
    if (t[0] == "ws_items_damage" && t.size() > 1)  // REF: damaged at its full rating, as an attack leaves it
    {
        void* r = ResolveRefToken(t[1]);
        wsdaily::Damage d;
        const bool ok = r && wsdaily::RatingsOf(r, d.d);
        if (ok)
            wsdaily::g_damage[FormID(r)] = d;
        modlab::Out("ws_items_damage: %d", (int)ok);
        return 1;
    }
    if (t[0] != "ws_hudtext")
        return 0;
    if (page::Tile* hud = page::MenuTile(t.size() > 1 ? atoi(t[1].c_str()) : 1004))  // ws_hudtext [MENU]
        HudTexts(hud, page::TraitID("visible"), 0);
    return 1;
}
#endif
}  // namespace items
