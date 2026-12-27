// ws_trade.inc: Traders and vendor income (phase 3, PHASE3.md section 1), the settler's dialog and the settlements page
// (PHASE3.md section 3, step A).
//
// Included into nvworkshop.cpp's anonymous namespace after ws_settlers.inc (it reads the settlers, their work and the
// ratings) and before ws_supply.inc (declared below, defined there). One feature per file: this feature's code, state,
// verbs (prefix ws_trade) and values are in here. ws_settlers.inc is not edited: this file reads its state.
//
// How it works:
// - The rules come from the lanes ports (lanes/port/vendor_math.h on settlement_math.h; vendor_wiring_phase3, Opus B):
//   income (vendor::DailyVendorIncome, ws 733-748), the stores' rating (VendorIncomeRating), the services
//   (ServicesFor, F4's buy-everything factions: 0x47F), the tiers a store level sells (ChestsLinked, wp 947-953) and
//   the restock (F4TryResetVendor, one timer per vendor type, iDaysToRespawnVendor 2). The income itself is paid by each
//   settlement's daily update (ws_daily.inc RunDay: settlement_math.h's ws 733-748 with the linked population, which
//   vendor_math_test checks against DailyVendorIncome) through Paid, from StoreRating. Theft is settlement_math.h's
//   ResolveAttack rule (wp 1681-1689) on the workbench's caps (StealCaps, called from wsdaily::ResolveAway on every
//   attackers-win).
// - Stores: Data\NVWorkshop\trade.txt (tools/tradefile.py, from Fallout4.esm's own values: game-derived, never git): a
//   line per store piece: fid, F4's VendorType (0 general, 1 armor, 2 weapons, 3 bar, 4 clinic, 5 clothing), level 0-2,
//   F4's VendorIncome. ratings.txt already makes every store a work object (work 1), so settlers::Assign takes it.
// - A vendor: a settler whose work is a store (F4's SetVendorData, wp 932, on assignment). Every second Sync() looks at
//   the settlers' work: a new store gets a vendor container (an empty FalloutNV.esm container without Respawns, placed
//   1,500 units under the store, persistent: F4 places its chests in a holding cell), stocked as F4's chests 0..L
//   together (below), the settler's ref gets it as its
//   merchant container (ExtraMerchantContainer, extra 0x3C, set by 0x00421430 on the ref's extra list at +0x44), and the
//   settler's base gets services flags 0x47F, every kind of item, as F4's workshop vendors (TESAIForm at base +0x90,
//   SetServiceFlags 0x0047efb0; the barter menu filters what it buys by them, 0x0072e6c0). Each of the mod's
//   settlers has a base of its own (settlers_esp.py), so this is per settler. Losing the store (reassigned, scrapped, dead) undoes it: the old services back, the extra off, the
//   container deleted.
// - Barter: the player activating a settler (TESObjectREFR::Activate, through ws_menu.inc's g_activateHook) opens the
//   settler's dialog (below); a vendor's first button is "Trade", which opens New Vegas's barter menu with the settler as
//   the merchant (0x00704f80, what ShowBarterMenu calls: the barter menu at 0x0072d250). Caps and items move by the
//   game's own barter (CompleteBarterTransaction 0x0072fd10, the merchant container's caps).
// - Stock (NV_MAPPING.md section 3): New Vegas has one merchant container per vendor where F4 links the type's chests
//   0..L (wp 947-953), so a level-L store's container is filled with tiers 0..L together: per type and tier, FalloutNV.esm
//   vendor lists (kTier; the caravan tier-1/2 lists are switched off by chanceNone 100 and a global, so their entries
//   are used), each rolled by AddItem on the container (a leveled list is resolved there: AddItem's 0x34 path,
//   tesscriptfunctions.cpp 43481-43497). Caps by store level as F4's chests 0..L (vendor::kF4ChestCaps, F4VendorCaps),
//   not New Vegas's VendorChestCaps lists, which scale with the player's level (review7 V2, the lead's decision).
// - New Vegas's merchant reset (the actor update 0x00886360, GameDaysPassed % 7 = 0 or 3, a loaded vendor) calls the
//   merchant container's vfunc +0x208 with !Respawns: ResetInventory (0x00574920; LoadGame calls it directly, or
//   through +0x208 while loading). Our box has Respawns off, so it gets abLeveledOnly = true: the changes stay, only
//   entries marked ExtraLeveledItem go (0x004d17a0), and the base's leveled entries are rolled again (0x004d1440; the
//   base is empty). Script AddItem (0x005d8e80 -> 0x004821a0 -> 0x00574fa0) marks nothing leveled, so the stock
//   should survive it. Respawns on would remove the whole change list (ExtraContainerChanges 0x15) and refill from
//   the empty base. Kept off; trade_test's merchant-reset check confirms it in the game.
// - Restock (phase3_review V3): F4 resets a vendor faction's chests when barter opens and iDaysToRespawnVendor (2) whole
//   days have passed since its last reset (TESFaction::TryResetVendorContainer; vendor::F4TryResetVendor). Here the
//   check runs on each day DayWatch sees, one timer per vendor type, and a due type's containers are emptied and
//   filled again in place. New Vegas's own merchant reset (Sun/Wed, the actor update 0x00886360) still runs for a
//   loaded vendor; with an empty, non-respawning base, what it does to our stock is a lab check.
// - Income (vendor::DailyVendorIncome, F4's ws 733-748; settlement_math.h lines 303-313 with the linked population):
//   once a game day, after the settlers' own daily update (it may draw a settler first, as F4's order has it), the
//   stores' VendorIncome (vendor::VendorIncomeRating; only worked stores count: a store without its vendor has none)
//   x 2, if population + linked population >= 5: ceil(v + v x 0.03 x (pop x productivity + linked pop x their
//   productivity)), at most 50 caps, into the workbench's stock (build::BenchRef). Productivity is the happiness before
//   the day's change (min 0.25). The linked population is supply::LinkedPopulation (ws_supply.inc), which the supply
//   wiring computes with supply_math.h's LinkedPopulation (wp 1770-1789; Fixes::ownLinkedDamage, the same flag as
//   vendor::Fixes). Each settlement's own settlers, happiness and stores (MULTI_DAILY.md), and its own crate
//   (build::BenchRef(site)); a settlement without a workbench container (wsdaily::HasContainer: unclaimed, or its bench
//   isn't placed yet; BENCHES.md D7) gets no income, as F4's ws 485-490.
// - The settler's dialog (the engine's button dialog 0x00703e80, as the workbench menu): Trade (vendors), Work at a
//   store (the stores near it, nearest first), the supply line buttons (ws_supply.inc), Settlements, Close.
// - The settlements page: every owned settlement (ws_settlements.inc) with its settlers, food, water, beds, defense,
//   happiness, vendors and caps a day, supply lines and attack state, from the placed pieces inside its area. This file
//   makes the lines (Line, Details); ws_page.inc shows them in a panel over the HUD, used by keyboard, opened from the
//   settler's dialog or with F7 anywhere outside menus. ShowPage, the message-box page, is its fallback.
//   Happiness is each settlement's own (wsdaily::HappyOf).
// - Attack state: wsattack::PageState (in nvworkshop.cpp, which sets g_attackHook), a line for the page per
//   settlement, shown by ws_page.inc.
// - Saving: <save>.nvws ("trade") next to the save (as the settlers' record): the vendors, the day income was last paid and
//   each vendor type's last restock day (@restock; a record without it restocks at the next day change).
//   The extra and the services are set again after a load (the save keeps the ref's extra and the base change, but
//   checking costs nothing).
namespace trade
{
// a button of this file's dialogs (and ws_supply.inc's)
struct Btn
{
    std::string label;
    std::function<void()> fn;
};
}  // namespace trade
namespace ask  // ws_ask.inc (Trade, "Need anything?", "Work here"), included after people
{
void SettlerButtons(UInt32 settler, bool selling, std::vector<trade::Btn>& bs);
}

namespace supply  // ws_supply.inc
{
float LinkedPopulation(int settlement, bool weighted);           // F4's GetLinkedPopulation (wp 1770)
void SettlerButtons(UInt32 settler, std::vector<trade::Btn>& out);  // the settler dialog's supply buttons
std::string PageLine(int settlement);                            // "supply lines: ..." ("" none)
bool IsProvisioner(UInt32 settler);
int HomeOf(UInt32 settler);                                      // a provisioner's home settlement (-1: none)
}  // namespace supply

namespace page  // ws_page.inc
{
bool Open();  // the settlements page over the HUD
}  // namespace page

namespace trade
{
namespace sm = ::nvws::settlement;

// ---------------------------------------------------------------------------------------------------
// Values

namespace vm = ::nvws::vendor;

const UInt32 kCaps = 0x0000000F;  // Caps001: F4's WorkshopProduceVendorIncome is one LVLI entry, Caps001 x1
const UInt32 kVendorBox = 0x00019FA2;  // Locker01Empty: an empty FalloutNV.esm CONT, Respawns off (a cell reset adds nothing)
const float kContainerBelow = 1500.f;
const float kStoreReach = 4000.f;  // "Work at a store" lists stores this close to the settler

struct VType
{
    const char* name;
};
// F4's VendorType order (vendor::VendorType). Services: vendor::ServicesFor(type, true) = 0x47F, every bit New Vegas's
// barter filter tests (0x0072e6c0): F4's workshop vendor factions buy and sell everything.
const VType kTypes[6] = {{"general store"}, {"armor store"}, {"weapons store"}, {"bar"}, {"clinic"}, {"clothing store"}};
UInt32 ServicesOf(int type) { return vm::ServicesFor(type, true); }

// The stock per type and tier (NV_MAPPING.md section 3; FalloutNV.esm LVLIs): {list, rolls}, rolled one AddItem each.
// A level-L store gets tiers 0..L (vm::ChestsLinked). Caps come once, by level (F4Caps below), not from these.
struct Roll
{
    UInt32 list;
    int n;
};
const int kRollsPerTier = 7;
const Roll kTier[6][3][kRollsPerTier] = {
    {   // general: junk store, fancy general store, general store
        {{0x0002D595, 1}}, {{0x000B41B5, 1}}, {{0x000B41A3, 1}}},
    {   // armor: VendorCaravanApparelBasic0/1/2List's armor entries
        {{0x0005D803, 3}, {0x00061CD7, 6}},
        {{0x00029D6E, 4}, {0x000544A1, 4}, {0x00029D70, 8}, {0x000B41B1, 3}},
        {{0x00064333, 12}}},
    {   // weapons: VendorCaravanWeaponsBasic0/1/2List's entries
        {{0x00029D65, 5}, {0x00054498, 2}, {0x0005D7F8, 2}, {0x0005D7F9, 8}, {0x0005D7FA, 2}, {0x0005D802, 4}, {0x0005D7FC, 4}},
        {{0x0005D508, 2}, {0x0005D5F2, 4}, {0x0005D7EC, 3}, {0x0005D7F4, 2}, {0x0005D7EF, 4}, {0x000B41AF, 6}, {0x00029D65, 3}},
        {{0x000B41AF, 10}, {0x0005D5BF, 1}, {0x0005D7E8, 3}, {0x0005D7F2, 2}, {0x0005D7F3, 2}, {0x0005D7F7, 1}}},
    {   // bar: drinks, food, the bartender's booze
        {{0x000B41A4, 1}}, {{0x000B41A5, 1}}, {{0x001298B6, 1}}},
    {   // clinic: stimpaks and rad meds; healing and drugs; medical supplies, chems, a doctor's bag
        {{0x000C499C, 1}, {0x00174008, 1}, {0x0017400C, 1}},
        {{0x0005449E, 5}, {0x0005449C, 3}},
        {{0x000B41A0, 1}, {0x000B41A6, 1}, {0x0017398B, 1}}},
    {   // clothing: wastelander, pre-war, pre-war again
        {{0x000B41A7, 1}}, {{0x000B41A8, 1}}, {{0x000B41A8, 1}}},
};
// F4's caps for a level-`level` store of `type`: per linked chest (0..level), its minimum plus one 0-9 change roll for
// each 9 of its range (Fallout4.esm: a level-0 chest's base list and its 2 or 12 change rolls; levels 1-2 a flat 50),
// so the sum is always in vendor::F4VendorCaps(type, level)
UInt32 g_capsRng = 0;
int F4Caps(int type, int level)
{
    if (!vm::ValidStore(type, level))
        return 0;
    if (!g_capsRng)
        g_capsRng = GetTickCount() | 1u;
    int sum = 0;
    for (int t = 0; t < vm::ChestsLinked(level); ++t)
    {
        const vm::CapsRange r = vm::kF4ChestCaps[type][t];
        sum += r.min;
        for (int k = 0; k < (r.max - r.min) / 9; ++k)
        {
            g_capsRng ^= g_capsRng << 13, g_capsRng ^= g_capsRng >> 17, g_capsRng ^= g_capsRng << 5;
            sum += (int)((g_capsRng >> 8) % 10u);
        }
    }
    return sum;
}

// ---------------------------------------------------------------------------------------------------
// The stores table

struct Store
{
    int type = 0, level = 0;
    float income = 0.f;
};
std::map<UInt32, Store> g_stores;  // piece base, low 24 bits
bool g_storesLoaded = false;

void LoadStores()
{
    if (g_storesLoaded)
        return;
    g_storesLoaded = true;
    std::string path = g_dir + "Data\\NVWorkshop\\trade.txt";
    FILE* f = fopen(path.c_str(), "r");
    if (!f)
    {
        Log("trade: no %s (no piece is a store)", path.c_str());
        return;
    }
    char line[256];
    while (fgets(line, sizeof line, f))
    {
        unsigned fid = 0;
        int type = 0, level = 0;
        float inc = 0.f;
        if (line[0] == '#' || sscanf(line, "%x %d %d %f", &fid, &type, &level, &inc) != 4 || type < 0 || type > 5)
            continue;
        Store s;
        s.type = type, s.level = level, s.income = inc;
        g_stores[fid & 0xFFFFFFu] = s;
    }
    fclose(f);
    Log("trade: %u stores", (unsigned)g_stores.size());
}

const Store* StoreOf(void* ref)
{
    LoadStores();
    void* b = ref ? BaseForm(ref) : nullptr;
    if (!b || !build::IsPieceBase(b))
        return nullptr;
    auto it = g_stores.find(FormID(b) & 0xFFFFFFu);
    return it == g_stores.end() ? nullptr : &it->second;
}
bool IsStore(void* ref) { return StoreOf(ref) != nullptr; }
bool IsBar(void* ref)
{
    const Store* s = StoreOf(ref);
    return s && s->type == 3;  // vendor_math.h kBar
}
// F4's WorkshopSandboxRelaxation20x4 looks for a WorkshopRelaxationObject in the settlement: its bars. One bar for each
// settler, when there are several
UInt32 BarFor(int site, UInt32 settler)
{
    static std::map<int, std::vector<UInt32>> bars;
    static DWORD at = 0;
    const DWORD now = GetTickCount();
    if (!at || now - at > 5000)
    {
        at = now, bars.clear();
        build::ForEachPlaced([&](void* f) {
            if (IsBar(f) && !build::IsGone(f))
                bars[settlers::SiteOfRef(f)].push_back(FormID(f));
        });
    }
    auto it = bars.find(site);
    if (it == bars.end())
        return 0;
    const UInt32 id = it->second[(settler & 0xFFFFFF) % it->second.size()];
    void* f = LookupForm(id);
    return f && !build::IsGone(f) && IsBar(f) ? id : 0;
}

// ---------------------------------------------------------------------------------------------------
// The engine

inline char* ExtraList(void* ref) { return (char*)ref + 0x44; }
void* MerchantContainer(void* actor)
{
    return actor ? ((void*(__thiscall*)(void*))0x00421400)(ExtraList(actor)) : nullptr;
}
void SetMerchantContainer(void* actor, void* cont)  // null: the extra removed
{
    if (actor)
        ((void(__thiscall*)(void*, void*))0x00421430)(ExtraList(actor), cont);
}
inline char* AIForm(void* base) { return (char*)base + 0x90; }  // TESActorBase's TESAIForm (0x0072e783: base + 0x90)
UInt32 Services(void* base) { return base ? *(UInt32*)(AIForm(base) + 0x0C) : 0; }
void SetServices(void* base, UInt32 flags)
{
    if (base)
        ((void(__thiscall*)(void*, UInt32, bool))0x0047efb0)(AIForm(base), flags, true);  // marks the base changed
}
bool MenuOpen(UInt32 id) { return ((bool(__cdecl*)(UInt32))0x00702450)(id); }
const UInt32 kBarterMenu = 1053;
void OpenBarter(void* merchant) { ((void(__cdecl*)(void*, void*))0x00704f80)(merchant, nullptr); }

// ---------------------------------------------------------------------------------------------------
// Vendors

struct Vendor
{
    UInt32 settler = 0, store = 0, cont = 0;
    int type = 0, level = 0;
    float income = 0.f;
    UInt32 oldServices = 0;
    int stockDay = 0;  // the game day the container was last filled
};
std::vector<Vendor> g_vendors;
std::vector<Vendor> g_loaded;
bool g_haveRecord = false, g_afterLoad = false;
int g_seenDay = -1;        // settlers::g_lastDay as last seen (-1: sync on the next look)
int g_incomeDays = 0, g_lastIncome = 0, g_lastPop = 0, g_paidTotal = 0;
float g_lastRating = 0.f, g_lastProd = 0.f, g_lastLinked = 0.f;
std::string (*g_attackHook)(int settlement) = nullptr;  // the attacks session's: "none", "under attack", ...
int g_lastReset[6] = {-1, -1, -1, -1, -1, -1};  // per vendor type: the day its containers were last reset (-1 never)
int g_restocks = 0;                              // tests: restocks done

Vendor* VendorOf(UInt32 settler)
{
    for (Vendor& v : g_vendors)
        if (v.settler == settler)
            return &v;
    return nullptr;
}

// F4's shop hours: the vendor factions trade from 7:00 to 20:00, the bar's to 24:00 (VENV of WorkshopVendorFaction*
// 00062555, 0010C88E, 0010C03F, 00062556, 0010C047, 0010C046 in Fallout4.esm), and a shopkeeper's Barter line asks
// GetOffersServicesNow (WorkshopParent 00063B4F). VENV's radius of 500 asks nothing: the six factions' place is the vendor
// itself (PLVD type 12, near self: PackageLocation::IsAtLocation 0x1407283a0 says yes), so they trade wherever they are met.
bool ShopOpen(const Vendor& v)
{
    const float h = settlers::GameHour();
    return nvws::hours::ShopOpen(h, v.type == nvws::vendor::kBar);
}

int Today() { return (int)floorf(settlers::DaysPassed()); }

// a vendor container by its stored id: deleted only while the id still names a ref of the vendor box's base (52d; a
// container of another base, from a record before phase 3's, is left where it is and logged)
void DeleteRef(UInt32 id)
{
    auto box = [](void*, void* b) { return (FormID(b) & 0xFFFFFFu) == kVendorBox; };
    if (void* r = StoredRef(id, "trade: vendor container", box))
    {
        settlers::Persist(r, false);
        DropRef(r);
    }
}

// A container's stock as the game holds it: its ExtraContainerChanges (extra type 0x15, BaseExtraList::GetByType
// 0x00410220) -> InventoryChanges -> entries {extendData, countDelta, form} (decomp/hook/capture_views.h,
// InventoryChangesView). The vendor box's base holds nothing (Locker01Empty), so an entry's countDelta is its count.
struct StockLine
{
    UInt32 id;
    int type, count;
};
std::vector<StockLine> Stock(void* c)
{
    std::vector<StockLine> out;
    char* x = c ? (char*)((void*(__thiscall*)(void*, UInt8))0x00410220)(ExtraList(c), 0x15) : nullptr;
    char* changes = x ? *(char**)(x + 0x0C) : nullptr;
    struct Node
    {
        char* entry;
        Node* next;
    };
    for (Node* n = changes ? *(Node**)changes : nullptr; n; n = n->next)
    {
        char* f = n->entry ? *(char**)(n->entry + 8) : nullptr;
        int count = n->entry ? *(int*)(n->entry + 4) : 0;
        if (f && count > 0)
            out.push_back({FormID(f), (int)*(UInt8*)(f + 4), count});
    }
    return out;
}
bool HoldsAny(void* container) { return !Stock(container).empty(); }

// the stock of a level-`level` store of `type`: emptied, then tiers 0..level rolled and the level's caps
void Fill(void* c, int type, int level)
{
    if (!c || type < 0 || type > 5)
        return;
    UnlistScripted(c);  // 52b: emptying doesn't unlist it; the first scripted AddItem below lists it once
    RunCmd(c, "RemoveAllItems");
    const int tiers = vm::ChestsLinked(level);  // wp 947-953: chests 0..level
    int rolls = 0;
    for (int t = 0; t < tiers; ++t)
        for (const Roll& r : kTier[type][t])
            for (int k = 0; k < r.n && r.list; ++k, ++rolls)
                RunCmd(c, "AddItem %08X 1 1", r.list);
    const int caps = F4Caps(type, level < 0 ? 0 : level > 2 ? 2 : level);
    if (caps > 0)
        RunCmd(c, "AddItem %08X %d 1", kCaps, caps);
    Log("trade: container %08X filled: %s level %d, tiers 0-%d, %d rolls, %u item lines, %d caps", FormID(c),
        kTypes[type].name, level + 1, tiers - 1, rolls, (unsigned)Stock(c).size(), build::ItemCount(c, kCaps));
}

void (*g_goodsHook)(void* c, UInt32 settler, int type) = nullptr;  // ws_merchant.inc: a special merchant's own

// a fresh vendor container under the store, stocked
UInt32 NewContainer(const Vendor& v)
{
    void* store = LookupForm(v.store);
    if (!store)
        return 0;
    float* p = RefPos(store);
    void* c = settlers::PlaceAt(kVendorBox, kFormType_Reference, p[0], p[1], p[2] - kContainerBelow);
    if (!c)
    {
        Log("trade: PlaceAtMe of the vendor container %08X failed", kVendorBox);
        return 0;
    }
    settlers::Persist(c, true);
    Fill(c, v.type, v.level);
    if (g_goodsHook)
        g_goodsHook(c, v.settler, v.type);
    return FormID(c);
}

// F4's reset of the vendor's chests (wp 947-953 chests, TryResetVendorContainer): the same container emptied and filled
// again; a container of another base (a record from before this patch) is replaced by a new one, and left in the world
// (52d: an id that no longer names a vendor box isn't ours to delete)
void Restock(Vendor& v)
{
    void* c = v.cont ? LookupForm(v.cont) : nullptr;
    void* b = c ? BaseForm(c) : nullptr;
    if (c && b && (FormID(b) & 0xFFFFFFu) == kVendorBox && !(build::FormFlags(c) & build::kFlagDeleted))
    {
        Fill(c, v.type, v.level);
        if (g_goodsHook)
            g_goodsHook(c, v.settler, v.type);
    }
    else
    {
        UInt32 old = v.cont;
        v.cont = NewContainer(v);
        if (!v.cont)
        {
            v.cont = old;
            return;
        }
        if (old)
            DeleteRef(old);
        if (void* a = LookupForm(v.settler))
            SetMerchantContainer(a, LookupForm(v.cont));
    }
    v.stockDay = Today();
    ++g_restocks;
    Log("trade: %08X restocked (container %08X)", v.settler, v.cont);
}

// the vendor's container, extra and services in place (after a load, or a container lost)
void Apply(Vendor& v)
{
    void* a = LookupForm(v.settler);
    if (!a)
        return;
    // 52f: the box only while v.cont still names a live vendor box; an id that now names another form is lost too (the
    // form is left alone, counted in ws_delete_mismatch), so it never becomes the merchant container
    void* c = StoredRefOf(v.cont, kVendorBox, "trade: vendor box");
    if (!c)
    {
        if (settle::LoadSettling())  // 51j: nothing placed until the save's cells settle; Sync comes back every second
            return;
        v.cont = NewContainer(v), v.stockDay = Today();
        c = v.cont ? LookupForm(v.cont) : nullptr;
    }
    if (c && MerchantContainer(a) != c)
        SetMerchantContainer(a, c);
    void* base = BaseForm(a);
    if (base && Services(base) != ServicesOf(v.type))
        SetServices(base, ServicesOf(v.type));
}

void Make(UInt32 settler, UInt32 storeID, const Store& st)
{
    Vendor v;
    v.settler = settler, v.store = storeID, v.type = st.type, v.level = st.level, v.income = st.income;
    void* a = LookupForm(settler);
    v.oldServices = a && BaseForm(a) ? Services(BaseForm(a)) : 0;
    g_vendors.push_back(v);
    Apply(g_vendors.back());
    if (g_lastReset[st.type] < 0)  // F4's faction timer starts with its first vendor (the chests come stocked)
        g_lastReset[st.type] = Today();
    Log("trade: %08X is now a %s vendor (level %d) at %08X, container %08X", settler, kTypes[st.type].name, st.level + 1,
        storeID, g_vendors.back().cont);
    settlers::Msg("A settler now runs the %s.", kTypes[st.type].name);
}

void Unmake(size_t i)
{
    Vendor v = g_vendors[i];
    g_vendors.erase(g_vendors.begin() + i);
    if (void* a = LookupForm(v.settler))
    {
        SetMerchantContainer(a, nullptr);
        if (BaseForm(a))
            SetServices(BaseForm(a), v.oldServices);
    }
    DeleteRef(v.cont);
    Log("trade: %08X no longer runs the store %08X", v.settler, v.store);
}

// the settlers' work against the vendors (F4: SetVendorData on assign and unassign)
void Sync()
{
    for (size_t i = 0; i < g_vendors.size();)
    {
        Vendor& v = g_vendors[i];
        const settlers::Settler* s = settlers::Find(v.settler);
        bool keep = s && !s->work.empty() && s->work[0] == v.store && LookupForm(v.store) &&
                    !build::IsGone(LookupForm(v.store)) && !supply::IsProvisioner(v.settler);
        if (!keep)
            Unmake(i);
        else
            ++i;
    }
    for (const settlers::Settler& s : settlers::g_settlers)
    {
        if (s.work.empty() || VendorOf(s.ref) || supply::IsProvisioner(s.ref))  // never a vendor on the road
            continue;
        void* piece = LookupForm(s.work[0]);
        const Store* st = piece && !build::IsGone(piece) ? StoreOf(piece) : nullptr;
        if (st)
            Make(s.ref, s.work[0], *st);
    }
    for (Vendor& v : g_vendors)
        Apply(v);
}

// F4's restock rule on day `day` (whole game days): each vendor type's timer (vm::F4TryResetVendor, 2 days); returns the
// types due (bit t)
unsigned RestockDue(int day)
{
    unsigned due = 0;
    bool any[6] = {};
    for (const Vendor& v : g_vendors)
        any[v.type] = true;
    for (int t = 0; t < 6; ++t)
        if (any[t] && vm::F4TryResetVendor(g_lastReset[t], day))
            due |= 1u << t;
    return due;
}

// ---------------------------------------------------------------------------------------------------
// Income (F4's ws 733-748; settlement_math.h 303-313 with the linked population passed in)

float Productivity(float happiness)  // ws 904-906
{
    using namespace sm;
    return F(kMinProductivity + F(F(happiness / 100.0f) * F(1.0f - kMinProductivity)));
}

int VendorIncome(float rating, int pop, float happiness, float linkedRaw, float linkedWeighted)
{
    return vm::DailyVendorIncome(rating, pop, Productivity(happiness), linkedRaw, linkedWeighted);  // ws 733-748
}

// the stores' VendorIncome rating: F4's per type and level (vm::kStore), every vendor's store worked; site -1: all
float StoreRating(int site)
{
    vm::StoreRef r[64];
    int n = 0;
    for (const Vendor& v : g_vendors)
        if (n < 64 && (site < 0 || settlers::SiteOfRef(LookupForm(v.store)) == site))
            r[n++] = vm::StoreRef{v.type, v.level, true};
    return vm::VendorIncomeRating(r, n);
}
float Rating() { return StoreRating(-1); }

// Theft (wp 1681-1689, settlement_math.h ResolveAttack): raiders take ceil(caps x damage / 100) of the workbench's caps
// (F4's workshop container; never the vendor containers). wsdaily::ResolveAway calls it with ResolveAttack's local
// damage (wp 1664) on every attackers-win, also when no new damage applies; returns the caps taken.
int StealCaps(int site, float damage)
{
    if (!wsdaily::HasContainer(site))  // F4's GetContainer (wp 2700): none, nothing to take (BENCHES.md D7)
        return 0;
    void* bench = build::BenchRef(site, false);
    if (!bench || !(damage > 0.f))
        return 0;
    const int caps = build::ItemCount(bench, kCaps);
    int n = sm::PapCeil(sm::F(sm::F((float)caps * damage) / 100.0f));
    n = std::min(n, caps);  // RemoveItem can't take more than there is
    if (n > 0)
        RunCmd(bench, "RemoveItem %08X %d 1", kCaps, n);
    Log("trade: raiders took %d of %d caps (damage %.1f)", n, caps, damage);
    return n;
}

// a test verb's settlement argument: an id (settle::Find) or the table's index
int SiteArg(const std::string& a)
{
    return !a.empty() && isdigit((unsigned char)a[0]) ? atoi(a.c_str()) : settle::Find(a);
}

// a settlement's daily update paid its stores' income (ws_daily.inc RunDay, F4's ws 733-748 inside DailyUpdate): the
// caps go into that settlement's workbench crate (BENCHES.md; the update has no income without a container)
void Paid(int site, int caps, float rating, int pop, float linkedRaw, float productivity)
{
    ++g_incomeDays;
    g_lastIncome = caps, g_lastPop = pop, g_lastRating = rating, g_lastLinked = linkedRaw, g_lastProd = productivity;
    if (caps > 0)
        if (void* bench = wsdaily::HasContainer(site) ? build::BenchRef(site, true) : nullptr)
        {
            RunCmd(bench, "AddItem %08X %d 1", kCaps, caps);
            g_paidTotal += caps;
        }
    Log("trade: daily income at settlement %d: stores %.0f, %d settlers (+%.1f linked), productivity %.3f -> %d caps",
        site, rating, pop, linkedRaw, productivity, caps);
}

// the restock timers, one check per day the settlers' day moved (the income is the daily update's, Paid)
void DayWatch()
{
    int d = settlers::g_lastDay;
    if (g_seenDay < 0 || d < 0 || d < g_seenDay)
    {
        g_seenDay = d;
        return;
    }
    if (d > g_seenDay)
    {
        int n = std::min(d - g_seenDay, settlers::kMaxCatchUpDays);
        unsigned due = 0;
        for (int i = 0; i < n; ++i)
            due |= RestockDue(d - n + 1 + i);  // the timers per day; the stock rolled once below
        for (Vendor& v : g_vendors)
            if (due & (1u << v.type))
                Restock(v);
        g_seenDay = d;
    }
}

struct Dialog
{
    std::string text;
    std::vector<Btn> buttons;
    bool pending = false, shown = false, seen = false;
    DWORD notBefore = 0, shownAt = 0;
    int shows = 0;
    std::string name;  // tests: which dialog
} g_dlg;
volatile int g_pressed = -1;

void __cdecl OnButton()
{
    char* im = *(char**)0x011d8a80;
    g_pressed = im ? *(UInt8*)(im + 0xE4) : -1;
}

// queue a dialog; shown on a later frame once no message box is up (one closing now drops a dialog shown with it)
void Ask(const std::string& name, const std::string& text, const std::vector<Btn>& buttons)
{
    g_dlg.name = name, g_dlg.text = text, g_dlg.buttons = buttons;
    if (g_dlg.buttons.size() > 10)
        g_dlg.buttons.resize(10);
    g_dlg.pending = true, g_dlg.shown = false, g_dlg.seen = false;
    g_dlg.notBefore = GetTickCount() + 250;
}

void DialogTick()
{
    DWORD now = GetTickCount();
    if (g_dlg.shown)
    {
        bool open = menu::MessageBoxOpen();
        g_dlg.seen |= open;
        int p = g_pressed;
        if (p >= 0)
        {
            g_pressed = -1;
            g_dlg.shown = false;
            std::function<void()> fn;
            if (p < (int)g_dlg.buttons.size())
                fn = g_dlg.buttons[p].fn;
            Log("trade: dialog %s: %d %s", g_dlg.name.c_str(), p,
                p < (int)g_dlg.buttons.size() ? g_dlg.buttons[p].label.c_str() : "?");
            if (fn)
                fn();
            return;
        }
        if ((g_dlg.seen && !open) || (!g_dlg.seen && now - g_dlg.shownAt > 3000))
            g_dlg.shown = false;  // closed some other way
        return;
    }
    if (!g_dlg.pending || now < g_dlg.notBefore || menu::MessageBoxOpen())
        return;
    const char* b[11] = {};
    for (size_t i = 0; i < g_dlg.buttons.size(); ++i)
        b[i] = g_dlg.buttons[i].label.c_str();
    g_pressed = -1;
    bool ok = ((menu::ShowButtonDialogFn)0x00703e80)(g_dlg.text.c_str(), nullptr, "SETTLEMENTS", OnButton, 0, 0x17, 0.f,
                                                     0.f, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8],
                                                     b[9], b[10]);
    g_dlg.pending = false;
    if (ok)
        g_dlg.shown = true, g_dlg.seen = false, g_dlg.shownAt = now, ++g_dlg.shows;
    else
        Log("trade: the dialog %s was not shown", g_dlg.name.c_str());
}

// ---------------------------------------------------------------------------------------------------
// The settlements page

struct Sums
{
    settlers::Totals t;  // as the build menu's: damage taken off, what wants a worker or power counted only with it
    std::string needs;   // what it is short of (settlers::Needs)
    int vendors = 0;
    float rating = 0;
};

// the settlement a vendor's store stands in: one test for the page's vendor count and its store list (ws_page.inc)
// (multi_daily's site rule); none for a store that is gone, until the vendor is let go
int SiteOfVendor(const Vendor& v)
{
    void* r = LookupForm(v.store);
    return r ? settlers::SiteOfRef(r) : -1;
}

Sums SumsOf(int i)
{
    Sums s;
    {
        wsdaily::At at(i);
        const DWORD last = settlers::g_lastCalc;  // (the settlement selected now keeps its own clock)
        settlers::Recalculate();
        settlers::g_lastCalc = last;
        s.t = settlers::g_tot, s.needs = settlers::Needs();
    }
    for (const Vendor& v : g_vendors)
        if (SiteOfVendor(v) == i)
            ++s.vendors, s.rating += (float)vm::Store(v.type, v.level).vendorIncome;
    return s;
}

// its people alone: those whose home it is (a provisioner counts at home, as F4's) and the companions sent there
int PeopleOf(int i)
{
    int n = settlers::g_guests ? settlers::g_guests(i) : 0;
    for (const settlers::Settler& s : settlers::g_settlers)
        n += settlers::SiteOf(s) == i;
    return n;
}

std::string AttackOf(int i) { return g_attackHook ? g_attackHook(i) : "none"; }

// happiness is going down: its rating is the target less what it is, whole numbers (GetHappinessRating 0x1401eea40)
bool Falling(int i, const Sums& m) { return m.t.pop > 0 && nvws::hud::Trend(wsdaily::HappyOf(i), m.t.target) < 0; }

// F4's Pip-Boy puts a warning by a settlement with any rating too low (UpdateWorkshopRatings 0x140c48ed0, over the ratings
// PipboyWorkshopData::Populate 0x140c47e50 registers: those of the build menu's markers, and happiness)
std::string Line(int i)
{
    const settle::Settlement* s = settle::Get(i);
    const Sums m = SumsOf(i);
    const settlers::Totals& t = m.t;
    char b[512];
    std::string h = "-";
    if (t.pop > 0)
        h = settlers::Num(floorf(wsdaily::HappyOf(i)));
    snprintf(b, sizeof b, "%s%s: settlers %d, food %s, water %s, beds %s, defense %s, happiness %s, attack %s",
             s ? s->name.c_str() : "?", m.needs.empty() && !Falling(i, m) ? "" : " (!)", t.pop, settlers::Num(t.food).c_str(), settlers::Num(t.water).c_str(),
             settlers::Num(t.beds).c_str(), settlers::Num(t.safety).c_str(), h.c_str(), AttackOf(i).c_str());
    return b;
}

std::string Details(int i)
{
    const settle::Settlement* s = settle::Get(i);
    const Sums m = SumsOf(i);
    const settlers::Totals& t = m.t;
    bool home = t.pop > 0;
    const float happy = wsdaily::HappyOf(i);
    auto shown = [&](const char* what, float have) { return settlers::Num(have) + (m.needs.find(what) != std::string::npos ? " (short)" : ""); };
    char b[1024];
    snprintf(b, sizeof b,
             "%s\nSettlers %d\nFood %s   Water %s\nBeds %s   Defense %s   Power %s\nHappiness %s\nVendors %d, about %d caps a "
             "day\nAttack: %s",
             s ? s->name.c_str() : "?", t.pop, shown("food", t.food).c_str(), shown("water", t.water).c_str(),
             shown("beds", t.beds).c_str(), shown("defense", t.safety).c_str(), shown("power", t.powerMade).c_str(),
             home ? (settlers::Num(floorf(happy)) + (Falling(i, m) ? " (falling)" : "")).c_str() : "-", m.vendors,
             VendorIncome(m.rating, t.pop, home ? happy : 50.f, supply::LinkedPopulation(i, false),
                          supply::LinkedPopulation(i, true)),
             AttackOf(i).c_str());
    std::string out = b;
    std::string sl = supply::PageLine(i);
    if (!sl.empty())
        out += "\n" + sl;
    return out;
}

std::vector<int> Owned()
{
    std::vector<int> v;
    for (int i = 0; i < (int)settle::All().size(); ++i)
        if (settle::Owned(i))
            v.push_back(i);
    return v;
}

// a button dialog of ours, or the workbench's menu, is up or about to be (the page waits for it)
bool DialogBusy() { return g_dlg.shown || g_dlg.pending || menu::MessageBoxOpen(); }

// the message-box page: the fallback when the HUD page's tiles can't be loaded (ws_page.inc)
// A list's buttons: up to 8 and Close, or 7 with "Next page" (a dialog holds ten). Until 21 Dec the two settlement lists
// (a settler's new home, a supply line's end) stopped at eight, and the last of the twelve were never offered
std::vector<Btn> PageOf(const std::vector<Btn>& all, int offset, std::function<void(int)> next)
{
    std::vector<Btn> bs;
    const int n = (int)all.size(), per = n <= 8 ? 8 : 7;
    if (offset >= n)
        offset = 0;
    for (int k = offset; k < n && k < offset + per; ++k)
        bs.push_back(all[k]);
    if (n > per)
        bs.push_back({offset + per < n ? "Next page" : "First page", [next, offset, per, n]() { next(offset + per < n ? offset + per : 0); }});
    bs.push_back({"Close", nullptr});
    return bs;
}

void ShowPage(int offset = 0);
void ShowDetails(int i, int offset)
{
    Ask("details", Details(i), {{"Back", [offset]() { ShowPage(offset); }}, {"Close", nullptr}});
}

void ShowPage(int offset)
{
    std::vector<int> own = Owned();
    std::string text = "Your settlements";
    if (own.empty())
        text += "\nNone yet: claim one at its workbench.";
    for (int i : own)
        text += "\n" + Line(i);
    std::vector<Btn> bs;
    const int per = 7;
    for (int k = offset; k < (int)own.size() && k < offset + per; ++k)
    {
        int i = own[k];
        bs.push_back({settle::Get(i)->name, [i, offset]() { ShowDetails(i, offset); }});
    }
    if (offset + per < (int)own.size())
        bs.push_back({"Next page", [offset]() { ShowPage(offset + 7); }});
    bs.push_back({"Close", nullptr});
    Ask("page", text, bs);
}

// ---------------------------------------------------------------------------------------------------
// The settler's dialog

std::string JobOf(const settlers::Settler& s)
{
    if (const Vendor* v = VendorOf(s.ref))
        return std::string("runs the ") + kTypes[v->type].name + " (level " + std::to_string(v->level + 1) + ")";
    if (supply::IsProvisioner(s.ref))
        return "provisioner";
    if (s.work.empty())
        return "no work";
    void* w = LookupForm(s.work[0]);
    const settlers::Rating* r = w ? settlers::RateOf(w) : nullptr;
    if (r && r->food > 0)
        return "farms " + std::to_string(s.work.size()) + " crops";
    if (r && r->safety > 0)
        return "guards";
    return "works";
}

void ShowStores(UInt32 settler)
{
    void* a = LookupForm(settler);
    if (!a)
        return;
    std::vector<std::pair<float, UInt32>> cands;
    build::ForEachPlaced([&](void* f) {
        if (!StoreOf(f))
            return;
        float d = settlers::Dist(a, f);
        if (d < kStoreReach)
            cands.push_back({d, FormID(f)});
    });
    std::sort(cands.begin(), cands.end());
    std::vector<Btn> bs;
    for (size_t k = 0; k < cands.size() && bs.size() < 8; ++k)
    {
        UInt32 id = cands[k].second;
        const Store* st = StoreOf(LookupForm(id));
        UInt32 w = settlers::WorkerOf(id);
        std::string label = std::string(kTypes[st->type].name) + " " + std::to_string(st->level + 1) +
                            (w == settler ? " (this one's)" : w ? " (taken)" : "");
        bs.push_back({label, [settler, id]() {
                          settlers::Settler* s = settlers::Find(settler);
                          void* p = LookupForm(id);
                          std::string why;
                          if (s && p && settlers::Assign(*s, p, &why))
                              Sync();
                          else
                              settlers::Msg("Can't work there%s.", why.empty() ? "" : (": " + why).c_str());
                      }});
    }
    bs.push_back({"Close", nullptr});
    Ask("stores", cands.empty() ? "No store nearby. Build one (Stores in the workbench menu)." : "Work at which store?",
        bs);
}

UInt32 g_talkThrough = 0;  // the settler whose next activation is the game's own (the Talk button)

void ShowSettler(UInt32 settler)
{
    settlers::Settler* s = settlers::Find(settler);
    if (!s)
        return;
    std::vector<Btn> bs;
    const Vendor* v = VendorOf(settler);
    if (v && ShopOpen(*v))
        bs.push_back({"Trade", [settler]() {
                          if (void* a = LookupForm(settler))
                              OpenBarter(a);
                      }});
    ask::SettlerButtons(settler, v && ShopOpen(*v), bs);
    // the settler's own lines (greeting_esp.py's GREETING and the vanilla voice): the game's activation, which our hook
    // lets through once (review B9, 20 Dec: E always opened this dialog, so the 103 greetings were never heard)
    bs.push_back({"Talk", [settler]() {
                      if (void* a = LookupForm(settler))
                      {
                          g_talkThrough = settler;
                          RunCmd(a, "Activate %08X", FormID(Player()));
                      }
                  }});
    bs.push_back({"Work at a store", [settler]() { ShowStores(settler); }});
    supply::SettlerButtons(settler, bs);
    bs.push_back({"Settlements", []() { page::Open(); }});
    bs.push_back({"Close", nullptr});
    Ask("settler", "Settler: " + JobOf(*s) + (v && !ShopOpen(*v) ? ". It opens at 7:00." : ""), bs);
}

bool g_hooked = false;
DWORD g_lastActivate = 0;

// TESObjectREFR::Activate for the player (ws_menu.inc's hook): our settlers get their dialog
bool PieceUsed(void* ref);  // ws_use.inc: a crop picked, a bell rung, a jukebox switched
bool CaravanUsed(void* ref);  // ws_caravan.inc: its merchant
bool OnActivate(void* ref)
{
    if (command::Talking())  // E gives the command (ws_command.inc Frame); it opens and uses nothing
        return true;
    if (ref && FormType(ref) == kFormType_Reference && PieceUsed(ref))
        return true;
    if (ref && FormType(ref) == kFormType_Character && CaravanUsed(ref))
        return true;
    // a settlement bed a settler owns, used by the player: the player's from now on (owner the player's base, so the
    // bed passes leave it, as a bed owned outside the settlement), and that settler takes another free bed. The game's
    // own activation follows (sleep): an owned bed refused it ("You cannot sleep in an owned bed", 0x005095b0), and
    // settlers took every free bed within 5 s (review B10, 20 Dec)
    if (ref && FormType(ref) == kFormType_Reference && !g_hold.active)
        if (const settlers::Rating* r = settlers::RateOf(ref))
            if (r->bed)
                if (void* o = settlers::OwnerOf(ref))
                    for (settlers::Settler& st : settlers::g_settlers)
                        if (o == LookupForm(st.base) && st.bed == FormID(ref))
                        {
                            void* pb = BaseForm(Player());
                            settlers::SetOwner(ref, pb);
                            st.bed = 0, st.aiTarget = 0;
                            settlers::AssignBeds();
                            settlers::Msg("This bed is yours now.");
                            Log("trade: bed %08X taken from %08X by the player", FormID(ref), st.ref);
                            return false;
                        }
    if (!ref || FormType(ref) != kFormType_Character)
        return false;
    settlers::Settler* s = settlers::Find(FormID(ref));
    if (!s || settlers::IsDead(ref) || g_hold.active)
        return false;
    if (g_talkThrough == FormID(ref))  // the Talk button: this one goes to the game (the conversation)
    {
        g_talkThrough = 0;
        Log("trade: %08X: talk (the game's activation)", FormID(ref));
        return false;
    }
    g_lastActivate = GetTickCount();
    ShowSettler(s->ref);
    return true;
}

// ---------------------------------------------------------------------------------------------------
// The save's section "trade"

void Write()
{
    auto f = savefile::Begin("trade");
    f.Put("@state %d %d %d\n", g_seenDay, g_incomeDays, g_paidTotal);
    f.Put("@restock %d %d %d %d %d %d\n", g_lastReset[0], g_lastReset[1], g_lastReset[2], g_lastReset[3],
            g_lastReset[4], g_lastReset[5]);
    for (const Vendor& v : g_vendors)
        f.Put("%08X %08X %08X %d %d %g %08X %d\n", v.settler, v.store, v.cont, v.type, v.level, v.income,
                v.oldServices, v.stockDay);
}

void Read()
{
    g_loaded.clear();
    g_haveRecord = false;
    for (int& r : g_lastReset)
        r = -1;
    auto f = savefile::Get("trade");
    if (!f)
        return;
    char line[256];
    while (f.Line(line, sizeof line))
    {
        int a, b, c;
        if (sscanf(line, "@state %d %d %d", &a, &b, &c) == 3)
        {
            g_seenDay = a, g_incomeDays = b, g_paidTotal = c;
            continue;
        }
        int r[6];
        if (sscanf(line, "@restock %d %d %d %d %d %d", &r[0], &r[1], &r[2], &r[3], &r[4], &r[5]) == 6)
        {
            for (int t = 0; t < 6; ++t)
                g_lastReset[t] = r[t];
            continue;
        }
        Vendor v;
        unsigned s, st, co, os;
        if (sscanf(line, "%x %x %x %d %d %f %x %d", &s, &st, &co, &v.type, &v.level, &v.income, &os, &v.stockDay) == 8 &&
            v.type >= 0 && v.type <= 5)
        {
            v.settler = s, v.store = st, v.cont = co, v.oldServices = os;
            g_loaded.push_back(v);
        }
    }
    g_haveRecord = true;
}

// ---------------------------------------------------------------------------------------------------
// 52a: GetSelf in a stocked item's script (trade_test's crash, round 53)
//
// When a container's 3D attaches (0x00565730), 0x004d1960 runs the script of each scripted item in it on a temporary
// TESObjectREFR of its own (new, SetTemporary 0x00484490, no base; deleted after). An OnAdd block that asks GetSelf
// (0x005ce3e0) there reads that ref's base's form type (0x00401170, called at 0x005ce411) and faults on the null base.
// YUP's RechargerWeaponMFCellAddSCRIPT (the Recharger pistol and rifle, in the general and weapons stock) does so; our
// AddItem stocking leaves their OnAdd waiting for the container's 3D. GetSelf must give 0 for such a ref, not its id:
// TESForm's constructor (0x00483370) gives it the next free FF id and SetTemporary hands that id back (0x00483c70) but
// leaves it on the ref, so the id would name the next form placed. Two calls in GetSelf come here instead:
// - its base (0x007af430, called at 0x005ce40a): none for a temporary ref (form flag 0x4000, SetTemporary's); a ref
//   PlaceAtMe makes can't have the flag (TESWorldSpace::AddPersistentReference 0x00587ff0 refuses such refs, and ours
//   go in), so only the engine's own temporaries are affected;
// - its base's form type (0x00401170, at 0x005ce411): for no base an inventory item's type (MISC), so GetSelf takes
//   its own branch for an item that isn't persistent (0x00481f30 yes) and returns 0 without reading the ref's id.
// The script's own `!= 0` check then stops. Both calls are checked byte for byte first; neither is changed unless both
// are the game's, except (52c) that the type call may also be NVAC's inlined form of it: NVAC 7.5's Load writes
// `0F B6 41 04 90` (movzx eax, byte [ecx+4]; nop) over 944 calls to 0x00401170, this one included. That reads the same
// byte from the same register: at 0x005ce40f GetSelf does mov ecx, eax (the base) in both forms, and 0x00401170 itself
// is movzx eax, byte [ecx+4] in a frame. NVAC writes once, in its Load (its patcher only checks the site's E8 opcode,
// keeps no copy and never reads the site again), and our install runs at PostLoad, after every plugin's Load, so our E8
// call over its read stays. The code after the site was compiled for a call, so it expects ecx and edx clobbered.
namespace getself
{
const UInt32 kBaseCallAt = 0x005CE40A;  // call 0x007af430 (the ref's base, +0x20), in GetSelf
const UInt32 kBaseFn = 0x007AF430;
const UInt32 kTypeCallAt = 0x005CE411;  // call 0x00401170 (TESForm form type) on the ref's base, in GetSelf
const UInt32 kTypeFn = 0x00401170;
const UInt32 kItemType = 0x1F;          // MISC: an inventory item type (0x00481f30), so GetSelf's result is 0
const UInt32 kFlagTemporary = 0x4000;   // SetTemporary's form flag (0x00484490)
int g_state = 0;  // 0 not tried, 1 installed, 2 the calls aren't the game's: left alone, 3 installed over NVAC's read
volatile LONG g_hits = 0;               // temporary or baseless refs seen

void* __fastcall SelfBase(void* ref)
{
    if (*(UInt32*)((char*)ref + 0x08) & kFlagTemporary)
        return nullptr;
    return *(void**)((char*)ref + 0x20);
}

UInt32 __fastcall BaseType(void* base)
{
    if (base)
        return *((UInt8*)base + 4);
    LONG n = InterlockedIncrement(&g_hits);
    if (n <= 3 || (n & (n - 1)) == 0)
        Log("trade: GetSelf on a temporary ref or one without a base (an item's script in a container), %ld so far: 0",
            n);
    return kItemType;
}

// 52c: NVAC's inlined form of the type call (movzx eax, byte [ecx+4]; nop)
bool IsNvacTypeRead(UInt32 at)
{
    static const unsigned char k[5] = {0x0F, 0xB6, 0x41, 0x04, 0x90};
    return memcmp((const void*)at, k, 5) == 0;
}

void Install()
{
    if (g_state)
        return;
    static const char* const what = "a trader whose stock has an item with a script can crash the game";
    const bool nvac = IsNvacTypeRead(kTypeCallAt);  // 52c
    if (!patches::Calls(kBaseCallAt, kBaseFn) || !(patches::Calls(kTypeCallAt, kTypeFn) || nvac))
    {
        g_state = 2;
        patches::Done(patches::Calls(kBaseCallAt, kBaseFn) ? kTypeCallAt : kBaseCallAt, what, patches::kChanged);
        return;
    }
    if (nvac)  // 52c: a call again where NVAC inlined the read. First: it does no harm alone, the other one would
    {
        UInt8 put[5] = {0xE8};
        *(DWORD*)(put + 1) = (DWORD)&BaseType - (kTypeCallAt + 5);
        if (!patches::Done(kTypeCallAt, what, patches::Write(kTypeCallAt, put, 5) ? nullptr : patches::kNoWrite))
            return;
    }
    else if (!patches::Own(kTypeCallAt, kTypeFn, (void*)&BaseType, what))
        return;
    if (!patches::Own(kBaseCallAt, kBaseFn, (void*)&SelfBase, what))
        return;
    g_state = nvac ? 3 : 1;
    Log("trade: GetSelf guard installed (a temporary ref, or one without a base, gives GetSelf 0)%s",
        nvac ? ", the type call over NVAC's inlined read (0F B6 41 04 90)" : ", over the game's calls");
}

// 52c, tests: both sites still call ours
bool Intact() { return patches::Calls(kBaseCallAt, (UInt32)&SelfBase) && patches::Calls(kTypeCallAt, (UInt32)&BaseType); }
}  // namespace getself

// ---------------------------------------------------------------------------------------------------
// Tick, messages

void Tick()
{
    if (!g_hooked)
    {
        g_hooked = true;
        menu::g_activateHook = OnActivate;
        build::AddRemadeHook([](UInt32 was, UInt32 made) {  // a broken stall repaired: the same shop, box and stock
            for (Vendor& v : g_vendors)
                if (v.store == was)
                    v.store = made;
        });
    }
    if (g_afterLoad && !settlers::g_rebuild)
    {
        g_afterLoad = false;
        g_vendors = g_loaded;
        g_loaded.clear();
        for (Vendor& v : g_vendors)
            Apply(v);
        Log("trade: after load %u vendors", (unsigned)g_vendors.size());
        if (!g_haveRecord)
            g_seenDay = -1;
    }
    const bool settling = settle::LoadSettling();  // 51j: vendor boxes placed and deleted by both of these
    if (!settling)
        DayWatch();
    DialogTick();
    // F7 and the settlements page's keys: ws_page.inc
    DWORD now = GetTickCount();
    static DWORD last = 0;
    if (now - last < 1000)
        return;
    last = now;
    if (!settling)
        Sync();
}

void OnMsg(NVSEMessage* msg)
{
    if (!msg)
        return;
    switch (msg->type)
    {
    case kMessage_PostLoad:
        getself::Install();  // 52a
        break;
    case kMessage_SaveGame:
        Write();
        break;
    case kMessage_PreLoadGame:
        g_dlg = Dialog(), g_talkThrough = 0;  // a dialog waiting to show is about the old game's refs
        g_vendors.clear();
        g_seenDay = -1;
        Read();
        break;
    case kMessage_PostLoadGame:
        g_afterLoad = true;
        break;
    case kMessage_ExitToMainMenu:
    case kMessage_NewGame:
        g_vendors.clear(), g_loaded.clear();
        g_seenDay = -1, g_incomeDays = g_lastIncome = g_paidTotal = 0;
        for (int& r : g_lastReset)
            r = -1;
        g_dlg = Dialog();
        break;
    }
}

#ifdef NVWS_TESTBUS
void Report(const Vendor& v)
{
    void* a = LookupForm(v.settler);
    void* c = v.cont ? LookupForm(v.cont) : nullptr;
    void* mc = a ? MerchantContainer(a) : nullptr;
    modlab::Out("ws_trade_vendor: %08X store %08X type %d level %d income %g cont %08X extra %08X services %X caps %d "
                "stockday %d",
                v.settler, v.store, v.type, v.level, v.income, v.cont, mc ? FormID(mc) : 0,
                a && BaseForm(a) ? Services(BaseForm(a)) : 0, c ? build::ItemCount(c, kCaps) : -1, v.stockDay);
}

void ListDialog()
{
    std::string t = g_dlg.text;
    std::replace(t.begin(), t.end(), '\n', '|');
    modlab::Out("ws_trade_dialog: %s shown %d pending %d open %d [%s]", g_dlg.name.c_str(), (int)g_dlg.shown,
                (int)g_dlg.pending, (int)menu::MessageBoxOpen(), t.c_str());
    for (size_t i = 0; i < g_dlg.buttons.size(); ++i)
        modlab::Out("ws_trade_button: %u %s", (unsigned)i, g_dlg.buttons[i].label.c_str());
    modlab::Value("ws_trade_shown", g_dlg.shown && menu::MessageBoxOpen() ? 1.f : 0.f);
    modlab::Value("ws_trade_buttons", (float)g_dlg.buttons.size());
}

int Verb(const std::vector<std::string>& t, const std::string& line, void* a, DWORD now)
{
    (void)line, (void)a, (void)now;
    const std::string& c = t[0];
    if (c.rfind("ws_trade", 0) != 0)
        return 0;
    if (c == "ws_trade_vendors")  // every vendor, and the income state
    {
        Sync();
        for (const Vendor& v : g_vendors)
            Report(v);
        modlab::Out("ws_trade_vendors: %u, rating %g, income days %d, last %d caps (pop %d, prod %.3f, linked %.1f), paid "
                    "%d, seen day %d",
                    (unsigned)g_vendors.size(), Rating(), g_incomeDays, g_lastIncome, g_lastPop, g_lastProd, g_lastLinked,
                    g_paidTotal, g_seenDay);
        modlab::Value("ws_trade_count", (float)g_vendors.size());
        modlab::Value("ws_trade_rating", Rating());
        modlab::Value("ws_trade_incomedays", (float)g_incomeDays);
        modlab::Value("ws_trade_lastincome", (float)g_lastIncome);
        modlab::Value("ws_trade_lastpop", (float)g_lastPop);
        modlab::Value("ws_trade_paid", (float)g_paidTotal);
        // the caps in a settlement's crate: Wolfhorn's, or ws_trade_vendors SITE's (review15 M2: trade_test reads Wolfhorn's)
        const int bsite = t.size() >= 2 ? SiteArg(t[1]) : settlers::WolfSite();
        void* bench = bsite >= 0 ? build::BenchRef(bsite, false) : nullptr;
        modlab::Value("ws_trade_benchcaps", bench ? (float)build::ItemCount(bench, kCaps) : -1.f);
        return 1;
    }
    if (c == "ws_trade_listed" && t.size() >= 2)  // 52b, tests: ws_trade_listed SETTLER|last: its vendor box's entries
    {                                             // on its cells' scripted-ref lists ("last": the box named last time)
        static void* s_box = nullptr;   // compared by address only: after an unmake the box may be freed (an address
        static void* s_cells[2] = {};   // reused by a new listed ref within the test's seconds would count: unlikely)
        static int s_nc = 0;
        static UInt32 s_id = 0;
        const bool last = t[1] == "last";
        if (!last)
        {
            Vendor* v = VendorOf((UInt32)strtoul(t[1].c_str(), nullptr, 16));
            s_box = v && v->cont ? LookupForm(v->cont) : nullptr;
            s_id = s_box ? FormID(s_box) : 0;
            s_nc = s_box ? ScriptedListCells(s_box, s_cells) : 0;
        }
        int n = 0, scripted = 0, has = -1;
        for (int i = 0; i < s_nc; ++i)
            n += ScriptedEntries(s_cells[i], s_box);
        if (!last && s_box)
        {
            for (const StockLine& l : Stock(s_box))
                if (void* f = LookupForm(l.id))
                    scripted += ((void*(__cdecl*)(void*))0x004826D0)(f) != nullptr;  // the item has a script
            has = ((bool(__thiscall*)(void*))0x005656D0)(s_box) ? 1 : 0;           // HasScript
        }
        modlab::Out("ws_trade_listed: %08X %d entries on %d cells, %d scripted stock lines, HasScript %d", s_id, n, s_nc,
                    scripted, has);
        modlab::Value("ws_trade_listed", s_nc ? (float)n : -1.f);
        modlab::Value("ws_trade_listed_scripted", (float)scripted);
        return 1;
    }
    if (c == "ws_trade_getself")  // 52a: the GetSelf guard's state and the null bases it has seen
    {
        const bool intact = getself::Intact();  // 52c
        modlab::Out("ws_trade_getself: state %d hits %ld intact %d", getself::g_state, (long)getself::g_hits,
                    intact ? 1 : 0);
        modlab::Value("ws_trade_getself_state", (float)getself::g_state);
        modlab::Value("ws_trade_getself_intact", intact ? 1.f : 0.f);
        modlab::Value("ws_trade_getself_hits", (float)getself::g_hits);
        return 1;
    }
    if (c == "ws_trade_who" && t.size() >= 2)  // ws_trade_who SETTLER: vendor or not, its extra and services
    {
        Sync();
        void* r = ResolveRefToken(t[1]);
        UInt32 id = r ? FormID(r) : 0;
        Vendor* v = VendorOf(id);
        void* mc = r ? MerchantContainer(r) : nullptr;
        void* mcBase = mc ? BaseForm(mc) : nullptr;
        if (v)
            Report(*v);
        else
            modlab::Out("ws_trade_who: %08X is not a vendor (extra %08X, services %X)", id, mc ? FormID(mc) : 0,
                        r && BaseForm(r) ? Services(BaseForm(r)) : 0);
        modlab::Value("ws_trade_isvendor", v ? 1.f : 0.f);
        modlab::Value("ws_trade_type", v ? (float)v->type : -1.f);
        modlab::Value("ws_trade_level", v ? (float)v->level : -1.f);
        modlab::Value("ws_trade_extra", mc ? 1.f : 0.f);
        modlab::Value("ws_trade_extraok", v && mc && FormID(mc) == v->cont ? 1.f : 0.f);
        modlab::Value("ws_trade_contbase", mcBase ? (float)(FormID(mcBase) & 0xFFFFFF) : 0.f);
        modlab::Value("ws_trade_services", r && BaseForm(r) ? (float)Services(BaseForm(r)) : -1.f);
        modlab::Value("ws_trade_contcaps", mc ? (float)build::ItemCount(mc, kCaps) : -1.f);
        const vm::CapsRange cr = v ? vm::F4VendorCaps(v->type, v->level) : vm::CapsRange{0, 0};
        modlab::Value("ws_trade_capsmin", (float)cr.min);  // F4's range for its type and level
        modlab::Value("ws_trade_capsmax", (float)cr.max);
        modlab::Value("ws_trade_cont", v ? (float)(v->cont & 0xFFFFFF) : 0.f);
        modlab::Value("ws_trade_stockday", v ? (float)v->stockDay : -1.f);
        return 1;
    }
    if (c == "ws_trade_activate" && t.size() >= 2)  // the game's activation of REF by the player (through the hook)
    {
        void* r = ResolveRefToken(t[1]);
        bool ok = r && menu::ActivateAsPlayer(r);
        modlab::Out("ws_trade_activate: %d", (int)ok);
        return 1;
    }
    if (c == "ws_trade_dialog")
    {
        ListDialog();
        return 1;
    }
    if (c == "ws_trade_press" && t.size() >= 2)  // press button N of our open dialog, as the message menu does
    {
        int idx = atoi(t[1].c_str());
        char* im = *(char**)0x011d8a80;
        bool ok = g_dlg.shown && menu::MessageBoxOpen();
        if (ok)
        {
            if (im)
                *(UInt8*)(im + 0xE4) = (UInt8)idx;
            OnButton();
            RunCmd(nullptr, "CloseActiveMenu");
        }
        modlab::Out("ws_trade_press %d: %s", idx, ok ? "pressed" : "no dialog of ours open");
        modlab::Value("ws_trade_pressed", ok ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_trade_page")  // the settlements page, as F7 opens it (ws_page.inc, over the HUD)
    {
        modlab::Out("ws_trade_page: %d", page::Open() ? 1 : 0);
        return 1;
    }
    if (c == "ws_trade_line" && t.size() >= 2)  // the page's line for settlement N (or id), and its numbers
    {
        int i = isdigit((unsigned char)t[1][0]) ? atoi(t[1].c_str()) : settle::Find(t[1]);
        Sums s = SumsOf(i);
        modlab::Out("ws_trade_line: %s", Line(i).c_str());
        std::string d = Details(i);
        std::replace(d.begin(), d.end(), '\n', ' ');
        modlab::Out("ws_trade_details: %s", d.c_str());
        modlab::Value("ws_trade_pop", (float)s.t.pop);
        modlab::Value("ws_trade_food", s.t.food);
        modlab::Value("ws_trade_water", s.t.water);
        modlab::Value("ws_trade_beds", s.t.beds);
        modlab::Value("ws_trade_safety", s.t.safety);
        modlab::Value("ws_trade_vendorsat", (float)s.vendors);
        modlab::Value("ws_trade_index", (float)i);
        return 1;
    }
    if (c == "ws_trade_barter")  // is the barter menu open, and with whom
    {
        bool open = MenuOpen(kBarterMenu);
        modlab::Out("ws_trade_barter: open %d", (int)open);
        modlab::Value("ws_trade_barteropen", open ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_trade_close")  // close the open menu (barter)
    {
        RunCmd(nullptr, "CloseAllMenus");
        modlab::Out("ws_trade_close");
        return 1;
    }
    if (c == "ws_trade_income" && t.size() >= 6)  // ws_trade_income RATING POP HAPPY LINKEDRAW LINKEDW: the formula alone
    {
        int r = VendorIncome((float)atof(t[1].c_str()), atoi(t[2].c_str()), (float)atof(t[3].c_str()),
                             (float)atof(t[4].c_str()), (float)atof(t[5].c_str()));
        modlab::Out("ws_trade_income: %d", r);
        modlab::Value("ws_trade_income", (float)r);
        return 1;
    }
    if (c == "ws_trade_steal" && t.size() >= 2)  // ws_trade_steal DAMAGE [SITE]: the theft rule on a crate's caps (Wolfhorn's)
    {
        const int site = t.size() >= 3 ? SiteArg(t[2]) : settlers::WolfSite();
        void* bench = site >= 0 ? build::BenchRef(site, false) : nullptr;
        int before = bench ? build::ItemCount(bench, kCaps) : -1;
        int n = site >= 0 ? StealCaps(site, (float)atof(t[1].c_str())) : 0;
        modlab::Out("ws_trade_steal: %d of %d caps", n, before);
        modlab::Value("ws_trade_stolen", (float)n);
        modlab::Value("ws_trade_stealbefore", (float)before);
        return 1;
    }
    if (c == "ws_trade_stock" && t.size() >= 2)  // ws_trade_stock SETTLER: its container's item lines (form, type, count)
    {
        Vendor* v = VendorOf((UInt32)strtoul(t[1].c_str(), nullptr, 16));
        void* cont = v && v->cont ? LookupForm(v->cont) : nullptr;
        std::vector<StockLine> st = Stock(cont);
        int items = 0;
        for (const StockLine& x : st)
        {
            items += x.count;
            modlab::Out("ws_trade_item: %08X type %02X x%d", x.id, x.type, x.count);
        }
        modlab::Out("ws_trade_stock: %s, %u lines, %d items", cont ? "container" : "no vendor container", (unsigned)st.size(),
                    items);
        modlab::Value("ws_trade_stocklines", (float)st.size());
        modlab::Value("ws_trade_stockitems", (float)items);
        return 1;
    }
    if (c == "ws_trade_drain" && t.size() >= 2)  // ws_trade_drain SETTLER: its container emptied (a restock fills it)
    {
        UInt32 id = (UInt32)strtoul(t[1].c_str(), nullptr, 16);
        Vendor* v = VendorOf(id);
        void* cont = v && v->cont ? LookupForm(v->cont) : nullptr;
        if (cont)
            RunCmd(cont, "RemoveAllItems");
        modlab::Out("ws_trade_drain: %s", cont ? "emptied" : "no vendor container");
        modlab::Value("ws_trade_drained", cont ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_trade_fill" && t.size() >= 2)  // tests: ws_trade_fill SETTLER: its stock rolled now (F4's reset; the timer)
    {
        Vendor* v = VendorOf((UInt32)strtoul(t[1].c_str(), nullptr, 16));
        if (v)
        {
            Restock(*v);
            g_lastReset[v->type] = Today();
        }
        modlab::Out("ws_trade_fill: %s", v ? "filled" : "not a vendor");
        modlab::Value("ws_trade_filled", v ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_trade_restockstate")  // each vendor type's last reset day, the restocks done, today
    {
        modlab::Out("ws_trade_restockstate: today %d, last %d %d %d %d %d %d, restocks %d", Today(), g_lastReset[0],
                    g_lastReset[1], g_lastReset[2], g_lastReset[3], g_lastReset[4], g_lastReset[5], g_restocks);
        modlab::Value("ws_trade_today", (float)Today());
        modlab::Value("ws_trade_dow", (float)(Today() % 7));  // New Vegas's merchant reset days: 0 and 3
        modlab::Value("ws_trade_restocks", (float)g_restocks);
        for (int k = 0; k < 6; ++k)
        {
            char n[32];
            snprintf(n, sizeof n, "ws_trade_lastreset%d", k);
            modlab::Value(n, (float)g_lastReset[k]);
        }
        return 1;
    }
    if (c == "ws_trade_clear")  // tests: every vendor undone
    {
        while (!g_vendors.empty())
            Unmake(0);
        g_incomeDays = g_lastIncome = g_paidTotal = 0;
        g_restocks = 0;
        for (int& r : g_lastReset)
            r = -1;
        modlab::Out("ws_trade_clear");
        return 1;
    }
    return 0;
}

bool Value(void* a, const std::string& prop, float& v)
{
    (void)a;
    if (prop == "ws_trade_count")
        v = (float)g_vendors.size();
    else
        return false;
    return true;
}
#endif
}  // namespace trade
