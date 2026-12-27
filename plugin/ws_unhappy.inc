// ws_unhappy.inc: a settlement whose people stay unhappy is lost (ws_unhappy_map.h has Fallout 4's rule). Included after
// ws_firstcall.inc, inside nvworkshop.cpp's anonymous namespace.
//
// Only a settlement with an `@canlose` line in clutter.txt (tools/clutterfile.py CAN_LOSE) can be lost, and none has one:
// Fallout 4 allows it on 12 of its 30 workshops, and every New Vegas one starts empty.
// SetOwnedByPlayer(False) (ws 335-354): the message, the supply lines from and to it end. Its people stay and its daily
// updates go on. (FarmDiscountFaction and WorkshopPlayerLostControl, for the Minutemen's quests: no counterpart.) Its
// workbench takes it back, as an unclaimed one (CheckOwnership, ws 268-271).
namespace supply
{
int EndLinesOf(int site);  // ws_supply.inc: ClearCaravansFromWorkshopPUBLIC (wp 1049-1065)
}
namespace wsdaily
{
int g_warnings = 0, g_losses = 0;  // tests

void Lose(int i)
{
    if (!settle::Owned(i))
        return;
    settle::St(i).owned = false, settle::St(i).lost = true;
    ++g_losses;
    const int lines = supply::EndLinesOf(i);
    settlers::Msg("%s is no longer yours: its people have had enough.", NameOf(i));
    Log("daily: %s is lost (happiness %.0f, target %.1f): %d supply lines ended", NameOf(i), g_sites[i].happy,
        g_sites[i].carry.happinessTarget, lines);
}

// the selected site's day is over (RunDay), which moved its modifier from `before` to `after`
void UnhappyDay(int i, int before, int after)
{
    const settle::Settlement* s = settle::Get(i);
    if (!s || settlers::g_tot.pop <= 0)
        return;
    Save();
    nvws::daily::Site& d = g_sites[i];
    const nvws::unhappy::What w = nvws::unhappy::AfterUpdate(s->canLose, settle::Owned(i), d.happy, d.warned);
    if (w == nvws::unhappy::kWarning)
    {
        ++g_warnings;
        settlers::Msg("The people of %s are very unhappy. If nothing changes, you will lose the settlement.", NameOf(i));
        Log("daily: %s warned (happiness %.0f)", NameOf(i), d.happy);
    }
    if (w == nvws::unhappy::kLost ||
        nvws::unhappy::LostByDay(s->canLose, settle::Owned(i), d.carry.happinessTarget, before, after, settlers::g_tot.pop))
        Lose(i);
}

// a settler of site i died: its modifier changed by `change` (ws_daily.inc SettlerDied, which saved the site)
void UnhappyDeath(int i, float change)
{
    const settle::Settlement* s = settle::Get(i);
    if (s && nvws::unhappy::LostByModifier(s->canLose, settle::Owned(i), g_sites[i].carry.happinessTarget, change,
                                           HasSettlers(i) ? 1 : 0))
        Lose(i);
}

// each second, for the selected site i: taken back at its workbench
void UnhappyTick(int i)
{
    if (!settle::Owned(i) || !settle::St(i).lost)
        return;
    settle::St(i).lost = false;
    nvws::unhappy::TakenBack(settlers::g_happy, g_carry.happinessTarget);
    Save();
    Log("daily: %s is yours again: happiness %.0f", NameOf(i), settlers::g_happy);
}

#ifdef NVWS_TESTBUS
// ws_daily_unhappy [allow 0|1]: the selected site: can it be lost, warned, owned, lost (allow: as an @canlose line)
int UnhappyVerb(const std::vector<std::string>& t)
{
    settle::Load();
    if (t.size() >= 3 && t[1] == "allow" && g_at >= 0 && g_at < (int)settle::g_all.size())
        settle::g_all[g_at].canLose = atoi(t[2].c_str()) != 0;
    const settle::Settlement* s = settle::Get(g_at);
    modlab::Out("ws_daily_unhappy: %s: can be lost %d, warned %d, owned %d, lost %d, warnings %d, losses %d", NameOf(g_at),
                s && s->canLose ? 1 : 0, (int)g_sites[g_at].warned, (int)settle::Owned(g_at), (int)settle::St(g_at).lost,
                g_warnings, g_losses);
    return 1;
}
#endif
}  // namespace wsdaily
