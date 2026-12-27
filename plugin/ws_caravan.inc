// ws_caravan.inc: the caravans a hitching post brings (24 Dec). Included after ws_devices.inc, inside nvworkshop.cpp's
// anonymous namespace. One feature per file: its code, verbs (prefix ws_caravan) and values.
//
// Fallout 4 (Fallout4.esm): coming into an owned settlement (0x33C) whose WorkshopRatingCaravan is at least 1 (the hitching
// post, 000A46FC) and whose population is over 2, the story manager's node 001E07C0 starts one of four quests (000AB32F,
// 001E07A9, 001E07AA, 001E07AB), a trader each, and each again only 72 hours later (RNAM). Its stage 5 brings the trader,
// two guards and a pack brahmin: at the settlement's attack marker with the player within 3000 of the post, else at the
// post. They walk to the post and stay about it (a sandbox of 512).
//
// Here the four are nobody's names, one per kind of goods (devices_esp.py's 0xF7B1..0xF7B7: New Vegas's own Traveling
// Merchants and caravan guards, in a faction of their own), and are gone again for good: made for the visit, deleted
// after it, found again after a load by <save>.nvws ("caravan"), and any the record doesn't name are deleted. New Vegas's own
// caravans are other references and aren't touched.
// - APPROX(caravan-spot): no attack marker: a spot on the settlement's edge as far from the player as the loaded cells
//   allow, on the navmesh (wsattack::SpawnSpot).
// - APPROX(caravan-leave): what ends F4's quests wasn't found. They leave when the player is far away, or after a day once
//   the player isn't close.
// - APPROX(caravan-stock): the goods and caps of a second level store of that kind (ws_trade.inc Fill), new every visit.
// - Shipments (LL_Vendor_Components_Caravan_*: each trader sells some components, 25 of each, steel and wood 50; the stores of
//   a settlement never do): the New Vegas items those components are in our recipes, in that amount. In bulk, not as a note.
//   APPROX(caravan-shipments): the general trader has wood and concrete too, which Fallout 4's town traders sell.
// - Using the merchant opens the trade at once: their lines have no recorded voice.
namespace caravan
{
const UInt32 kPost = 0x0009DF;  // NVWSWorkshopCaravanHitchingPost
const UInt32 kMerchant = 0xF7B1, kGuard = 0xF7B5, kBrahmin = 0xF7B7;
const int kType[4] = {0, 1, 2, 4};  // trade::kTypes: general store, armor, weapons, clinic
const char* const kGoods[4] = {"general goods", "armor", "weapons", "medicine"};
const double kAgain = 72.0, kStay = 24.0;                        // game hours
const float kNearPost = 3000.f, kAway = 7000.f, kClose = 1500.f;
const int kPeople = 3;

struct Bulk
{
    UInt32 item;  // FE......: ours
    int n;
};
const Bulk kBulk[4][5] = {
    {{0x0013B2B1, 24}, {0x00022105, 12}, {0x0002210A, 8}, {0xFE00F000, 50}, {0xFE00F002, 50}},  // circuitry, crystal; oil; screws
    {{0xFE00F001, 50}, {0x0002210C, 25}, {0x00031944, 25}},                                     // fibers; leather; steel
    {{0x0002210A, 16}, {0x00140C2F, 25}, {0x00031944, 12}},                                     // gears, springs; lead; silver
    {{0x00022103, 25}, {0x0013B2B2, 8}},                                                        // glass; rubber (acid: in no recipe)
};

struct Visit
{
    int site = -1, who = 0;     // who: 0..3
    UInt32 post = 0, box = 0;   // the hitching post; the merchant's goods
    double since = 0;           // game hours
    std::vector<UInt32> refs;   // the merchant first
};
Visit g_v;
double g_last[4] = {-1e9, -1e9, -1e9, -1e9};
int g_was = -2;                 // the settlement the player stood in; -2: not looked yet (a load brings nobody)
int g_due = -1;                 // one just come into, waiting for its cells
bool g_sweep = true;
int g_visits = 0, g_ended = 0, g_swept = 0;  // tests

inline UInt32 Own(UInt32 low) { return ModID(0xFE000000u | low); }
double Hours() { return settlers::DaysPassed() * 24.0; }
bool OurBase(void* b)
{
    const UInt32 id = b ? FormID(b) : 0;
    return id >= Own(kMerchant) && id <= Own(kBrahmin);
}
void* Member(UInt32 id)
{
    return StoredRef(id, "caravan", [](void*, void* b) { return OurBase(b); });
}
void* Merchant() { return g_v.refs.empty() ? nullptr : Member(g_v.refs[0]); }

int People(int site)
{
    int n = 0;
    for (const settlers::Settler& s : settlers::g_settlers)
        if (settlers::SiteOf(s) == site)
            if (void* a = LookupForm(s.ref))
                n += !build::IsGone(a) && !settlers::IsDead(a);
    return n;
}

void* PostOf(int site)
{
    void* post = nullptr;
    build::ForEachPlaced([&](void* f) {
        if (!post && !build::IsGone(f) && FormID(BaseForm(f)) == Own(kPost) && settle::At(RefPos(f)) == site &&
            !wsdaily::g_damage.count(FormID(f)))
            post = f;
    });
    return post;
}

void Link(void* a, void* to, bool package)
{
    if (to)
        RunCmd(a, "SetLinkedRef %08X", FormID(to));
    else
        RunCmd(a, "SetLinkedRef");  // JIP's optional ref: none clears the link
    if (package)
        RunCmd(a, "EvaluatePackage");
}

void End(const char* why)
{
    for (UInt32 id : g_v.refs)
        if (void* a = Member(id))
        {
            settlers::Persist(a, false);
            DropRef(a);
        }
    trade::DeleteRef(g_v.box);
    Log("caravan: gone from settlement %d (%s)", g_v.site, why);
    ++g_ended;
    g_v = Visit();
}

void Goods()  // the merchant's box, on the merchant (after a load too)
{
    void* m = Merchant();
    if (!m || settlers::IsDead(m))
        return;
    void* box = StoredRefOf(g_v.box, trade::kVendorBox, "caravan: goods");
    if (!box)
    {
        void* post = LookupForm(g_v.post);
        const float* p = RefPos(post ? post : m);
        box = settlers::PlaceAt(trade::kVendorBox, kFormType_Reference, p[0], p[1], p[2] - trade::kContainerBelow);
        if (!box)
            return;
        settlers::Persist(box, true);
        g_v.box = FormID(box);
        trade::Fill(box, kType[g_v.who], 1);
        for (const Bulk& b : kBulk[g_v.who])
            if (b.item)
                RunCmd(box, "AddItem %08X %d 1", ModID(b.item), b.n);
    }
    if (trade::MerchantContainer(m) != box)
        trade::SetMerchantContainer(m, box);
}

// where they come from: with the player near the post, the settlement's edge, the far side of it from the player
bool From(const settle::Settlement& s, void* post, float out[3])
{
    void* p = Player();
    const float *me = RefPos(p), *at = RefPos(post);
    float best = 0.f;
    if (power::Dist(me, at) < kNearPost)
        for (int k = 0; k < 8; ++k)
        {
            const float a = k * 0.785398f, r = s.r + 500.f;
            float q[3];
            if (!wsattack::SpawnSpot(s, s.cx + cosf(a) * r, s.cy + sinf(a) * r, q))
                continue;
            const float d = power::Dist(q, me);
            if (d > best)
                best = d, out[0] = q[0], out[1] = q[1], out[2] = q[2];
        }
    if (best > 600.f)
        return true;
    out[0] = at[0], out[1] = at[1] + 150.f, out[2] = at[2];
    return GroundAt(p, out[0], out[1], at[2], &out[2]);
}

bool Arrive(int site, bool force = false)
{
    const settle::Settlement* s = settle::Get(site);
    void* post = s && settle::Owned(site) ? PostOf(site) : nullptr;
    if (!post || !Get3D(post) || (!force && People(site) < kPeople) || !g_v.refs.empty())
        return false;
    std::vector<int> free;
    for (int i = 0; i < 4; ++i)
        if (force || Hours() - g_last[i] >= kAgain)
            free.push_back(i);
    if (free.empty() || !LookupForm(Own(kMerchant)))
        return false;
    float at[3];
    if (!From(*s, post, at))
        return false;
    Visit v;
    v.site = site, v.who = free[GetTickCount() / 7 % free.size()], v.post = FormID(post), v.since = Hours();
    const UInt32 bases[4] = {kMerchant + v.who, kGuard, kGuard + 1, kBrahmin};
    const float off[4][2] = {{0.f, 0.f}, {110.f, 40.f}, {-110.f, -40.f}, {40.f, -160.f}};
    for (int i = 0; i < 4; ++i)
    {
        float x = at[0] + off[i][0], y = at[1] + off[i][1], z = at[2];
        if (!GroundAt(Player(), x, y, at[2], &z) || fabsf(z - at[2]) > 100.f)
            x = at[0], y = at[1], z = at[2];
        void* a = settlers::PlaceAt(Own(bases[i]), i == 3 ? kFormType_Creature : kFormType_Character, x, y, z + 10.f);
        if (!a)
            continue;
        settlers::SetRefPersists(a, true);  // so that they can still be found, and deleted, once their cells unload
        v.refs.push_back(FormID(a));
        Link(a, post, true);
    }
    g_v = v;
    void* m = Merchant();
    if (!m || FormID(BaseForm(m)) != Own(bases[0]))
    {
        End("no merchant");
        return false;
    }
    g_last[v.who] = Hours();
    ++g_visits;
    Goods();
    Log("caravan: %s, %u of them, for settlement %d from (%.0f, %.0f, %.0f), %.0f from its post", kGoods[v.who],
        (unsigned)g_v.refs.size(), site, at[0], at[1], at[2], power::Dist(at, RefPos(post)));
    return true;
}

// links::BeforeGone: the post is being deleted; the link would point at freed memory
void BeforeGone(void* ref)
{
    if (g_v.refs.empty() || FormID(ref) != g_v.post)
        return;
    void* an = settlers::Anchor(g_v.site);
    if (an == ref || an == Player())
        an = nullptr;
    for (UInt32 id : g_v.refs)
        if (void* a = id == FormID(ref) ? nullptr : Member(id))
            Link(a, an, false);
    g_v.post = an ? FormID(an) : 0;
}

bool OnActivate(void* ref)
{
    if (!ref || g_v.refs.empty() || FormID(ref) != g_v.refs[0] || Merchant() != ref || settlers::IsDead(ref) ||
        settle::Hostile(ref) || settle::Cond(settle::InCombat(), ref) != 0)
        return false;
    Goods();
    trade::OpenBarter(ref);
    return true;
}

// members a save kept that no record names (its .nvwscar gone): deleted, once after a load
void Sweep()
{
    refs::Walk(refs::kActor, [&](void* f) {
        if (!OurBase(BaseForm(f)) || build::IsGone(f) || std::find(g_v.refs.begin(), g_v.refs.end(), FormID(f)) != g_v.refs.end())
            return;
        settlers::Persist(f, false);
        DropRef(f);
        ++g_swept;
    });
}

void Tick()
{
    static DWORD last = 0, relink = 0;
    const DWORD now = GetTickCount();
    if (now - last < 1000)
        return;
    last = now;
    void* p = Player();
    if (!p || *(UInt8*)0x011DEA2B != 0 || settlers::g_rebuild || settle::LoadSettling() ||
        nvws::navgate::HoldAI(false, settle::MsSinceCellChange()) != nvws::navgate::kAIGo)
        return;
    if (g_sweep)
        g_sweep = false, Sweep();
    void* pc = ParentCell(p);
    const bool outside = pc && !wsdaily::CellInterior(pc);
    const int site = outside ? settle::At(RefPos(p)) : -1;
    if (outside && site != g_was)
    {
        if (g_was != -2 && site >= 0)
            g_due = site;
        g_was = site;
    }
    if (g_due >= 0)
    {
        if (g_due != site || !g_v.refs.empty())
            g_due = -1;
        else if (settle::MsSinceCellChange() > 4000)
            Arrive(g_due), g_due = -1;
    }
    if (g_v.refs.empty())
        return;
    void* m = nullptr;  // the first of them still there
    for (UInt32 id : g_v.refs)
        m = m ? m : Member(id);
    if (!m)
        return End("nobody left");
    const float d = outside && settlers::SameWorld(p, m) ? power::Dist(RefPos(p), RefPos(m)) : outside ? 1e9f : 0.f;
    if (site != g_v.site && d > kAway)  // (indoors they wait: the player is about to come out again)
        return End("the player is far away");
    if (Hours() - g_v.since > kStay && d > kClose)
        return End("a day is over");
    if (now - relink < 5000)
        return;
    relink = now;
    Goods();
    void* post = g_v.post ? LookupForm(g_v.post) : nullptr;
    for (UInt32 id : g_v.refs)
        if (void* a = post ? Member(id) : nullptr)
            if (Get3D(a) && !settlers::IsDead(a) && settlers::LinkedRef(a) != post)
                Link(a, post, true);
}

// the save's section "caravan": when each was last here, then the visit
void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_SaveGame)
    {
        auto f = savefile::Begin("caravan");
        f.Put("%.3f %.3f %.3f %.3f\n%d %d %08X %08X %.3f", g_last[0], g_last[1], g_last[2], g_last[3], g_v.site, g_v.who, g_v.post,
              g_v.box, g_v.since);
        for (UInt32 id : g_v.refs)
            f.Put(" %08X", id);
        f.Put("\n");
        return;
    }
    if (msg->type != kMessage_PreLoadGame && msg->type != kMessage_NewGame && msg->type != kMessage_ExitToMainMenu)
        return;
    g_v = Visit();
    for (double& t : g_last)
        t = -1e9;
    g_was = -2, g_due = -1, g_sweep = true;
    auto f = savefile::Get("caravan");
    char line[256];
    Visit v;
    unsigned post = 0, box = 0, id = 0;
    int n = 0;
    if (f.Line(line, sizeof line) && sscanf(line, "%lf %lf %lf %lf", &g_last[0], &g_last[1], &g_last[2], &g_last[3]) == 4 &&
        f.Line(line, sizeof line) && sscanf(line, "%d %d %x %x %lf%n", &v.site, &v.who, &post, &box, &v.since, &n) == 5 &&
        v.who >= 0 && v.who < 4)
    {
        v.post = post, v.box = box;
        for (const char* p = line + n; v.refs.size() < 4 && sscanf(p, "%x%n", &id, &n) == 1; p += n)
            v.refs.push_back(id);
        if (!v.refs.empty())
            g_v = v;
    }
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)
{
    if (t[0] == "ws_caravan")  // ws_caravan [again]: the visit; again: each of them may come at once
    {
        if (t.size() > 1 && t[1] == "again")
            for (double& h : g_last)
                h = -1e9;
        void* m = Merchant();
        modlab::Value("ws_caravan_n", (float)g_v.refs.size());
        modlab::Value("ws_caravan_site", (float)g_v.site);
        modlab::Value("ws_caravan_visits", (float)g_visits);
        modlab::Value("ws_caravan_swept", (float)g_swept);
        void* post = g_v.post ? LookupForm(g_v.post) : nullptr;
        std::string s;
        for (UInt32 id : g_v.refs)
            if (void* a = Member(id))
            {
                char b[96];
                snprintf(b, sizeof b, " %08X:%.0f:%d", id, post ? power::Dist(RefPos(a), RefPos(post)) : -1.f,
                         settlers::IsDead(a) ? 1 : 0);
                s += b;
            }
        void* box = g_v.box ? LookupForm(g_v.box) : nullptr;
        int bulk = 0;
        for (const Bulk& b : kBulk[g_v.who])
            bulk += box && b.item && build::ItemCount(box, ModID(b.item)) >= b.n;
        modlab::Value("ws_caravan_bulk", (float)bulk);  // shipments in the box
        modlab::Out("ws_caravan: site %d who %d people %d lines %u caps %d sells %d refs (id:from the post:dead)%s", g_v.site, g_v.who,
                    People(settle::At(RefPos(Player()))), (unsigned)trade::Stock(box).size(),
                    box ? build::ItemCount(box, trade::kCaps) : 0, m && trade::MerchantContainer(m) == box ? 1 : 0, s.c_str());
        return 1;
    }
    return 0;
}
#endif
}  // namespace caravan
bool trade::CaravanUsed(void* ref) { return caravan::OnActivate(ref); }
