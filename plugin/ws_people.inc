// ws_people.inc: how people talk and stand (23 Dec, the creator: settlers "should have like passive comments like, hey,
// howdy ... that you might hear at another camp as you walk by"). Included after ws_use.inc, inside nvworkshop.cpp's
// anonymous namespace.
//
// The game's own rules, from the decomp (HighProcess::Update 0x008eeec0, at 0x008ef715..0x008ef9d3):
// - A HELLO: the actor sees the player (detection over 0), the player doesn't sneak and is within fAIMinGreetingDistance
//   (150) of it, the actor isn't fighting, talking, busy or already turned to the player (process 0x66c, 0x128, 0x4b0),
//   its package allows it (0x008a78f0(0): only a package with the flag "Fallout behavior" 0x1000 is asked, its bit 0),
//   and Actor 0x008bc3d0 finds the game's one hello clock clear: player +0xE24, set to the time at every hello and
//   cleared fHelloCooldownTime (30 real seconds) later. So one hello in 30 s from everybody together, wherever you are.
// - Else, idle chatter (IdleChatter 000000D5: coughs, hums, a "Huh?"), every fIdleChatterCommentTimer(15)..Max(60) s, only
//   if the package has Fallout behavior bit 0x80.
// - Else (process 0x200, 0x00904800) a conversation between two people who see each other, the other within
//   fAISocialRadiusToTriggerConversation (2,000; 1,000 indoors) of the player, 25 in 100, every 30 to 60 s: not while either's
//   package is a sleep, a wait at a place or a dialogue, or a sandbox that forbids it.
// - The line (TESTopic 0x0061a7d0): every running quest whose conditions the speaker meets, by priority; the first line
//   without "random" that passes, else one of all the random ones up to a "random end".
//
// Ours: packages and lines of our own in NVWorkshop.esp (tools/people_esp.py), said by the rules above; nothing is spoken
// by the plugin. The plugin adds two things the game has no record for:
// - Pack: our copies of the vanilla packages the settlers use, with the talk bits on (0017BA1E, the old post package, has
//   the flag 0x1000 and no bit: every shopkeeper and guard was mute). The settlers' code keeps the vanilla ids.
// - Tick: which of our lines was said last, in the global NVWSLastHello; each line has the condition that it wasn't it.
//
// Shopkeepers. New Vegas's stand behind a counter on a travel package of radius 0 to a marker they face along
// (GSTrudyAtBarPackage8x12, DefaultStayAtEditorLocation), with a sandbox outside its hours. Fallout 4's workshop vendor
// uses the stall as furniture, 60 behind it and facing it over the counter (the FURN's SNAM: 0, 60, heading pi; the wide
// counters -64), from 7 (WorkshopSandboxAtWork7x17) while the stall buys from 7 to 20, the bar to 24 (VENV). Ours: an
// XMarkerHeading there and our travel package of radius 0 to it, as long as it works (ws_hours_map.h), selling or not.
// APPROX(vendor-spot): 72 out, not 60: Fallout 4's actor doesn't collide with the furniture it uses, ours does.
namespace people
{
const UInt32 kProcessLists = 0x011e0e80;  // +88 the actors processed high (at most 50), +150 how many

template <class F>
void ForEachNear(F f)
{
    char* pl = (char*)kProcessLists;
    const int n = *(int*)(pl + 0x150);
    for (int i = 0; i < n && i < 50; ++i)
        if (void* a = ((void**)(pl + 0x88))[i])
            if (a != Player())
                f(a);
}
inline char* ProcessOf(void* a) { return *(char**)((char*)a + 0x68); }
inline void* VCall(void* o, UInt32 slot) { return ((void*(__thiscall*)(void*))(*(UInt32**)o)[slot / 4])(o); }
inline char* PackageOf(void* a) { return ProcessOf(a) ? (char*)VCall(ProcessOf(a), 0x27c) : nullptr; }
float Dist3(void* a, void* b)
{
    float *p = RefPos(a), *q = RefPos(b);
    return sqrtf((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]));
}

const UInt32 kOwnPost = 0xFE00F800, kOwnShop = 0xFE00F801, kOwnWork = 0xFE00F802, kOwnIdle = 0xFE00F803;  // people_esp.py
const UInt32 kOwnAlert = settlers::kPkgAlert;
const UInt32 kLastHello = 0xFE00F808, kLine0 = 0xF810, kEnd0 = 0xF8F0, kLine1 = 0xF900;  // the global, our lines
const UInt32 kHeadingMarker = 0x00000034;                                // XMarkerHeading (STAT)
const float kBehind = 72.f, kWideX = -64.f;

// the package given for a vanilla one: ours with the talk bits, or itself with an esp made before people_esp.py
UInt32 Pack(UInt32 pkg)
{
    if (pkg == settlers::kPkgAlert)
        return LookupForm(ModID(kOwnAlert)) ? ModID(kOwnAlert) : Pack(settlers::kPkgIdle);
    const UInt32 own = pkg == settlers::kPkgPost   ? kOwnPost
                       : pkg == settlers::kPkgShop ? kOwnShop
                       : pkg == settlers::kPkgWork ? kOwnWork
                       : pkg == settlers::kPkgIdle ? kOwnIdle
                                                   : 0;
    return own && LookupForm(ModID(own)) ? ModID(own) : pkg;
}

bool ShopOpen(void* store, float hour)
{
    const trade::Store* s = trade::StoreOf(store);
    return s && nvws::hours::ShopOpen(hour, s->type == nvws::vendor::kBar);
}

// where a stall's keeper stands, and its heading (radians)
void SpotOf(void* store, float at[3], float* yaw)
{
    static const UInt32 wide[] = {0x9DC, 0xA10, 0xA16, 0xA1C, 0xA22, 0xA28};  // the level 2 counters, 256 long
    const UInt32 fid = FormID(BaseForm(store)) & 0xFFFFFFu;
    const float x = std::find(std::begin(wide), std::end(wide), fid) != std::end(wide) ? kWideX : 0.f;
    const float *p = RefPos(store), a = RefRot(store)[2];
    at[0] = p[0] + x * cosf(a) + kBehind * sinf(a);
    at[1] = p[1] - x * sinf(a) + kBehind * cosf(a);
    at[2] = p[2];
    *yaw = a + 3.14159265f;
}

std::map<UInt32, UInt32> g_spot;  // stall -> its marker (the save keeps the ref; found again by where it is)

inline bool IsSpot(void* r)
{
    return r && BaseForm(r) && FormID(BaseForm(r)) == kHeadingMarker && !build::IsGone(r);
}

void Forget();  // below; a load

// the marker a stall's keeper walks to, made or moved as needed; 0: none (yet)
UInt32 ShopSpot(void* store)
{
    float at[3], yaw;
    SpotOf(store, at, &yaw);
    const UInt32 id = FormID(store);
    void* m = g_spot.count(id) ? LookupForm(g_spot[id]) : nullptr;
    auto off = [&](void* r) {
        float* p = RefPos(r);
        return sqrtf((p[0] - at[0]) * (p[0] - at[0]) + (p[1] - at[1]) * (p[1] - at[1]) + (p[2] - at[2]) * (p[2] - at[2]));
    };
    if (!IsSpot(m))
    {
        m = nullptr;
        build::ForEachDynRef([&](void* f) {
            if (!m && IsSpot(f) && off(f) < 2.f)
                m = f;
        });
    }
    if ((!m || off(m) > 1.f) && settle::LoadSettling())  // 51j: none placed or moved until a load's cells settle
        return 0;
    if (!m)
    {
        m = settlers::PlaceAt(kHeadingMarker, kFormType_Reference, at[0], at[1], at[2], store);
        if (!m)
            return 0;
        settlers::SetRefPersists(m, true);
        RunCmd(m, "SetAngle Z %.2f", yaw * 57.29578f);
        Log("people: %08X marks the keeper's place at %08X", FormID(m), id);
    }
    else if (off(m) > 1.f)  // the stall was moved
    {
        RunCmd(m, "SetPos X %.1f", at[0]), RunCmd(m, "SetPos Y %.1f", at[1]), RunCmd(m, "SetPos Z %.1f", at[2]);
        RunCmd(m, "SetAngle Z %.2f", yaw * 57.29578f);
    }
    return g_spot[id] = FormID(m);
}

// Where to go for work at a piece nobody can walk to the middle of: 0 the piece itself, else a marker beside it. The
// walking map ends some way round a large piece, and the game looks for its goal only a few units off it: with none it has
// no way at all, and stood where it was all morning (Spring Mountain's scavenging station, one settler of eleven, 24 Dec).
// Fallout 4's worker uses the piece as furniture, which has places of its own to walk to.
struct WorkAt
{
    float at[3];
    DWORD when;
    bool beside;
};
std::map<UInt32, WorkAt> g_workAt;  // work piece -> what the last look found
int g_beside = 0;                   // tests

UInt32 WorkSpot(void* a, void* work)
{
    const UInt32 id = FormID(work);
    const float* p = RefPos(work);
    void* m = g_spot.count(id) ? LookupForm(g_spot[id]) : nullptr;
    if (!IsSpot(m))
        m = nullptr;
    auto it = g_workAt.find(id);
    const bool moved = it != g_workAt.end() && power::Dist(it->second.at, p) > 1.f;
    if (it != g_workAt.end() && !moved && (GetTickCount() - it->second.when < 60000 || !Get3D(a) || !Get3D(work)) && (m || !it->second.beside))
        return m && it->second.beside ? FormID(m) : 0;
    if (!Get3D(a) || !Get3D(work) || !navbuild::On() || settle::LoadSettling())
        return m && !moved ? FormID(m) : 0;
    WorkAt w = {{p[0], p[1], p[2]}, GetTickCount(), false};
    const navbuild::Way way = navbuild::WayTo(a, p);
    if (way.to != 0xFFFF)
        return g_workAt[id] = w, 0;
    if (way.from == 0xFFFF)  // (one who lies in bed is off the map: asked again when it is up)
        return m && !moved ? FormID(m) : 0;
    if (!m)  // one from before a load
        build::ForEachDynRef([&](void* f) {
            if (m || !IsSpot(f) || power::Dist(RefPos(f), p) > 150.f)
                return;
            for (const auto& kv : g_spot)
                if (kv.second == FormID(f))
                    return;
            m = f;
        });
    float at[3];
    bool any = false;
    const float face = RefRot(work)[2];
    for (float r : {60.f, 90.f, 120.f, 150.f})
        for (int k = 0; k < 8 && !any; ++k)  // its front first (+Y), then to both sides
        {
            const float t = face + (k % 2 ? -1.f : 1.f) * (float)((k + 1) / 2) * 0.7853982f;
            at[0] = p[0] + r * sinf(t), at[1] = p[1] + r * cosf(t), at[2] = p[2];
            const navbuild::Way to = navbuild::WayTo(a, at);
            any = to.found && to.to != 0xFFFF && !to.at.empty() && fabsf(to.at.back().z - p[2]) < 60.f;
            if (any)
                at[2] = to.at.back().z;
        }
    if (!any)
        return g_workAt[id] = w, 0;
    w.beside = true, g_workAt[id] = w, ++g_beside;
    const float yaw = atan2f(p[0] - at[0], p[1] - at[1]) * 57.29578f;
    if (!m)
    {
        m = settlers::PlaceAt(kHeadingMarker, kFormType_Reference, at[0], at[1], at[2], work);
        if (!m)
            return 0;
        settlers::SetRefPersists(m, true);
        Log("people: %08X beside %08X is where its settler goes: no way to its middle", FormID(m), id);
    }
    else
        RunCmd(m, "SetPos X %.1f", at[0]), RunCmd(m, "SetPos Y %.1f", at[1]), RunCmd(m, "SetPos Z %.1f", at[2]);
    RunCmd(m, "SetAngle Z %.2f", yaw < 0.f ? yaw + 360.f : yaw);
    return g_spot[id] = FormID(m);
}

// a stall that is gone takes its marker along
void Forget() { g_spot.clear(), g_workAt.clear(); }
void SweepSpots()
{
    for (auto it = g_spot.begin(); it != g_spot.end();)
    {
        void *s = LookupForm(it->first), *m = LookupForm(it->second);
        if (s && !build::IsGone(s))
        {
            ++it;
            continue;
        }
        if (IsSpot(m))
            settlers::SetRefPersists(m, false), build::DeleteRef(m);
        it = g_spot.erase(it);
    }
}

// A New Vegas actor takes a bed's first free side (0x005682c0: the first marker not marked used), also when a wall stands
// there: it walks up to the wall and stays awake all night (two beds of Base drivein, 52 units from the pillow side). The
// sides that can't be got at are marked used before its owner goes to bed, so it takes the other. Returns those sides.
#ifdef NVWS_TESTBUS
bool g_bedTold = false;  // ws_people_bed: a line a side
#endif
UInt32 BedSides(void* bed)
{
    void* node = Get3D(bed);
    char* mk = node ? (char*)((void*(__cdecl*)(void*))0x00c54400)(node) : nullptr;  // its BSFurnitureMarker
    void* base = BaseForm(bed);
    if (!mk || !base || FormType(base) != 0x27)
        return 0;
    const char* m = *(const char**)(mk + 0x10);  // {offset, heading (u16), refs} of 16 bytes
    const int n = (int)std::min(*(UInt32*)(mk + 0x14), 30u);
    const float *p = RefPos(bed), yaw = RefRot(bed)[2], c = cosf(yaw), sn = sinf(yaw);
    UInt32 shut = 0, all = 0;
    for (int i = 0; m && i < n; ++i)
    {
        if (!((bool(__thiscall*)(void*, UInt32))0x00509450)(base, i))  // IsMarkerEnabled
            continue;
        all |= 1u << i;
        const float* o = (const float*)(m + 16 * i);
        const float d = sqrtf(o[0] * o[0] + o[1] * o[1]), k = d > 1.f ? (d + 20.f) / d : 1.f;  // and a body's width past it
        float from[3] = {p[0], p[1], p[2] + 40.f}, hit[3];
        float to[3] = {p[0] + (o[0] * c + o[1] * sn) * k, p[1] + (o[1] * c - o[0] * sn) * k, p[2] + 40.f};
        void* col = nullptr;
        const bool struck = Raycast(Player(), from, to, hit, nullptr, &col);
        void* r = col ? clutter::RefFromCollidable(col) : nullptr;
#ifdef NVWS_TESTBUS
        if (g_bedTold)
            modlab::Out("ws_people_side: %d of %d at %.1f %.1f %.1f: to %.0f %.0f %.0f %s %08X", i, n, o[0], o[1], o[2], to[0], to[1], to[2],
                        struck ? "strikes" : "clear", r ? FormID(r) : 0u);
#endif
        if (!struck)
            continue;
        if (r != bed && !(r && IsActorRef(r)))
            shut |= 1u << i;
    }
    if (shut == all)  // no way in at all: as the game would
        shut = 0;
    for (int i = 0; i < n; ++i)
        if (all & (1u << i))
            ((void(__thiscall*)(void*, UInt32, bool))0x00568020)(bed, i, (shut >> i) & 1);
    return shut;
}

// Where one who stands at pos beside its bed should stand to lie down: 0 nowhere, 1 it is at a free side, but off its
// height (at: that side's), 2 beside the bed only (at: the nearest free side). The engine asks for the side's own height
// before anyone lies down (FUN_00919320 0x00919320, CanReach): with a second bed 124 units off, the gap is narrower than a
// body, the sleeper is lifted 31 onto the other bed's edge, and stands there all night (24 Dec, Base springmt).
int Bedside(void* bed, const float* pos, float* at, float reach, void* who)
{
    void* node = Get3D(bed);
    char* mk = node ? (char*)((void*(__cdecl*)(void*))0x00c54400)(node) : nullptr;
    void* base = BaseForm(bed);
    if (!mk || !base || FormType(base) != 0x27)
        return 0;
    const char* m = *(const char**)(mk + 0x10);
    const int n = (int)std::min(*(UInt32*)(mk + 0x14), 30u);
    const float *p = RefPos(bed), yaw = RefRot(bed)[2], c = cosf(yaw), sn = sinf(yaw);
    float best = 1e9f;
    for (int i = 0; m && i < n; ++i)
    {
        if (!((bool(__thiscall*)(void*, UInt32))0x00509450)(base, i) || ((bool(__thiscall*)(void*, UInt32, bool))0x00567f80)(bed, i, true))
            continue;  // no such side, or one that is shut or taken
        const float* o = (const float*)(m + 16 * i);
        const float x = p[0] + o[0] * c + o[1] * sn, y = p[1] + o[1] * c - o[0] * sn;
        float d = std::hypot(pos[0] - x, pos[1] - y);
        // someone else stands there: the other side first (two neighbours in the one gap between their beds pushed each other
        // out of it all night, 24 Dec, Base drivein)
        for (const settlers::Settler& s : settlers::g_settlers)
            if (void* o2 = who ? LookupForm(s.ref) : nullptr)
                if (o2 != who && Get3D(o2) && fabsf(RefPos(o2)[2] - p[2]) < 100.f && std::hypot(RefPos(o2)[0] - x, RefPos(o2)[1] - y) < 45.f)
                {
                    d += 90.f;
                    break;
                }
        if (d < best)
            best = d, at[0] = x, at[1] = y, at[2] = p[2] + o[2];
    }
    if (best > reach || (reach <= 200.f && fabsf(pos[2] - at[2]) > 60.f))
        return 0;
    return best < 30.f && fabsf(pos[2] - at[2]) > 8.f ? 1 : 2;
}

#ifdef NVWS_TESTBUS
struct Line
{
    DWORD at;
    UInt32 who, info, topic, quest;
    float dist;
    std::string voice;  // the sound file it asks for
    float secs;         // how long it was said for
};
std::vector<Line> g_lines;
std::map<UInt32, void*> g_item;  // actor -> the line it was saying at the last frame
bool g_logging = false;
DWORD g_from = 0;
#endif

// Furniture on the border of two map cells: a person sits or lies down only when its own cell is the furniture's
// (HighProcess's package movement 0x008E5E90 and FUN_008E9640: `subject's cell == target's cell`). A bed's side is 70 off
// its middle, so one bed in 15 put down has a side over a border: the sleeper stood at it all night (24 Dec, Base
// junction15, the border at x -16384). For our pieces outdoors the neighbour cell counts as the same one.
void* __thiscall CellForUse(void* target)
{
    void* own = ParentCell(target);
    char* frame = *(char**)__builtin_frame_address(0);  // the caller's ebp; its first argument is the person
    void* who = *(void**)(frame + 8);
    void* cell = who ? ParentCell(who) : nullptr;
    if (!own || !cell || own == cell || !build::IsPiece(target))
        return own;
    auto inside = (bool(__thiscall*)(void*))0x00425FD0;  // IsCellInterior
    if (inside(own) || inside(cell) || *(void**)((char*)own + 0xC0) != *(void**)((char*)cell + 0xC0))
        return own;
    return cell;
}
void HookCellForUse()
{
#ifdef NVWS_TESTBUS
    if (GetFileAttributesA((g_dir + "LLBus\\cellbug").c_str()) != INVALID_FILE_ATTRIBUTES)
        return Log("people: furniture over a cell's border: as the game has it (LLBus\\cellbug)");  // for an A/B
#endif
    for (UInt32 at : {0x008E6C9Fu, 0x008E9BD6u})
        patches::Own(at, 0x008D6F30, (void*)&CellForUse, "a few beds and chairs, those on the border of two map squares, can't be used");
}

void Tick()
{
    static bool hooked = false;
    if (!hooked)
        hooked = true, build::AddRemadeHook([](UInt32 was, UInt32 made) {
            if (g_spot.count(was))
                g_spot[made] = g_spot[was], g_spot.erase(was);
        });
    static DWORD swept = 0;
    if (GetTickCount() - swept > 1000)
        swept = GetTickCount(), SweepSpots();
    ForEachNear([&](void* a) {
        char* pr = ProcessOf(a);
        if (!pr || *(UInt32*)(pr + 0x28) != 0)  // high process only: the fields below are its own
            return;
        char* item = *(char**)(pr + 0x368);
        void* info = item ? *(void**)(item + 0x0C) : nullptr;
        if (info)  // our line: not the next one's
        {
            const UInt32 id = FormID(info), low = id & 0xFFFFFFu;
            void* g = low >= kLine0 && low < kLine1 && (id >> 24) == (ModID(kLastHello) >> 24) ? LookupForm(ModID(kLastHello)) : nullptr;
            if (g)
                *(float*)((char*)g + 0x24) = (float)(low >= kEnd0 ? low - kEnd0 + 1 : low - kLine0 + 1);  // an end is LINES' first or second
        }
#ifdef NVWS_TESTBUS
        void*& last = g_item[FormID(a)];
        if (g_logging && item && item != last)
        {
            Line l = {GetTickCount(), FormID(a), 0, 0, 0, Dist3(a, Player()), "", 0.f};
            char* re = *(char**)item;  // the item's first DialogueResponse; its voice file's path at +0x10
            if (re && *(char**)(re + 0x10)) l.voice = *(char**)(re + 0x10);
            if (info) l.info = FormID(info);
            if (void* t = *(void**)(item + 0x10)) l.topic = FormID(t);
            if (void* q = *(void**)(item + 0x14)) l.quest = FormID(q);
            g_lines.push_back(l);
        }
        if (g_logging && item)
            for (size_t k = g_lines.size(); k-- > 0;)
                if (g_lines[k].who == FormID(a))
                {
                    g_lines[k].secs = (GetTickCount() - g_lines[k].at) / 1000.f;
                    break;
                }
        last = item;
#endif
    });
}

#ifdef NVWS_TESTBUS
// why this actor says no hello now: the gates of 0x008ef715, in order ("" : it would)
std::string Gate(void* a)
{
    char *pl = (char*)Player(), *pr = ProcessOf(a);
    if (!pr || *(UInt32*)(pr + 0x28) != 0)
        return "not processed high";
    if (((bool(__thiscall*)(void*, bool))0x008a6650)(a, false))
        return "fleeing or fighting";
    bool seen = false;
    const int det = ((int(__thiscall*)(void*, bool, void*, bool*, bool, bool, int, bool*))0x008a0d10)(
        a, false, pl, &seen, false, false, 0, nullptr);
    char b[64];
    snprintf(b, sizeof b, "detection %d", det);
    if (det <= 0)
        return b;
    if (((bool(__thiscall*)(void*))0x004997b0)(pl))
        return "player sneaking";
    if (!((bool(__thiscall*)(void*))(*(UInt32**)pr)[0x66c / 4])(pr))
        return "looking at someone";
    if (Dist3(a, pl) > 150.f)
        return "over 150 away";
    if (((bool(__thiscall*)(void*, int))0x008a78f0)(a, 0))
        return "its package says no hellos";
    if (((bool(__thiscall*)(void*))0x008a69d0)(a))
        return "special idle";
    if (((bool(__thiscall*)(void*))0x009336c0)(a))
        return "in a conversation";
    if (VCall(pr, 0x128) == pl)
        return "its target is the player";
    if (*(float*)(pl + 0xE24) > 0.f)
        return "the game's hello clock";
    return "";
}

int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD now)
{
    if (t[0] == "ws_people_log" && t.size() > 1)  // 1: from now, an empty list; 0: stop
    {
        g_logging = atoi(t[1].c_str()) != 0;
        if (g_logging)
            g_lines.clear(), g_item.clear(), g_from = now;
        return 1;
    }
    if (t[0] == "ws_people_lines")  // what was said since ws_people_log 1
    {
        for (const Line& l : g_lines)
            modlab::Out("ws_people_line: %.1f %08X info %08X topic %08X quest %08X dist %.0f secs %.2f voice %s", (l.at - g_from) / 1000.f, l.who,
                        l.info, l.topic, l.quest, l.dist, l.secs, l.voice.c_str());
        modlab::Value("ws_people_lines", (float)g_lines.size());
        return 1;
    }
    if (t[0] == "ws_people_ring" && t.size() > 1)  // ws_people_ring BELL: use_test presses it, this doesn't walk there
    {
        if (void* b = LookupForm(strtoul(t[1].c_str(), nullptr, 16)))
            use::Ring(b);
        return 1;
    }
    if (t[0] == "ws_people_marks" && t.size() >= 2)  // BED: the sides the game holds for used (ExtraUsedMarkers 0x12)
    {
        void* b = LookupForm(modlab::Hex(t[1]));
        void* x = b ? ((void*(__thiscall*)(void*, UInt32))0x00410220)(((void*(__thiscall*)(void*))0x005d43c0)(b), 0x12) : nullptr;
        UInt32 used = 0;
        for (UInt32 i = 0; x && i < 30; ++i)
            used |= ((bool(__thiscall*)(void*, UInt32))0x00432f80)(x, i) ? 1u << i : 0u;
        void* y = b ? ((void*(__thiscall*)(void*, UInt32))0x00410220)(((void*(__thiscall*)(void*))0x005d43c0)(b), 0x82) : nullptr;
        modlab::Out("ws_people_marks: %s used %X reserved %X", t[1].c_str(), used, y ? *(UInt32*)((char*)y + 0xC) : 0u);
        void* who = t.size() > 2 ? LookupForm(modlab::Hex(t[2])) : nullptr;
        if (char* pr = who ? ProcessOf(who) : nullptr)  // the side it is bound for (furniture 0x140, side 0x144, place 0x148)
            if (*(int*)(pr + 0x28) <= 1)
            {
                void* f = *(void**)(pr + 0x140);
                const float* m = (const float*)(pr + 0x148);
                modlab::Out("ws_people_bound: %s to %08X side %d at %.1f %.1f %.1f", t[2].c_str(), f ? FormID(f) : 0u, (int)*(UInt8*)(pr + 0x144),
                            m[0], m[1], m[2]);
            }
        return 1;
    }
    if (t[0] == "ws_people_bed" && t.size() >= 2)  // BED: its shut sides, worked out and marked again
    {
        void* b = LookupForm(strtoul(t[1].c_str(), nullptr, 16));
        g_bedTold = true;
        const UInt32 shut = b ? BedSides(b) : 0u;
        g_bedTold = false;
        modlab::Out("ws_people_bed: %s shut sides %X", t[1].c_str(), shut);
        return 1;
    }
    if (t[0] == "ws_people_shops")  // every shopkeeper here: how far from its place, turned how far from the customer
    {
        for (const settlers::Settler& s : settlers::g_settlers)
        {
            void *a = LookupForm(s.ref), *w = s.work.empty() ? nullptr : LookupForm(s.work[0]);
            const trade::Store* st = trade::StoreOf(w);
            if (!a || !st || !Get3D(a))
                continue;
            float at[3], yaw;
            SpotOf(w, at, &yaw);
            float *p = RefPos(a), d = fabsf(fmodf(RefRot(a)[2] - yaw, 6.2831853f)) * 57.29578f;
            modlab::Out("ws_people_shop: %08X stall %08X type %d open %d off %.0f turn %.0f pkg %08X", s.ref, FormID(w), st->type,
                        ShopOpen(w, settlers::GameHour()) ? 1 : 0,
                        sqrtf((p[0] - at[0]) * (p[0] - at[0]) + (p[1] - at[1]) * (p[1] - at[1]) + (p[2] - at[2]) * (p[2] - at[2])),
                        d > 180.f ? 360.f - d : d, s.aiPkg);
        }
        return 1;
    }
    if (t[0] == "ws_people_talks")  // ws_people_talks [ACTOR]: who has a talk running, with whom, about what
    {
        void* with = t.size() > 1 ? LookupForm(modlab::Hex(t[1])) : nullptr;
        int n = 0;
        ForEachInProcess([&](void* b) {
            void* proc = *(void**)((char*)b + 0x68);
            char* run = proc ? (char*)((void*(__thiscall*)(void*))(*(void***)proc)[0x20C / 4])(proc) : nullptr;
            char* own = proc ? (char*)((void*(__thiscall*)(void*))(*(void***)proc)[0x22C / 4])(proc) : nullptr;
            char* pkg = run && run[0x20] == 0x1C ? run : own && own[0x20] == 0x1C ? own : nullptr;
            if (!pkg)
                return;
            void *speaker = *(void**)(pkg + 0xB0), *listener = *(void**)(pkg + 0xB4), *topic = *(void**)(pkg + 0x8C);
            if (with && b != with && speaker != with && listener != with)
                return;
            ++n;
            modlab::Out("ws_people_talk: %08X %s package %p speaker %08X listener %08X topic %08X", FormID(b), pkg == run ? "runs" : "has",
                        (void*)pkg, speaker ? FormID(speaker) : 0u, listener ? FormID(listener) : 0u,
                        topic && ffguard::Readable((uintptr_t)topic, 0x10) ? FormID(topic) : 0u);
        });
        modlab::Out("ws_people_talks: %d", n);
        return 1;
    }
    if (t[0] == "ws_people_list")  // ws_people_list [RADIUS]: who is near, the package, what stops a hello
    {
        const float r = t.size() > 1 ? (float)atof(t[1].c_str()) : 1e9f;
        ForEachNear([&](void* a) {
            const float d = Dist3(a, Player());
            if (d > r)
                return;
            char* pk = PackageOf(a);
            float* p = RefPos(a);
            modlab::Out("ws_people: %08X base %08X npc %d dead %d at %.0f %.0f %.0f dist %.0f package %08X type %d flags %08X fb "
                        "%04X hello '%s' sitting %d", FormID(a), BaseForm(a) ? FormID(BaseForm(a)) : 0u,
                        BaseForm(a) && FormType(BaseForm(a)) == 0x2A ? 1 : 0, settlers::IsDead(a) ? 1 : 0, p[0], p[1], p[2], d,
                        pk ? FormID(pk) : 0u, pk ? (int)*(signed char*)(pk + 0x20) : -1, pk ? *(UInt32*)(pk + 0x1C) : 0u,
                        pk ? *(UInt16*)(pk + 0x22) : 0, Gate(a).c_str(), settlers::Sitting(a));
        });
        return 1;
    }
    return 0;
}
#endif
}  // namespace people
