// ws_stores.inc: the workbench's real food, water and scrap (STORES_REAL.md, Opus A's design; LANES rulings). Included
// after ws_supply.inc, inside nvworkshop.cpp's anonymous namespace; ws_daily.inc calls it through the declarations at
// its top. The pure part (item sets, F4's food pick, a day's change in counts) is ws_stores_map.h.
//
// - The crate is the truth: a site's food, water and scrap are what its workbench crate holds (the crate under that
//   site's workbench: build::BenchRef(site); a site without a workbench container, wsdaily::HasContainer, has none, and
//   F4 skips its update). The port stays on counts: In reads the crate into the Carry before each port call (the daily
//   update, the linked sites, an attack, the target the menu shows), and Out and Stolen turn the port's change into
//   item operations after it.
// - Out, per site, in F4's order: the linked transfer first (wp 1805-1810: RemoveItem from each linked workbench, into
//   this one), then consumption (what the settlers took from the crate once the day's production was used up, ws
//   595-611), then production (DailyUpdateSurplusResources ws 715-730: ProduceFood's pick per unit, wp 2830-2872;
//   water as Purified Water, LVLI 00026833's stand-in; scrap by the scavenge table, LVLI 00026839 through the recipes' component table,
//   tools/stores.py). An attackers-win takes stolenFood, stolenWater and stolenScrap after the day's income
//   (Stolen, from ResolveAway after StealCaps; wp 1681-1689).
// - Removal order: F4's RemoveItem(keyword or list, n) walks the container's own inventory list, first entry first. New
//   Vegas's list appends a new kind at the tail (InventoryChanges 0x004c3380 AddTail), so the oldest kinds go first;
//   Take walks trade::Stock's list in that order.
// - The scrap cap counts the whole crate (F4: every item with the scavenge keyword, the player's building stock too).
// - Old saves: a version 6 sidecar's counts are owed to the crate, paid in once when it exists (PayOwed, from
//   wsdaily::Tick); nothing else is ever owed (a site with no crate produces nothing).
// - Without stores.txt (no item sets) In, Out, Stolen and PayOwed do nothing: the stores stay the port's counts, a save
//   writes them as owed (CountsKept), and owed stays owed until the file is there (review11 F1). Logged once.
// - Item sets: Data\NVWorkshop\stores.txt (tools/stores.py, from FalloutNV.esm; game data, not in git). The F4 lists'
//   own contents (Fallout4.esm's LVLI/FLST) are open (STORES_REAL O1): New Vegas items stand in.
namespace stores
{
namespace sx = ::nvws::stores;

struct Table
{
    std::map<UInt32, int> set;             // item -> sx::kFood, kWater, kScrap
    std::map<UInt32, UInt32> produce;      // piece base (24 bits) -> harvest item
    std::vector<UInt32> types;             // the food types' order (F4's WorkshopFoodTypes array): first harvest seen
    std::vector<unsigned> fallback;        // ProduceFood's fallback
    UInt32 waterOut = 0;                   // what water production adds
    std::vector<std::pair<unsigned, int>> scavenge;
    bool loaded = false, ok = false;
} g_t;
int g_paid = 0, g_lastKinds = 0, g_days = 0, g_skipsLent = 0, g_drift = 0, g_stolen = 0;  // tests
int g_opens = 0, g_openRefused = 0;                                                     // tests: OpenCrate

void Load()
{
    if (g_t.loaded)
        return;
    g_t.loaded = true;
    std::string path = g_dir + "Data\\NVWorkshop\\stores.txt";
    FILE* f = fopen(path.c_str(), "r");
    if (!f)
    {
        Log("stores: no %s (tools/stores.py): the settlements' food, water and scrap stay counts, and an old save's "
            "stores stay owed until it is there (review11 F1)",
            path.c_str());
        return;
    }
    char line[256];
    unsigned a = 0, b = 0;
    int w = 0;
    while (fgets(line, sizeof line, f))
    {
        if (sscanf(line, "@food %x", &a) == 1)
            g_t.set[ModID(a)] = sx::kFood;
        else if (sscanf(line, "@water %x", &a) == 1)
            g_t.set[ModID(a)] = sx::kWater;
        else if (sscanf(line, "@scrap %x", &a) == 1)
            g_t.set[ModID(a)] = sx::kScrap;
        else if (sscanf(line, "@produce %x %x", &a, &b) == 2)
        {
            g_t.produce[a & 0xFFFFFFu] = ModID(b);
            if (std::find(g_t.types.begin(), g_t.types.end(), ModID(b)) == g_t.types.end())
                g_t.types.push_back(ModID(b));
        }
        else if (sscanf(line, "@fallback %x", &a) == 1)
            g_t.fallback.push_back(ModID(a));
        else if (sscanf(line, "@waterout %x", &a) == 1)
            g_t.waterOut = ModID(a);
        else if (sscanf(line, "@scavenge %x %d", &a, &w) == 2)
            g_t.scavenge.push_back({ModID(a), w});
    }
    fclose(f);
    g_t.ok = !g_t.set.empty();
    Log("stores: %s: %u items in the food, water and scrap sets, %u food pieces, %u fallback, %u scavenge", path.c_str(),
        (unsigned)g_t.set.size(), (unsigned)g_t.produce.size(), (unsigned)g_t.fallback.size(),
        (unsigned)g_t.scavenge.size());
}

int SetOf(UInt32 id)
{
    auto it = g_t.set.find(id);
    return it == g_t.set.end() ? -1 : it->second;
}

// the site's crate: the one under its workbench (BENCHES.md; create: placed as trade::Paid places it), none at a site
// without a workbench container
void* Crate(int site, bool create) { return wsdaily::HasContainer(site) ? build::BenchRef(site, create) : nullptr; }

// what the crate holds of one set, in its own list order
sx::Items Have(void* c, int set)
{
    sx::Items out;
    if (!c)
        return out;
    for (const trade::StockLine& l : trade::Stock(c))
        if (SetOf(l.id) == set)
            out.push_back({l.id, l.count});
    return out;
}

void Counts(int site, int& food, int& water, int& scrap)
{
    Load();
    food = water = scrap = 0;
    void* c = Crate(site, false);
    if (!c)
        return;
    for (const trade::StockLine& l : trade::Stock(c))
        switch (SetOf(l.id))
        {
        case sx::kFood: food += l.count; break;
        case sx::kWater: water += l.count; break;
        case sx::kScrap: scrap += l.count; break;
        }
}

bool Ready() { return Load(), g_t.ok; }  // the item sets are loaded (stores.txt): without them the stores stay counts
bool Truth() { return sx::CrateIsTruth(Ready()); }

// the crate's counts into a Carry, before a port call
void In(int site, nvws::daily::Carry& c)
{
    if (!Truth())
        return;  // no item sets (counts stay the port's), or the crate is short of the lent components (the last stand)
    Counts(site, c.storedFood, c.storedWater, c.storedScavenge);
}

// F4's food types at the site: each harvest among the worked food pieces, its rating the pieces' food (the actor
// value WorkshopFoodTypes[k].resourceValue sums), in the table's order
std::vector<sx::FoodType> FoodTypes(int site)
{
    Load();
    std::map<UInt32, float> rate;
    build::ForEachPlaced([&](void* f) {
        if (settlers::SiteOfRef(f) != site)
            return;
        const settlers::Rating* r = settlers::RateOf(f);
        void* b = BaseForm(f);
        if (!r || !b || !(r->food > 0) || (r->work && !settlers::WorkerOf(FormID(f))))
            return;
        auto it = g_t.produce.find(FormID(b) & 0xFFFFFFu);
        if (it != g_t.produce.end())
            rate[it->second] += r->food;
    });
    std::vector<sx::FoodType> out;
    for (UInt32 item : g_t.types)
        if (rate.count(item))
            out.push_back({item, rate[item]});
    return out;
}

void Add(void* c, const sx::Items& items)
{
    for (const auto& x : items)
        if (x.second > 0)
            RunCmd(c, "AddItem %08X %d 1", x.first, x.second);
}
void Remove(void* c, const sx::Items& items)
{
    for (const auto& x : items)
        if (x.second > 0)
            RunCmd(c, "RemoveItem %08X %d 1", x.first, x.second);
}
std::string Show(const sx::Items& items)
{
    std::string s;
    char b[32];
    for (const auto& x : items)
    {
        snprintf(b, sizeof b, "%s%08X x%d", s.empty() ? "" : ", ", x.first, x.second);
        s += b;
    }
    return s.empty() ? "-" : s;
}

struct Dice
{
    float operator()() { return wsdaily::Die(); }  // Utility.RandomFloat(0, 1) (wp 2849)
};

// the day's change on the crates, in F4's order (after DayAt; the Carry's counts are the port's)
void Out(int site, const nvws::daily::Carry& before, const nvws::daily::Carry& after,
         const nvws::settlement::DailyResult& o, const nvws::supply::TransferContext& moved)
{
    Load();
    ++g_days;
    if (!g_t.ok)
        return;  // no item sets: the day stays in the Carry's counts (logged once, by Load)
    const sx::Delta d = sx::DayDelta(before, after, o, moved.movedFood, moved.movedWater);
    void* ci = Crate(site, true);
    if (!d.ok || !ci)
    {
        Log("stores: %s: %s: no items moved", wsdaily::NameOf(site), !ci ? "no crate" : "the counts don't add up");
        return;
    }
    // 1. the linked transfer (wp 1805-1810): from each linked crate, what it gave, its list order
    for (int j = 0; j < nvws::supply::kMaxSettlements; ++j)
        for (int k = 0; k < 2; ++k)
        {
            const int n = k == 0 ? moved.fromFood[j] : moved.fromWater[j];
            void* cj = n > 0 ? Crate(j, false) : nullptr;
            if (!cj || cj == ci)
                continue;
            const sx::Items take = sx::Take(Have(cj, k == 0 ? sx::kFood : sx::kWater), n);
            Remove(cj, take);
            Add(ci, take);
            Log("stores: %s <- %s: %s", wsdaily::NameOf(site), wsdaily::NameOf(j), Show(take).c_str());
        }
    // 2. consumption: the crate's food and water the settlers took, its list order
    sx::Items ate[2];
    for (int k = 0; k < 2; ++k)
    {
        ate[k] = sx::Take(Have(ci, k == 0 ? sx::kFood : sx::kWater), d.consumed[k]);
        Remove(ci, ate[k]);
    }
    // 3. production: ProduceFood, water, scrap
    Dice dice;
    const std::vector<sx::FoodType> types = FoodTypes(site);
    const sx::Items food = sx::ProduceFood(types, d.added[0], g_t.fallback, dice);
    const sx::Items water = d.added[1] > 0 && g_t.waterOut ? sx::Items{{g_t.waterOut, d.added[1]}} : sx::Items();
    const sx::Items scrap = sx::Scavenge(d.added[2], g_t.scavenge, dice);
    Add(ci, food);
    Add(ci, water);
    Add(ci, scrap);
    g_lastKinds = (int)(food.size() + water.size() + scrap.size());
    Log("stores: %s: ate %s; drank %s; made food %s, water %s, scrap %s (%u food types)", wsdaily::NameOf(site),
        Show(ate[0]).c_str(), Show(ate[1]).c_str(), Show(food).c_str(), Show(water).c_str(), Show(scrap).c_str(),
        (unsigned)types.size());
    int f = 0, w = 0, s = 0;
    Counts(site, f, w, s);
    if (f != after.storedFood || w != after.storedWater || s != after.storedScavenge)
    {
        ++g_drift;
        Log("stores: %s: the crate holds %d food %d water %d scrap, the port %d %d %d (an item outside the sets, or "
            "one the console refused)",
            wsdaily::NameOf(site), f, w, s, after.storedFood, after.storedWater, after.storedScavenge);
    }
}

// an attackers-win's theft (wp 1681-1689), after StealCaps: the port's counts, the crate's list order
void Stolen(int site, const nvws::settlement::AttackResult& o)
{
    if (!o.attackersWin || !Truth())
        return;  // no item sets: the port's theft came off the Carry's counts
    void* c = Crate(site, false);
    if (!c)
        return;
    const int n[3] = {o.stolenFood, o.stolenWater, o.stolenScrap};
    std::string s;
    for (int k = 0; k < 3; ++k)
    {
        const sx::Items take = sx::Take(Have(c, k), n[k]);
        Remove(c, take);
        s += (k ? "; " : "") + Show(take);
        g_stolen += sx::Count(take);
    }
    Log("stores: %s: the attackers took %s", wsdaily::NameOf(site), s.c_str());
}

// an old save's stores into the crate, once (sidecar version 6 or older; LANES ruling: migration only)
void PayOwed()
{
    if (!Truth())
        return;  // no item sets: owed stays owed (review11 F1); or components lent
    for (int i = 0; i < (int)wsdaily::g_sites.size(); ++i)
    {
        int* owed = wsdaily::g_sites[i].owed;
        if (owed[0] <= 0 && owed[1] <= 0 && owed[2] <= 0)
            continue;
        void* c = Crate(i, menu::WorkbenchOf(i) != nullptr);  // made now if the site's bench stands (BENCHES.md)
        if (!c)
            continue;  // no crate yet: owed until there is one (a site with none produces nothing)
        Dice dice;
        const sx::Items food = sx::ProduceFood(FoodTypes(i), owed[0], g_t.fallback, dice);
        const sx::Items water = owed[1] > 0 && g_t.waterOut ? sx::Items{{g_t.waterOut, owed[1]}} : sx::Items();
        const sx::Items scrap = sx::Scavenge(owed[2], g_t.scavenge, dice);
        Add(c, food);
        Add(c, water);
        Add(c, scrap);
        Log("stores: %s: an old save's stores paid into the crate: %d food (%s), %d water, %d scrap (%s)",
            wsdaily::NameOf(i), owed[0], Show(food).c_str(), owed[1], owed[2], Show(scrap).c_str());
        owed[0] = owed[1] = owed[2] = 0;
        ++g_paid;
    }
}

// The settlements page's Stores button (ws_page.inc wires the key): opens a site's workbench crate in the game's
// container menu, as F4's workbench opens its inventory (the workshop ref's own container, used at the bench).
// - Only while the player is inside that settlement (settle::At of the player's position), as F4's is opened standing
//   at the bench. False otherwise, and the page says "go there".
// - Also false (sx::CanOpen, first reason first): no such settlement; no player or a dead one; a site with no workbench
//   container (F4 has nothing to open either); menu mode
//   (TESObjectREFR::Activate 0x00573170 returns true there and opens nothing); no crate and none can be placed.
// - The crate is the menu's hidden one under the workbench (build::BenchRef places it there if the bench stands and
//   the crate isn't made yet). It opens by the game's own activation of a container: TESObjectREFR::Activate as the
//   player (the workbench hook passes other refs through). Its base, NVWS_StoreCrate (CrateShippingEmpty's copy;
//   review14 S1), has a name (FULL "Crate"), so the player's Activate isn't refused for want of one.
// - Where: anywhere inside the settlement, APPROX(open-anywhere-in-site): F4 opens the workshop's inventory at the
//   bench.
// - Taking from it is not theft at Wolfhorn (its cells have no owner in FalloutNV.esm, and the crate ref has none);
//   Activate changes no ownership. A crate in an owned cell (per-settlement benches) needs the player as owner first.
// - For the builder's Stores key (review14 N2): call this from the HUD page. From the message-box fallback page the box
//   is still up when its button runs, so this refuses with kMenu ("a menu is open"): close the box first and call
//   OpenCrate on the next frame, once MenuMode is false.
// - What the player takes or leaves is the stores: the next In reads the crate (without stores.txt only the items
//   change; the stores stay counts).
bool OpenCrate(int site)
{
    const bool known = site >= 0 && site < (int)wsdaily::g_sites.size();
    void* p = Player();
    sx::OpenState st;
    st.site = known;
    st.player = p && !settlers::IsDead(p);
    st.playerAt = st.player ? settle::At(RefPos(p)) : -1;
    st.container = known && wsdaily::HasContainer(site);
    st.menu = *(bool*)0x011DEA2B;  // menu mode (as ws_attack.inc reads it)
    void* c = nullptr;
    if (sx::CanOpen(site, st) == sx::OpenWhy::kOpen)  // only then is the crate looked up (and placed under the bench)
        c = Crate(site, menu::WorkbenchOf(site) != nullptr), st.crate = c != nullptr;
    sx::OpenWhy why = sx::CanOpen(site, st);
    const char* text = sx::OpenWhyText(why);
    if (why == sx::OpenWhy::kOpen && !menu::ActivateAsPlayer(c))
        text = "the game didn't open it";
    else if (why == sx::OpenWhy::kOpen)
    {
        ++g_opens;
        Log("stores: %s: the workbench crate %08X opened", wsdaily::NameOf(site), FormID(c));
        return true;
    }
    ++g_openRefused;
    Log("stores: open crate at %s: %s", known ? wsdaily::NameOf(site) : "?", text);
    return false;
}

#ifdef NVWS_TESTBUS
// the selected site's (wsdaily::Rest)
bool Value(void*, const std::string& prop, float& v)
{
    if (prop.compare(0, 10, "ws_stores_") != 0)
        return false;
    wsdaily::Rest();
    const int i = wsdaily::g_at;
    int f = 0, w = 0, s = 0;
    Counts(i, f, w, s);
    const int* owed = wsdaily::g_sites[i].owed;
    if (prop == "ws_stores_food") v = (float)f;  // the crate's counts
    else if (prop == "ws_stores_water") v = (float)w;
    else if (prop == "ws_stores_scrap") v = (float)s;
    else if (prop == "ws_stores_owedfood") v = (float)owed[0];
    else if (prop == "ws_stores_owedwater") v = (float)owed[1];
    else if (prop == "ws_stores_owedscrap") v = (float)owed[2];
    else if (prop == "ws_stores_paid") v = (float)g_paid;  // old saves' stores paid in
    else if (prop == "ws_stores_lastkinds") v = (float)g_lastKinds;  // kinds of item the last update added
    else if (prop == "ws_stores_days") v = (float)g_days;
    else if (prop == "ws_stores_drift") v = (float)g_drift;  // updates after which the crate and the port disagreed
    else if (prop == "ws_stores_lentskips") v = (float)g_skipsLent;
    else if (prop == "ws_stores_stolen") v = (float)g_stolen;  // items attackers took
    else if (prop == "ws_stores_foodtypes") v = (float)FoodTypes(i).size();
    else if (prop == "ws_stores_loaded") v = g_t.ok ? 1.f : 0.f;
    else if (prop == "ws_stores_opens") v = (float)g_opens;  // OpenCrate: opened, refused
    else if (prop == "ws_stores_openrefused") v = (float)g_openRefused;
    else
        return false;
    return true;
}

// ws_stores_dump: the selected site's crate, set by set, list order. ws_stores_owe F W S: owe the selected site (an old
// save's stores, as a version 6 sidecar would; PayOwed pays them on the next tick). ws_stores_open [id]: OpenCrate on
// the selected site, or on the settlement given by id or settlements-table index (the page's Stores button)
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)
{
    const std::string& c = t[0];
    if (c == "ws_stores_dump")
    {
        Load();
        wsdaily::Rest();
        void* cr = Crate(wsdaily::g_at, false);
        static const char* kName[3] = {"food", "water", "scrap"};
        for (int k = 0; k < 3; ++k)
        {
            const sx::Items h = Have(cr, k);
            modlab::Out("ws_stores_dump: %s %d: %s", kName[k], sx::Count(h), Show(h).c_str());
        }
        std::string ft;
        for (const sx::FoodType& x : FoodTypes(wsdaily::g_at))
        {
            char b[48];
            snprintf(b, sizeof b, "%s%08X %.1f", ft.empty() ? "" : ", ", x.item, x.rating);
            ft += b;
        }
        modlab::Out("ws_stores_dump: crate %08X, food types: %s", cr ? FormID(cr) : 0, ft.empty() ? "-" : ft.c_str());
        return 1;
    }
    if (c == "ws_stores_owe" && t.size() >= 4)
    {
        wsdaily::Rest();
        int* owed = wsdaily::g_sites[wsdaily::g_at].owed;
        for (int k = 0; k < 3; ++k)
            owed[k] = std::max(0, atoi(t[1 + k].c_str()));
        modlab::Out("ws_stores_owe: site %d owed %d food %d water %d scrap", wsdaily::g_at, owed[0], owed[1], owed[2]);
        return 1;
    }
    if (c == "ws_stores_open")
    {
        wsdaily::Rest();
        int site = wsdaily::g_at;
        if (t.size() >= 2)  // a settlement id (as ws_daily_site: wolfhorn, drivein) or its settlements-table index
            site = isdigit((unsigned char)t[1][0]) ? atoi(t[1].c_str()) : settle::Find(t[1]);
        const bool ok = OpenCrate(site);
        modlab::Out("ws_stores_open: site %d: %s", site, ok ? "opened" : "refused");
        return 1;
    }
    return 0;
}
#endif
}  // namespace stores
