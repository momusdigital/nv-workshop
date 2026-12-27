// ws_brahmin.inc: the settlements' brahmin (BRAHMIN.md; F4's WorkshopBrahmin).
//
// Included into nvworkshop.cpp's anonymous namespace after ws_settlers.inc (PlaceAt, GroundAt, SetRefPersists, Anchor,
// LinkedRef) and before ws_daily.inc, which keeps the refs (nvws::daily::Site::brahmin, the sidecar's @brahmin lines)
// and calls this file. One feature per file: this feature's code, verbs (prefix ws_brahmin) and values.
//
// What F4 does (BRAHMIN.md part 1): a non-guard recruit at a settlement with no living brahmin brings one 20% of the
// time (ws 528-532: the port's brahminAdded). CreateActor(bBrahmin) places WorkshopBrahmin at the recruit's spawn
// marker and adds it to the workshop without a job (wp 787-801), not counted in the population (bCountsForPopulation
// False, npc 63): no greeting, no happiness at its death (wp 742). Its WorkshopRatingBrahmin is what the daily update
// reads (ws 469): food += ceil(min(brahmin x 10, food) x 0.5) and fertilizer min(brahmin, 3) (both in the port). It
// grazes around a feeding trough (WorkshopBrahminSandboxObject).
//
// - The base: NVWS_Brahmin (NVWorkshop.esp CREA 0xF2E0, tools/settlers_esp.py), New Vegas's CrBrahmin with Respawn off,
//   No Low Level Processing on and DefaultSandboxLinkedMarker512 as its one package: it grazes within 512 units of its
//   linked ref, the package on the base and the link on the ref (both saved), so a load needs nothing from here.
// - Add: placed near the day's recruit (CreateActor's spawn marker is the recruit's), on the ground, persistent (as the
//   settlers: a cell reset while the player is away doesn't delete it), then Link. Spot: beside the site's trough if
//   one is built, else 150 units from the recruit toward the workbench (the way it walks in), else to either side;
//   one whose ground is more than kSpotRise from the reference's height (the ray hit a wall, fence or roof top) is
//   skipped, and the recruit's own spot is the last resort (review12 N3: a fixed +x offset could land in a wall).
//   The ground is a Havok ray, which hits nothing in a cell that isn't loaded, the daily update's usual case: when no
//   ray hit anything, the spot toward the workbench is used at the recruit's height, beside the recruit as before
//   review12 (review14 B1: else every brahmin of an away day stood inside its recruit). nvws::daily::PickSpot.
// - Link: the nearest feeding trough at its site (NVWSWorkshopBrahminFeedTrough, local 0x0009DE), else the site's
//   anchor (its workbench); never the player (with no workbench settlers::Anchor falls back to the player: then no
//   link, and the package, with nothing linked, leaves it standing). Tick links again when that target changes
//   (a trough built or scrapped).
// - APPROX(brahmin-beds): F4's AddActorToWorkshop gives a brahmin a bed (TryToAssignBedToActor, wp DEBUG 2002); here a
//   brahmin is not a settler, so it takes no bed (the port's noBedsForRobotsAndBrahmin; the lanes' ruling, 10 Dec).
//   Not a settler either for the population, happiness, assignment or the settler sweeps (ws_settle_clear).
// - Dead or gone: the daily sidecar keeps only living refs (Alive); Released turns a dead one's persistence off, so a
//   cell reset may clear the body.
namespace brahmin
{
const UInt32 kOwnBrahmin = 0xFE00F2E0;  // NVWS_Brahmin (settlers_esp.py BRAHMIN)
const UInt32 kOwnTrough = 0xFE0009DE;   // NVWSWorkshopBrahminFeedTrough (build_menu Resources/Misc)
const float kBeside = 150.f;            // from the recruit
const float kSpotRise = 100.f;          // a spot's ground this far over or under its reference: a wall or roof top
const DWORD kRelinkMs = 5000;
int g_added = 0, g_failed = 0, g_relinks = 0;  // tests

inline UInt32 Base() { return ModID(kOwnBrahmin); }

bool IsBrahmin(void* r)  // a creature ref first: kept ids and ws_brahmin_clear's scan meet any form type (24, review20 F1)
{
    return r && FormType(r) == kFormType_Creature && BaseForm(r) && FormID(BaseForm(r)) == Base();
}

bool Alive(UInt32 ref)
{
    void* a = ref ? LookupForm(ref) : nullptr;
    // IsGone: deleted or disabled (ws_brahmin_clear's Disable + MarkForDelete, or a console disable, before the engine
    // flushes the ref: review12 R2)
    return a && IsBrahmin(a) && !build::IsGone(a) && !settlers::IsDead(a);
}

// the site's trough nearest to `at` (x, y), or nullptr
void* NearestTrough(int site, const float* at)
{
    void* best = nullptr;
    float bestD = 0.f;
    const UInt32 trough = ModID(kOwnTrough);
    build::ForEachPlaced([&](void* f) {
        void* b = BaseForm(f);
        if (!b || FormID(b) != trough || build::IsGone(f) || f == settlers::g_going || settle::At(RefPos(f)) != site)
            return;
        const float* q = RefPos(f);
        float d = (q[0] - at[0]) * (q[0] - at[0]) + (q[1] - at[1]) * (q[1] - at[1]);
        if (!best || d < bestD)
            best = f, bestD = d;
    });
    return best;
}

// where it grazes: the nearest trough at the site, else the site's workbench; nullptr: nothing (never the player)
void* TargetOf(void* a, int site)
{
    if (void* best = NearestTrough(site, RefPos(a)))
        return best;
    void* an = settlers::Anchor(site);
    return an && an != Player() ? an : nullptr;
}

// 44f (review41 N2): no link or EvaluatePackage while the player's cell settles (settle::CellClock); Tick links every
// loaded brahmin again each kRelinkMs, so a held one is linked once the hold ends. moving (links::BeforeGone): its
// link is to a ref being deleted, so the link moves even then (it would point at freed memory), without the package
std::map<UInt32, bool> g_evalDue;  // 44f: moved while held: EvaluatePackage at the first Link after the hold
void Link(void* a, int site, bool moving = false)
{
    const bool held = nvws::navgate::HoldAI(false, settle::MsSinceCellChange()) != nvws::navgate::kAIGo;
    if (held && !moving)
        return;
    void* to = TargetOf(a, site);
    void* now = settlers::LinkedRef(a);
    if (to == now)
    {
        if (!held && g_evalDue.erase(FormID(a)))
            RunCmd(a, "EvaluatePackage");
        return;
    }
    if (to)
        RunCmd(a, "SetLinkedRef %08X", FormID(to));
    else
        RunCmd(a, "SetLinkedRef");  // JIP's optional ref: none clears the link
    if (!held)
        RunCmd(a, "EvaluatePackage"), g_evalDue.erase(FormID(a));
    else
        g_evalDue[FormID(a)] = true;
    ++g_relinks;
    bool trough = to && BaseForm(to) && FormID(BaseForm(to)) == ModID(kOwnTrough);
    Log("brahmin: %08X grazes at %08X%s", FormID(a), to ? FormID(to) : 0,
        !to ? " (no workbench: nothing)" : trough ? " (a trough)" : " (the workbench)");
}

// F4's CreateActor(workshop, True): 0 if none was placed
UInt32 Add(int site, UInt32 beside)
{
    void* r = beside ? LookupForm(beside) : nullptr;
    void* at = r ? r : settlers::AnchorSpot(site);  // 44f (review41 R1): a place, so the player when no anchor
    void* p = Player();
    if (!at || !p || !LookupForm(Base()))
    {
        ++g_failed;
        Log("brahmin: none placed at %d (%s)", site, !LookupForm(Base()) ? "NVWorkshop.esp has no CREA 0xF2E0: "
                                                                            "tools/settlers_esp.py" : "no spot");
        return 0;
    }
    // candidates (x, y, the reference height), in order; the first with ground near its reference wins
    const float* q = RefPos(at);
    struct Spot { float x, y, refZ; const char* what; };
    std::vector<Spot> spots;
    if (void* tr = NearestTrough(site, q))
    {
        const float* t = RefPos(tr);
        float dx = q[0] - t[0], dy = q[1] - t[1], d = sqrtf(dx * dx + dy * dy);
        if (d < 1.f)
            dx = 1.f, dy = 0.f, d = 1.f;
        spots.push_back({t[0] + dx / d * kBeside, t[1] + dy / d * kBeside, t[2], "by the trough"});
    }
    const int toward = (int)spots.size();  // toward the workbench: used when no ray hit (the cell isn't loaded)
    {
        void* an = settlers::Anchor(site);
        const float* w = an && an != p ? RefPos(an) : nullptr;
        float dx = w ? w[0] - q[0] : 1.f, dy = w ? w[1] - q[1] : 0.f, d = sqrtf(dx * dx + dy * dy);
        if (d < 1.f)
            dx = 1.f, dy = 0.f, d = 1.f;
        dx /= d, dy /= d;
        spots.push_back({q[0] + dx * kBeside, q[1] + dy * kBeside, q[2], "toward the workbench"});
        spots.push_back({q[0] - dy * kBeside, q[1] + dx * kBeside, q[2], "to one side"});
        spots.push_back({q[0] + dy * kBeside, q[1] - dx * kBeside, q[2], "to the other side"});
    }
    using nvws::daily::SpotRay;
    std::vector<SpotRay> rays;
    float gz = 0.f;
    for (const Spot& s : spots)
    {
        const bool hit = GroundAt(p, s.x, s.y, s.refZ, &gz);
        rays.push_back(!hit ? SpotRay::kMiss : fabsf(gz - s.refZ) <= kSpotRise ? SpotRay::kGround : SpotRay::kFar);
        if (rays.back() == SpotRay::kGround)
            break;
    }
    float x = q[0], y = q[1], z = q[2];
    const char* where = "the recruit's own spot";
    const int k = nvws::daily::PickSpot(rays, toward);
    if (k >= 0 && rays[k] == SpotRay::kGround)
        x = spots[k].x, y = spots[k].y, z = gz, where = spots[k].what;  // the last ray cast was this one's
    else if (k >= 0)
        x = spots[k].x, y = spots[k].y, z = spots[k].refZ,
        where = "toward the workbench (no ground read: cell not loaded)";
    void* a = settlers::PlaceAt(Base(), kFormType_Creature, x, y, z + 10.f, at);  // made in at's world (review B1)
    if (!a)
    {
        ++g_failed;
        Log("brahmin: PlaceAtMe %08X made no creature", Base());
        return 0;
    }
    settlers::SetRefPersists(a, true);  // right after PlaceAtMe, as the settlers (persistence.md)
    Link(a, site);
    ++g_added;
    Log("brahmin: %08X arrives at settlement %d with %08X (%s)", FormID(a), site, beside, where);
    return FormID(a);
}

// dropped from the list (dead, or gone): its body may go with a cell reset, as any creature's
void Released(UInt32 ref)
{
    if (void* a = LookupForm(ref))
        settlers::Persist(a, false);
    Log("brahmin: %08X no longer counts (dead or gone)", ref);
}

// the loaded ones (near the player): their trough or workbench again when it changed. sites: the daily update's
// (index = settlement), which keeps the refs
void Tick(const std::vector<nvws::daily::Site>& sites)
{
    DWORD now = GetTickCount();
    static DWORD last = 0;
    if (now - last < kRelinkMs)
        return;
    last = now;
    for (int i = 0; i < (int)sites.size(); ++i)
        for (unsigned id : sites[i].brahmin)
            if (void* a = Alive(id) ? LookupForm(id) : nullptr)
                if (Get3D(a))
                    Link(a, i);
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)
{
    const std::string& c = t[0];
    if (c.rfind("ws_brahmin", 0) != 0)
        return 0;
    if (c == "ws_brahmin_who" && t.size() >= 2)  // ws_brahmin_who REF: one brahmin's state as values
    {
        void* a = ResolveRefToken(t[1]);
        int site = a ? settle::At(RefPos(a)) : -1;
        // 44c (review35): the link is never read through (it may be freed memory). It is known when it is the target
        // Link would give it now (a live form) or the player; anything else reads linked -1, its pointer in linkedptr
        void* raw = a ? settlers::LinkedRef(a) : nullptr;
        void* lk = raw && raw == Player() ? raw : nullptr;
        for (int i = -1; a && raw && !lk && i < (int)settle::g_all.size(); ++i)  // here's site first, then each one
            if (TargetOf(a, i < 0 ? site : i) == raw)
                lk = raw;
        modlab::Value("ws_brahmin_linkedptr", (float)(uintptr_t)raw);
        bool trough = lk && BaseForm(lk) && FormID(BaseForm(lk)) == ModID(kOwnTrough);
        modlab::Value("ws_brahmin_is", IsBrahmin(a) ? 1.f : 0.f);
        modlab::Value("ws_brahmin_alive", a && Alive(FormID(a)) ? 1.f : 0.f);
        modlab::Value("ws_brahmin_3d", a && Get3D(a) ? 1.f : 0.f);
        modlab::Value("ws_brahmin_persist", settlers::Persists(a) ? 1.f : 0.f);
        modlab::Value("ws_brahmin_site", (float)site);
        modlab::Value("ws_brahmin_linked", lk ? (float)(FormID(lk) & 0xFFFFFFu) : raw ? -1.f : 0.f);
        modlab::Value("ws_brahmin_trough", trough ? 1.f : 0.f);
        modlab::Value("ws_brahmin_bench", lk && lk == settlers::Anchor(site) ? 1.f : 0.f);
        modlab::Value("ws_brahmin_player", lk && lk == Player() ? 1.f : 0.f);
        modlab::Value("ws_brahmin_dist", a && lk ? settlers::Dist(a, lk) : -1.f);
        modlab::Out("ws_brahmin_who: %08X brahmin %d alive %d 3d %d persist %d site %d linked %08X%s%s dist %.0f",
                    a ? FormID(a) : 0, IsBrahmin(a) ? 1 : 0, a && Alive(FormID(a)) ? 1 : 0, a && Get3D(a) ? 1 : 0,
                    settlers::Persists(a) ? 1 : 0, site, lk ? FormID(lk) : 0, trough ? " (trough)" : "",
                    raw && !lk ? " (linked elsewhere, not read)" : "",
                    a && lk ? settlers::Dist(a, lk) : -1.f);
        return 1;
    }
    if (c == "ws_brahmin_clear")  // tests: every NVWS_Brahmin actor leaves (disabled, deleted); the lists drop them
    {
        int n = 0;
        refs::Walk(refs::kActor, [&](void* f) {
            if (IsBrahmin(f) && !build::IsGone(f))
                settlers::Persist(f, false), DropRef(f), ++n;
        });
        g_added = g_failed = g_relinks = 0;
        modlab::Out("ws_brahmin_clear: %d", n);
        modlab::Value("ws_brahmin_cleared", (float)n);
        return 1;
    }
    return 0;
}
#endif

void OnMsg(NVSEMessage* msg)
{
    if (msg && (msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu))
        g_added = g_failed = g_relinks = 0;
    if (msg && msg->type == kMessage_PreLoadGame)
        g_evalDue.clear();  // 44f: the old game's ids
}
}  // namespace brahmin
