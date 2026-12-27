// ws_ask.inc: what the player does with a settler by talking (24 Dec, the creator: "if someone can use it in the Fallout 4
// settlement mechanic, we should be able to use it in FNV"). Included after ws_people.inc; ShowSettler (ws_trade.inc) asks
// for the buttons. Read from Fallout 4 1.10.163 (Fallout4.esm, its scripts):
//
// - Trade (INFO 00212B9A; its answers run OpenInventoryInfoScript: speaker.OpenInventory(true)): not while the settler
//   sells at its shop (GetOffersServicesNow == 0), where the choice is Barter. Ours is New Vegas's own companion menu:
//   OpenTeammateContainer 1 (0x005d9430; the 1 takes someone who is no companion) -> 0x00709470 -> container_menu.xml in
//   mode 3. Its Close (0x0075b750) runs TESNPC 0x00606540 with "rebuild", which takes everything off and puts on, for each
//   body slot, the armor with the highest DR and DT (0x004c8220), and the weapon that does the most damage
//   (0x004c7400), one that needs ammo only with some in the pockets. So they dress themselves, and it is the actor's
//   inventory, which the save and the cells keep.
//   APPROX(gear-equip): Fallout 4's menu has an Equip key for a settler's clothes; New Vegas picks the best by itself.
//   Ammo is the same in both: only a weapon with "NPCs use ammo" uses it up (Fallout 4 Actor::ShouldUseAmmo 0x140dfde80,
//   New Vegas 0x008a8dd0), any other fires for ever from one round.
// - Need anything? (DIAL 0011202E, answers 0011202A): the first that holds, three ways to say each: raided under 7 days ago;
//   damage over 10 with more than one hurt; food, then water missing with more than one settler; defense under 10 with
//   more than five; beds missing with more than one; nothing. APPROX(need-voice): our own words, on the screen only: New
//   Vegas's voices have no such lines. APPROX(need-raider): Fallout 4 asks that the last attackers were raiders; ours takes
//   any attack until the record keeps who it was.
// - A new settler (WorkshopNewSettler, forcegreet package 0011204D: 6:00 for 12 hours, in an owned settlement, the player
//   within 1,000; a settler who came by the beacon and has no work yet, one a visit) walks up and asks for work: Yes /
//   No / Trade / Need anything? Once: the first words clear bNewSettler, so does a job. One asks for all: ResetWorkshop
//   (wp, OnWorkshopLocationLoad) puts the first new one in the alias with the forcegreet and counts the others
//   (CurrentNewSettlerCount, up to MaxNewSettlerCount 4), who stay near the player (package 0011204E) meanwhile, and the
//   one who asks says how many they are. APPROX(new-settler-talk): the walk is a travel package to where the player
//   stands, for the others as well, the talk our dialog.
// - Yes, and "Work here" on the settler's dialog: StartCommandState (npc 202), command mode without build mode, while the
//   settler is in the settlement (ws_command.inc StartTalk).
//
// Wounded settlers in bed (the review's row 10) are not in Fallout 4: WorkshopWoundedPackage 00038C0F has the conditions
// WorkshopActorWounded == 1 and == 0, both needed, so it never runs, and the wounded's own line 000C8604 has the same two
// and no words. What is left of a wound, a provisioner staying home, ws_supply.inc has.
namespace ask
{
UInt32 g_who = 0;                           // the new settler on its way to the player
UInt32& g_mark = settlers::g_walkMarks[1];  // where it walks to (an XMarker)
UInt32 g_look = 0;                          // who asked, and still looks at the player
std::vector<UInt32> g_with;    // the other new ones, who come along
DWORD g_since = 0, g_wait = 0;
int g_visit = -1;              // the settlement of this visit's question (one a visit)
int g_asked = 0, g_gear = 0;   // tests

std::string Name(const settlers::Settler& s) { return s.name.empty() ? settlers::FullNameOf(LookupForm(s.base)) : s.name; }

// ---- Need anything?
enum Want { kNothing, kRaid, kDamage, kFood, kWater, kDefense, kBeds };
Want NeedOf(int site)
{
    wsdaily::At at(site);
    const nvws::daily::Carry& c = wsdaily::g_carry;
    const int pop = settlers::g_tot.pop;
    if (c.lastAttack != nvws::dialogue::LastAttack::None && c.daysSinceLastAttack < 7)
        return kRaid;
    if (c.damageCurrent > 10.f && c.resourceDamage[nvws::daily::kPopulation] > 1.f)
        return kDamage;
    if (c.missingFood > 0 && pop > 1)
        return kFood;
    if (c.missingWater > 0 && pop > 1)
        return kWater;
    if (settlers::g_tot.safety < 10.f && pop > 5)
        return kDefense;
    if (c.missingBeds > 0 && pop > 1)
        return kBeds;
    return kNothing;
}
const char* const kWords[7][3] = {
    {"We're fine, thanks. Nothing I'd bother you with.", "Can't think of a thing. It's a good place.",
     "No, we have what we need for now."},
    {"They hit us once and they'll be back. Anything that keeps them off would help.",
     "Nobody has slept right since that attack. We need to be ready for the next one.",
     "The attack. That's what everyone here still talks about."},
    {"Half of this place is still broken, and some of us got hurt. A hand with the repairs would be good.",
     "We patch what we can, but there's more broken than we can mend.", "See the damage? Start there, if you have the time."},
    {"There isn't enough to eat. More crops, or more people working them.", "We've been cutting the meals smaller. We need food.",
     "Food. I went to bed hungry again."},
    {"Water. There's never enough to go round.", "The pump can't keep up with us. We're thirsty.",
     "We need clean water, more than we've got."},
    {"We'd be easy to rob. Some turrets or a guard post would let me sleep.",
     "There's a lot of us here now and hardly any defenses.", "If somebody came for us, what would stop them? Defenses, please."},
    {"There aren't enough beds. We take turns.", "I'd like a bed of my own. A few of us would.",
     "Beds. Some of us sleep on the ground."}};

void Tell(UInt32 settler)
{
    settlers::Settler* s = settlers::Find(settler);
    if (!s)
        return;
    const Want w = NeedOf(settlers::SiteOf(*s));
    static unsigned turn = 0;
    Log("ask: %08X needs %d", settler, (int)w);
    trade::Ask("need", Name(*s) + ": \"" + kWords[w][turn++ % 3] + "\"", {{"Close", nullptr}});
}

// ---- Trade
void Gear(UInt32 settler)
{
    void* a = LookupForm(settler);
    if (!a || !Get3D(a) || settlers::IsDead(a))
        return;
    ++g_gear;
    Log("ask: %08X's things", settler);
    RunCmd(a, "OpenTeammateContainer 1");
}

void Work(UInt32 settler)
{
    void* a = LookupForm(settler);
    if (a && Get3D(a) && !settlers::IsDead(a))
        command::StartTalk(a);
}

void SettlerButtons(UInt32 settler, bool selling, std::vector<trade::Btn>& bs)
{
    if (!selling)
        bs.push_back({"Trade", [settler]() { Gear(settler); }});
    bs.push_back({"Need anything?", [settler]() { Tell(settler); }});
    bs.push_back({"Work here", [settler]() { Work(settler); }});
}

// ---- A new settler asks for work
void LetGo(const char* why)
{
    if (!g_who)
        return;
    Log("ask: %08X: %s", g_who, why);
    std::vector<UInt32> all = g_with;
    all.push_back(g_who);
    settlers::g_askHeld.clear(), g_with.clear(), g_who = 0;
    for (UInt32 id : all)
        if (settlers::Settler* s = settlers::Find(id))
            settlers::UpdateAI(*s, true);  // its link leaves the marker first
    if (void* m = g_mark ? LookupForm(g_mark) : nullptr)
        if (BaseForm(m) && FormID(BaseForm(m)) == command::kXMarkerBase && !build::IsGone(m))
            settlers::SetRefPersists(m, false), build::DeleteRef(m);
    g_mark = 0;
}

void Question(UInt32 who, int others)
{
    settlers::Settler* s = settlers::Find(who);
    if (!s)
        return;
    s->fresh = false;
    ++g_asked;
    const std::string line = others ? "There are " + std::to_string(others + 1) + " of us, we only just got here. We can work. "
                                    : "I only just got here. I can work. ";
    trade::Ask("newsettler", Name(*s) + ": \"" + line + "Is there something you want done?\"",
               {{"Yes", [who]() { Work(who); }},
                {"No", nullptr},
                {"Trade", [who]() { Gear(who); }},
                {"Need anything?", [who]() { Tell(who); }}});
}

void SendTo(void* a, const float* p)
{
    void* m = g_mark ? LookupForm(g_mark) : nullptr;
    if (!m)
    {
        m = settlers::PlaceAt(command::kXMarkerBase, kFormType_Reference, p[0], p[1], p[2]);
        if (!m)
            return;
        settlers::SetRefPersists(m, true);
        g_mark = FormID(m);
    }
    else
        RunCmd(m, "SetPos X %.1f", p[0]), RunCmd(m, "SetPos Y %.1f", p[1]), RunCmd(m, "SetPos Z %.1f", p[2]);
    RunCmd(a, "SetLinkedRef %08X", g_mark);
    RunCmd(a, "AddScriptPackage %08X", settlers::kPkgPost);
    RunCmd(a, "EvaluatePackage");
}

#ifdef NVWS_TESTBUS
bool g_quiet = false;  // ws_ask_quiet 1: nobody asks (the question stops the game under a test that doesn't answer)
#endif

void Tick()
{
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    if (now - last < 500)
        return;
    last = now;
#ifdef NVWS_TESTBUS
    if (g_quiet)
        return;
#endif
    void* p = Player();
    if (!p || !ParentCell(p))
        return;
    if (g_look && !trade::g_dlg.pending && !trade::g_dlg.shown)  // answered: Look has no end of its own
    {
        void* a = LookupForm(g_look);
        if (a && Get3D(a) && settlers::g_commandHeld != g_look)
            RunCmd(a, "StopLook");
        g_look = 0;
    }
    const int here = settle::At(RefPos(p));
    if (here != g_visit)  // another visit
    {
        LetGo("the player left");
        g_visit = here, g_wait = 0;
    }
    if (here < 0 || !settle::Owned(here))
        return;
    const float h = settlers::GameHour();
    const bool busy = menu::KeysElsewhere() || trade::g_dlg.pending || trade::g_dlg.shown || menu::WorkshopOpen() || g_hold.active ||
                      command::Talking() || settle::Cond(settle::InCombat(), p) != 0;
    if (!g_who)
    {
        if (busy || h < 6.f || h >= 18.f || (g_wait && now < g_wait))
            return;
        for (settlers::Settler& s : settlers::g_settlers)
        {
            if (!s.fresh)
                continue;
            if (!s.work.empty())
            {
                s.fresh = false;  // put to work before it could ask
                continue;
            }
            void* a = LookupForm(s.ref);
            if (!a || !Get3D(a) || settlers::SiteOf(s) != here || supply::IsProvisioner(s.ref) || people::Dist3(a, p) > 1000.f ||
                settle::Cond(settle::InCombat(), a) != 0)
                continue;
            settlers::g_askHeld.insert(s.ref);
            (g_who ? g_with.emplace_back() : g_who) = s.ref;
            SendTo(a, RefPos(p));
            if (g_with.size() == 3)
                break;
        }
        if (g_who)
            g_since = now, Log("ask: %08X, new here, comes to the player, %u more with it", g_who, (unsigned)g_with.size());
        return;
    }
    // one sent to another settlement on the way is new nowhere (AddActorToWorkshop clears bNewSettler) and asks nothing here:
    // all are let go, and the next look asks those who are left
    auto sentAway = [&](UInt32 id) {
        const settlers::Settler* s = settlers::Find(id);
        return s && (!s->fresh || settlers::SiteOf(*s) != here);
    };
    if (sentAway(g_who) || std::any_of(g_with.begin(), g_with.end(), sentAway))
    {
        LetGo("sent to another settlement on the way");
        return;
    }
    void* a = LookupForm(g_who);
    settlers::Settler* s = settlers::Find(g_who);
    if (!a || !s || !Get3D(a) || settlers::IsDead(a) || !s->work.empty() || settle::Cond(settle::InCombat(), a) != 0 ||
        settle::Cond(settle::InCombat(), p) != 0 || now - g_since > 60000)
    {
        LetGo("doesn't get to ask");
        g_wait = now + 60000;
        return;
    }
    if (people::Dist3(a, p) < 160.f)
    {
        if (busy)
            return;
        RunCmd(a, "Look player");
        RunCmd(a, "SayTo player 000000D2");  // a hello in its own voice
        const UInt32 who = g_look = g_who;
        const int others = (int)g_with.size();
        LetGo("asks for work");
        Question(who, others);
        g_wait = ~0u;  // one a visit
        return;
    }
    void* m = g_mark ? LookupForm(g_mark) : nullptr;
    if (!m || people::Dist3(m, p) > 100.f)  // the player walked on
    {
        SendTo(a, RefPos(p));
        for (UInt32 id : g_with)
            if (void* o = LookupForm(id))
                SendTo(o, RefPos(p));
    }
}

void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu)
        g_who = g_mark = g_look = 0, g_with.clear(), g_wait = 0, g_visit = -1, settlers::g_askHeld.clear();
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)
{
    if (t[0] == "ws_ask")  // ws_ask [SETTLER]: who is on the way, and that settler's need, freshness and what it wears
    {
        modlab::Out("ws_ask: who %08X with %u asked %d gear %d talking %d", g_who, (unsigned)g_with.size(), g_asked, g_gear,
                    command::Talking() ? 1 : 0);
        modlab::Value("ws_ask_with", (float)g_with.size());
        modlab::Value("ws_ask_who", (float)(g_who & 0xFFFFFF));
        modlab::Value("ws_ask_mark", (float)(g_mark & 0xFFFFFF));
        modlab::Value("ws_ask_asked", (float)g_asked);
        modlab::Value("ws_ask_talking", command::Talking() ? 1.f : 0.f);
        void* a = t.size() > 1 ? ResolveRefToken(t[1]) : nullptr;
        if (settlers::Settler* s = a ? settlers::Find(FormID(a)) : nullptr)
        {
            modlab::Out("ws_ask_settler: %08X fresh %d need %d", s->ref, s->fresh ? 1 : 0, (int)NeedOf(settlers::SiteOf(*s)));
            modlab::Value("ws_ask_looks", settlers::LooksAt(a) ? 1.f : 0.f);
            for (const trade::StockLine& l : trade::Stock(a))
            {
                void* f = LookupForm(l.id);
                // its extra list with "worn" (0x004bfda0 on the reference's inventory changes, 0x004bf220)
                void* inv = ((void*(__cdecl*)(void*))0x004bf220)(a);
                void* worn = inv ? ((void*(__thiscall*)(void*, void*, bool))0x004bfda0)(inv, f, false) : nullptr;
                modlab::Out("ws_ask_item: %08X type %02X count %d worn %d", l.id, l.type, l.count, worn ? 1 : 0);
            }
        }
        return 1;
    }
    if (t[0] == "ws_ask_quiet" && t.size() >= 2)
        return g_quiet = t[1] != "0", 1;
    if (t[0] == "ws_ask_fresh" && t.size() >= 2)  // SETTLER [0]: as one the beacon drew; 0: one that has asked
    {
        void* a = ResolveRefToken(t[1]);
        if (settlers::Settler* s = a ? settlers::Find(FormID(a)) : nullptr)
            s->fresh = t.size() < 3 || t[2] != "0", g_wait = 0;
        return 1;
    }
    return 0;
}
#endif
}  // namespace ask
