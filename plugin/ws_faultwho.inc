// ws_faultwho.inc: test builds only. NVAC skips a bad read and says only where; this says who called: the return
// addresses on the stack at the first faults of each address inside the game, one line each, written by Tick.
namespace faultwho
{
struct Seen
{
    UInt32 eip, bad, ret[24], up[10];  // (up: who called, by the frames)
    DWORD thread;
    void *ref, *cell, *node;  // when the walk over a cell's references (0x0054C740) is on the stack
    UInt32 raw[8];
    UInt32 cid;
};
Seen g_seen[48];
volatile LONG g_n = 0;
LONG g_said = 0;

// what happened to a ref's block: put into a cell's list (0x00548230), taken out (0x0054CA90), freed (lchk's hook)
struct Ev
{
    void *ref, *cell;
    UInt32 id, cid, ret[6], base, flags;
    float pos[3];
    char what;
    DWORD at;
};
const int kEvs = 1 << 16;
Ev* g_ev = nullptr;
volatile LONG g_evN = 0;
typedef void(__thiscall* AddFn)(void*, void*, bool);
typedef void(__thiscall* TakeFn)(void*, void*);
AddFn g_add = nullptr;
TakeFn g_take = nullptr;
void Note(char what, void* ref, void* cell, DWORD ebp)
{
    if (!g_ev || !ref)
        return;
    Ev& e = g_ev[(InterlockedIncrement(&g_evN) - 1) & (kEvs - 1)];
    e.ref = ref, e.cell = cell, e.what = what, e.at = GetTickCount();
    e.id = FormID(ref), e.cid = cell ? FormID(cell) : 0;
    void* b = BaseForm(ref);
    e.base = b && ffguard::Readable((uintptr_t)b, 0x10) ? FormID(b) : 0, e.flags = ((UInt32*)ref)[2];
    memcpy(e.pos, RefPos(ref), 12);
    memset(e.ret, 0, sizeof e.ret);
    for (int i = 0; i < 6 && ebp && ffguard::Readable(ebp, 8); ++i)
    {
        e.ret[i] = ((DWORD*)ebp)[1];
        const DWORD next = ((DWORD*)ebp)[0];
        if (next <= ebp)
            break;
        ebp = next;
    }
}
void __fastcall AddHook(void* cell, void*, void* ref, bool b)
{
    if (ref && (FormID(ref) >> 24) == 0xFF)
        Note('+', ref, cell, (DWORD)__builtin_frame_address(0));
    g_add(cell, ref, b);
}
void __fastcall TakeHook(void* cell, void*, void* ref)
{
    if (ref && (FormID(ref) >> 24) == 0xFF)
        Note('-', ref, cell, (DWORD)__builtin_frame_address(0));
    g_take(cell, ref);
}
// raw list adds of a created plain ref (0x005AE3D0: BSSimpleList::AddHead), and its block's life in the heap
typedef void(__thiscall* InsFn)(void*, void**);
InsFn g_ins = nullptr;
std::unordered_set<void*> g_seenRefs;  // blocks that held one of them
std::mutex g_seenLock;
void NoteRaw(char what, void* p, void* list, UInt32 n, DWORD ebp)
{
    Ev& e = g_ev[(InterlockedIncrement(&g_evN) - 1) & (kEvs - 1)];
    memset(&e, 0, sizeof e);
    e.ref = p, e.cell = list, e.what = what, e.at = GetTickCount(), e.id = n, e.cid = (UInt32)list;
    for (int i = 0; i < 6 && ebp && ffguard::Readable(ebp, 8); ++i)
    {
        e.ret[i] = ((DWORD*)ebp)[1];
        const DWORD next = ((DWORD*)ebp)[0];
        if (next <= ebp)
            break;
        ebp = next;
    }
}
void __fastcall InsHook(void* list, void*, void** arg)
{
    void* item = arg ? *arg : nullptr;
    if (item && ((UInt32)item & 3) == 0 && ffguard::Readable((uintptr_t)item, 16) && *(UInt32*)item == 0x0102F55C && (FormID(item) >> 24) == 0xFF)
    {
        {
            std::lock_guard<std::mutex> lk(g_seenLock);
            g_seenRefs.insert(item);
        }
        NoteRaw('>', item, list, FormID(item), (DWORD)__builtin_frame_address(0));
    }
    g_ins(list, arg);
}
void NoteHeap(char what, void* p, UInt32 n, DWORD ebp)
{
    {
        std::lock_guard<std::mutex> lk(g_seenLock);
        if (!g_seenRefs.count(p))
            return;
    }
    NoteRaw(what, p, nullptr, n, ebp);
}
void History(void* ref)
{
    const LONG n = g_evN;
    const DWORD now = GetTickCount();
    int said = 0;
    for (LONG i = n - 1; i >= 0 && i > n - kEvs && said < 30; --i)
    {
        const Ev& e = g_ev[i & (kEvs - 1)];
        if (e.ref != ref)
            continue;
        ++said;
        std::string from;
        for (UInt32 r : e.ret)
        {
            HMODULE m = nullptr;
            char f[MAX_PATH] = "", b[80];
            if (r > 0x01300000 && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)r, &m))
                GetModuleFileNameA(m, f, sizeof f);
            const char* n = strrchr(f, '\\');
            snprintf(b, sizeof b, m ? " %s+%X" : " %s%08X", m ? (n ? n + 1 : f) : "", m ? r - (UInt32)m : r);
            from += b;
        }
        Log("faultwho:     %6lu ms ago %c %08X base %08X flags %08X at %.0f %.0f %.0f, cell %08X:%s", now - e.at, e.what, e.id, e.base,
            e.flags, e.pos[0], e.pos[1], e.pos[2], e.cid, from.c_str());
    }
}

LONG CALLBACK Handler(EXCEPTION_POINTERS* x)
{
    const DWORD code = x->ExceptionRecord->ExceptionCode;  // (what lies at a wild address may be no instruction at all)
    if ((code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_PRIV_INSTRUCTION) || g_n >= 48)
        return EXCEPTION_CONTINUE_SEARCH;
    const UInt32 eip = x->ContextRecord->Eip;
    const UInt32 esp = x->ContextRecord->Esp;  // (a call of a freed object's function lands anywhere: its caller is on the stack)
    const UInt32 from = ffguard::Readable(esp, 4) ? *(UInt32*)esp : 0;
    if ((eip < 0x00401000 || eip >= 0x00FDF000) && (eip >= 0x10000000 || from < 0x00401000 || from >= 0x00FDF000))
        return EXCEPTION_CONTINUE_SEARCH;
    int same = 0;
    for (LONG i = 0; i < g_n; ++i)
        same += g_seen[i].eip == eip;
    if (same >= 2)
        return EXCEPTION_CONTINUE_SEARCH;
    const LONG k = InterlockedIncrement(&g_n) - 1;
    if (k >= 48)
        return EXCEPTION_CONTINUE_SEARCH;
    Seen& s = g_seen[k];
    s.eip = eip, s.thread = GetCurrentThreadId();
    s.bad = x->ExceptionRecord->NumberParameters > 1 ? (UInt32)x->ExceptionRecord->ExceptionInformation[1] : 0;
    s.ref = s.cell = s.node = nullptr, s.cid = 0;
    NT_TIB* tib = (NT_TIB*)NtCurrentTeb();
    UInt32 *sp = (UInt32*)x->ContextRecord->Esp, *top = (UInt32*)tib->StackBase;
    const UInt32 us = (UInt32)&Handler & 0xFFF00000u;
    int n = 0;
    for (; sp < top && n < 24; ++sp)
    {
        const UInt32 v = *sp;
        if (v > 0x00401005 && v < 0x00FDF000 && *(unsigned char*)(v - 5) == 0xE8)
            s.ret[n++] = v;
        else if (v >= us && v < us + 0x200000)
            s.ret[n++] = v;
    }
    UInt32* bp = (UInt32*)x->ContextRecord->Ebp;
    memset(s.up, 0, sizeof s.up);
    for (UInt32 *f = bp, u = 0; u < 10 && f > (UInt32*)x->ContextRecord->Esp && f < top - 2; ++u, f = (UInt32*)f[0])
        s.up[u] = f[1];
    for (int k = 0; k < 12 && bp > (UInt32*)x->ContextRecord->Esp && bp < top - 2; ++k, bp = (UInt32*)bp[0])
        if (bp[1] == 0x005AA798)  // the queue of enables (0x011CAC98): its ref, 0x00574400's this
        {
            s.ref = (void*)bp[-12];
            if (ffguard::Readable((uintptr_t)s.ref, 32))
                memcpy(s.raw, s.ref, 32);
            break;
        }
        else if (bp[1] == 0x004555C1 || bp[1] == 0x00455539)
        {
            s.ref = (void*)bp[-3], s.node = (void*)bp[-2], s.cell = (void*)bp[-7];
            if (s.cell && ffguard::Readable((uintptr_t)s.cell, 0x10))
                s.cid = FormID(s.cell);
            if (ffguard::Readable((uintptr_t)s.ref, 32))
                memcpy(s.raw, s.ref, 32);
            break;
        }
    return EXCEPTION_CONTINUE_SEARCH;
}

// every exterior cell's list, for entries whose block is back in the heap: a fault only shows when something reuses it
int g_dangling = 0;
void Scan(const char* when)
{
    std::set<std::pair<void*, void*>> bad;  // {cell, ref}
    for (void* w : lchk::g_worlds)
    {
        void* map = *(void**)((char*)w + 0x30);
        if (!map || !ffguard::Readable((uintptr_t)map, 0x10))
            continue;
        const UInt32 size = ((UInt32*)map)[1];
        void** buckets = ((void***)map)[2];
        if (!buckets || !size || size >= 0x100000 || !ffguard::Readable((uintptr_t)buckets, size * 4))
            continue;
        std::lock_guard<std::mutex> lk(lchk::g_heapLock);
        for (UInt32 i = 0; i < size; ++i)
            for (void* it = buckets[i]; it && ffguard::Readable((uintptr_t)it, 12); it = ((void**)it)[0])
                if (void* cell = ((void**)it)[2])
                    for (int list = 0; list < 2; ++list)  // its references; its loaded data's things with a script
                    {
                        char* at = list ? *(char**)((char*)cell + 0xC4) : (char*)cell + 0xAC - 0x4C;
                        for (void** n = at ? (void**)(at + 0x4C) : nullptr; n && ffguard::Readable((uintptr_t)n, 8); n = (void**)n[1])
                            if (n[0] && (lchk::g_freedBlocks.count(n[0]) || *(UInt32*)n[0] < 0x01000000 ||
                                         *(UInt32*)n[0] >= 0x01200000))
                                bad.insert({cell, n[0]});
                    }
    }
    for (auto& b : bad)
        if (++g_dangling <= 12)
        {
            Log("faultwho: DANGLING %s: cell %08X still lists %p; %s", when, FormID(b.first), b.second, lchk::Name(b.second).c_str());
            History(b.second);
        }
}

// the weapon's ammo as an actor has it (0x00525980) asked for a ref that is no actor: it reads past the ref's end
typedef void*(__thiscall* AmmoFn)(void*, void*);
AmmoFn g_ammo = nullptr;
UInt32 g_noActor[4][11];
volatile LONG g_noActorN = 0;
void* __fastcall AmmoHook(void* weapon, void*, void* who)
{
    if (who && FormType(who) != 0x3B && FormType(who) != 0x3C)
        if (const LONG k = InterlockedIncrement(&g_noActorN) - 1; k < 4)
        {
            DWORD ebp = (DWORD)__builtin_frame_address(0);
            g_noActor[k][0] = FormID(who);
            for (int i = 1; i < 11 && ffguard::Readable(ebp, 8); ++i)
            {
                g_noActor[k][i] = ((DWORD*)ebp)[1];
                if (((DWORD*)ebp)[0] <= ebp)
                    break;
                ebp = ((DWORD*)ebp)[0];
            }
        }
    return g_ammo(weapon, who);
}
void Install()
{
    static const UInt8 want[6] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x1C};
    g_ev = (Ev*)VirtualAlloc(nullptr, sizeof(Ev) * kEvs, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_add = (AddFn)lchk::Detour(0x00548230, want, 6, (void*)AddHook);
    g_take = (TakeFn)lchk::Detour(0x0054CA90, want, 6, (void*)TakeHook);
    static const UInt8 wantIns[5] = {0x55, 0x8B, 0xEC, 0x6A, 0xFF};
    g_ins = (InsFn)lchk::Detour(0x005AE3D0, wantIns, 5, (void*)InsHook);
    static const UInt8 want24[6] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x24};
    g_ammo = (AmmoFn)lchk::Detour(0x00525980, want24, 6, (void*)AmmoHook);
    lchk::g_noteFree = Note, lchk::g_noteHeap = NoteHeap;
    Log("faultwho: add %p take %p insert %p", (void*)g_add, (void*)g_take, (void*)g_ins);
    AddVectoredExceptionHandler(1, Handler);
}

void Tick()
{
    static DWORD last = 0;
    if (const DWORD now = GetTickCount(); now - last >= 1000)
        last = now, Scan("in play");
    static LONG told = 0;
    for (; told < g_noActorN && told < 4; ++told)
    {
        const UInt32* r = g_noActor[told];
        Log("faultwho: 00525980 asked for %08X, no actor, from %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X", r[0], r[1], r[2], r[3], r[4], r[5],
            r[6], r[7], r[8], r[9], r[10]);
    }
    for (; g_said < g_n && g_said < 48; ++g_said)
    {
        const Seen& s = g_seen[g_said];
        char b[400];
        int n = 0;
        for (UInt32 r : s.ret)
            if (r)
                n += snprintf(b + n, sizeof b - n, " %08X", r);
        Log("faultwho: %08X reading %08X thread %lu (handler %08X):%s", s.eip, s.bad, s.thread, (UInt32)&Handler, b);
        Log("faultwho:   called from %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X", s.up[0], s.up[1], s.up[2], s.up[3], s.up[4], s.up[5], s.up[6],
            s.up[7], s.up[8], s.up[9]);
        if (s.ref)
            Log("faultwho:   cell %08X's list, node %p, ref %p: %08X %08X %08X %08X %08X %08X %08X %08X; %s", s.cid, s.node, s.ref,
                s.raw[0], s.raw[1], s.raw[2], s.raw[3], s.raw[4], s.raw[5], s.raw[6], s.raw[7], lchk::Name(s.ref).c_str()), History(s.ref);
    }
}
}  // namespace faultwho
