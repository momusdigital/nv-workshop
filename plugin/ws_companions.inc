// ws_companions.inc: a companion sent home can live at one of the player's settlements (24 Dec). Included after ws_ask.inc.
//
// Fallout 4 1.10.163: FollowersScript.DismissCompanion opens the settlement list (OpenWorkshopSettlementMenuEx, with the
// companion's home as "previous location"); the companion then belongs to that settlement (AddActorToWorkshop) and counts as
// one of its people if its WorkshopNPCScript says so (bCountsForPopulation); it is asked back where it lives.
//
// New Vegas's companions keep where they belong in quest variables, and their own package lists read those (VNPCFollowers'
// Hired, Fired, L38; ws_companions_map.h). This never writes those, nor their bases, factions, names or inventories:
// - Dismissed near the player by the game's own talk (teammate no more, Fired set, no quest's package waiting): the list
//   "Where should X live?", "As agreed" first, which does nothing.
// - A settlement picked: our sandbox package NVWSIdle (0xF803) at its workbench, and <save>.nvws ("companions") says so. No vanilla
//   package stands in for ours: it isn't a "must complete" one, so it is just the actor's current package, and the save keeps
//   its form id only (0x008c6250). Without NVWorkshop.esp that id names nothing and the game picks from the companion's own
//   list, its home; without our file, Sweep below lets go of anyone who still has the package or a link to a workbench.
// - Hired again by the game's own talk, or anything MustGo and MovedAway name (its variables, a quest's package, disabled,
//   moved by a script, another link): let go at once, and the game's own list decides again.
// - Data\NVSE\Plugins\NVWorkshop.ini, [Companions] bLiveInSettlements=0 turns it off and lets everyone go. No file: on.
//
// APPROX(companion-jobs): no jobs or bed of its own: Fallout 4's take both. The settlers' code renames and deletes by base.
// APPROX(companion-walk): it walks while it is loaded; once the player can't see it, it is put at the settlement (Fallout
//   4's walk there too; New Vegas's own dismissals often teleport).
// APPROX(companion-count): ws_companions_map.h.
// - A dog keeps to the doghouse if there is one: Fallout 4's WorkshopDogSandbox (001C4032) sandboxes at what has the keyword
//   WorkshopDogSandboxObject, the doghouse 001C244E. APPROX(doghouse-static): Rex stays about it, he doesn't lie down in it.
//   Fallout 4's own settlement dog (WorkshopDog 00176337) is sold in one encounter on the road (RESceneKMK08): not here.
namespace companion
{
namespace cm = nvws::companions;
struct Home
{
    int who = 0;  // cm::kAll
    int site = -1;
    cm::Snap was;
    UInt32 link = 0;  // what we linked it to (0: to do)
    DWORD at = 0;     // the package given
    UInt32 spot = 0;  // a dog's doghouse, looked for every 5 s
    DWORD spotAt = 0;
    bool seen = false, inside = false;
    void* world = nullptr;
    float pos[3] = {};
};
std::vector<Home> g_homes;
struct Seen
{
    bool mate = false, nearby = false;
};
Seen g_seen[cm::kCount];
int g_ask = -1;  // the one to ask about
DWORD g_askAt = 0;
bool g_fresh = true, g_sweep = true;  // the first look after a load; the sweep to do
int g_asked = 0, g_given = 0, g_put = 0;
std::string g_last;  // why the last one was let go, or not asked (tests)

bool Enabled()
{
    static int on = -1;
    if (on < 0)
        on = GetPrivateProfileIntA("Companions", "bLiveInSettlements", 1, (g_dir + "Data\\NVSE\\Plugins\\NVWorkshop.ini").c_str()) != 0;
    return on != 0;
}
UInt32 Ours()
{
    void* f = LookupForm(ModID(people::kOwnIdle));
    return f ? FormID(f) : 0;
}
settle::EvalFn QuestVar()
{
    static bool looked = false;
    static settle::EvalFn fn = nullptr;
    if (!looked)
        looked = true, fn = settle::FindEval("GetQuestVariable");
    return fn;
}
int Var(UInt32 quest, int n)
{
    void* q = n && quest ? LookupForm(quest) : nullptr;
    double r = 0;
    return q && QuestVar()(Player(), q, (void*)(size_t)n, &r) ? (int)r : 0;
}

// The first package of its own list (TESActorBase +0x90 the AI form, +0x18 its packages) whose conditions (+0x40, 0x00680c30)
// hold: what PackageList::GetPackageForActor (0x0067e780) looks for, without the schedule and without its events.
UInt32 OwnPackage(void* a)
{
    char* base = (char*)BaseForm(a);
    if (!base)
        return 0;
    int guard = 0;
    for (void** n = (void**)(base + 0xA8); n && n[0] && guard < 100; n = (void**)n[1], ++guard)
    {
        void** conds = (void**)((char*)n[0] + 0x40);
        if (!conds[0] || ((bool(__thiscall*)(void*, void*, void*))0x00680c30)(conds, a, nullptr))
            return FormID(n[0]);
    }
    return 0;
}

cm::State StateOf(int who)
{
    const cm::Companion& c = cm::kAll[who];
    cm::State s;
    void* a = LookupForm(c.ref);
    s.here = a && (FormType(a) == kFormType_Character || FormType(a) == kFormType_Creature) &&
             !(build::FormFlags(a) & build::kFlagDeleted);
    if (!s.here)
        return s;
    s.dead = settlers::IsDead(a);
    s.disabled = (build::FormFlags(a) & 0x800) != 0;
    s.mate = settle::Cond(settle::Teammate(), a) != 0;
    s.hired = Var(cm::kFollowersQuest, c.hired), s.fired = Var(cm::kFollowersQuest, c.fired);
    s.l38 = Var(cm::kFollowersQuest, c.l38), s.quit = Var(c.quitQuest, c.quit);
    // without a process (far away) there is nothing to ask its conditions of: as before, at home
    s.own = s.disabled ? 0 : people::ProcessOf(a) ? OwnPackage(a) : c.home[0];
    return s;
}

bool Held() { return nvws::navgate::HoldAI(false, settle::MsSinceCellChange()) != nvws::navgate::kAIGo; }
bool HasOurs(void* a)
{
    char* p = people::PackageOf(a);
    return p && Ours() && FormID(p) == Ours();
}
const char* NameOf(int who)
{
    void* a = LookupForm(cm::kAll[who].ref);
    const char* n = a ? settlers::FullNameOf(BaseForm(a)) : nullptr;
    return n && *n ? n : cm::kAll[who].who;
}
int CountAt(int site)  // settlers::g_guests: the settlement's people who aren't settlers
{
    int n = 0;
    for (const Home& h : g_homes)
        n += h.site == site && cm::kAll[h.who].counts;
    return n;
}

// our package and link off, whoever set the last one: only ours are touched
void Release(void* a, UInt32 link)
{
    if (!a)
        return;
    void* ln = settlers::LinkedRef(a);
    const bool ours = HasOurs(a);
    if (ours)
        RunCmd(a, "RemoveScriptPackage");
    if (ln && link && FormID(ln) == link)
        RunCmd(a, "SetLinkedRef");  // JIP's optional ref: none clears the link
    Log("companions: %08X released: linked to %08X, ours was %08X, now %08X, package ours %d", FormID(a), ln ? FormID(ln) : 0, link,
        settlers::LinkedRef(a) ? FormID(settlers::LinkedRef(a)) : 0, ours ? 1 : 0);
    if (ours)
        RunCmd(a, "EvaluatePackage");
}

void Give(Home& h, void* a, void* anchor)
{
    RunCmd(a, "SetLinkedRef %08X", FormID(anchor));
    RunCmd(a, "AddScriptPackage %08X", Ours());
    RunCmd(a, "EvaluatePackage");
    h.link = FormID(anchor), h.at = GetTickCount(), ++g_given;
}

// what it stays about: the workbench, or for Rex the doghouse nearest to it
const UInt32 kOwnDoghouse = 0xFE000812, kRex = 0x0010D8DF;
void* TargetOf(Home& h, void* anchor)
{
    if (cm::kAll[h.who].ref != kRex)
        return anchor;
    if (!h.spotAt || GetTickCount() - h.spotAt > 5000)
    {
        h.spotAt = GetTickCount(), h.spot = 0;
        float best = 0.f;
        build::ForEachPlaced([&](void* f) {
            void* b = BaseForm(f);
            if (!b || FormID(b) != ModID(kOwnDoghouse) || build::IsGone(f) || f == settlers::g_going || settle::At(RefPos(f)) != h.site)
                return;
            const float d = settlers::Dist(f, anchor);
            if (!h.spot || d < best)
                h.spot = FormID(f), best = d;
        });
    }
    void* f = h.spot ? LookupForm(h.spot) : nullptr;
    return f && !build::IsGone(f) ? f : anchor;
}

void Live(int who, int site)
{
    const cm::State s = StateOf(who);
    if (const char* no = cm::NoOffer(cm::kAll[who], s))  // things moved on while the list was up
    {
        g_last = no;
        return Log("companions: %s stays as it was (%s)", cm::kAll[who].who, no);
    }
    Home h;
    h.who = who, h.site = site, h.was = cm::SnapOf(s);
    const bool first = cm::kAll[who].counts && wsdaily::Empty(site);
    g_homes.push_back(h);
    if (first)
        wsdaily::FirstCame(site);  // as a settler's (AddActorToWorkshop, bCountsForPopulation)
    settlers::Recalculate();
    settlers::Msg("%s is going to live at %s.", NameOf(who), wsdaily::NameOf(site));
    Log("companions: %s lives at settlement %d now", cm::kAll[who].who, site);
}

void Ask(int who, int offset = 0)
{
    std::vector<trade::Btn> all = {{"As agreed", nullptr}};
    for (int j : trade::Owned())
        all.push_back({wsdaily::NameOf(j), [who, j]() { Live(who, j); }});
    std::vector<trade::Btn> bs = trade::PageOf(all, offset, [who](int o) { Ask(who, o); });
    bs.pop_back();  // no Close: "As agreed" is the same
    if (offset > 0)
        bs.insert(bs.begin(), all[0]);
    trade::Ask("companion", std::string("Where should ") + NameOf(who) + " live?", bs);
}

// someone no record names, but with our package or a link to a workbench of ours: the file is gone, or the save is older
void Sweep()
{
    for (int i = 0; i < cm::kCount; ++i)
    {
        bool known = false;
        for (const Home& h : g_homes)
            known = known || h.who == i;
        void* a = known ? nullptr : LookupForm(cm::kAll[i].ref);
        if (!a || (FormType(a) != kFormType_Character && FormType(a) != kFormType_Creature))
            continue;
        void* ln = settlers::LinkedRef(a);
        bool bench = ln && FormID(ln) >> 24 == 0xFF;  // something built (a doghouse): the game links them to nothing
        for (int j = 0; ln && !bench && j < (int)settle::All().size(); ++j)
            bench = ln == settlers::Anchor(j) && ln != Player();
        if (!bench && !HasOurs(a))
            continue;
        Log("companions: %s has our %s and no record: let go", cm::kAll[i].who, bench ? "link" : "package");
        Release(a, bench ? FormID(ln) : 0);
    }
}

// one that lives at a settlement; false: let go
bool Keep(Home& h)
{
    const cm::Companion& c = cm::kAll[h.who];
    void* a = LookupForm(c.ref);
    const cm::State s = StateOf(h.who);
    const char* why = !Enabled() ? "switched off" : !Ours() ? "NVWorkshop.esp has no NVWSIdle"
                      : !settle::Owned(h.site) ? "the settlement isn't the player's" : cm::MustGo(c, s, h.was);
    void* an = settlers::Anchor(h.site);
    if (!settlers::IdleAt(an))
        an = nullptr;
    if (!why && h.link)
    {
        void* ln = settlers::LinkedRef(a);
        if (!ln || FormID(ln) != h.link)
            why = "something else linked it";
    }
    void* world = nullptr;
    const int kind = why ? 0 : settle::CellOf(a, &world);
    if (!why && kind != nvws::benches::kCellNone)
    {
        const float* p = RefPos(a);
        const bool inside = kind == nvws::benches::kCellInterior;
        const float d = h.seen ? sqrtf((p[0] - h.pos[0]) * (p[0] - h.pos[0]) + (p[1] - h.pos[1]) * (p[1] - h.pos[1])) : 0.f;
        const bool homeWorld = an && settlers::SameWorld(a, an);
        if (h.seen && cm::MovedAway(d, homeWorld ? settlers::Dist(a, an) : 1e9f, h.inside, inside, world == h.world || homeWorld))
            why = "something moved it";
        h.seen = true, h.inside = inside, h.world = world;
        memcpy(h.pos, p, sizeof h.pos);
    }
    if (why)
    {
        g_last = why;
        Log("companions: %s is let go: %s", c.who, why);
        Release(a, h.link);
        return false;
    }
    if (!an)
        return true;  // no workbench at the moment
    void* to = TargetOf(h, an);
    if (!h.link || ((FormID(to) != h.link || !HasOurs(a)) && GetTickCount() - h.at > 5000 && !menu::KeysElsewhere() &&
                    !menu::MessageBoxOpen() && settle::Cond(settle::InCombat(), a) == 0))
        Give(h, a, to);
    if (!Get3D(a) && (!settlers::SameWorld(a, an) || settlers::Dist(a, an) > 1500.f) && GetTickCount() - h.at > 3000)
    {
        float x = settlers::kNoGroundOut, y = 0.f, z = settlers::kNoGroundUp;
        void* p = Player();
        if (Get3D(an) && settlers::SameWorld(p, an))  // the player is there: it walks in, from the far side, as a recruit
        {
            const float *ap = RefPos(an), *pp = RefPos(p);
            const float dx = ap[0] - pp[0], dy = ap[1] - pp[1], d = std::max(1.f, sqrtf(dx * dx + dy * dy));
            float gz = ap[2];
            const float fx = dx / d * settlers::kArriveDist, fy = dy / d * settlers::kArriveDist;
            if (GroundAt(p, ap[0] + fx, ap[1] + fy, ap[2], &gz))
                x = fx, y = fy, z = gz - ap[2] + 10.f;
        }
        RunCmd(a, "MoveTo %08X %.0f %.0f %.0f", FormID(an), x, y, z);
        h.seen = false, h.at = GetTickCount(), ++g_put;  // where it is now is our doing
        Log("companions: %s, out of sight, is put at settlement %d", c.who, h.site);
    }
    return true;
}

// links::BeforeGone: the workbench goes; the link first (freed memory a frame later), the new one at the next look
void BeforeGone(void* ref)
{
    for (Home& h : g_homes)
        if (void* a = LookupForm(cm::kAll[h.who].ref))
            if (settlers::LinkedRef(a) == ref)
                RunCmd(a, "SetLinkedRef"), h.link = h.spot = 0;
}

void Tick()
{
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    if (now - last < 250)
        return;
    last = now;
    void* p = Player();
    if (!p || !ParentCell(p) || !QuestVar() || !settle::Teammate())
        return;
    settlers::g_guests = CountAt;
    if (!Held())
    {
        if (g_sweep)
            g_sweep = false, Sweep();
        const size_t n = g_homes.size();
        for (size_t i = 0; i < g_homes.size();)
            if (Keep(g_homes[i]))
                ++i;
            else
                g_homes.erase(g_homes.begin() + i);
        if (g_homes.size() != n)
            settlers::Recalculate();
    }
    for (int i = 0; i < cm::kCount; ++i)
    {
        void* a = LookupForm(cm::kAll[i].ref);
        const bool mate = a && settle::Cond(settle::Teammate(), a) != 0;
        if (!g_fresh && g_seen[i].mate && !mate && g_seen[i].nearby && Enabled() && Ours())
            g_ask = i, g_askAt = now;  // it was by the player: the talk, not the week's wait running out elsewhere
        g_seen[i].mate = mate;
        g_seen[i].nearby = mate && Get3D(a) && people::Dist3(a, p) < 1500.f;
    }
    g_fresh = false;
    if (g_ask < 0 || now - g_askAt < 1500)
        return;
    if (now - g_askAt > 60000)
    {
        g_ask = -1;
        return;
    }
    if (menu::KeysElsewhere() || menu::MessageBoxOpen() || trade::g_dlg.pending || trade::g_dlg.shown || menu::WorkshopOpen() ||
        settle::Cond(settle::InCombat(), p) != 0)
        return;
    const int who = g_ask;
    g_ask = -1;
    const char* no = cm::NoOffer(cm::kAll[who], StateOf(who));
    if (!no && trade::Owned().empty())
        no = "no settlement";
    g_last = no ? no : "";
    Log("companions: %s was sent home: %s", cm::kAll[who].who, no ? no : "asked where it should live");
    if (!no)
        ++g_asked, Ask(who);
}

// the save's section "companions": ref, settlement, the quest's variables when it went there
void Write()
{
    if (g_homes.empty())
        return;
    auto f = savefile::Begin("companions");
    f.Put("NVWorkshop companions 1\n");
    for (const Home& h : g_homes)
        if (const settle::Settlement* s = settle::Get(h.site))
            f.Put("%08X %s %d %d %d %d\n", cm::kAll[h.who].ref, s->id.c_str(), h.was.hired, h.was.fired, h.was.l38, h.was.quit);
}
void Read()
{
    g_homes.clear();
    g_ask = -1, g_fresh = g_sweep = true;
    for (Seen& s : g_seen)
        s = Seen();
    auto f = savefile::Get("companions");
    if (!f)
        return;
    char line[160], id[64];
    unsigned ref;
    Home h;
    while (f.Line(line, sizeof line))
        if (sscanf(line, "%x %63s %d %d %d %d", &ref, id, &h.was.hired, &h.was.fired, &h.was.l38, &h.was.quit) == 6)
            for (int i = 0; i < cm::kCount; ++i)
                if (cm::kAll[i].ref == ref && (h.site = settle::Find(id)) >= 0)
                    h.who = i, g_homes.push_back(h);
    Log("companions: %u live at settlements", (unsigned)g_homes.size());
}
void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_SaveGame)
        Write();
    else if (msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu)
        Read();
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)
{
    if (t[0] != "ws_comp")  // every companion: the game's side and ours
        return 0;
    for (int i = 0; i < cm::kCount; ++i)
    {
        const cm::State s = StateOf(i);
        void* a = s.here ? LookupForm(cm::kAll[i].ref) : nullptr;
        int site = -1;
        for (const Home& h : g_homes)
            if (h.who == i)
                site = h.site;
        void* ln = a ? settlers::LinkedRef(a) : nullptr;
        char* pk = a ? people::PackageOf(a) : nullptr;
        const char* no = cm::NoOffer(cm::kAll[i], s);
        modlab::Out("ws_comp: %08X %s mate %d hired %d fired %d l38 %d quit %d own %08X now %08X link %08X site %d 3d %d offer [%s]",
                    cm::kAll[i].ref, cm::kAll[i].who, s.mate ? 1 : 0, s.hired, s.fired, s.l38, s.quit, s.own, pk ? FormID(pk) : 0,
                    ln ? FormID(ln) : 0, site, a && Get3D(a) ? 1 : 0, no ? no : "yes");
    }
    modlab::Out("ws_comp_last: [%s]", g_last.c_str());
    modlab::Value("ws_comp_homes", (float)g_homes.size());
    modlab::Value("ws_comp_asked", (float)g_asked);
    modlab::Value("ws_comp_given", (float)g_given);
    modlab::Value("ws_comp_put", (float)g_put);
    settlers::Recalculate();
    modlab::Value("ws_comp_pop", (float)settlers::g_tot.pop);  // the settlement in use, companions included
    modlab::Value("ws_comp_on", Enabled() ? 1.f : 0.f);
    return 1;
}
#endif
}  // namespace companion
