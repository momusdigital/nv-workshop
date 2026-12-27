// ws_patches.inc: every change the plugin makes to the game's code, in one table: where, what the player misses without it,
// installed or not and why. All are made by the time xNVSE has loaded every plugin (PostLoad), so what couldn't be is known
// at the main menu: one message there says what doesn't work because of it (Problem, Tick). A place that doesn't hold what
// it should (another plugin's change), or that can't be written, is left as it is.
// Another plugin's own redirect in the same place is followed where ours calls on to what was there (Call, and Detour with
// `follow`); where ours takes the game's function's place (Own, Detour, Bytes) it is a failure.

namespace patches
{
struct Site
{
    DWORD at;
    const char* what;   // what the player misses without it, in plain words; null: the test build's own watching
    std::string why;    // not installed: why
    UInt8 now[5];       // what we put there
    UInt8 n;
};
std::vector<Site> g_sites;
#ifdef NVWS_TESTBUS
std::set<DWORD> g_locked;  // tests: places that can't be written (Spoil)
std::vector<std::pair<DWORD, DWORD>> g_later;  // tests: calls written over once the main menu stands, and where they go
bool g_noMenu = false;     // tests: as if the main menu never stood
#endif

bool Done(DWORD at, const char* what, const char* why, UInt8 n = 5)  // why: null when it is installed; n: bytes we wrote
{
    Site s = {at, what, why ? why : "", {}, 0};
    if (!why)
        memcpy(s.now, (void*)at, s.n = n);
    else
    {
        const UInt8* b = (const UInt8*)at;
        Log("patch: %08X (%s) not installed: %s; it holds %02X %02X %02X %02X %02X", (unsigned)at, what ? what : "a test's watch", why, b[0], b[1], b[2], b[3], b[4]);
    }
    g_sites.push_back(s);
    return !why;
}
bool Write(DWORD at, const void* bytes, size_t n)
{
#ifdef NVWS_TESTBUS
    if (g_locked.count(at))
        return false;
#endif
    DWORD old;
    if (!VirtualProtect((void*)at, n, PAGE_EXECUTE_READWRITE, &old))
        return false;
    memcpy((void*)at, bytes, n);
    VirtualProtect((void*)at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, n);
    return true;
}
inline DWORD Target(DWORD at) { return at + 5 + *(DWORD*)(at + 1); }  // of the E8 or E9 at `at`
inline bool Calls(DWORD at, DWORD to) { return *(UInt8*)at == 0xE8 && Target(at) == to; }

const char* const kChanged = "it isn't the game's own code (another plugin's change?)";
const char* const kNoWrite = "it can't be written";

// The call at `at` goes to `to`, which calls what the call went to before (*orig): the game's `expect`, or another plugin's
// hook in its place, which takes the same arguments.
bool Call(DWORD at, DWORD expect, void* to, void** orig, const char* what)
{
    if (*(UInt8*)at != 0xE8)
        return Done(at, what, kChanged);
    const DWORD was = Target(at), rel = (DWORD)to - (at + 5);
    *orig = (void*)was;
    if (!Write(at + 1, &rel, 4))
        return Done(at, what, kNoWrite);
    if (was != expect)
        Log("patch: %08X called %08X, not the game's %08X: another plugin's, called after ours", (unsigned)at, (unsigned)was, (unsigned)expect);
    return Done(at, what, nullptr);
}
// The call at `at` goes to `to`, which does what the game's `expect` did: only over the game's own.
bool Own(DWORD at, DWORD expect, void* to, const char* what)
{
    void* orig;
    return Calls(at, expect) ? Call(at, expect, to, &orig, what) : Done(at, what, kChanged);
}
// The function (or place) at `at`, whose first n >= 5 bytes are `want`, goes to `to`. *orig: a way to run it as it was; orig
// null: ours takes its place. follow: another plugin's jump there is no failure, ours comes first and *orig is theirs.
bool Detour(DWORD at, const UInt8* want, size_t n, void* to, void** orig, const char* what, bool follow = false)
{
    UInt8 put[16];
    memset(put, 0x90, sizeof put);
    put[0] = 0xE9;
    *(DWORD*)(put + 1) = (DWORD)to - (at + 5);
    if (follow && *(UInt8*)at == 0xE9)
    {
        *orig = (void*)Target(at);
        Log("patch: %08X jumps to %08X: another plugin's, called after ours", (unsigned)at, (unsigned)Target(at));
        n = 5;
    }
    else if (memcmp((void*)at, want, n) != 0)
        return Done(at, what, kChanged);
    else if (orig)
    {
        UInt8* tramp = (UInt8*)VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!tramp)
            return Done(at, what, "no memory");
        memcpy(tramp, want, n);
        tramp[n] = 0xE9;
        *(DWORD*)(tramp + n + 1) = at + n - (DWORD)(tramp + n + 5);
        *orig = tramp;
    }
    return Done(at, what, Write(at, put, n) ? nullptr : kNoWrite);
}
// The n bytes at `at`, `want` until now, become `put`.
bool Bytes(DWORD at, const UInt8* want, const UInt8* put, size_t n, const char* what)
{
    if (memcmp((void*)at, want, n) != 0)
        return Done(at, what, kChanged);
    return Done(at, what, Write(at, put, n) ? nullptr : kNoWrite);
}
// The function pointer at `at` (a class's table) becomes `to`, which calls the one before (*orig).
bool Slot(DWORD at, DWORD expect, void* to, void** orig, const char* what)
{
    *orig = *(void**)at;
    if (*(DWORD*)at != expect)
        Log("patch: %08X held %08X, not the game's %08X: another plugin's, called after ours", (unsigned)at, (unsigned)*(DWORD*)at, (unsigned)expect);
    return Done(at, what, Write(at, &to, 4) ? nullptr : kNoWrite, 4);
}

// Another plugin may write over a place later, from the game's own loop. Looked at again before the message: a call named to Keep
// is taken back, theirs called after ours; any other counts as not made.
struct Kept
{
    DWORD at;
    void* to;
    void** orig;
};
std::vector<Kept> g_kept;
void Keep(DWORD at, void* to, void** orig) { g_kept.push_back({at, to, orig}); }
void LookAgain()
{
    for (Site& s : g_sites)
    {
        if (!s.why.empty() || !memcmp((void*)s.at, s.now, s.n))
            continue;
        const auto k = std::find_if(g_kept.begin(), g_kept.end(), [&](const Kept& e) { return e.at == s.at; });
        if (k != g_kept.end() && *(UInt8*)s.at == 0xE8)
        {
            const DWORD was = Target(s.at), rel = (DWORD)k->to - (s.at + 5);
            void* const before = *k->orig;
            *k->orig = (void*)was;
            if (Write(s.at + 1, &rel, 4))
            {
                Log("patch: %08X was written over, a call of %08X: ours again, that one after it", (unsigned)s.at, (unsigned)was);
                continue;
            }
            *k->orig = before;
        }
        s.why = "another plugin wrote over it later";
        Log("patch: %08X (%s): %s", (unsigned)s.at, s.what ? s.what : "a test's watch", s.why.c_str());
    }
}

// What doesn't work because of the places not changed, for the player; empty when all is well.
std::string Problem()
{
    std::vector<const char*> miss;
    for (const Site& s : g_sites)
        if (s.what && !s.why.empty() && std::find_if(miss.begin(), miss.end(), [&](const char* m) { return !strcmp(m, s.what); }) == miss.end())
            miss.push_back(s.what);
    if (miss.empty())
        return "";
    std::string t = "NV Workshop could not make all of its changes to the game. Another mod probably changes the same places. "
                    "The rest works, but this may go wrong:\n";
    const size_t kMost = 6;  // (what fits in the game's box)
    for (size_t i = 0; i < miss.size() && i < kMost; ++i)
        t += std::string("\n- ") + miss[i];
    if (miss.size() > kMost)
        t += "\n- and " + std::to_string(miss.size() - kMost) + " more";
    return t + "\n\nNVWorkshop.log in the game's folder names the places.";
}

// the game's button dialog with "OK" and no callback, as its own "controller lost" box (0x0070C5AA); false: not now
bool Box(const std::string& t)
{
    return !((bool(__cdecl*)(UInt32))0x00702450)(1001) &&  // IsMenuActive: another box is up: after it
           ((bool(__cdecl*)(const char*, const char*, const char*, void (*)(), int, int, float, float, ...))0x00703E80)(
               t.c_str(), nullptr, nullptr, nullptr, 0, 0x17, 0.f, 0.f, "OK", nullptr);
}
bool g_shown = false;
void Tick()  // each frame outside the world: the message, once, when the main menu stands
{
    static bool done = false;
    if (done || !((bool(__cdecl*)(UInt32))0x00702450)(1013))  // StartMenu
        return;
#ifdef NVWS_TESTBUS
    if (g_noMenu)
        return;
    for (const auto& l : g_later)
    {
        UInt8* stub = (UInt8*)VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        stub[0] = 0xE9, *(DWORD*)(stub + 1) = l.second - (DWORD)(stub + 5);
        const DWORD rel = (DWORD)stub - (l.first + 5);
        Write(l.first + 1, &rel, 4);
    }
    g_later.clear();
#endif
    LookAgain();
    const std::string t = Problem();
    done = t.empty() || Box(t);
    g_shown = done && !t.empty();
    if (g_shown)
        Log("patch: shown at the main menu: %s", t.c_str());
}

#ifdef NVWS_TESTBUS
// Tests: LLBus\spoil, read before anything is patched, one place a line, makes it as another plugin would leave it:
//   ADDR call        the call there goes through a stub of another plugin (which calls on)
//   ADDR jump N      the function there starts with another plugin's jump (its first N bytes run from a copy)
//   ADDR byte I XX   byte I is XX
//   ADDR locked      it can't be written
//   ADDR later T     the call there goes to T, past ours, once the main menu stands (as lStewieAl's Tweaks does)
//   0 nomenu         the main menu is never seen (a game started straight into a save)
void Spoil()
{
    FILE* f = fopen((g_dir + "LLBus\\spoil").c_str(), "r");
    if (!f)
        return;
    char line[80], how[16];
    while (fgets(line, sizeof line, f))
    {
        unsigned at = 0, a = 0, b = 0;
        if (sscanf(line, "%x %15s", &at, how) != 2)
            continue;
        UInt8* stub = (UInt8*)VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        const DWORD rel = (DWORD)stub - (at + 5);
        const bool jump = !strcmp(how, "jump");
        bool ok = true;
        if (!strcmp(how, "locked"))
            g_locked.insert(at), g_locked.insert(at + 1);
        else if (!strcmp(how, "later") && sscanf(line, "%*x %*s %x", &a) == 1)
            g_later.push_back({at, a});
        else if (!strcmp(how, "nomenu"))
            g_noMenu = true;
        else if (!strcmp(how, "byte") && sscanf(line, "%*x %*s %u %x", &a, &b) == 2)
            ok = Write(at + a, &b, 1);
        else if ((jump && sscanf(line, "%*x %*s %u", &a) == 1 && a >= 5 && a < 27) || (!strcmp(how, "call") && *(UInt8*)at == 0xE8))
        {
            if (jump)
                memcpy(stub, (void*)at, a);
            stub[jump ? a : 0] = 0xE9;
            *(DWORD*)(stub + (jump ? a : 0) + 1) = (jump ? at + a : Target(at)) - (DWORD)(stub + (jump ? a : 0) + 5);
            const UInt8 e9 = 0xE9;
            ok = Write(at + 1, &rel, 4) && (!jump || Write(at, &e9, 1));
        }
        else
            ok = false;
        Log("patch: spoiled for a test: %08X %s%s", at, how, ok ? "" : ": FAILED");
    }
    fclose(f);
}
int Verb(const std::vector<std::string>& t)  // ws_patches: the table, and whether each place still holds what we put there
{
    if (t[0] != "ws_patches")
        return 0;
    int on = 0, off = 0, lost = 0;
    for (const Site& s : g_sites)
    {
        const bool ours = s.why.empty() && !memcmp((void*)s.at, s.now, s.n);
        ++(s.why.empty() ? on : off), lost += s.why.empty() && !ours;
        modlab::Out("ws_patches %08X %s: %s", (unsigned)s.at, !s.why.empty() ? s.why.c_str() : ours ? "on" : "ON, BUT WRITTEN OVER SINCE",
                    s.what ? s.what : "(the test build's own)");
    }
    modlab::Value("ws_patches_on", (float)on);
    modlab::Value("ws_patches_off", (float)off);
    modlab::Value("ws_patches_lost", (float)lost);
    modlab::Value("ws_patches_box", ((bool(__cdecl*)(UInt32))0x00702450)(1001) ? 1.f : 0.f);  // a message box is up
    modlab::Out("ws_patches_problem: %s", Problem().empty() ? "none" : "one");
    return 1;
}
#endif
}  // namespace patches
