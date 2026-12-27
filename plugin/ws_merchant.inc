// ws_merchant.inc: a named merchant with special goods (24 Dec, the code review's row 20). Included after ws_supply.inc and
// ws_daily.inc: the linked population, Arrival.
//
// Fallout 4: a store of the top level (vendorLevel 2) in a settlement of the player's sets its kind's topVendorFlag while
// settlers and linked settlers together reach minPopulationForTopVendor (UpdateVendorFlags, wp 1484-1510; WorkshopVendorTypes
// of QUST 0002058E: general 10, armor 10, weapons 30, bar 20, clinic 20, clothing 40). With the flag up, that kind's own
// merchant can be met on the road and sent to a settlement, and behind a counter of that kind sells from a container of its
// own besides the store's (specialVendorType, specialVendorContainerBase, SetVendorData, wp 957-968).
// APPROX(special-merchant): New Vegas has no such meetings on its roads: the merchant walks into the settlement, one chance in
// three a day, by day, with the player there. The goods are New Vegas's top lists (kSpecial); the names are ours. One of each
// kind in a playthrough, as in Fallout 4: a dead one doesn't come back.
// <save>.nvws ("merchants"): kind, settler.
namespace merchant
{
const int kNeed[6] = {10, 10, 30, 20, 20, 40};
const char* const kName[6] = {"Sparrow Marsh", "Ash Pell", "Hask the Gunsmith", "Fitz", "Doc Verity",
                              "Calloway"};  // for a man, a woman or a ghoul: the newcomer's base is any
const char* const kTrade[6] = {"general", "armor", "weapons", "drinks", "medicine", "clothing"};
const trade::Roll kSpecial[6][5] = {
    {{0x00177DAF, 3}, {0x00173F88, 1}, {0x00174B41, 4}},                                      // repair kits and parts, reloading
    {{0x00167121, 3}},                                                                        // VendorArmorTier5
    {{0x0011FBC7, 3}, {0x0014E765, 1}, {0x0017B5F3, 2}, {0x0017B5FB, 1}, {0x0014E763, 4}},    // guns, energy, ammo, mods
    {{0x0011702E, 1}, {0x001298B1, 1}},                                                       // the Wrangler's and the Tops' bars
    {{0x001607B2, 3}, {0x0017398B, 3}},                                                       // super stimpaks, doctor's bags
    {{0x0017B7E3, 1}, {0x0017B7E2, 1}, {0x0017B7E1, 1}, {0x001547AB, 3}},                     // gamblers', rangers', Freeside's
};
UInt32 g_who[6] = {};
int g_day = -1;           // the day the die was cast last
#ifdef NVWS_TESTBUS
float g_forceRoll = 2.f;  // the die: < 0 random. Test builds: none comes unasked
#else
float g_forceRoll = -1.f;
#endif
int g_rolls = 0;  // tests: the last goods' rolls

int KindOf(UInt32 settler)
{
    for (int k = 0; k < 6; ++k)
        if (settler && g_who[k] == settler)
            if (const settlers::Settler* s = settlers::Find(settler); s && s->name == kName[k])  // an id can be used again
                return k;
    return -1;
}
// after a store's own stock (trade::NewContainer, Restock)
void Goods(void* c, UInt32 settler, int type)
{
    if (KindOf(settler) != type)
        return;
    int& rolls = g_rolls = 0;
    for (const trade::Roll& r : kSpecial[type])
        for (int k = 0; k < r.n && r.list; ++k, ++rolls)
            RunCmd(c, "AddItem %08X 1 1", r.list);
    Log("merchant: %08X's own goods into %08X: %d rolls", settler, FormID(c), rolls);
}
// has settlement i, whose people are counted now (wsdaily::At), what draws that kind's merchant
bool Draws(int i, int type)
{
    if (settlers::g_tot.pop + (int)supply::LinkedPopulation(i, false) < kNeed[type])
        return false;
    bool top = false;
    build::ForEachPlaced([&](void* f) {
        const trade::Store* s = top ? nullptr : trade::StoreOf(f);
        top = top || (s && s->type == type && s->level >= 2 && settlers::SiteOfRef(f) == i);
    });
    return top;
}
void Tick()
{
    if (!trade::g_goodsHook)
        trade::g_goodsHook = Goods;
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    if (now - last < 5000)
        return;
    last = now;
    void* p = Player();
    if (!p || !ParentCell(p) || settle::LoadSettling())
        return;
    const int here = settle::At(RefPos(p)), day = (int)settlers::DaysPassed();
    const float h = settlers::GameHour();
    if (here < 0 || !settle::Owned(here) || h < 8.f || h >= 18.f || day == g_day)
        return;
    wsdaily::At at(here);
    settlers::Recalculate();
    if (settlers::g_tot.pop < 1)
        return;
    for (int k = 0; k < 6; ++k)
    {
        if (g_who[k] || !Draws(here, k))
            continue;
        g_day = day;
        const float roll = g_forceRoll >= 0.f ? g_forceRoll : settlers::Rand01();
        Log("merchant: %s draws a %s merchant: roll %.2f under 0.33?", wsdaily::NameOf(here), kTrade[k], roll);
        if (roll >= 1.f / 3.f)
            return;  // one die a day
        settlers::g_nextName = kName[k];
        const UInt32 ref = wsdaily::Arrival(here);
        settlers::g_nextName.clear();
        if (!ref)
            return;
        g_who[k] = ref;
        build::Msg("%s deals in %s, the best there is. Give them a %s.", kName[k], kTrade[k], trade::kTypes[k].name);
        return;
    }
}
void Write()
{
    if (std::none_of(g_who, g_who + 6, [](UInt32 r) { return r != 0; }))
        return;
    auto f = savefile::Begin("merchants");
    f.Put("NVWorkshop merchants 1\n");
    for (int k = 0; k < 6; ++k)
        if (g_who[k])
            f.Put("%d %08X\n", k, g_who[k]);
}
void Read()
{
    std::fill(g_who, g_who + 6, 0u);
    g_day = -1;
    auto f = savefile::Get("merchants");
    char line[96];
    int k;
    unsigned ref;
    while (f.Line(line, sizeof line))
        if (sscanf(line, "%d %8x", &k, &ref) == 2 && k >= 0 && k < 6)
            g_who[k] = ref;
}
void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_SaveGame)
        Write();
    else if (msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu)
        Read();
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t)  // ws_merchant [roll X|forget]: the die fixed (-1 random), none has come; who has
{
    if (t[0] != "ws_merchant")
        return 0;
    if (t.size() >= 3 && t[1] == "roll")
        g_forceRoll = (float)atof(t[2].c_str()), g_day = -1;
    if (t.size() >= 2 && t[1] == "forget")
        std::fill(g_who, g_who + 6, 0u), g_day = -1;
    modlab::Out("ws_merchant: %08X %08X %08X %08X %08X %08X day %d", g_who[0], g_who[1], g_who[2], g_who[3], g_who[4], g_who[5], g_day);
    modlab::Value("ws_merchant_rolls", (float)g_rolls);
    for (int k = 0; k < 6; ++k)
        if (const settlers::Settler* s = g_who[k] ? settlers::Find(g_who[k]) : nullptr)
            modlab::Out("ws_merchant_name: %s (kind %d)", s->name.c_str(), KindOf(s->ref));
    void* p = Player();
    const int here = p ? settle::At(RefPos(p)) : -1;
    if (here >= 0)
    {
        wsdaily::At at(here);
        settlers::Recalculate();
        std::string s;
        for (int k = 0; k < 6; ++k)
            s += Draws(here, k) ? '1' : '0';
        modlab::Out("ws_merchant_draws: %s people %d linked %.0f", s.c_str(), settlers::g_tot.pop, supply::LinkedPopulation(here, false));
    }
    return 1;
}
#endif
}  // namespace merchant
