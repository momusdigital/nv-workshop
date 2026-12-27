// ws_viewkey.inc: build mode from anywhere in a settlement, by holding the view key (24 Dec, the parity reviews).
// Included after ws_command.inc (it reads settlers:: for the player's seat); ws_menu.inc installs it and ticks it.
//
// Fallout 4 1.10.163, TogglePOVHandler::HandleEvent 0x140f4a270:
// - at the press it looks for a workshop: Workshop::FindNearbyWorkshop 0x1401ee670, the one whose location the player is
//   in; none while workshop mode is on already, or while it is blocked (its script blocks it until it is the player's)
// - with one near, holding the key gives no vanity camera; held fEnterWorkshopDelay (0x14379a870: 1.5 s) and not seated
//   (GetSitSleepState 0), StartNearbyWorkshop 0x1401ee6f0 opens it, and this press no longer switches the view
// New Vegas: the player's update (0x0093e860) reads control 13 (F by default) at 0x942c4d (pressed), 0x942c5d (held) and
// 0x942d14 (released). A press puts the third-person view on at once and starts the orbiting camera; a release within
// fVanityModeDelay puts first person on when the press came in third. In a settlement of the player's those reads get
// "no" for the whole press, the view switches at the release instead, and outside one nothing changes.
namespace menu
{
const DWORD kViewHoldMs = 1500;  // fEnterWorkshopDelay
struct ViewKey
{
    bool ours = false;    // this press is kept from the game
    bool fired = false;   // it opened build mode (or was refused): its release does nothing
    bool open = false;    // to open on the next tick (never inside the player's own update)
    int site = -1;
    DWORD at = 0;
    int opens = 0, taps = 0;  // tests
} g_view;

// F4's FindNearbyWorkshop with the status "none": the settlement the player stands in, theirs, its workbench there
int ViewSite()
{
    const int s = settle::Current();
    if (s < 0 || !settle::Owned(s) || g.buildMode || g_hold.active || PipState() != 0 || !WorkbenchOf(s))
        return -1;
    return s;
}

// what the game asks before it acts on the key (0x942c6a to 0x942c94): the view switch not disabled by a script, no
// console, and 0x011a3b31 (the vanity camera allowed)
bool ViewAllowed()
{
    char* p = (char*)Player();
    return p && !(*(UInt32*)(p + 0x680) & 0x10) && !((bool(__cdecl*)())0x00702360)() && *(bool*)0x011A3B31;
}

ControlFn g_viewOrig[3] = {};
bool g_viewOn = false;  // all three reads are ours: a press kept from the game must see its release
template <int kState>  // 1 pressed, 0 held, 2 released, in the order the game asks
int __fastcall ViewHook(void* in, void* /*edx*/, int control, int state)
{
    const int r = g_viewOrig[kState](in, control, state);
    if (kState == 1 && r)
    {
        g_view.site = g_viewOn && ViewAllowed() ? ViewSite() : -1;
        g_view.ours = g_view.site >= 0;
        g_view.fired = g_view.open = false;
        g_view.at = GetTickCount();
    }
    if (!g_view.ours)
        return r;
    if (kState == 0 && r && !g_view.fired && GetTickCount() - g_view.at >= kViewHoldMs)
        g_view.fired = g_view.open = true;
    if (kState == 2 && r)  // (asked every frame of the press: the two before it were answered "no")
    {
        g_view.ours = false;
        if (!g_view.fired && ViewAllowed())
        {
            char* p = (char*)Player();
            ((bool(__thiscall*)(void*, bool))0x00950110)(p, *(bool*)(p + 0x64B));  // third person: to first, and back
            p[0x64D] = p[0x64E] = 0;  // as the game's release does (0x942dce)
            ++g_view.taps;
        }
    }
    return 0;
}

void InstallViewKey()
{
    static const char* const what = "holding the view key does not open build mode";
    g_viewOn = patches::Call(0x00942C4D, 0x00A24660, (void*)&ViewHook<1>, (void**)&g_viewOrig[1], what) &
               patches::Call(0x00942C5D, 0x00A24660, (void*)&ViewHook<0>, (void**)&g_viewOrig[0], what) &
               patches::Call(0x00942D14, 0x00A24660, (void*)&ViewHook<2>, (void**)&g_viewOrig[2], what);
}

void ViewKeyReset() { g_view.ours = g_view.fired = g_view.open = false; }

void ViewKeyTick()
{
    if (!g_view.open)
        return;
    g_view.open = false;
    const int s = ViewSite();
    if (s < 0 || s != g_view.site || settlers::Sitting(Player()) || settlers::Sleeping(Player()))
        return;
    ++g_view.opens;
    g.openSite = s;
    Log("menu: the view key held %u ms at settlement %d: build mode", (unsigned)(GetTickCount() - g_view.at), s);
    Open();
}

#ifdef NVWS_TESTBUS
void ViewKeyValues()
{
    modlab::Value("ws_viewkey_opens", (float)g_view.opens);
    modlab::Value("ws_viewkey_taps", (float)g_view.taps);
    modlab::Out("ws_viewkey: allowed %d (%02X), site %d of %d, owned %d, bench %d", (int)ViewAllowed(), *(UInt8*)0x011A3B31, ViewSite(),
                settle::Current(), settle::Current() >= 0 ? (int)settle::Owned(settle::Current()) : -1,
                settle::Current() >= 0 && WorkbenchOf(settle::Current()) ? 1 : 0);
    modlab::Value("ws_viewkey_third", *(bool*)((char*)Player() + 0x64B) ? 1.f : 0.f);
}
#endif
}  // namespace menu
