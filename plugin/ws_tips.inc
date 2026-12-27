// ws_tips.inc: Fallout 4's workshop lessons (24 Dec, the player review's row 26). Included last: reads menuinfo::, settlers::, power::.
//
// Fallout 4: quest WorkshopTutorial (001A5096), WorkshopTutorialScript: ten lessons, each once in a playthrough, set off by
// what happens at a workshop (built, assigned, damaged, powered, menu opened). A lesson has one or two steps: messages when
// a step starts, a reminder in the workshop menu while it is open, a message at the end. Lessons that exclude each other (0
// and 1, 2 and 3, 4 and 5) end together. A step open in one workshop starts over when something happens in another
// (RollBackTutorial). The texts are ours. Fallout 4 shows "run a wire" as lesson 2's second message, by mistake: ours says
// how to give the job.
// APPROX(tips-pace): the reminder comes back every 45 s and at most four times; Fallout 4's comes every 10 s without end,
// and New Vegas shows it in the corner where the game's own messages go.
//
// Data\NVSE\Plugins\NVWorkshop.ini, [Tips] bShow=0 turns them off. Test builds: off unless bShow=2, or by ws_tips 1.
// Which are done goes into <save>.nvws ("tips").
namespace tips
{
enum Lesson { kNeedsPower, kGenerator, kNeedsWorker, kNoWorkers, kFood, kDefense, kDamage, kRaids, kHappy, kIntro, kLessons };
UInt32 g_done = 0;
int g_open = -1, g_step = 0, g_site = -1;  // one of the first four, waiting for its next step
int g_reminded = 0, g_poweredThen = 0;
DWORD g_nextReminder = 0, g_introAt = 0;
int g_shown = 0;  // tests
std::vector<UInt32> g_built;           // placed since the last look
std::map<UInt32, size_t> g_jobs;       // settler -> how many jobs it had
bool g_fresh = true;                   // the jobs aren't counted yet (a load)

int Setting()
{
    static int v = -1;
    if (v < 0)
        v = GetPrivateProfileIntA("Tips", "bShow", 1, (g_dir + "Data\\NVSE\\Plugins\\NVWorkshop.ini").c_str());
    return v;
}
#ifdef NVWS_TESTBUS
int g_force = -1;
bool On() { return g_force >= 0 ? g_force != 0 : Setting() == 2; }
#else
bool On() { return Setting() != 0; }
#endif

bool Done(int l) { return (g_done >> l & 1) != 0; }
void Say(const char* text, float secs)
{
    ++g_shown;
    Log("tips: %s", text);
    ((bool(__cdecl*)(const char*, UInt32, const char*, const char*, float, bool))0x007052f0)(text, 0, nullptr, nullptr, secs, false);
}
int PoweredUsers(int site)
{
    int n = 0;
    build::ForEachPlaced([&](void* f) {
        const power::Info* in = settle::At(RefPos(f)) == site ? menuinfo::PowerOf(FormID(BaseForm(f))) : nullptr;
        auto it = power::g_powered.find(FormID(f));
        n += in && in->needed > 0 && it != power::g_powered.end() && it->second ? 1 : 0;
    });
    return n;
}
void Finish(int l)
{
    static const int with[kLessons] = {kGenerator, kNeedsPower, kNoWorkers, kNeedsWorker, kDefense, kFood, -1, -1, -1, -1};
    g_done |= 1u << l;
    if (with[l] >= 0)
        g_done |= 1u << with[l];
    if (g_open == l || (g_open >= 0 && g_open == with[l]))
        g_open = -1;
    Log("tips: lesson %d done (%03X)", l, g_done);
}
void Start(int l, int step, int site)
{
    g_open = l, g_step = step, g_site = site, g_reminded = 0, g_nextReminder = GetTickCount() + 45000;
    if (step == 1)
    {
        g_poweredThen = PoweredUsers(site);
        Say("Now the wire: aim at the generator and press T, then press T on the piece that needs power.", 7.f);
        if (l == kNeedsPower)
            Say("Lights and other small things take power from a connector near them, without a wire.", 6.f);
    }
    else if (l == kNeedsPower)
        Say("This needs power. Build a generator and run a wire to it.", 6.f);
    else if (l == kGenerator)
        Say("That gives power. Build something that needs it, and wire the two together.", 6.f);
    else if (l == kNeedsWorker)
    {
        Say("This gives nothing until someone works it.", 5.f);
        Say("In build mode, press E on a settler, then E on the piece.", 6.f);
    }
    else
        Say("This needs someone to work it, and nobody lives here yet. A recruitment radio beacon brings people.", 7.f);
}
const char* Reminder()
{
    if (g_step == 1)
        return "Wire the generator to the piece that needs power (T).";
    return g_open == kNeedsPower ? "Build a generator." : g_open == kGenerator ? "Build something that needs power."
           : g_open == kNeedsWorker ? "Give a settler the job: E on the settler, then on the piece."
                                    : "Build a recruitment radio beacon and give it power.";
}

void Placed(void* ref)
{
    if (On() && g_built.size() < 32)
        g_built.push_back(FormID(ref));
}

void Built(void* f, int site)
{
    const UInt32 base = FormID(BaseForm(f));
    const power::Info* in = menuinfo::PowerOf(base);
    const settlers::Rating* r = menuinfo::RatingOf(base);
    const bool uses = in && in->needed > 0, makes = in && in->made > 0;
    if (g_open >= 0 && g_site != site)
        g_open = -1;  // RollBackTutorial
    if (g_open == kNeedsPower && g_step == 0 && makes)
        return Start(kNeedsPower, 1, site);
    if (g_open == kGenerator && g_step == 0 && uses)
        return Start(kGenerator, 1, site);
    if (r && r->safety > 0 && !Done(kRaids))
    {
        Say("Low defense draws raids. Keep it at least as high as food and water together.", 7.f);
        Finish(kRaids);
    }
    if (g_open >= 0)
        return;
    if (uses && !Done(kNeedsPower))
        Start(kNeedsPower, 0, site);
    else if (makes && !Done(kGenerator))
        Start(kGenerator, 0, site);
    else if (r && r->work && settlers::g_tot.pop > 0 && !Done(kNeedsWorker))
        Start(kNeedsWorker, 0, site);
    else if (r && r->work && settlers::g_tot.pop == 0 && settlers::g_tot.radio == 0 && !Done(kNoWorkers))
        Start(kNoWorkers, 0, site);
}

void Assigned(UInt32 piece)
{
    if (g_open == kNeedsWorker)
        Finish(kNeedsWorker);
    void* f = Done(kNoWorkers) ? LookupForm(piece) : nullptr;  // (Fallout 4: lesson 3 first, or 2, which ends it)
    const settlers::Rating* r = f && BaseForm(f) ? menuinfo::RatingOf(FormID(BaseForm(f))) : nullptr;
    if (!r || Done(kFood))
        return;
    const bool food = r->food > 0;
    if (!food && !(r->safety > 0))
        return;
    Say(food ? "One settler can work several crops, up to 6 food." : "One guard can keep several posts, up to 6 defense.", 5.f);
    Say(food ? "Plant more, and whoever has room takes them on without being told."
             : "Build more, and whoever has room takes them on without being told.", 6.f);
    Say(food ? "Guard posts work the same way, up to 6 defense." : "Crops work the same way, up to 6 food.", 5.f);
    Finish(food ? kFood : kDefense);
}

void Tick()
{
    static bool hooked = false;
    if (!hooked)
        hooked = true, build::AddPlacedHook(Placed);
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    if (now - last < 500)
        return;
    last = now;
    void* p = Player();
    if (!On() || g_done == (1u << kLessons) - 1 || !p || !ParentCell(p) || menu::MessageBoxOpen())
        return;
    const int here = settle::At(RefPos(p));
    if (here < 0 || !settle::Owned(here))
    {
        g_built.clear(), g_fresh = true, g_introAt = 0;
        return;
    }
    // the menu opened
    if (!menu::WorkshopOpen())
        g_introAt = 0;
    else if (!g_introAt)
        g_introAt = now;
    else if (now - g_introAt > 1000)
    {
        if (!Done(kIntro))
        {
            if (menu::Tell("Your workshop\n\nBuild, move and scrap anything of this settlement's. Choose a category and a piece with "
                           "the arrow keys. Green: it can stand there. Red: move it, or stand somewhere else.\n\nPieces are "
                           "made of parts. Junk in your bag and in the workbench is broken down for them as you build."))
                ++g_shown, Finish(kIntro), g_introAt = now + 20000;
            return;
        }
        if ((int)(now - g_introAt) > 1000 && settlers::g_tot.pop > 0 && !Done(kHappy))
        {
            Say("Everyone here needs food, water, a bed and a roof over it. The more of that, the happier the settlement.", 7.f);
            Say("Defense makes people happier too, and raids rarer.", 5.f);
            Finish(kHappy);
        }
    }
    std::vector<UInt32> built;
    built.swap(g_built);
    for (UInt32 id : built)
        if (void* f = LookupForm(id))
            if (BaseForm(f) && !build::IsGone(f) && settle::At(RefPos(f)) == here)
                Built(f, here);
    // jobs given
    std::map<UInt32, size_t> jobs;
    for (const settlers::Settler& s : settlers::g_settlers)
        if (settlers::SiteOf(s) == here)
        {
            jobs[s.ref] = s.work.size();
            auto it = g_jobs.find(s.ref);
            if (!g_fresh && s.work.size() > (it == g_jobs.end() ? 0 : it->second))
                Assigned(s.work.back());
        }
    g_jobs.swap(jobs), g_fresh = false;
    // something of the settlement's is broken
    static DWORD lastSlow = 0;
    if (now - lastSlow > 2000)
    {
        lastSlow = now;
        if (!Done(kDamage))
        {
            bool any = false;
            build::ForEachPlaced([&](void* f) { any = any || (power::Broken(FormID(f)) && settle::At(RefPos(f)) == here); });
            if (any)
            {
                Say("Something here is broken. It gives nothing until it is repaired.", 6.f);
                Say("In build mode, aim at it and press R. Your settlers mend things too, but that can take days.", 7.f);
                Finish(kDamage);
            }
        }
        if (g_open >= 0 && g_site == here && g_step == 1 && PoweredUsers(here) > g_poweredThen)
        {
            Say("It has power now. Well done.", 4.f);
            Finish(g_open);
        }
        else if (g_open == kNoWorkers && g_site == here && settlers::g_tot.radio > 0)
        {
            Say("While the beacon is on, new settlers may come, on any day.", 6.f);
            Finish(kNoWorkers);
        }
    }
    if (g_open >= 0 && g_site == here && menu::WorkshopOpen() && (int)(now - g_nextReminder) > 0 && g_reminded < 4)
        ++g_reminded, g_nextReminder = now + 45000, Say(Reminder(), 3.f);
}

// the save's section "tips": the lessons done, the one open, its step and settlement
void Write()
{
    const settle::Settlement* s = g_open >= 0 ? settle::Get(g_site) : nullptr;
    if (g_done || s)
        savefile::Begin("tips").Put("NVWorkshop tips 1\n%X %d %d %s\n", (unsigned)g_done, s ? g_open : -1, g_step,
                                    s ? s->id.c_str() : "-");
}
void Read()
{
    g_done = 0, g_open = -1, g_step = 0, g_site = -1, g_reminded = 0, g_poweredThen = 0, g_introAt = 0;
    g_built.clear(), g_jobs.clear(), g_fresh = true;
    auto f = savefile::Get("tips");
    if (!f)
        return;
    char line[160], id[64];
    unsigned done = 0;
    int open = -1, step = 0;
    if (f.Line(line, sizeof line) && f.Line(line, sizeof line) && sscanf(line, "%x %d %d %63s", &done, &open, &step, id) == 4)
    {
        g_done = done & ((1u << kLessons) - 1);
        if (open >= 0 && open < kFood && (g_site = settle::Find(id)) >= 0)
            g_open = open, g_step = step == 1 ? 1 : 0, g_nextReminder = GetTickCount() + 45000;
    }
    Log("tips: lessons done %03X, open %d", g_done, g_open);
}
void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_SaveGame)
        Write();
    else if (msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu)
        Read();
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t)
{
    if (t[0] != "ws_tips")  // ws_tips [0|1|built REF|break REF]: on or off, from the start; how they stand
        return 0;
    if (t.size() >= 3 && t[1] == "built")  // ws_tips built REF: put there by ws_build_put, which tells no one
    {
        if (void* r = ResolveRefToken(t[2]))
            Placed(r);
    }
    else if (t.size() >= 3 && t[1] == "break")  // ws_tips break REF: as shot to pieces
    {
        if (void* r = ResolveRefToken(t[2]))
            health::Destroy(r);
    }
    else if (t.size() >= 2)
        g_force = t[1] != "0", Read();
    modlab::Out("ws_tips: on %d done %03X open %d step %d shown %d", On() ? 1 : 0, g_done, g_open, g_step, g_shown);
    modlab::Value("ws_tips_done", (float)g_done);
    modlab::Value("ws_tips_open", (float)g_open);
    modlab::Value("ws_tips_step", (float)g_step);
    modlab::Value("ws_tips_shown", (float)g_shown);
    return 1;
}
#endif
}  // namespace tips
