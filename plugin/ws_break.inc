// ws_break.inc: a settlement piece broken by the NV Destruction mod (23 Dec; the creator: "any sort of barricades within the
// settlements ... can be destroyed as well, and then you have to repair them").
//
// NV Destruction newer than 2.1.0 (nvd_api.h, 24 Dec) breaks our walls board by board and sheet by sheet, by the list we ship
// (NVDestruction_NVWorkshop.ini), and says what share of a piece still stands. The first dent, hole or board gone: the piece is
// damaged, it offers its repair and loses nothing else. At kDown or less it is down: its ratings are lost and people walk through.
// Whole again, it is put back where it stands (MakeWhole).
// Nothing of it left standing: it is destroyed. It leaves the settlement as a scrapped piece does, with nothing back, a line
// names it, and its outline stands there: built again with R or cleared with X (ws_ghost.inc; the creator, 24 Dec). Its rubble
// lies there until a load or the area is left (Forget). What stood on it stays where it is, but a turret with nothing under it
// any more blows up.
//
// Pieces that aren't on the list, and 2.1.0, which has no interface: a broken piece is told by its own state. When parts of a wall fall, or
// a hole a person fits through opens, NV Destruction takes the model's collision out of the Havok world and hangs boxes for
// what still stands under the ref's root (game_pieces.h StandingCollision). A piece near the player whose own bodies are all
// out of the world, in two looks running, is broken. Bullet holes alone change no collision: they are not damage here.
//
// A broken piece goes on the daily update's damage list (ws_daily.inc g_damage), as a destroyed turret does: its ratings are
// lost and build mode offers its repair (R) at the usual price. When it is whole again (R, or the settlers' mending) it is
// made again at its spot as a new ref: NV Destruction keeps its cuts by form id and would put them back on the old one.
//
// NV Destruction makes everything whole at a load (its Reset; D3: damage isn't saved), and a cell that was reset. So does our
// record (24 Dec: a wall stood whole after a load and still asked for its repair): the damage of a piece broken by NV
// Destruction goes, back to what a raid had done to it before.
// Without NVDestruction.dll nothing here runs.

namespace brk
{
const float kDownWire = 0.8f;   // APPROX(broken-down): a wire fence's share counts its squares, and a hole to walk through is few
const float kDown = 0.5f;       // APPROX(broken-down): Fallout 4's walls don't break; where the hole is isn't known here
const float kGoneWire = 0.2f;   // APPROX(broken-down): the last few squares at a fence's posts are no fence
const DWORD kLookMs = 500;
const float kNear = 6000.f;     // the loaded cells reach 8192 or more from the player: nearer than this, bodies are in the world
const DWORD kSettleMs = 4000;   // after a load, the pieces' bodies go in over some frames

std::map<UInt32, int> g_out;    // looks running with the collision out
std::map<UInt32, wsdaily::Damage> g_broken;  // broken now, and the damage each had before (a raid's)
std::map<UInt32, wsdaily::Damage> g_undo;    // broken in the save that was loaded: whole now
std::map<UInt32, int> g_backIn;              // broken pieces whose own collision is back: looks running
std::set<UInt32> g_whole;       // whole again: to be made again once their 3D is there
std::set<UInt32> g_gone;        // ids of deleted pieces that had holes: NV Destruction still holds the cuts for them
struct Drawn { void* root; std::vector<void*> data; };
std::map<UInt32, Drawn> g_drawn;  // each piece's geometry as first seen: a cut puts new geometry in its place
double g_lookMs = 0;            // tests: the last look at all of them
DWORD g_loadAt = 0;
int g_destroyed = 0, g_chipped = 0, g_breaks = 0, g_remade = 0, g_freshIds = 0, g_undone = 0, g_restored = 0;  // tests
UInt32 g_lastWas = 0, g_lastMade = 0;            // tests: the last piece made again

const nvdapi::Api* g_api = nullptr;
std::map<UInt32, DWORD> g_room;  // pieces just built or whole again, and when
std::map<UInt32, nvdapi::PiecesMsg> g_told;  // what its messages said since the last frame, by ref
std::set<UInt32> g_lost;         // nothing of them stands: destroyed on the next look
std::map<std::string, int> g_lostNames;  // ... and to be named, once no more fall
DWORD g_lostAt = 0;
const DWORD kLostSayMs = 1500;
std::set<UInt32> g_down;         // of the broken ones: nothing to stand in anybody's way

// on the main thread, from inside its own frame: only noted here
void FromDestruction(NVSEMessage* msg)
{
    const nvdapi::PiecesMsg* m = msg && msg->type == nvdapi::kMsgPieces ? (const nvdapi::PiecesMsg*)msg->data : nullptr;
    if (!m || msg->dataLen < nvdapi::kPiecesMsgFirst)
        return;
    nvdapi::PiecesMsg& t = g_told[m->refId];
    t = nvdapi::PiecesMsg();
    memcpy(&t, m, (std::min)((size_t)msg->dataLen, sizeof t));
}

// does NV Destruction break this piece by its own boards and sheets, and tell us?
int ByPieces(void* ref)  // 1 boards and sheets, 2 a wire fence, 0 no
{
    void* base = g_api && ref ? BaseForm(ref) : nullptr;
    if (!base || FormType(base) != 0x20)  // (it breaks statics only)
        return 0;
    static std::map<UInt32, int> known;
    const auto it = known.find(FormID(base));
    if (it != known.end())
        return it->second;
    const char* model = menu::ModelPath(base);
    return known[FormID(base)] = model ? g_api->Breaks(model) : 0;
}

bool Left(void* ref, nvdapi::PiecesMsg& m)
{
    m = nvdapi::PiecesMsg();
    m.size = sizeof m;
    return g_api && g_api->Left(ref, &m);
}

bool Active()
{
    static int on = -1;
    if (on < 0)
    {
        on = GetModuleHandleA("NVDestruction.dll") != nullptr;
        if (on)
            if (auto get = (nvdapi::ApiFn)GetProcAddress(GetModuleHandleA("NVDestruction.dll"), "NVDestruction_Api"))
                if (const nvdapi::Api* a = get(); a && a->version >= 1 && a->size >= offsetof(nvdapi::Api, Forget))
                    g_api = a;
        Log("break: NV Destruction is %s", g_api ? "there, and tells what breaks" : on ? "there: broken pieces need repair" :
            "not installed");
    }
    return on != 0;
}

// how many bodies the ref's own model has, and how many are in the Havok world. NV Destruction's boxes for what stands hang
// under a node of their own without collision (LooksLikeStanding): not counted as the model's.
struct Bodies { int own = 0, in = 0, standing = 0; };
Bodies Look(void* ref)
{
    Bodies b;
    void* root = Get3D(ref);
    auto body = [](char* node) -> char* {
        char* col = *(char**)(node + 0x1C);                 // NiAVObject's collision object
        char* wo = col ? *(char**)(col + 0x10) : nullptr;   // its bhkWorldObject
        return wo ? *(char**)(wo + 8) : nullptr;            // the hkpWorldObject: its world at +8
    };
    auto standing = [&](char* n) {
        void* node = ((void*(__thiscall*)(void*))(*(void***)n)[3])(n);  // GetAsNiNode
        if (!node || *(char**)(n + 0x1C))
            return 0;
        char** kids = *(char***)(n + 0xA0);
        const UInt16 count = *(UInt16*)(n + 0xA6);
        int boxes = 0;
        for (UInt16 i = 0; kids && i < count; ++i)
            if (kids[i])
            {
                if (!*(char**)(kids[i] + 0x1C))
                    return 0;
                ++boxes;
            }
        return boxes;
    };
    if (!root)
        return b;
    std::set<char*> theirs;
    char** kids = *(char***)((char*)root + 0xA0);
    const UInt16 count = *(UInt16*)((char*)root + 0xA6);
    for (UInt16 i = 0; kids && i < count; ++i)
        if (kids[i])
            if (const int n = standing(kids[i]))
            {
                b.standing += n;
                char** g = *(char***)(kids[i] + 0xA0);
                for (UInt16 k = 0; k < *(UInt16*)(kids[i] + 0xA6); ++k)
                    theirs.insert(g[k]);
            }
    WalkNiTree((char*)root, 0, [&](char* node) {
        if (theirs.count(node))
            return;
        if (char* w = body(node))
            ++b.own, b.in += *(void**)(w + 8) != nullptr;
    });
    return b;
}

// the geometry data the ref draws (NiGeometry +0xB8)
std::vector<void*> DataOf(void* root)
{
    std::vector<void*> d;
    WalkNiTree((char*)root, 0, [&](char* n) {
        const char** rtti = ((const char**(__thiscall*)(void*))(*(void***)n)[2])(n);  // NiObject::GetRTTI: its name first
        if (rtti && rtti[0] && !strncmp(rtti[0], "NiTri", 5))
            d.push_back(*(void**)(n + 0xB8));
    });
    return d;
}

// has any of the geometry it was first seen with gone? (a decal only adds some)
bool Holed(void* ref)
{
    void* root = Get3D(ref);
    if (!root)
        return false;
    const std::vector<void*> now = DataOf(root);
    Drawn& was = g_drawn[FormID(ref)];
    if (was.root != root)
    {
        was = {root, now};
        return false;
    }
    for (void* d : was.data)
        if (std::find(now.begin(), now.end(), d) == now.end())
            return true;
    return false;
}

// on the damage list, as TurretDeaths does it: all its ratings, or none taken off when it has none
void Break(void* ref, bool down = true)
{
    const UInt32 id = FormID(ref);
    if (!down)  // a dent, a hole, a board or a sheet off: listed for its repair, with a raid's damage as it was
    {
        if (!g_broken.count(id))
            g_broken[id] = wsdaily::g_damage.count(id) ? wsdaily::g_damage[id] : wsdaily::Damage();
        wsdaily::g_damage.emplace(id, wsdaily::Damage());
        ++g_chipped;
        Log("break: %08X (base %08X) dented or chipped: repair offered", id, FormID(BaseForm(ref)));
        return;
    }
    g_down.insert(id);
    if (!g_broken.count(id))
        g_broken[id] = wsdaily::g_damage.count(id) ? wsdaily::g_damage[id] : wsdaily::Damage();
    wsdaily::At at(settlers::SiteOfRef(ref));
    float r[4] = {0, 0, 0, 0};
    wsdaily::Damage d = wsdaily::Damage();
    if (wsdaily::RatingsOf(ref, r))
        for (int k = 0; k < 4; ++k)
            d.d[k] = r[k];
    wsdaily::g_damage[id] = d;
    if (!wsdaily::NoDamage(d))
    {
        bool touched[4];
        for (int k = 0; k < 4; ++k)
            touched[k] = d.d[k] > 0.f;
        std::vector<UInt32> ids;
        std::vector<nvws::daily::RatedPiece> pieces;
        wsdaily::Pieces(ids, pieces);
        nvws::daily::DamageRatingsFromPieces(pieces, touched, wsdaily::g_carry);
    }
    settlers::Recalculate();
    ++g_breaks;
    Log("break: %08X (base %08X) broken at site %d: food %.1f water %.1f safety %.1f power %.1f lost until it is repaired", id,
        FormID(BaseForm(ref)), settlers::SiteOfRef(ref), d.d[0], d.d[1], d.d[2], d.d[3]);
}

// whole without a repair (a load, a cell reset): the damage the breaking put on it goes, and what it had before stays
void Undo(UInt32 id, const wsdaily::Damage& before)
{
    auto it = wsdaily::g_damage.find(id);
    void* ref = LookupForm(id);
    if (it == wsdaily::g_damage.end() || health::ByHits(id))  // (destroyed by hits as well: that stays)
        return;
    wsdaily::Damage back;
    bool touched[4], any = false;
    for (int k = 0; k < 4; ++k)
    {
        touched[k] = it->second.d[k] > 0.f, any = any || touched[k];
        back.d[k] = std::min(before.d[k], it->second.d[k]);
    }
    if (wsdaily::NoDamage(back))
        wsdaily::g_damage.erase(it);
    else
        it->second = back;
    ++g_undone;
    Log("break: %08X stands whole again by itself: its damage goes%s", id, wsdaily::NoDamage(back) ? "" : ", but for a raid's");
    if (!any || !ref || build::IsGone(ref))
        return;
    wsdaily::At at(settlers::SiteOfRef(ref));
    std::vector<UInt32> ids;
    std::vector<nvws::daily::RatedPiece> pieces;
    wsdaily::Pieces(ids, pieces);
    nvws::daily::DamageRatingsFromPieces(pieces, touched, wsdaily::g_carry);
    settlers::Recalculate();
}

std::map<unsigned, nvws::daily::DamageRec> ToSave()
{
    std::map<unsigned, nvws::daily::DamageRec> out;
    for (const auto* list : {&g_undo, &g_broken})  // (g_undo: a save made in the first seconds after a load)
        for (const auto& kv : *list)
            if (wsdaily::g_damage.count(kv.first))
                for (int k = 0; k < 4; ++k)
                    out[kv.first].d[k] = kv.second.d[k];
    return out;
}
void Loaded(const std::map<unsigned, nvws::daily::DamageRec>& broken)
{
    g_undo.clear();
    for (const auto& kv : broken)
        for (int k = 0; k < 4; ++k)
            g_undo[kv.first].d[k] = kv.second.d[k];
}

// the ref made again where it stands: whole, with a form id NV Destruction holds nothing for
void* Again(void* ref)
{
    void* on = build::StackParentOf(ref);
    const float* p = RefPos(ref);
    const float x = p[0], y = p[1], z = p[2], yaw = RefRot(ref)[2] * 57.29578f;
    void* made = build::RemadeHere(ref, FormID(BaseForm(ref)), x, y, z, yaw, true);
    if (!made || made == ref)
        return ref;
    build::Placed(made);
    if (on && !build::IsGone(on))
        build::SetStackParent(made, on);
    return made;
}

// ws_daily's Revive: a damaged piece is whole again
void Whole(UInt32 id)
{
    if (g_broken.count(id))
        g_whole.insert(id);
}

// where the line from + t d (t 0 to 1) enters r's box, grown by `grow` all round; 2: it doesn't
float CrossesBox(void* r, const std::vector<float>& B, const float from[3], const float d[3], float grow)
{
    float l[3], ld[3], t0 = 0.f, t1 = 1.f;
    RefLocal(r, from, d, l, ld);
    for (int k = 0; k < 3; ++k)
    {
        const float lo = B[k] - grow, hi = B[k + 3] + grow;
        if (fabsf(ld[k]) < 1e-4f)
        {
            if (l[k] < lo || l[k] > hi)
                return 2.f;
            continue;
        }
        const float a = (lo - l[k]) / ld[k], b = (hi - l[k]) / ld[k];
        t0 = std::max(t0, std::min(a, b)), t1 = std::min(t1, std::max(a, b));
    }
    return t0 <= t1 ? t0 : 2.f;
}

// APPROX(rug-aim), 25 Dec (pieces_test): a rug has no body here (it is walked over; Fallout 4's have one), so the ray goes through it to
// the floor or the land, and a rug on a built floor couldn't be selected, moved, stored or scrapped. It is met at its box
bool IsRug(void* r, const std::vector<float>& B)
{
    return B[5] - B[2] < 4.f && !g_boxes.count(FormID(BaseForm(r)) & 0xFFFFFFu);
}

// build mode's crosshair when its ray met no piece: a broken or damaged one whose box the ray crosses (a wall that lies flat has nothing
// for the ray to meet, and is the one to repair), or with `small` also a small thing (a lamp stand, a chair, a rack: its
// collision follows its shape, and between its parts the ray meets nothing) and a rug. The nearest box. `rugs`: rugs only (the ray met
// a piece, and a rug may lie on it)
const float kSmallThing = 130.f;  // across, both ways: no wall, fence, door frame or stair
void* Aimed(const float from[3], const float to[3], bool small, bool rugs)
{
    const float d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    void* best = nullptr;
    float at = 2.f;
    std::vector<UInt32> ids;
    if (small)
        ids = refs::Ours();
    const size_t placed = ids.size();
    if (!rugs)
    {
        for (const auto& kv : g_broken)
            ids.push_back(kv.first);
        for (const auto& kv : wsdaily::g_damage)  // one half broken has gaps between its boards: R missed it through them (24 Dec)
            if (!g_broken.count(kv.first))
                ids.push_back(kv.first);
    }
    for (size_t i = 0; i < ids.size(); ++i)
    {
        void* r = LookupForm(ids[i]);
        if (!r || !BaseForm(r) || fabsf(RefPos(r)[0] - from[0]) > 900.f || fabsf(RefPos(r)[1] - from[1]) > 900.f)
            continue;
        const std::vector<float>* B = build::IsPiece(r) && !build::IsGone(r) && !build::IsWireRef(r) ? BoundsOf(r) : nullptr;
        if (!B || (i < placed && FormID(r) == build::g_b.refID))
            continue;
        const bool rug = i < placed && IsRug(r, *B);
        if (i < placed && !rug && (rugs || (*B)[3] - (*B)[0] > kSmallThing || (*B)[4] - (*B)[1] > kSmallThing))
            continue;
        const float t0 = CrossesBox(r, *B, from, d, rug ? 1.f : i < placed ? 0.f : 4.f);
        if (t0 < at)
            at = t0, best = r;
    }
    return best;
}

void Remade(UInt32 was, UInt32)
{
    // (Deleted follows and takes its damage back.) Only one that had holes: every turret set down is made again, and the next
    // piece got the first one's id and was made again a moment later, without the wire just put on it (24 Dec)
    if (void* r = Active() ? LookupForm(was) : nullptr; r && !ByPieces(r) && (g_broken.count(was) || g_whole.count(was) || (g_drawn.count(was) && Holed(r))))
        g_gone.insert(was);
    g_told.erase(was), g_down.erase(was);
    g_out.erase(was), g_broken.erase(was), g_backIn.erase(was), g_whole.erase(was), g_drawn.erase(was);
}

void Deleted(UInt32 id)
{
    if (void* r = Active() ? LookupForm(id) : nullptr; r && ByPieces(r))
        g_api->MakeWhole(r);  // or the next piece with this id would start with its damage
    else if (Active() && (g_broken.count(id) || g_drawn.count(id)))
        if (void* r = LookupForm(id))
            if (g_broken.count(id) || Holed(r))
                g_gone.insert(id);
    g_told.erase(id), g_down.erase(id), g_lost.erase(id);
    g_out.erase(id), g_broken.erase(id), g_backIn.erase(id), g_undo.erase(id), g_whole.erase(id), g_drawn.erase(id);
}

// a new piece on a deleted one's form id would take over its holes: made again, on another id
void Built(void* ref)
{
    if (Active())
        g_room[FormID(ref)] = GetTickCount();  // what fell where it stands now: taken away once it is drawn (Tick)
    g_drawn.erase(FormID(ref));  // stored and set up again, its 3D is new: at the old one's address by chance, it read as holed (26 Dec)
    if (g_gone.count(FormID(ref)))
        g_broken[FormID(ref)] = wsdaily::Damage(), g_whole.insert(FormID(ref)), ++g_freshIds;
}

bool Carried(UInt32 id)
{
    for (const build::Carried& c : build::g_carry)
        if (c.id == id)
            return true;
    return false;
}

// the pieces nothing is left of: gone from the settlement, and named once no more fall
void DestroyLost(DWORD now)
{
    std::set<UInt32> lost;
    lost.swap(g_lost);
    for (UInt32 id : lost)
    {
        void* r = LookupForm(id);
        if (!r || build::IsGone(r) || !build::IsPiece(r))
            continue;
        const UInt32 base = FormID(BaseForm(r));
        const std::string name = menu::PieceName(base);
        Log("break: %08X (base %08X) destroyed: nothing of it stands", id, base);
        if (g_api->size > offsetof(nvdapi::Api, Forget) && g_api->Forget)
            g_api->Forget(r);  // before Deleted's MakeWhole, which would clear its rubble away
        ghost::Leave(r);
        build::Removed(r);
        build::DeleteRef(r);
        ++g_lostNames[name.empty() ? "A PIECE" : name], g_lostAt = now, ++g_destroyed;
    }
    if (!lost.empty())
        settlers::Recalculate();
    if (g_lostNames.empty() || now - g_lostAt < kLostSayMs)
        return;
    std::string s;
    int kinds = 0, more = 0;
    for (const auto& kv : g_lostNames)
        if (++kinds <= 3)
            s += (s.empty() ? "" : ", ") + kv.first + (kv.second > 1 ? " x" + std::to_string(kv.second) : "");
        else
            more += kv.second;
    build::Msg("Destroyed: %s%s.", s.c_str(), more ? (" and " + std::to_string(more) + " more").c_str() : "");
    g_lostNames.clear();
}

void Tick()
{
    static bool hooked = false;
    if (!hooked)
    {
        hooked = true, build::AddBuiltHook(Built), build::AddRemadeHook(Remade), build::AddDeletedHook(Deleted);
        // a wall broken through stands in nobody's way: the settlement's navmesh is made without it, and with it again once
        // it is repaired. APPROX(broken-standing): what still stands of it isn't cut out
        navbuild::g_skipPiece = [](void* ref) { return g_down.count(FormID(ref)) != 0; };
    }
    const DWORD now = GetTickCount();
    // broken in the save, whole after its load, with NV Destruction or without; the ratings once everything is powered again
    if (!settlers::g_rebuild && !g_undo.empty())
        for (auto it = g_undo.begin(); it != g_undo.end();)
        {
            const auto d = wsdaily::g_damage.find(it->first);
            if (now - g_loadAt < kSettleMs && d != wsdaily::g_damage.end() && !wsdaily::NoDamage(d->second))
            {
                ++it;
                continue;
            }
            Undo(it->first, it->second);
            it = g_undo.erase(it);
        }
    if (!Active() || settlers::g_rebuild || now - g_loadAt < kSettleMs)
        return;
    // what fell of a piece that stood here, out of the new one's room (bodies::Clear): once its 3D is there, and again for what still
    // drops in a moment later
    for (auto it = g_room.begin(); it != g_room.end();)
    {
        void* r = LookupForm(it->first);
        const DWORD old = now - it->second;
        if (r && !build::IsGone(r) && Get3D(r))
            bodies::Clear(r);
        it = !r || build::IsGone(r) || old > 1500 ? g_room.erase(it) : std::next(it);
    }
    const UInt32 held = build::g_b.kind != build::kNone ? build::g_b.refID : g_hold.active ? g_hold.refID : 0;
    if (!g_whole.empty() && !held)
    {
        const std::set<UInt32> due = g_whole;
        for (UInt32 id : due)
        {
            void* r = LookupForm(id);
            if (r && !build::IsGone(r) && build::IsPiece(r) && !Get3D(r))
                continue;  // its cell isn't loaded: once it is
            g_whole.erase(id);
            if (!r || build::IsGone(r) || !build::IsPiece(r))
                continue;
            if (ByPieces(r))  // put back where it stands
            {
                g_api->MakeWhole(r);
                g_told.erase(id), g_down.erase(id), g_broken.erase(id), g_backIn.erase(id);
                g_room[id] = now;
                ++g_restored, g_lastWas = g_lastMade = id;
                Log("break: %08X whole again where it stands", id);
                continue;
            }
            g_down.erase(id);
            void* made = Again(r);
            if (made == r)
                g_broken.erase(id);  // (couldn't be made: the next look finds it broken anew)
            ++g_remade, g_lastWas = id, g_lastMade = FormID(made);
            Log("break: %08X whole again as %08X", id, FormID(made));
        }
    }
    std::map<UInt32, nvdapi::PiecesMsg> told;
    told.swap(g_told);
    for (const auto& kv : told)
    {
        void* r = LookupForm(kv.first);
        if (!r || build::IsGone(r) || !build::IsPiece(r) || g_whole.count(kv.first))
            continue;
        ghost::Shaken(r);
        nvdapi::PiecesMsg is = kv.second;  // as it is now: the message can be older than a repair
        if (nvdapi::PiecesMsg m; g_api && is.standing > 0)
        {
            if (!Left(r, m))
                continue;  // nothing is known of it any more: whole
            is = m;
        }
        if (kv.first == held || Carried(kv.first))
            g_told.insert(kv);  // once it is set down
        else if (is.pieces > 0 && (is.standing <= 0 || (ByPieces(r) == 2 && is.left <= kGoneWire)))
            g_lost.insert(kv.first);
        else if (is.left <= (ByPieces(r) == 2 ? kDownWire : kDown) && !g_down.count(kv.first))
            Break(r);
        else if ((is.standing < is.pieces || is.marked > 0) && !g_broken.count(kv.first))
        {
            Log("break: %08X has %d of %d pieces standing, %d marked, %.2f left", kv.first, is.standing, is.pieces, is.marked, is.left);
            Break(r, false);
        }
    }
    DestroyLost(now);
    ghost::Perch(now, g_lostNames, g_lostAt);
    static DWORD last = 0;
    void* p = Player();
    if (now - last < kLookMs || !p)
        return;
    last = now;
    LARGE_INTEGER t0, t1, hz;
    QueryPerformanceCounter(&t0);
    const float* pp = RefPos(p);
    std::vector<void*> broke;
    std::vector<UInt32> whole;
    std::map<UInt32, int> out;
    build::ForEachPlaced([&](void* f) {
        const UInt32 id = FormID(f);
        if (id == held || g_whole.count(id) || !BaseForm(f) || FormType(BaseForm(f)) != 0x20 || !Get3D(f))  // statics
            return;
        if (Carried(id))
            return;
        const float* fp = RefPos(f);
        if (fabsf(fp[0] - pp[0]) > kNear || fabsf(fp[1] - pp[1]) > kNear)
            return;
        nvdapi::PiecesMsg m;
        if (ByPieces(f) && Left(f, m))  // it tells (one it holds nothing of, or breaks by its old rules: looked at)
        {
            g_backIn.erase(id);
            return;
        }
        if (!g_drawn.count(id) || g_drawn[id].root != Get3D(f))
            Holed(f);  // its geometry noted
        const Bodies b = Look(f);
        if (g_broken.count(id) && b.own > 0 && b.in == b.own)
        {
            if (++g_backIn[id] >= 4)  // two seconds: its cell came back and NV Destruction didn't put the hole in again
                whole.push_back(id);
        }
        else
            g_backIn.erase(id);
        if (!b.own || b.in)
            return;
        const auto was = g_out.find(id);
        out[id] = was == g_out.end() ? 1 : was->second + 1;
        if (out[id] >= 2 && !g_broken.count(id))  // (one a raid had damaged as well: paid for once, 24 Dec)
            broke.push_back(f);
    });
    g_out.swap(out);
    for (void* f : broke)
        Break(f);
    for (UInt32 id : whole)
    {
        const wsdaily::Damage before = g_broken[id];
        g_broken.erase(id), g_backIn.erase(id), g_down.erase(id);
        Undo(id, before);
    }
    QueryPerformanceCounter(&t1), QueryPerformanceFrequency(&hz);
    g_lookMs = 1000.0 * (double)(t1.QuadPart - t0.QuadPart) / (double)hz.QuadPart;
}

void OnMsg(NVSEMessage* msg)
{
    if (!msg)
        return;
    if (msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu)
        g_room.clear(), bodies::g_dead.clear(), g_lost.clear(), g_lostNames.clear(), g_told.clear(), g_down.clear(), g_out.clear(), g_broken.clear(), g_backIn.clear(), g_whole.clear(), g_gone.clear(), g_drawn.clear(), g_loadAt = GetTickCount();
    else if (msg->type == kMessage_PostLoadGame)
        g_loadAt = GetTickCount();
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)
{
    if (t[0] != "ws_break")  // ws_break [REF [again]]: the counts, and the ref's state; again: made again as a repaired one is
        return 0;
    void* r = t.size() > 1 ? ResolveRefToken(t[1]) : nullptr;
    if (r && t.size() > 2 && t[2] == "again")
    {
        r = Again(r);
        modlab::Out("ws_break: made again as %08X", FormID(r));
        return 1;
    }
    const Bodies b = r ? Look(r) : Bodies();
    modlab::Out("ws_break: active %d, %d broken, %d made again, %d fresh ids; %08X: %d of its %d bodies in the world, %d boxes standing, damaged %d; last %08X -> %08X",
                (int)Active(), g_breaks, g_remade, g_freshIds, r ? FormID(r) : 0, b.in, b.own, b.standing,
                r ? (int)wsdaily::g_damage.count(FormID(r)) : 0, g_lastWas, g_lastMade);
    if (void* root = r && t.size() > 2 ? Get3D(r) : nullptr)  // a third word: its tree
        WalkNiTree((char*)root, 0, [&](char* n) {
            const char** rtti = ((const char**(__thiscall*)(void*))(*(void***)n)[2])(n);
            char* col = *(char**)(n + 0x1C);
            char* wo = col ? *(char**)(col + 0x10) : nullptr;
            char* hk = wo ? *(char**)(wo + 8) : nullptr;
            modlab::Out("ws_break: %08X %s '%s' parent %08X collision %08X world %08X", (UInt32)n, rtti ? rtti[0] : "?",
                        *(char**)(n + 8) ? *(char**)(n + 8) : "", *(UInt32*)(n + 0x18), (UInt32)col, hk ? *(UInt32*)(hk + 8) : 0);
        });
    modlab::Value("ws_break_active", Active() ? 1.f : 0.f);
    modlab::Value("ws_break_api", Active() && g_api ? 1.f : 0.f);
    modlab::Value("ws_break_destroyed", (float)g_destroyed);
    modlab::Value("ws_break_chipped", (float)g_chipped);
    modlab::Value("ws_break_restored", (float)g_restored);
    modlab::Value("ws_break_down", r && g_down.count(FormID(r)) ? 1.f : 0.f);
    modlab::Value("ws_break_bypieces", r && Active() && ByPieces(r) ? (float)ByPieces(r) : 0.f);
    nvdapi::PiecesMsg left;
    const bool hit = r && Left(r, left);
    modlab::Value("ws_break_marked", hit ? (float)left.marked : 0.f);
    modlab::Value("ws_break_left", hit ? left.left : 1.f);
    modlab::Value("ws_break_pieces", hit ? (float)left.pieces : -1.f);
    modlab::Value("ws_break_onfoot", hit ? (float)left.standing : -1.f);
    modlab::Value("ws_break_breaks", (float)g_breaks);
    modlab::Value("ws_break_remade", (float)g_remade);
    modlab::Value("ws_break_freshids", (float)g_freshIds);
    modlab::Value("ws_break_undone", (float)g_undone);
    modlab::Value("ws_break_gonenodes", (float)clutter::g_goneNodes);
    modlab::Value("ws_break_own", (float)b.own);
    modlab::Value("ws_break_in", (float)b.in);
    modlab::Value("ws_break_standing", (float)b.standing);
    modlab::Value("ws_break_holed", r && Holed(r) ? 1.f : 0.f);
    modlab::Value("ws_break_lookms", (float)g_lookMs);
    if (const std::vector<float>* B = r ? BoundsOf(r) : nullptr)  // its box's middle, in the world
    {
        const float *p = RefPos(r), lx = ((*B)[0] + (*B)[3]) / 2, ly = ((*B)[1] + (*B)[4]) / 2;
        const float c = cosf(RefRot(r)[2]), sn = sinf(RefRot(r)[2]);
        modlab::Value("ws_break_mx", p[0] + lx * c + ly * sn);
        modlab::Value("ws_break_my", p[1] - lx * sn + ly * c);
        modlab::Value("ws_break_mz", p[2] + ((*B)[2] + (*B)[5]) / 2);
    }
    modlab::Value("ws_break_aimed", r && build::CrosshairPiece() == r ? 1.f : 0.f);
    modlab::Value("ws_break_there", r && !build::IsGone(r) && build::IsPiece(r) ? 1.f : 0.f);  // (an explosion takes a freed id)
    modlab::Value("ws_break_damaged", r && wsdaily::g_damage.count(FormID(r)) ? 1.f : 0.f);
    return 1;
}
#endif
}  // namespace brk
