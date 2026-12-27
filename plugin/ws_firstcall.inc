// ws_firstcall.inc: a settlement's first recruitment beacon brings settlers at once, and the first settler of an empty
// settlement sets its happiness. Included after ws_daily.inc, inside nvworkshop.cpp's anonymous namespace.
//
// F4: UpdateRadioObject (wp 1405-1437) sends WorkshopEventRadioBeacon for a beacon that is on and powered, while its
// workshop's RadioBeaconFirstRecruit is false. The quest it starts (WorkshopRadioBeaconRecruit 00176327: its only
// condition is a workshop that isn't type 02) waits RandomFloat(0.2, 0.5) game hours, brings its settlers through
// CreateActorPUBLIC, wherever the player is and whatever the beacon does meanwhile, and sets the flag. So once per
// settlement. The daily roll (ws 516-538) is beside it, unchanged. Counts and hours: ws_daily_map.h FirstCall.
// New Vegas's settlers walk in from where Recruit puts them (F4: the attack marker of the settlement).
namespace wsdaily
{
int g_firstCalls = 0;    // tests: beacons answered
int g_firstCame = 0;     // tests: happiness set by a first settler outside the daily update
bool g_callHold = false;  // tests (ws_daily_firstcall hold): a first beacon counts as answered

// ResetHappiness (wp 1246-1254) at site i, whose first settler is in g_settlers now
void FirstCame(int i)
{
    At at(i);
    settlers::Recalculate();
    const float before = settlers::g_happy;
    nvws::daily::Carry c = g_carry;
    stores::In(i, c);
    nvws::daily::FirstSettlerCame(TotalsFrom(settlers::g_tot, i), settlers::g_happy, Charisma(), c);
    g_carry.happinessModifier = c.happinessModifier, g_carry.daysSinceLastAttack = c.daysSinceLastAttack;
    g_carry.happinessTarget = c.happinessTarget, g_carry.missingBeds = c.missingBeds;
    Save();
    ++g_firstCame;
    Log("daily: %s has its first settler: happiness %.0f -> %.0f (the target it earns now, 20 at least)", NameOf(i),
        before, settlers::g_happy);
}

// a settler for site i outside its daily update (CreateActorPUBLIC, wp 780-815)
UInt32 Arrival(int i)
{
    At at(i);
    const bool first = Empty(i);
    const UInt32 ref = settlers::Recruit();
    if (!ref)
        return 0;
    AfterRecruit(ref, 1 + std::min(99, (int)(Die() * 100.f)) <= nvws::settlement::kRecruitmentGuardChance);  // wp 796
    if (first)
        FirstCame(i);
    settlers::Recalculate();
    WriteVars();
    return ref;
}

// a working beacon stands in site i (Recalculate's radio, without the rest of it)
bool BeaconOn(int i)
{
    bool on = false;
    build::ForEachPlaced([&](void* f) {
        const settlers::Rating* r = on ? nullptr : settlers::RateOf(f);
        on = on || (r && r->radio > 0 && settlers::SiteOfRef(f) == i && (!r->power || settlers::Powered(f)));
    });
    return on;
}

// each second, for the selected site i (Tick)
void FirstCall(int i, bool here)
{
    nvws::daily::Site& s = g_sites[i];
    if (s.beacon < 0)  // a save from before this: settlers there already answered its beacon
        s.beacon = HasSettlers(i) ? 1 : 0;
    if (s.beacon > 0)
        return;
    const double now = settlers::DaysPassed();
    if (s.beaconAt <= 0)
    {
        if (!here || !BeaconOn(i))  // a beacon starts working with the player there
            return;
        if (g_callHold)
        {
            s.beacon = 1;
            return;
        }
        s.beaconAt = now + nvws::daily::FirstCallHours(Die()) / 24.0;
        Log("daily: %s: its first beacon is on: settlers in %.2f game hours", NameOf(i), (s.beaconAt - now) * 24.0);
        return;
    }
    if (now < s.beaconAt || settle::LoadSettling())  // 51j: no settler placed until a load's cells settle
        return;
    const int n = nvws::daily::FirstCallCount(1 + std::min(99, (int)(Die() * 100.f)));
    int came = 0;
    for (int k = 0; k < n; ++k)
        came += Arrival(i) != 0;
    g_sites[i].beacon = 1, g_sites[i].beaconAt = 0;
    ++g_firstCalls;
    Log("daily: %s: the first beacon brought %d of %d settlers", NameOf(i), came, n);
}

#ifdef NVWS_TESTBUS
// ws_daily_firstcall: what the selected site's is; hold | go: first beacons count as answered |
// bring settlers again; new: as never answered;
// due: the settlers come now
int FirstCallVerb(const std::vector<std::string>& t)
{
    nvws::daily::Site& s = g_sites[g_at];
    if (t.size() >= 2)
    {
        if (t[1] == "hold" || t[1] == "go")
            g_callHold = t[1] == "hold";
        else if (t[1] == "new")
            s.beacon = 0, s.beaconAt = 0;
        else if (t[1] == "due" && s.beaconAt > 0)
            s.beaconAt = settlers::DaysPassed() - 1e-4;
    }
    const float h = s.beaconAt > 0 ? (float)((s.beaconAt - settlers::DaysPassed()) * 24.0) : -1.f;
    modlab::Out("ws_daily_firstcall: %s: answered %d, due in %.3f h, calls %d, first settlers %d, sinceattack %d",
                NameOf(g_at), s.beacon, h, g_firstCalls, g_firstCame, g_carry.daysSinceLastAttack);
    modlab::Value("ws_daily_firstcall", (float)s.beacon);
    modlab::Value("ws_daily_firstcall_h", h);
    modlab::Value("ws_daily_firstcalls", (float)g_firstCalls);
    return 1;
}
#endif
}  // namespace wsdaily
