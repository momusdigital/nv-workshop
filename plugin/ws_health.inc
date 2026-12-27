// ws_health.inc: what a raid does to the settlement's crops, generators, water and shops (24 Dec). Fallout 4's rule, mapped in
// audit/AUDIT.md "Hits on pieces": such a piece has a health of its own (its DEST record), every hit on it counts, whoever fired,
// and at none it is destroyed: its ratings are lost until it is repaired (WorkshopObjectScript OnDestructionStageChanged ->
// HandleDestruction). A raid won live so leaves what its stray rounds broke. Nobody aims at a piece: Fallout 4 has a quest for
// that (AO_ShootAtWorkshopObjects) and ships it switched off, so there is none here (turrets are fought as actors).
//
// The healths are health.txt (tools/health.py, from Fallout4.esm); without it nothing here runs. The hits come from
// TESObjectREFR::DamageObject (0x00579220, the table 0x0102F55C +0x144): the game calls it for every object a round, a blast or
// the player's swing meets, with the damage, also for an object that can't be destroyed in New Vegas, where it does nothing.
// NV Destruction hooks the calls and passes them on through the table, so the two don't meet. A blast hits an object once, by
// its distance (0x009b0e00 keeps one entry an object; 0x009b00a0: damage x (1 - (distance / radius)^2)).
// Hits may come on another thread: they are queued, and counted on the main thread.
// APPROX(picked-blast): a picked plant carries New Vegas's destroyed flag (ws_use.inc), and the game's blasts skip those.

namespace health
{
std::map<UInt32, float> g_full;            // piece base (24 bits) -> its health; not changed once the hook is in
std::map<UInt32, float> g_left;            // pieces hit: what is left (0: destroyed by hits); saved
struct Hit { UInt32 id; float damage; };
std::vector<Hit> g_queue;
std::mutex g_lock;
typedef void(__thiscall* DamageFn)(void*, float, int);
DamageFn g_orig = nullptr;
int g_hits = 0, g_destroyed = 0;           // tests

void __fastcall DamageHook(void* ref, void*, float damage, int flag)
{
    g_orig(ref, damage, flag);
    if (!ref || !(damage > 0.f) || (FormID(ref) >> 24) != 0xFF)
        return;
    void* b = BaseForm(ref);
    if (!b || !g_full.count(FormID(b) & 0xFFFFFFu))
        return;
    std::lock_guard<std::mutex> lk(g_lock);
    if (g_queue.size() < 4096)
        g_queue.push_back({FormID(ref), damage});
}

void Install()
{
    std::vector<std::string> lines;
    if (!menu::ReadLines(g_dir + "Data\\NVWorkshop\\health.txt", lines))
    {
        Log("health: no health.txt (tools/health.py): hits do nothing to crops, generators, water and shops");
        return;
    }
    for (const std::string& l : lines)
    {
        unsigned id;
        float h;
        if (sscanf(l.c_str(), "%x %f", &id, &h) == 2 && h > 0.f)
            g_full[id & 0xFFFFFFu] = h;
    }
    // TESObjectREFR's own table: actors have theirs
    if (!g_full.empty() && patches::Slot(0x0102F55C + 0x144, 0x00579220, (void*)DamageHook, (void**)&g_orig, "hits do no harm to crops, generators, water and shops"))
        Log("health: %u kinds of piece can be destroyed by hits", (unsigned)g_full.size());
}

float FullOf(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    auto it = b && build::IsPieceBase(b) ? g_full.find(FormID(b) & 0xFFFFFFu) : g_full.end();
    return it == g_full.end() ? 0.f : it->second;
}

// destroyed: on the damage list with all its ratings, as a destroyed turret (wsdaily::TurretDeaths)
void Destroy(void* ref)
{
    const UInt32 id = FormID(ref);
    wsdaily::At at(settlers::SiteOfRef(ref));
    wsdaily::Damage d = wsdaily::Damage();
    bool touched[4];
    wsdaily::RatingsOf(ref, d.d);
    for (int k = 0; k < 4; ++k)
        touched[k] = d.d[k] > 0.f;
    wsdaily::g_damage[id] = d;
    std::vector<UInt32> ids;
    std::vector<nvws::daily::RatedPiece> pieces;
    wsdaily::Pieces(ids, pieces);
    nvws::daily::DamageRatingsFromPieces(pieces, touched, wsdaily::g_carry);
    settlers::Recalculate();
    Log("health: %08X (base %08X) destroyed at site %d: food %.1f water %.1f safety %.1f power %.1f lost until it is repaired", id,
        FormID(BaseForm(ref)), settlers::SiteOfRef(ref), d.d[0], d.d[1], d.d[2], d.d[3]);
}

bool ByHits(UInt32 id)
{
    auto it = g_left.find(id);
    return it != g_left.end() && it->second <= 0.f;
}
void Whole(UInt32 id) { g_left.erase(id); }  // repaired or mended: its full health again

void Remade(UInt32 was, UInt32 made)
{
    auto it = g_left.find(was);
    if (it == g_left.end())
        return;
    g_left[made] = it->second;
    g_left.erase(was);
}
void Deleted(UInt32 id)
{
    g_left.erase(id);
    std::lock_guard<std::mutex> lk(g_lock);  // its id is free again: its hits aren't the next piece's
    g_queue.erase(std::remove_if(g_queue.begin(), g_queue.end(), [&](const Hit& h) { return h.id == id; }), g_queue.end());
}

std::map<unsigned, float> ToSave() { return std::map<unsigned, float>(g_left.begin(), g_left.end()); }
void Loaded(const std::map<unsigned, float>& left)
{
    g_left.clear();
    g_left.insert(left.begin(), left.end());
    std::lock_guard<std::mutex> lk(g_lock);
    g_queue.clear();
}

void Tick()
{
    static bool begun = false;
    if (!begun)
        begun = true, build::AddRemadeHook(Remade), build::AddDeletedHook(Deleted);
    if (!g_orig || settlers::g_rebuild)
        return;
    std::vector<Hit> hits;
    {
        std::lock_guard<std::mutex> lk(g_lock);
        hits.swap(g_queue);
    }
    for (const Hit& h : hits)
    {
        void* r = RefByID(h.id);
        const float full = r && !build::IsGone(r) ? FullOf(r) : 0.f;
        if (full <= 0.f || ByHits(h.id))
            continue;
        ++g_hits;
        float& left = g_left.insert({h.id, full}).first->second;
        left = std::max(0.f, left - h.damage);
        if (left > 0.f)
            continue;
        ++g_destroyed;
        Destroy(r);
    }
    // destroyed without its ratings (no power, no worker): they are lost once it would have them, as a turret's
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    if (now - last < 1000)
        return;
    last = now;
    for (const auto& kv : g_left)
    {
        if (kv.second > 0.f)
            continue;
        auto d = wsdaily::g_damage.find(kv.first);
        void* r = d != wsdaily::g_damage.end() && wsdaily::NoDamage(d->second) ? RefByID(kv.first) : nullptr;
        float rate[4];
        if (r && !build::IsGone(r) && wsdaily::RatingsOf(r, rate))
            Destroy(r);
    }
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)  // ws_health REF
{
    if (t[0] != "ws_health")
        return 0;
    void* r = t.size() > 1 ? ResolveRefToken(t[1]) : nullptr;
    const UInt32 id = r ? FormID(r) : 0;
    const float full = FullOf(r);
    if (r && t.size() > 2 && t[2] == "0")  // ws_health REF 0: hit until it is destroyed
    {
        std::lock_guard<std::mutex> lk(g_lock);
        g_queue.push_back({id, full});
    }
    auto it = g_left.find(id);
    modlab::Out("ws_health: %08X %.0f of %.0f; %d hits counted, %d destroyed", id, it == g_left.end() ? full : it->second, full,
                g_hits, g_destroyed);
    float rate[4] = {0, 0, 0, 0};
    if (r)
        wsdaily::RatingsOf(r, rate);
    modlab::Value("ws_health_on", g_orig ? 1.f : 0.f);
    modlab::Value("ws_health_left", it == g_left.end() ? full : it->second);
    modlab::Value("ws_health_full", full);
    modlab::Value("ws_health_hits", (float)g_hits);
    modlab::Value("ws_health_destroyed", (float)g_destroyed);
    modlab::Value("ws_health_damaged", id && wsdaily::g_damage.count(id) ? 1.f : 0.f);
    modlab::Value("ws_health_rates", rate[0] + rate[1] + rate[2] + rate[3]);
    if (r)
    {
        const std::vector<float>* B = BoundsOf(r);  // its middle, to aim at
        const float* p = RefPos(r);
        const float lx = B ? ((*B)[0] + (*B)[3]) / 2 : 0.f, ly = B ? ((*B)[1] + (*B)[4]) / 2 : 0.f;
        const float c = cosf(RefRot(r)[2]), s = sinf(RefRot(r)[2]);
        modlab::Value("ws_health_mx", p[0] + lx * c + ly * s);
        modlab::Value("ws_health_my", p[1] - lx * s + ly * c);
        modlab::Value("ws_health_mz", p[2] + (B ? ((*B)[2] + (*B)[5]) / 2 : 40.f));
    }
    return 1;
}
#endif
}  // namespace health
