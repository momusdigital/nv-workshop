// ws_raidquest.inc: the map objective of a settlement under attack while the player is away (24 Dec, the parity reviews).
// Included by nvworkshop.cpp before ws_attack.inc, whose AwayTick and Finish call it.
//
// F4's attack quest: stage 20 with the workshop not loaded shows objective 10, aimed at the settlement; stage 1000, if it
// is shown, completes or fails it with the message. New Vegas's objectives have no failed state: a lost one is taken down.
// The quest is NVWorkshop.esp's NVWSRaids (tools/raidquest_esp.py): one objective per settlement, numbered by its map
// marker's id. The game saves which are shown; nothing here is saved, and Check takes down one with no attack behind it.
namespace raidquest
{
const UInt32 kQuest = 0xFE00FE00;
int g_shows = 0, g_dones = 0, g_hides = 0;  // tests

// the objective's state bits: 1 shown, 2 completed (BGSQuestObjective, read as SetObjectiveDisplayed 0x005d7d30 does); -1
// when the esp has no such objective (an older NVWorkshop.esp)
int State(int site)
{
    const settle::Settlement* s = settle::Get(site);
    const UInt32 id = ModID(kQuest);
    void* q = s && s->marker && (id >> 24) != 0xFE ? LookupForm(id) : nullptr;
    void* o = q ? ((void*(__thiscall*)(void*, int))0x0060C8E0)(q, (int)(s->marker & 0xFFFFFF)) : nullptr;
    if (!o)
        return -1;
    return (((bool(__thiscall*)(void*))0x005A5E70)(o) ? 1 : 0) | (((bool(__thiscall*)(void*))0x005A5DC0)(o) ? 2 : 0);
}
void Run(const char* what, int site, int v)
{
    RunCmd(nullptr, "%s %08X %d %d", what, ModID(kQuest), (int)(settle::Get(site)->marker & 0xFFFFFF), v);
}
void Show(int site)
{
    if (State(site) < 0)
        return;
    Run("SetObjectiveCompleted", site, 0);  // the last raid's: a completed one isn't shown again as it is
    Run("SetObjectiveDisplayed", site, 1);
    ++g_shows;
}
// the attack is over; true when its objective was up
bool End(int site, bool won)
{
    if (State(site) != 1)
        return false;
    Run(won ? "SetObjectiveCompleted" : "SetObjectiveDisplayed", site, won ? 1 : 0);
    ++(won ? g_dones : g_hides);
    return true;
}
// shown with no attack behind it (an older save's, a settlement lost): down
void Check(int site, bool attacked)
{
    if (!attacked && State(site) == 1)
        End(site, false);
}
}  // namespace raidquest
