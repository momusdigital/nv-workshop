// ws_refs.inc: the created refs (form ids FF......), in one list kept by the game itself.
//
// A created ref is found by its base or its place, and the game has no list to ask: until 25 Dec every question was a lookup of
// 65,536 ids in the game's form map, 94 of them in 10 s with nothing built (3.6 to 4.2 ms each, 15 at worst). Fallout 4's
// workshop keeps the lists it needs. Here the map itself is followed: one form goes into it at two places, the form's
// constructor (0x004835BE) and SetFormID (0x00485D24), both NiTMap::SetAt 0x00844700, and comes out at two, 0x00483CA3 (in
// 0x00483C70: the destructor, a form made temporary, a created form deleted) and SetFormID (0x00485C78), both RemoveKey
// 0x00405430. The other writers (0x0045DAB5, 0x00483B80) drop the whole map as the game ends. So the list has every
// created form from the moment the game can find it to the moment before its memory goes, whoever makes or frees it: a
// placement, a load, a new game, a cell reset, a freed id given out again (0x004696F0 sets it as the next, 0x00469800).
//
// A new form has no type and no base yet: it is looked at (Sort) on the main thread, at the next question. What is asked:
//   kDyn    objects and creatures with a base (pieces, wires, lights, markers, dropped things)
//   kOurs   those of them whose base is one of NVWorkshop.esp's, or an XMarker (a switch that is off keeps one)
//   kActor  people and creatures

namespace perf  // test builds: how often and how long the plugin works, by QueryPerformanceCounter
{
enum What { kTick, kSearch, kWalk, kPass, kLook, kKinds };
#ifdef NVWS_TESTBUS
struct Count
{
    unsigned n = 0;
    double total = 0, longest = 0;
    void Add(double ms) { ++n, total += ms, longest = std::max(longest, ms); }
};
Count g_count[kKinds];
std::map<std::string, Count> g_part;  // each part of the frame, charged where X87Guard already stands after it
LONGLONG Now()
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
// Subtracted as whole ticks, and only then made a float: the game keeps the x87 at 24 bits, where the milliseconds of a
// machine up for five days go in steps of 32.
double Ms(LONGLONG from)
{
    static LARGE_INTEGER freq = {};
    if (!freq.QuadPart)
        QueryPerformanceFrequency(&freq);
    return (double)(Now() - from) * 1000.0 / (double)freq.QuadPart;
}
LONGLONG g_since = Now(), g_partAt = 0;
struct Span
{
    What what;
    LONGLONG t0 = Now();
    explicit Span(What w) : what(w) {}
    ~Span() { g_count[what].Add(Ms(t0)); }
};
void Part(const char* after)
{
    if (after)
        g_part[after].Add(Ms(g_partAt));
    g_partAt = Now();
}
int Verb(const std::vector<std::string>& t)  // ws_perf [reset]: each kind's calls, total and longest since the last reset
{
    if (t[0] != "ws_perf")
        return 0;
    static const char* const names[kKinds] = {"tick", "search", "walk", "pass", "look"};
    const double s = Ms(g_since) / 1000.0;
    for (int k = 0; k < kKinds; ++k)
    {
        const Count& c = g_count[k];
        modlab::Out("ws_perf %s: %u in %.1f s, %.2f ms in all, longest %.3f ms, mean %.4f ms, per 10 s %.1f calls %.2f ms", names[k],
                    c.n, s, c.total, c.longest, c.n ? c.total / c.n : 0.0, s > 0 ? c.n * 10 / s : 0.0, s > 0 ? c.total * 10 / s : 0.0);
        modlab::Value((std::string("ws_perf_") + names[k]).c_str(), (float)c.n);
        modlab::Value((std::string("ws_perf_") + names[k] + "_long").c_str(), (float)c.longest);
        modlab::Value((std::string("ws_perf_") + names[k] + "_ms").c_str(), (float)c.total);
    }
    for (const auto& kv : g_part)
        if (kv.second.longest > 0.5)
            modlab::Out("ws_perf_part %s: %.2f ms in all, longest %.3f ms", kv.first.c_str(), kv.second.total, kv.second.longest);
    if (t.size() > 1 && t[1] == "reset")
    {
        for (Count& c : g_count)
            c = Count{};
        g_part.clear();
        g_since = Now();
    }
    return 1;
}
#else
struct Span
{
    explicit Span(What) {}
};
inline void Part(const char*) {}
#endif
}  // namespace perf

namespace refs
{
enum Set { kDyn, kOurs, kActor, kSets };
struct Page  // 65,536 ids: FF00...., and more only if a game ever has that many created forms at once
{
    void* form[0x10000];
    UInt32 fresh[0x800];      // a bit an id: in the map, not looked at yet
    UInt32 late[2][0x800];    // made on another thread in this frame, and in the one before: may still be in the making
    UInt32 in[kSets][0x800];
};
Page* g_page[256] = {};
struct Lock : CRITICAL_SECTION  // forms are made and freed on other threads too
{
    Lock() { InitializeCriticalSection(this); }
} g_lock;
bool g_fresh = false;
DWORD g_main = 0;               // the game's main thread
int g_late = 0;                 // for how many frames more there is something in late
int g_others = 0;               // tests: forms made on other threads
bool g_followed = false;        // the four calls are ours; else the ids are searched, as before 25 Dec
DWORD g_searched = 0;           // when every id was last looked at
void *g_setOrig[2] = {}, *g_dropOrig[2] = {};

struct Locked
{
    Locked() { EnterCriticalSection(&g_lock); }
    ~Locked() { LeaveCriticalSection(&g_lock); }
};

void Put(UInt32 id, void* form)  // (form null: out). Locked
{
    Page*& pg = g_page[(id >> 16) & 0xFF];
    if (!pg && (!form || !(pg = (Page*)VirtualAlloc(nullptr, sizeof(Page), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))))
        return;
    const UInt32 low = id & 0xFFFF, w = low >> 5, bit = 1u << (low & 31);
    pg->form[low] = form;
    pg->fresh[w] = form ? pg->fresh[w] | bit : pg->fresh[w] & ~bit;
    for (auto& set : pg->in)
        set[w] &= ~bit;
    pg->late[0][w] &= ~bit, pg->late[1][w] &= ~bit;
    if (form && GetCurrentThreadId() != g_main)
        pg->late[0][w] |= bit, g_late = 2, ++g_others;
    g_fresh = g_fresh || form;
}
// After the game's own change of its map the list takes over what is there now. Our lock isn't held while the game works: it
// allocates in SetAt, and its clean-up (0x00866A90) can make a thread wait for another.
// set: the form just put in. The game's lookup has no lock: while another thread takes a form out it can come back with nothing for
// one that is there, so then this one is listed (Kind and the walks ask whether it is alive).
void Changed(UInt32 id, void* set)
{
    const Locked lk;
    void* now = EngineLookupForm(id);
    Put(id, now ? now : set);
}
#ifdef NVWS_TESTBUS
struct Life  // tests: what became of each created form: into the map, out of it, its destructor; the last 131,072 steps
{
    UInt32 id;
    void* form;
    DWORD at, thread;
    UInt32 flags;
    void* by[8];  // who asked for it
    char what;  // S set by its constructor, s by SetFormID, R out of the map, r out by SetFormID, D the destructor
} *g_life = (Life*)VirtualAlloc(nullptr, 0x20000 * sizeof(Life), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
volatile LONG g_lives = 0;
void Lived(char what, UInt32 id, void* form, void** frame)
{
    if (!g_life)
        return;
    Life& l = g_life[(InterlockedIncrement(&g_lives) - 1) & 0x1FFFF];
    l = {id, form, GetTickCount(), GetCurrentThreadId(), form ? *(UInt32*)((char*)form + 8) : 0, {}, what};
    for (void*& at : l.by)  // the frames' chain (the game keeps one in every function)
    {
        void** const up = (void**)frame[0];
        at = frame[1];
        if (up <= frame || up > frame + 0x4000 || (uintptr_t)up & 3)
            break;
        frame = up;
    }
}
std::string Where(void* at)  // an address by its module
{
    char b[MAX_PATH] = "", x[80];
    HMODULE m = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (const char*)at, &m);
    if (!m || m == GetModuleHandleA(nullptr))
        return snprintf(x, sizeof x, "%08X", (unsigned)(uintptr_t)at), x;
    GetModuleFileNameA(m, b, sizeof b);
    const char* n = strrchr(b, '\\');
    return snprintf(x, sizeof x, "%.40s+%X", n ? n + 1 : b, (unsigned)((char*)at - (char*)m)), x;
}
std::string LifeOf(UInt32 id, void* form)  // the last 16 steps of this id or this memory
{
    std::string t;
    int n = 0;
    const UInt32 end = (UInt32)g_lives;
    for (UInt32 i = 1; g_life && i <= 0x20000 && i <= end && n < 16; ++i)
    {
        const Life& l = g_life[(end - i) & 0x1FFFF];
        if (l.id != id && l.form != form)
            continue;
        char b[96];
        snprintf(b, sizeof b, " %c %08X %p %u ms ago on %s, flags %08X;", l.what, (unsigned)l.id, l.form, (unsigned)(GetTickCount() - l.at),
                 l.thread == g_main ? "main" : "another", (unsigned)l.flags);
        std::string by = " by";
        for (void* at : l.by)
            by += at ? " " + Where(at) : "";
        t = std::string(b, strlen(b) - 1) + (l.what == 'R' || l.what == 'r' ? "" : by) + ";" + t, ++n;
    }
    return t;
}
void Dead(UInt32 id, void* f);
void* g_savedOrig = nullptr;
void* __cdecl OnSaved(UInt32 id)  // a load asks for a saved ref's id (0x0084F8E0): the place that read freed memory
{
    void* f = ((void*(__cdecl*)(UInt32))g_savedOrig)(id);
    if (f && id >> 24 == 0xFF && !ffguard::Live(f, id))
        Dead(id, f);
    return f;
}
#else
inline void Lived(char, UInt32, void*, void**) {}
#endif
template <int K>
void __fastcall OnSet(void* map, void*, UInt32 id, void* form)
{
    const auto game = (void(__thiscall*)(void*, UInt32, void*))g_setOrig[K];
    game(map, id, form);
    if ((id >> 24) == 0xFF)
        Lived(K ? 's' : 'S', id, form, (void**)__builtin_frame_address(0));
    if ((id >> 24) == 0xFF && g_followed)
        Changed(id, form);
}
template <int K>
void __fastcall OnDrop(void* map, void*, UInt32 id)
{
    const auto game = (void(__thiscall*)(void*, UInt32))g_dropOrig[K];
    game(map, id);
    if ((id >> 24) == 0xFF)
        Lived(K ? 'r' : 'R', id, nullptr, (void**)__builtin_frame_address(0));
    if ((id >> 24) == 0xFF && g_followed)
        Changed(id, nullptr);
}

// the sets a form belongs to (a bit each), or -1: a ref still without its base, looked at again next time. Freed memory is
// in none: the game's map named freed forms while its marker bug stood (FixMarkerNode, which another plugin's bytes can keep out).
int Kind(void* f, UInt32 id, int own)
{
    if (!ffguard::Holds(f, id))
        return 0;
    const UInt8 t = FormType(f);
    if (!t)
        return -1;
    if (!nvws::refs::IsRefType(t))
        return 0;
    void* b = BaseForm(f);
    if (!b)
        return -1;
    const UInt32 bid = FormID(b);
    const bool dyn = IsPieceRefType(t);
    return (dyn ? 1 << kDyn : 0) | (dyn && ((int)(bid >> 24) == own || bid == 0x3B) ? 1 << kOurs : 0) | (IsActorRef(f) ? 1 << kActor : 0);
}
void Sort()
{
    if (!g_fresh)
        return;
    const int own = EspSlot();
    const Locked lk;
    g_fresh = false;
    for (UInt32 p = 0; p < 256; ++p)
        for (UInt32 w = 0; g_page[p] && w < 0x800; ++w)
            for (UInt32 bits = g_page[p]->fresh[w] & ~(g_page[p]->late[0][w] | g_page[p]->late[1][w]); bits; bits &= bits - 1)
            {
                Page* const pg = g_page[p];
                const UInt32 bit = bits & (0u - bits), low = w * 32 + __builtin_ctz(bits);
                const int k = Kind(pg->form[low], 0xFF000000u | p << 16 | low, own);
                if (k < 0)
                {
                    g_fresh = true;
                    continue;
                }
                pg->fresh[w] &= ~bit;
                for (int s = 0; s < kSets; ++s)
                    if (k >> s & 1)
                        pg->in[s][w] |= bit;
            }
}

inline void* Form(UInt32 id)  // the created form of this id, or null
{
    const Page* pg = g_page[(id >> 16) & 0xFF];
    return pg ? pg->form[id & 0xFFFF] : nullptr;
}

struct Diff
{
    int missed = 0, extra = 0, kind = 0;  // in the map and not here; here and not in the map; in the wrong sets
    std::string ids;
    int All() const { return missed + extra + kind; }
};
// ids [from, from + n) of page p against the game's map, put right where they differ
void Compare(int p, UInt32 from, UInt32 n, Diff& d)
{
    const int own = EspSlot();
    const Locked lk;
    for (UInt32 i = from; i < from + n; ++i)
    {
        const UInt32 id = 0xFF000000u | (UInt32)p << 16 | i;
        void* f = EngineLookupForm(id);
        void* mine = Form(id);
        if (f != mine && g_followed && d.All() < 4)  // another thread may stand between the game's change and Changed: once more
        {
            LeaveCriticalSection(&g_lock);
            Sleep(1);
            EnterCriticalSection(&g_lock);
            f = EngineLookupForm(id), mine = Form(id);
        }
        if (f != mine)
        {
            ++(f ? d.missed : d.extra);
            Put(id, f);
        }
        else
        {
            const Page* pg = g_page[p];
            const UInt32 w = i >> 5, bit = 1u << (i & 31);
            if (!f || pg->fresh[w] & bit)
                continue;
            int k = 0;
            for (int s = 0; s < kSets; ++s)
                k |= pg->in[s][w] & bit ? 1 << s : 0;
            const int want = Kind(f, id, own);
            if (want < 0 ? !k : want == k)  // (a ref whose base went is in none)
                continue;
            ++d.kind;
            Put(id, f);
        }
        if (d.All() <= 12)
        {
            char b[80];
            snprintf(b, sizeof b, " %08X(%p, was %p)", (unsigned)id, f, mine);
            d.ids += b;
        }
    }
}
// every id, once after a load (and at the questions while the game's calls can't be followed)
Diff Search()
{
    const perf::Span span(perf::kSearch);
    Diff d;
    Sort();
    for (int p = 0; p < 256; ++p)
        for (UInt32 i = 0; (!p || g_page[p]) && i < 0x10000; i += 0x800)
            Compare(p, i, 0x800, d);
    g_searched = GetTickCount();
    if (g_followed && d.All())
        Log("refs: the list differed from the game's: %d missed, %d too many, %d of another kind:%s", d.missed, d.extra, d.kind, d.ids.c_str());
    return d;
}

// fn(form) for each of a set, in the order of their ids. fn may delete and place: one that went meanwhile is passed over,
// one that came isn't met. Not followed: ours as of a search at most 250 ms old, each one asked for in the game's map again.
template <class Fn>
void Walk(Set s, Fn&& fn)
{
    std::vector<std::pair<UInt32, void*>> now;
    {
        const perf::Span span(perf::kWalk);
        if (!g_followed && (s != kOurs || GetTickCount() - g_searched >= 250))
            Search();
        Sort();
        for (int p = 0; p < 256; ++p)
            if (const Page* pg = g_page[p])
                for (int w = 0; w < 0x800; ++w)
                    for (UInt32 bits = pg->in[s][w]; bits; bits &= bits - 1)
                    {
                        const UInt32 low = w * 32 + __builtin_ctz(bits);
                        now.emplace_back(0xFF000000u | (UInt32)p << 16 | low, pg->form[low]);
                    }
    }
    for (const auto& one : now)
        if (one.second && (g_followed ? Form(one.first) : EngineLookupForm(one.first)) == one.second && ffguard::Holds(one.second, one.first))
            fn(one.second);
}
// the ids of our refs, ascending
std::vector<UInt32> Ours()
{
    std::vector<UInt32> ids;
    Walk(kOurs, [&](void* f) { ids.push_back(FormID(f)); });
    return ids;
}

// OURS(gone-from-map): a created ref with no base object, marked temporary by its flag alone, is in the map when a save that has a
// ref of the same id loads. JohnnyGuitar NVSE's camera overlays are such (eight of them, made at a new game and after each load, taken
// away before the next; now and then some stay behind: save_file_test, raids_test, 25 Dec). The more is built, the more ids can meet.
// New Vegas means to delete what is there and make the save's own, and dies twice on the way without New Vegas Anti Crash:
//  1. LoadFormData (0x00849D00) asks the ref's base for its id without looking whether there is one (0x00849DE8, read at 0x0084E3AA);
//     OnBaseID answers 0, "another object", and the game goes on as it means to;
//  2. the destructor's 0x00483C70 leaves a temporary form in the map (the game's own SetTemporary, 0x00484490, has taken it out before it
//     sets the flag), and the load reads the freed one (0x0084F9A7, 0x0084A931). Asked in the destructor alone (it has put TESForm's own
//     class, 0x0101C794, on the form), OnTemporary says such a form isn't temporary, and 0x00483C70 clears it up. (Not at the
//     destructor's call, 0x00483669: another plugin takes that at the main menu.)
void* g_baseIdOrig = nullptr;
UInt32 __fastcall OnBaseID(void* base)
{
    return base ? ((UInt32(__thiscall*)(void*))g_baseIdOrig)(base) : 0;
}
void* g_tempOrig = nullptr;
volatile LONG g_left = 0;
bool __fastcall OnTemporary(void* form)
{
    const bool is = ((bool(__thiscall*)(void*))g_tempOrig)(form);
    const UInt32 id = FormID(form);
    if (*(DWORD*)form != 0x0101C794 || id >> 24 != 0xFF)
        return is;
    Lived('D', id, form, (void**)__builtin_frame_address(0));
    if (!is || EngineLookupForm(id) != form)
        return is;
    InterlockedIncrement(&g_left);
#ifdef NVWS_TESTBUS
    Log("refs: %08X at %p goes, temporary and in the game's map: taken out; its life:%s", (unsigned)id, form, LifeOf(id, form).c_str());
    if (FILE* o = fopen((g_dir + "NVWorkshop.left.log").c_str(), "a"))  // (kept from one start to the next)
        fprintf(o, "%08X%s\n", (unsigned)id, LifeOf(id, form).c_str()), fclose(o);
#endif
    return false;
}

const struct { DWORD at, game; void *ours, **orig; } kCalls[4] = {{0x004835BE, 0x00844700, (void*)OnSet<0>, &g_setOrig[0]},
                                                                  {0x00485D24, 0x00844700, (void*)OnSet<1>, &g_setOrig[1]},
                                                                  {0x00483CA3, 0x00405430, (void*)OnDrop<0>, &g_dropOrig[0]},
                                                                  {0x00485C78, 0x00405430, (void*)OnDrop<1>, &g_dropOrig[1]}};
void Install()
{
    bool all = true;
    for (const auto& c : kCalls)
        all &= patches::Call(c.at, c.game, c.ours, c.orig, "finding what was built quickly (it is searched for instead, and the game may stutter)");
    g_followed = all;
    patches::Call(0x00483C7C, 0x004077C0, (void*)OnTemporary, &g_tempOrig, "clearing up what another plugin leaves in the game's list of forms (a later load could crash)");
#ifdef NVWS_TESTBUS
    patches::Call(0x0084F915, 0x004839C0, (void*)OnSaved, &g_savedOrig, "watching a load's lookups (tests)");
#endif
}
// At PostLoad, with every plugin loaded: New Vegas Anti Crash puts the read itself there, mov eax, [ecx+0C], as in all calls of
// 0x0084E3A0, whatever is called: a call again. (xNVSE 6.4.9 loads plugins by name, NVAC before us; 6.4.0 as the folder lists them.)
void InstallLate()
{
    static const char* const what = "a load that meets an object without a base (it could crash)";
    static const UInt8 read[3] = {0x8B, 0x41, 0x0C};  // (and two bytes of nothing)
    if (!memcmp((void*)0x00849DE8, read, 3))
    {
        UInt8 put[5] = {0xE8};
        *(DWORD*)(put + 1) = (DWORD)&OnBaseID - (0x00849DE8 + 5);
        g_baseIdOrig = (void*)0x0084E3A0;
        patches::Done(0x00849DE8, what, patches::Write(0x00849DE8, put, 5) ? nullptr : patches::kNoWrite);
    }
    else
        patches::Call(0x00849DE8, 0x0084E3A0, (void*)OnBaseID, &g_baseIdOrig, what);
}

void Frame()  // each frame, first
{
    // What another thread made is looked at once a whole frame has passed: a ref has its type (0x0055A362) before its base is
    // cleared of what the memory held (0x0055A37C), and the cell loader (0x00527CB0) makes them on its own thread.
    g_main = GetCurrentThreadId();
    if (g_late)
    {
        const Locked lk;
        for (Page* pg : g_page)
            if (pg)
                memcpy(pg->late[1], pg->late[0], sizeof pg->late[1]), memset(pg->late[0], 0, sizeof pg->late[0]);
        --g_late, g_fresh = true;
    }
    // Still ours? A plugin that takes one of the calls later, without going on to ours, would leave the list wrong. (Stewie
    // Tweaks can write 0x00485D24, by a debugging setting, iDebugBreakRefID, off unless added to its ini; and before us.)
    for (const auto& c : kCalls)
        if (g_followed && !patches::Calls(c.at, (DWORD)c.ours))
            g_followed = false, Log("refs: another plugin took %08X: what was built is searched for from now on", (unsigned)c.at);
}

#ifdef NVWS_TESTBUS
int g_checked = 0, g_wrong = 0, g_dead = 0;  // the slow check's full rounds, and what it found
struct Was
{
    void* form;
    UInt8 type;
    UInt32 base, cls, flags;
    DWORD at;
} g_was[0x10000];  // each created form as the last round found it alive
void Dead(UInt32 id, void* f)  // what it was when last seen alive, what became of it, and what its memory holds now
{
    ++g_dead, ffguard::Skipped(id, f);
    const Was& w = g_was[id & 0xFFFF];
    std::string now;
    for (int k = 0; k < 20 && ffguard::Readable((uintptr_t)f + k * 4, 4); ++k)
    {
        char x[12];
        snprintf(x, sizeof x, " %08X", (unsigned)((UInt32*)f)[k]);
        now += x;
    }
    char head[256];
    snprintf(head, sizeof head, "%08X is dead in the game's map at %p; %u ms ago (%s): type %02X base %08X class %08X flags %08X; memory now", (unsigned)id, f,
             (unsigned)(GetTickCount() - w.at), w.form == f ? "the same form" : w.form ? "another form" : "never seen alive", w.type, (unsigned)w.base,
             (unsigned)w.cls, (unsigned)w.flags);
    const std::string all = head + now + "; its life:" + LifeOf(id, f);
    Log("refs: %s", all.c_str());
    if (FILE* o = fopen((g_dir + "NVWorkshop.dead.log").c_str(), "a"))  // (kept from one start to the next; suite.sh reads it)
        fprintf(o, "%s\n", all.c_str()), fclose(o);
}
void AllAlive(const char* when)  // every created form the game's map names, before a load reads them
{
    int n = 0;
    for (UInt32 i = 0; i < 0x10000; ++i)
        if (void* f = Form(0xFF000000u | i))
            if (!ffguard::Live(f, 0xFF000000u | i) && EngineLookupForm(0xFF000000u | i) == f && ++n <= 8)
                Dead(0xFF000000u | i, f);
    if (n)
        Log("refs: %d dead in the game's map %s", n, when);
}
int g_flagged = 0;
void Flagged(UInt32 id, void* f)  // marked temporary and still in the map (OnTemporary)
{
    static std::set<UInt32> said;
    if (!said.insert(id).second)
        return;
    ++g_flagged;
    Log("refs: %08X at %p is temporary (type %02X, base %08X, flags %08X) and in the game's map; its life:%s", (unsigned)id, f, FormType(f),
        (unsigned)g_was[id & 0xFFFF].base, (unsigned)*(UInt32*)((char*)f + 8), LifeOf(id, f).c_str());
}
void Tick()  // the slow check: 256 ids a frame against the game's map, and each form still a live one (ffguard)
{
    static UInt32 at = 0;
    Diff d;
    Compare(0, at, 256, d);
    for (UInt32 i = at; i < at + 256; ++i)
        if (void* f = Form(0xFF000000u | i))
        {
            const UInt32 id = 0xFF000000u | i;
            if (ffguard::Live(f, id))
            {
                void* b = nvws::refs::IsRefType(FormType(f)) ? BaseForm(f) : nullptr;
                g_was[i] = {f, FormType(f), b && ffguard::Readable((uintptr_t)b, 0x10) ? FormID(b) : 0, *(UInt32*)f, *(UInt32*)((char*)f + 8), GetTickCount()};
                if (g_was[i].flags & 0x4000)
                    Flagged(id, f);
            }
            else if (Form(id) == f)
                Dead(id, f);
        }
    if (g_followed && d.All())  // (not followed, the list is only right after a search)
        g_wrong += d.All(), Log("refs: WRONG in the slow check: %d missed, %d too many, %d of another kind:%s", d.missed, d.extra, d.kind, d.ids.c_str());
    if ((at += 256) >= 0x10000)
        at = 0, ++g_checked;
}
int Verb(const std::vector<std::string>& t)
{
    if (t[0] == "ws_refs_compare")  // the list against a full search (suite.sh, after each group); the slow check's findings
    {
        if (!g_followed)
            Search();
        const Diff d = Search();
        int n[kSets] = {}, forms = 0;
        for (const Page* pg : g_page)
            for (int i = 0; pg && i < 0x10000; ++i)
                forms += pg->form[i] != nullptr;
        for (int s = 0; s < kSets; ++s)
            Walk((Set)s, [&](void*) { ++n[s]; });
        modlab::Out("ws_refs_compare: %s: %d missed, %d too many, %d of another kind%s; %d created forms: %d objects, %d ours, %d actors; "
                    "slow check: %d rounds, %d wrong, %d dead; followed %d; %d made on other threads; %d temporary in the map, %d taken out as they went",
                    d.All() || g_wrong || g_dead ? "WRONG" : "same", d.missed, d.extra, d.kind, d.ids.c_str(), forms, n[kDyn], n[kOurs],
                    n[kActor], g_checked, g_wrong, g_dead, g_followed, g_others, g_flagged, (int)g_left);
        modlab::Value("ws_refs_wrong", (float)(d.All() + g_wrong + g_dead));
        modlab::Value("ws_refs_rounds", (float)g_checked);
        modlab::Value("ws_refs_ours", (float)n[kOurs]);
        g_wrong = g_dead = 0;
        return 1;
    }
    if (t[0] == "ws_refs_rounds")
    {
        modlab::Value("ws_refs_rounds", (float)g_checked);
        return 1;
    }
    if (t[0] == "ws_refs_follow" && t.size() > 1)  // tests: 0: as when another plugin holds the calls; 1: followed again
    {
        for (const auto& c : kCalls)
        {
            const DWORD rel = (DWORD)c.ours - (c.at + 5);
            patches::Write(c.at + 1, &rel, 4);
        }
        if ((g_followed = t[1] == "1"))
            Search();
        modlab::Out("ws_refs_follow: %d", g_followed);
        return 1;
    }
    static UInt8 copy[0x48];
    if (t[0] == "ws_refs_stale" && t.size() > 1)  // tests: an id the game doesn't know, listed since the last search: with ID's
    {                                             // form, or with a copy of it that holds the id (freed, not overwritten yet)
        void* f = LookupForm(modlab::Hex(t[1]));
        if (t.size() > 2)
            f = memcpy(copy, f, sizeof copy), *(UInt32*)(copy + 0x0C) = 0xFF00FFF0;
        Search();
        {
            const Locked lk;
            Put(0xFF00FFF0, f);
        }
        int n = 0;
        Walk(kOurs, [&](void* o) { n += o == f; });
        Search();
        modlab::Out("ws_refs_stale: given out %d times", n);
        modlab::Value("ws_refs_stale", (float)n);
        return 1;
    }
    if (t[0] == "ws_refs_half" && t.size() > 1)  // tests: another thread lists a ref it is still making (ID's copy)
    {
        const UInt32 id = 0xFF00FFF1;
        memcpy(copy, LookupForm(modlab::Hex(t[1])), sizeof copy);
        *(UInt32*)(copy + 0x0C) = id;
        std::thread([id] { const Locked lk; Put(id, copy); }).join();
        int n[4] = {};
        for (int k = 0; k < 4; ++k)  // now, a frame on, two frames on, and gone again
        {
            if (k == 3)
            {
                const Locked lk;
                Put(id, nullptr);
            }
            else if (k)
                Frame();
            Walk(kOurs, [&](void* o) { n[k] += o == copy; });
        }
        modlab::Out("ws_refs_half: given out %d now, %d a frame on, %d two frames on, %d when gone", n[0], n[1], n[2], n[3]);
        return 1;
    }
    if (t[0] == "ws_refs_nobase" && t.size() > 1)  // tests: ID without its base for a moment: the check takes it out of its sets
    {
        const UInt32 id = modlab::Hex(t[1]);
        void*& base = *(void**)((char*)LookupForm(id) + 0x20);
        void* const was = base;
        Sort();
        Diff d;
        base = nullptr;
        Compare((id >> 16) & 0xFF, id & 0xFFFF, 1, d);
        base = was;
        modlab::Out("ws_refs_nobase: %d of another kind", d.kind);
        return 1;
    }
    if (t[0] == "ws_refs_ghost" && t.size() > 1)  // tests: a ref with no base under ID, temporary by its flag alone, as JohnnyGuitar's overlays
    {
        const UInt32 id = modlab::Hex(t[1]);
        void* const there = EngineLookupForm(id);
        void* const f = there ? nullptr : ((void*(__cdecl*)(UInt32))0x00401000)(0x68);
        if (f)
        {
            ((void*(__thiscall*)(void*))0x0055A2F0)(f);
            ((void(__thiscall*)(void*, UInt32, int))0x00485C10)(f, id, 1);
            *(UInt32*)((char*)f + 8) |= 0x4000;
        }
        modlab::Out("ws_refs_ghost: %08X %s", (unsigned)id, there ? "taken" : EngineLookupForm(id) == f ? "stands" : "isn't in the map");
        modlab::Value("ws_refs_left", (float)g_left);
        return 1;
    }
    if (t[0] == "ws_refs_fault" && t.size() > 2)  // tests: ws_refs_fault drop|kind|extra ID: the list made wrong; taken K: call K the game's again
    {
        if (t[1] == "taken")
        {
            const auto& c = kCalls[atoi(t[2].c_str()) & 3];
            const DWORD rel = c.game - (c.at + 5);
            return patches::Write(c.at + 1, &rel, 4), 1;
        }
        const UInt32 id = modlab::Hex(t[2]);
        const Locked lk;
        if (t[1] == "kind")
        {
            if (Page* pg = g_page[(id >> 16) & 0xFF])
                pg->in[kOurs][(id & 0xFFFF) >> 5] ^= 1u << (id & 31);
        }
        else
            Put(id, t[1] == "extra" ? (void*)Player() : nullptr);
        modlab::Out("ws_refs_fault: %s %08X", t[1].c_str(), (unsigned)id);
        return 1;
    }
    return 0;
}
#endif
}  // namespace refs
