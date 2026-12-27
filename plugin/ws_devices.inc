// ws_devices.inc: the settlement devices that do something by themselves or when used (23 Dec, the creator: "there's a bunch
// of small things in the game for Fallout 4 and the settlements that we need to enable"). Included after ws_use.inc,
// inside nvworkshop.cpp's anonymous namespace. What each does was read from Fallout 4's scripts, terminals and records
// (WorkshopSiren, WorkshopDelaySwitch, WorkshopTripwire, WorkshopTrap..., their properties and behaviour graph values).
//
// Data\NVWorkshop\use.txt (tools/use_esp.py) says what each piece is, NVWorkshop.esp's 0xF700..0xF7FF (tools/
// devices_esp.py) holds what they show and play. ws_power.inc asks Blocks() for the ones that open and close their grid.
//
// - siren: a receiver, off until switched on; three seconds on, the settlement's settlers come to it, until it is off.
//   A settler fighting within 2000 of one that is off goes and switches it on (F4's activity AO_WorkshopAlarm, with
//   WorkshopAlarmRule's 2000: IsPowered, GetOpenState 1, IsInCombat), and one no longer fighting switches it off again.
//   APPROX(alarm-hand): New Vegas's fighters can't leave a fight to use something, so the nearest settler who isn't
//   fighting walks to it and does it; with none, or none there in 25 seconds, it goes on after the time the nearest
//   fighter would need to run there. One the player switched on stays on (F4's AO_WorkshopAlarmTurnOff takes any that is on).
// - toggle: the radio beacon and the televisions, receivers with an on and off of their own.
// - a working beacon is a radio station the Pip-Boy takes within Fallout 4's 20,000 units, clear to 9,000 (Station()).
// - the ceiling fan and the mirror ball turn while they have power (Spin(): F4's GenericMotorScript, 6 and 1 radians a
//   second about their upright). The strobe light has a light of its own that pulses.
// - a wire begun at a piece with power sparks (F4's PowerUtils::EnableSparks 0x1402013c0: only a live one, only until its
//   other end is joined or let go). APPROX(wire-sparks): F4's hangs from the player's hand and sparks there; no wire is
//   drawn in hand here, so the sparks are at the piece's own wire point.
// - lightbox: E takes the next brightness (bright, normal, dim), then the next of F4's seven colours.
// - delayon (F4's Delayed On): passes power on after its delay. delayoff: passes it on at once, stops after its delay.
//   E starts them again. interval: on and off by turns. counter: a pulse once power has come on once more than its number.
//   APPROX(counter-pulse): the pulse lasts a second; F4's lasts one turn of its dial.
// - plate: passes power while anyone stands on it, a body lies on it or a dropped weapon does: what Fallout 4's L_TRIGGER
//   layer meets (COLL 0008876D: living and dead bodies and weapons; not clutter).
// - tripwire: armed while it has power; whoever comes into its beam trips it, or a shot at it does (TrapTripwire OnHit):
//   it passes power on, until E arms it again. "Enemies only" (ShouldTrigger): not an actor who isn't hostile to the player.
// - trapflame, traparc, traprad: power coming on sets one off after its warning, once; then it is broken until repaired in
//   build mode (wsdaily's damage), as F4 destroys a fired trap. Damage: F4's figures through New Vegas weapons fired from
//   the trap (devices_esp.py). As in F4 they hurt anyone, settlers and companions too (no condition on the spells; the
//   arcs pick FindRandomActorFromRef). Radiation (RadTrapRadiation, RadiationHazardStrong): not companions; feral ghouls
//   heal; robots, mutants and wild beasts are immune (F4's have the perk ImmuneToRadiation). New Vegas's own radiation
//   does nothing to other people, so theirs works here as F4's RadHealthMax: health is at most 1 - rads/1000 of the whole.
// - speaker: one note when power comes on. terminal: settings for everything of a kind on its grid.
// - mat: fast travel to its settlement arrives on it, the last one laid.
namespace devices
{
enum Kind { kNone, kSiren, kToggle, kLightbox, kDelayOn, kDelayOff, kInterval, kCounter, kPlate, kTripwire, kFlame, kArc,
            kRad, kSpeaker, kTerminal, kMat };
const UInt32 kLow = 0xF700;              // devices_esp.py's records:
const UInt32 kBeam = 0xF700;                 // the tripwires' beams (short, long)
const UInt32 kScreen = 0xF702;               // the televisions' pictures: 0009EB, 000A2D, 000A2E
const UInt32 kSparks = 0xF706;
const UInt32 kFace = 0xF710;                 // the light box's lit front: colour * 3 + brightness
const UInt32 kLight = 0xF730;                // its lights, the same way
const UInt32 kScreenLight = 0xF745, kStrobeLight = 0xF746;
const UInt32 kStation = 0xF7AF, kStationHome = 0xF7AD;  // the beacon's radio station: one ref of the esp's, moved, never made or deleted
const UInt32 kFan = 0x0009E0, kBall = 0x0009F0, kStrobe = 0x000A29, kBeacon = 0x000A07;
const UInt32 kSirenSound = 0xF750, kFlameSound = 0xF752, kArcSound = 0xF753;
const UInt32 kNote = 0xF760;                 // the loudspeaker's 25 notes, C3 to C5
const UInt32 kArcGun = 0xF780, kFlameGun = 0xF781, kFlameShow = 0xF782;
const UInt32 kOnSound = 0x00036C19, kPlateSound = 0x00071B75, kTripSound = 0x0006F8D9, kTripOff = 0x0006B198,
             kRadSound = 0x000235BC;
const float kDelays[] = {0.125f, 0.25f, 0.5f, 1.f, 2.f, 3.f, 4.f, 5.f, 10.f};  // iDelay 1..9
const float kPulse = 1.f, kWarn = 1.5f, kGather = 3.f;

struct Dev
{
    Kind kind = kNone;
    bool open = false;      // passes power on (the ones that block it)
    bool armed = true, tripped = false, enemies = false;
    bool known = false;     // seen before: a siren starts off
    bool autoOn = false;    // an attack switched it on
    int order = 0;          // mats: the last laid wins
    int count = 0, max = 9;
    int colour = 6, bright = 0, cycle = 0;  // white, bright; cycle: seconds a colour by itself, 0 none
    int delay = 4, on = 5, off = 5;
    int note = 12;
    // not saved
    bool p = false, done = false, seen = false;
    double since = 0, next = 0, until = 0;
    int phase = 0, shots = 0, inFire = 0;  // traps: 0 waiting, 1 warning, 2 going off; in a flame trap's fire at its last shot
    UInt32 guns[2] = {0, 0};
    UInt32 over = 0;           // its beam, picture or lit front
    int turns = 0;
    std::set<UInt32> in;       // tripwires: who is in the beam
    bool looked = false;
    double handAt = 0;         // sirens: when a settler is there to switch it, at the latest
    UInt32 hand = 0;           // the settler on the way
};
std::map<UInt32, Kind> g_kind;
std::map<UInt32, Dev> g_dev;
bool g_loaded = false;
double g_now = 0;          // seconds of play (menus don't count)
double g_quiet = 0;        // after a load, power that is there again starts nothing
int g_seq = 0;
int g_fires = 0, g_shots = 0, g_notes = 0;  // tests
UInt32 g_arrive = 0;                        // tests: the mat the last fast travel went to

void LoadTable()
{
    if (g_loaded)
        return;
    g_loaded = true;
    std::vector<std::string> lines;
    if (!menu::ReadLines(g_dir + "Data\\NVWorkshop\\use.txt", lines))
        return;
    static const std::map<std::string, Kind> names = {
        {"siren", kSiren}, {"toggle", kToggle}, {"lightbox", kLightbox}, {"delayon", kDelayOn}, {"delayoff", kDelayOff},
        {"interval", kInterval}, {"counter", kCounter}, {"plate", kPlate}, {"tripwire", kTripwire}, {"trapflame", kFlame},
        {"traparc", kArc}, {"traprad", kRad}, {"speaker", kSpeaker}, {"terminal", kTerminal}, {"mat", kMat}};
    for (const std::string& l : lines)
    {
        unsigned id;
        char k[16];
        if (sscanf(l.c_str(), "%x %15s", &id, k) == 2 && names.count(k))
            g_kind[id & 0xFFFFFFu] = names.at(k);
    }
    Log("devices: %u pieces work by themselves or by hand", (unsigned)g_kind.size());
}

Kind KindOf(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    if (!b || !build::IsPieceBase(b))
        return kNone;
    LoadTable();
    auto it = g_kind.find(FormID(b) & 0xFFFFFFu);
    return it == g_kind.end() ? kNone : it->second;
}

inline UInt32 Own(UInt32 low) { return ModID(0xFE000000u | low); }
Dev* Of(UInt32 id)
{
    auto it = g_dev.find(id);
    return it == g_dev.end() ? nullptr : &it->second;
}
// the ones the game's own prompt is on (use_esp.py makes them activators)
bool Prompted(Kind k) { return k == kSiren || k == kToggle || k == kLightbox || k == kDelayOn || k == kDelayOff || k == kTripwire || k == kTerminal; }
bool BlocksKind(Kind k) { return k >= kDelayOn && k <= kTripwire; }

// ---------------------------------------------------------------------------------------------------
// what ws_power.inc asks

bool Blocks(void* ref)
{
    const Kind k = KindOf(ref);
    if (!BlocksKind(k))
        return false;
    const Dev* d = Of(FormID(ref));
    return !d || !d->open;
}
bool IsLight(UInt32 bid) { return bid >= Own(kLight) && bid <= Own(kStrobeLight); }
bool IsSound(UInt32 bid) { return bid == Own(kSirenSound) || bid == Own(kSirenSound + 1); }
// refs of ours that power doesn't look after
bool IsOverlay(UInt32 bid) { return bid >= Own(kLow) && bid < Own(0xF7A0) && !IsLight(bid) && !IsSound(bid); }

UInt32 LightBase(void* ref, UInt32 usual)
{
    const Kind k = KindOf(ref);
    if (k == kToggle)
        return Own(kScreenLight);
    if (ref && BaseForm(ref) && FormID(BaseForm(ref)) == Own(kStrobe))
        return Own(kStrobeLight);
    const Dev* d = k == kLightbox ? Of(FormID(ref)) : nullptr;
    return k != kLightbox ? usual : Own(kLight + (d ? d->colour * 3 + d->bright : 18));
}

const float kNozzle[2][3] = {{8.5f, 46.f, 90.f}, {-10.f, 49.f, 49.f}};  // the flamethrower's (its mesh's FlameNozzle nodes)

void ToWorld(void* ref, const float l[3], float out[3])
{
    const float *p = RefPos(ref), y = RefRot(ref)[2], c = cosf(y), s = sinf(y);
    out[0] = p[0] + l[0] * c + l[1] * s, out[1] = p[1] - l[0] * s + l[1] * c, out[2] = p[2] + l[2];
}
void ToLocal(void* ref, const float w[3], float out[3])
{
    const float *p = RefPos(ref), y = RefRot(ref)[2], c = cosf(y), s = sinf(y), dx = w[0] - p[0], dy = w[1] - p[1];
    out[0] = dx * c - dy * s, out[1] = dx * s + dy * c, out[2] = w[2] - p[2];
}

// a light box's light in front of its face, a television's in front of its screen
bool LightAt(void* ref, float out[3])
{
    const Kind k = KindOf(ref);
    if (k != kLightbox && k != kToggle)
        return false;
    const std::vector<float>* bb = BoundsOf(ref);
    const float l[3] = {0.f, k == kLightbox ? -14.f : -34.f, k == kLightbox ? 0.f : bb ? (*bb)[5] - 25.f : 60.f};
    ToWorld(ref, l, out);
    return true;
}

// ---------------------------------------------------------------------------------------------------
// actors

template <class F>
void ForEachActor(F&& f, bool dead = false)  // the living near the player, and the player (ProcessLists 0x011E0E80's high ones)
{
    char* arr = (char*)0x011E0E80 + 4;
    const unsigned head = ((unsigned(__thiscall*)(void*, int))0x005DE0F0)(arr, 0);
    const unsigned tail = ((unsigned(__thiscall*)(void*, int))0x005BE5C0)(arr, 0);
    for (unsigned i = head; i < tail; ++i)
    {
        void* o = ((void*(__thiscall*)(void*, unsigned))0x00968670)(arr, i);
        if (o && IsActorRef(o) && Get3D(o) && !build::IsGone(o) && (dead || !settlers::IsDead(o)))
            f(o);
    }
    if (void* p = Player())
        f(p);
}
float GetAV(void* actor, UInt32 av)
{
    return ((float(__thiscall*)(void*, UInt32))(*(void***)((char*)actor + 0xA4))[3])((char*)actor + 0xA4, av);
}
bool Hostile(void* a) { return settle::HostileToPlayer(a); }

// a dead body's bones, where they lie (its ref can stay where it fell from)
template <class F>
void ForEachBone(void* node, F&& f)
{
    if (!node)
        return;
    char* n = (char*)node;
    const char* name = *(const char**)(n + 0x08);
    if (name && !strncmp(name, "Bip01", 5))
        f((const float*)(n + 0x8C));
    if (!((void*(__thiscall*)(void*))(*(void***)n)[3])(n))  // GetAsNiNode
        return;
    void** kids = *(void***)(n + 0xA0);
    const UInt16 count = *(UInt16*)(n + 0xA6);
    for (UInt16 i = 0; kids && i < count; ++i)
        ForEachBone(kids[i], f);
}

// a body's middle (its spine, where the pose has it; the feet's place and 60 up for one without)
void Middle(void* a, float out[3])
{
    const float* p = RefPos(a);
    out[0] = p[0], out[1] = p[1], out[2] = p[2] + 60.f;
    std::vector<void*> todo = {Get3D(a)};
    for (int n = 0; !todo.empty() && n < 400; ++n)
    {
        char* o = (char*)todo.back();
        todo.pop_back();
        if (!o)
            continue;
        const char* name = *(const char**)(o + 0x08);
        if (name && !strcmp(name, "Bip01 Spine1"))
        {
            if (const float* w = (const float*)(o + 0x8C); power::Dist(w, p) < 150.f)
                memcpy(out, w, 12);
            return;
        }
        if (((void*(__thiscall*)(void*))(*(void***)o)[3])(o))  // GetAsNiNode
            for (UInt16 i = 0; *(void***)(o + 0xA0) && i < *(UInt16*)(o + 0xA6); ++i)
                todo.push_back((*(void***)(o + 0xA0))[i]);
    }
}

std::vector<UInt32> g_loose;  // dropped weapons, what a plate or tripwire can meet: looked for four times a second while there is one
void Loose()
{
    g_loose.clear();
    if (std::any_of(g_dev.begin(), g_dev.end(), [](const auto& kv) { return kv.second.kind == kPlate || kv.second.kind == kTripwire; }))
        refs::Walk(refs::kDyn, [](void* f) {
            if (FormType(BaseForm(f)) == 0x28 && !build::IsGone(f))
                g_loose.push_back(FormID(f));
        });
}

// Who and what is in a box of a device's: the living by their feet, the dead by their bones, dropped weapons.
template <class F>
void ForEachIn(void* ref, F&& f, const float feet[4], const float thing[4])  // half x, half y, from z, to z
{
    auto in = [&](const float* w, const float b[4]) {
        float l[3];
        ToLocal(ref, w, l);
        return fabsf(l[0]) < b[0] && fabsf(l[1]) < b[1] && l[2] > b[2] && l[2] < b[3];
    };
    ForEachActor([&](void* a) {
        bool hit = false;
        if (a == Player() || !settlers::IsDead(a))
            hit = in(RefPos(a), feet);
        else if (power::Dist(RefPos(a), RefPos(ref)) < 600.f)
            ForEachBone(Get3D(a), [&](const float* w) { hit = hit || in(w, thing); });
        if (hit)
            f(a, true);
    }, true);
    for (UInt32 id : g_loose)
    {
        void* o = LookupForm(id);
        if (o && !build::IsGone(o) && Get3D(o) && in(RefPos(o), thing))
            f(o, false);
    }
}

bool StoodOn(void* plate)
{
    static const float box[4] = {38.f, 38.f, -8.f, 40.f};
    bool on = false;
    ForEachIn(plate, [&](void*, bool) { on = true; }, box, box);
    return on;
}

// somebody or something came into the beam (F4: OnTriggerEnter; whoever stands in it already doesn't trip it again)
bool Crossed(void* wire, Dev& d)
{
    const std::vector<float>* bb = BoundsOf(wire);
    const float half = bb ? ((*bb)[4] - (*bb)[1]) / 2.f - 14.f : 47.f;
    // the beam is 48 up. A body: 16 either side, from its feet to 110 up
    const float feet[4] = {16.f, half, -62.f, 48.f}, thing[4] = {14.f, half, 38.f, 58.f};
    std::set<UInt32> in;
    bool hit = false;
    ForEachIn(wire, [&](void* o, bool actor) {
        in.insert(FormID(o));
        if (d.looked && !d.in.count(FormID(o)) && !(actor && d.enemies && !Hostile(o)))
        {
            hit = true;
#ifdef NVWS_TESTBUS
            Log("devices: %08X came into the beam of %08X", FormID(o), FormID(wire));
#endif
        }
    }, feet, thing);
    d.in.swap(in);
    d.looked = true;
    return hit;
}

// shot or struck since it was last asked: its record can be destroyed (use_esp.py), its health is given back
bool Struck(void* ref)
{
    if (((float(__thiscall*)(void*))0x0041b6b0)((char*)ref + 0x44) == -1.0f)  // no ExtraHealth: untouched
        return false;
    ((void(__cdecl*)(void*))0x00477d10)(ref);  // its damage forgotten, the engine's way
    return true;
}

// ---------------------------------------------------------------------------------------------------
// traps

void Sound(void* ref, UInt32 snd) { RunCmd(ref, "PlaySound3D %08X", snd); }

// used up: damaged until it is repaired, what it counted for gone (as a turret destroyed: wsdaily::TurretDeaths)
void Break(void* ref)
{
    const UInt32 id = FormID(ref);
    wsdaily::At at(settlers::SiteOfRef(ref));
    float r[4] = {};
    bool touched[4] = {};
    wsdaily::RatingsOf(ref, r);
    wsdaily::Damage dmg;
    for (int k = 0; k < 4; ++k)
        dmg.d[k] = r[k], touched[k] = r[k] > 0.f;
    wsdaily::g_damage[id] = dmg;
    std::vector<UInt32> ids;
    std::vector<nvws::daily::RatedPiece> pieces;
    wsdaily::Pieces(ids, pieces);
    nvws::daily::DamageRatingsFromPieces(pieces, touched, wsdaily::g_carry);
    settlers::Recalculate();
}

void Drop(UInt32& id)
{
    if (void* r = StoredRef(id, "devices", [](void*, void* b) { return IsOverlay(FormID(b)); }))
        if (!build::IsGone(r))
            build::DeleteRef(r);
    id = 0;
}

void Fire(Dev& d, void* ref)
{
    ++g_fires;
    Break(ref);
    d.phase = 2, d.shots = 0, d.next = g_now, d.until = g_now + (d.kind == kFlame ? 8.f : d.kind == kArc ? 60.f : 4.9f);
    float at[3];
    const float up[3] = {0.f, 0.f, 27.f};
    for (int i = 0; i < (d.kind == kFlame ? 2 : d.kind == kArc ? 1 : 0); ++i)
    {
        ToWorld(ref, d.kind == kFlame ? kNozzle[i] : up, at);
        void* g = power::PlaceAt(Own(d.kind == kFlame ? kFlameSound : kArcSound), at);
        if (g)
            power::SetAngles(g, 0.f, 0.f, RefRot(ref)[2] * 57.29578f), d.guns[i] = FormID(g);
    }
    Log("devices: trap %08X goes off", FormID(ref));
}

// a second of F4's RadiationHazardStrong: 30 rads, less the resistance
void Irradiate(void* a)
{
    static settle::EvalFn type = settle::FindEval("GetIsCreatureType");
    const int rads = (int)(30.f * (1.f - std::max(0.f, std::min(GetAV(a, 20), 85.f)) / 100.f) + 0.5f);  // RadResist
    if (a == Player())
    {
        RunCmd(a, "ModAV RadiationRads %d", rads);
        RunCmd(a, "PlaySound %08X", kRadSound);
        return;
    }
    if (settle::Cond(settle::Teammate(), a) != 0)
        return;
    auto is = [&](int t) {
        double v = 0;
        return type && type(a, (void*)t, nullptr, &v) && v != 0;
    };
    if (FormType(BaseForm(a)) == 0x2B && !is(0))  // a creature, not an animal (dogs, brahmin)
    {
        if (is(5))  // a feral ghoul: RadiationHealing, 3 a second
            RunCmd(a, "RestoreAV Health 3");
        return;
    }
    RunCmd(a, "ModAV RadiationRads %d", rads);
    const float whole = ((float(__thiscall*)(void*, UInt32))(*(void***)((char*)a + 0xA4))[1])((char*)a + 0xA4, 16);
    const float over = GetAV(a, 16) - whole * (1.f - std::min(GetAV(a, 54), 1000.f) / 1000.f);
    if (over >= 0.5f)
        RunCmd(a, "DamageAV Health %d", (int)(over + 0.5f));
}

void Shots(Dev& d, void* ref)
{
    if (g_now >= d.until || (d.kind == kArc && d.shots >= 25))
    {
        d.phase = 0;
        Drop(d.guns[0]), Drop(d.guns[1]);
        return;
    }
    if (g_now < d.next)
        return;
    ++d.shots, ++g_shots;
    const float* p = RefPos(ref);
    if (d.kind == kFlame)  // two nozzles, 20 a second each: ten shots a second, for each one in it every fifth a hit of 10, the rest for the look
    {
        d.next += 0.1;
        // a hit is a bullet nobody sees (devices_esp.py: a flame fired by a thing hits for its first shots, then hardly ever), and
        // Fallout 4's fire hurts whoever is in it: it goes to each one's middle, the nozzle turned there a shot ahead
        const int n = d.shots % 5;  // 1 to 4: a hit, when there is somebody for it (never into an empty fire: it would mark a wall)
        const bool hits = n && n <= d.inFire;
        std::vector<std::array<float, 3>> in_;
        const int next = (d.shots + 1) % 5;
        if (next)
            ForEachActor([&](void* a) {
                std::array<float, 3> m;
                float l[3];
                Middle(a, m.data());
                ToLocal(ref, m.data(), l);
                const float on = l[1] - kNozzle[0][1];
                if (in_.size() < 4 && on > 0.f && on < 256.f && fabsf(l[0]) < 25.f + 0.35f * on && l[2] > 10.f - 0.35f * on && l[2] < 120.f + 0.35f * on)
                    in_.push_back(m);
            });
        d.inFire = (int)in_.size();
        for (UInt32 g : d.guns)
            if (void* r = g ? LookupForm(g) : nullptr)
            {
                RunCmd(r, "FireWeapon %08X", Own(hits ? kFlameGun : kFlameShow));
                float x = 0.f, z = RefRot(ref)[2] * 57.29578f;
                if (next && next <= d.inFire)
                {
                    const float *f = RefPos(r), dx = in_[next - 1][0] - f[0], dy = in_[next - 1][1] - f[1], dz = in_[next - 1][2] - f[2];
                    x = -atan2f(dz, sqrtf(dx * dx + dy * dy)) * 57.29578f, z = atan2f(dx, dy) * 57.29578f;
                }
                power::SetAngles(r, x, 0.f, z);
            }
        return;
    }
    if (d.kind == kArc)  // 25 arcs, half of them at someone within 256
    {
        d.next = g_now + 0.05 + 0.15 * (rand() % 100) / 100.0;
        std::vector<void*> near_;
        ForEachActor([&](void* a) {
            if (power::Dist(RefPos(a), p) < 256.f)
                near_.push_back(a);
        });
        float t[3] = {p[0] + rand() % 401 - 200, p[1] + rand() % 401 - 200, p[2] + rand() % 100};
        if (!near_.empty() && rand() % 2)
        {
            const float* a = RefPos(near_[rand() % near_.size()]);
            t[0] = a[0], t[1] = a[1], t[2] = a[2] + 45.f;
        }
        if (void* g = LookupForm(d.guns[0]))
        {
            const float *f = RefPos(g), dx = t[0] - f[0], dy = t[1] - f[1], dz = t[2] - f[2];
            power::SetAngles(g, -atan2f(dz, sqrtf(dx * dx + dy * dy)) * 57.29578f, 0.f, atan2f(dx, dy) * 57.29578f);
            RunCmd(g, "FireWeapon %08X", Own(kArcGun));
        }
        return;
    }
    d.next += 1.0;  // radiation: 30 a second within 512, for five
    ForEachActor([&](void* a) {
        if (power::Dist(RefPos(a), p) <= 512.f)
            Irradiate(a);
    });
}

// ---------------------------------------------------------------------------------------------------
// every frame

void Pass() { power::g_ask = true; }  // the grid is worked out again on the next frame
void Open(Dev& d, UInt32 id, bool on)
{
    if (d.open == on)
        return;
    d.open = on;
    Pass();
#ifdef NVWS_TESTBUS
    Log("devices: %08X %s", id, on ? "passes power" : "holds power back");
#else
    (void)id;
#endif
}

void Step(UInt32 id, Dev& d, void* ref)
{
    if (d.phase == 2)
        Shots(d, ref);
    const bool crossed = d.kind == kTripwire && Crossed(ref, d), struck = d.kind == kTripwire && Struck(ref);
    auto pw = power::g_powered.find(id);
    if (pw == power::g_powered.end() && d.kind != kMat)
        return;  // not looked at yet
    const bool p = pw != power::g_powered.end() && pw->second && !wsdaily::g_damage.count(id);
    const bool rise = p && !d.p && d.seen;
    if (g_now < g_quiet && !d.seen)  // a load: as it was saved
    {
        if (p && !d.p)
            d.since = g_now, d.next = g_now + (d.open ? d.on : d.off);
        d.p = p;
        return;
    }
    if (!d.seen)
    {
        d.seen = true;
        if (p && !d.p)  // built onto a grid that has power
            return Step(id, d, ref);
    }
    d.p = p;
    if (rise)
        d.since = g_now;
    const double t = g_now - d.since;
    switch (d.kind)
    {
    case kDelayOn:
        Open(d, id, p && t >= kDelays[d.delay - 1]);
        break;
    case kDelayOff:
        Open(d, id, p && t < kDelays[d.delay - 1]);
        break;
    case kInterval:
        if (rise)
            Open(d, id, true), d.next = g_now + d.on;
        else if (!p)
            Open(d, id, false);
        else if (g_now >= d.next)
            Open(d, id, !d.open), d.next = g_now + (d.open ? d.on : d.off);
        break;
    case kCounter:
        if (rise && ++d.count > d.max)
            d.count = 0, d.until = g_now + kPulse;
        Open(d, id, p && g_now < d.until);
        break;
    case kPlate:
    {
        const bool on = p && StoodOn(ref);
        if (on != d.open && p)
            Sound(ref, kPlateSound);
        Open(d, id, on);
        break;
    }
    case kTripwire:
        if (p && d.armed && !d.tripped && (crossed || struck))
            d.tripped = true, Sound(ref, kTripSound), Log("devices: tripwire %08X tripped", id);
        Open(d, id, p && d.tripped);
        break;
    case kFlame:
    case kArc:
    case kRad:
        if (rise && d.phase == 0)
            d.phase = 1, d.until = g_now + (d.kind == kFlame ? 0.f : kWarn), Sound(ref, kOnSound);
        if (d.phase == 1 && g_now >= d.until)
            Fire(d, ref);
        break;
    case kSpeaker:
        if (rise)
            Sound(ref, Own(kNote + d.note)), ++g_notes;
        break;
    case kLightbox:
        if (p && d.cycle && g_now >= d.next)
            d.colour = (d.colour + 1) % 7, d.next = g_now + d.cycle, Pass();
        break;
    default:
        break;
    }
}

// what a device shows while it works, a ref of ours on it
UInt32 Shows(const Dev& d, void* ref)
{
    if (!d.p)
        return 0;
    const UInt32 low = FormID(BaseForm(ref)) & 0xFFFFFFu;
    if (d.kind == kTripwire)
        return d.armed && !d.tripped ? Own(kBeam + (low == 0x000A34)) : 0;
    if (d.kind == kToggle)
        return low == 0x0009EB ? Own(kScreen) : low == 0x000A2D ? Own(kScreen + 1) : low == 0x000A2E ? Own(kScreen + 2) : 0;
    return d.kind == kLightbox ? Own(kFace + d.colour * 3 + d.bright) : 0;
}

void Overlay(Dev& d, void* ref, bool held)
{
    const UInt32 want = held ? 0 : Shows(d, ref);
    void* o = d.over ? LookupForm(d.over) : nullptr;
    if (d.over && (!o || build::IsGone(o) || !BaseForm(o) || FormID(BaseForm(o)) != want))
        Drop(d.over), o = nullptr;
    if (!want)
        return;
    if (!o)
    {
        if (g_now < g_quiet)  // a load: the save's own is taken up first (Sweep)
            return;
        o = power::PlaceAt(want, RefPos(ref));
        if (!o)
            return;
        d.over = FormID(o), d.turns = 0;
    }
    const float *a = RefPos(o), *b = RefPos(ref);
    if (power::Dist(a, b) > 0.05f)
    {
        RunCmd(o, "SetPos X %.3f", b[0]);
        RunCmd(o, "SetPos Y %.3f", b[1]);
        RunCmd(o, "SetPos Z %.3f", b[2]);
        d.turns = 0;
    }
    if (d.turns < 10 || fabsf(RefRot(o)[2] - RefRot(ref)[2]) > 0.002f)  // its 3D comes up some frames later, turned as the player
        ++d.turns, power::SetAngles(o, 0.f, 0.f, RefRot(ref)[2] * 57.29578f);
}

int g_adopted = 0, g_dropped = 0;  // tests
UInt32 g_sparks = 0, g_sparkAt = 0;  // the sparks at a live wire in hand, and the piece they are at

// The refs a save kept go back to the device they sit on (as ws_power.inc's Follow does with lights). One no device
// wants (a fire's sound, a picture whose set lost power) goes, once the load's first seconds are over.
void Sweep()
{
    refs::Walk(refs::kOurs, [](void* o) {
        const UInt32 id = FormID(o);
        if (build::IsGone(o) || !IsOverlay(FormID(BaseForm(o))))
            return;
        bool mine = id == g_sparks;
        for (const auto& kv : g_dev)
            mine = mine || kv.second.over == id || kv.second.guns[0] == id || kv.second.guns[1] == id;
        if (mine)
            return;
        for (auto& kv : g_dev)
        {
            void* r = kv.second.over ? nullptr : LookupForm(kv.first);
            if (r && !build::IsGone(r) && Shows(kv.second, r) == FormID(BaseForm(o)) && power::Dist(RefPos(r), RefPos(o)) < 2.f)
            {
                kv.second.over = id, kv.second.turns = 0, mine = true, ++g_adopted;
                Log("devices: %08X on %08X, from the save", id, kv.first);
                break;
            }
        }
        if (!mine && g_now >= g_quiet)
        {
            UInt32 gone = id;
            Drop(gone), ++g_dropped;
        }
    });
}

bool Works(UInt32 id)  // it has power, isn't switched off and isn't broken
{
    auto p = power::g_powered.find(id);
    return p != power::g_powered.end() && p->second && !wsdaily::g_damage.count(id);
}

std::vector<UInt32> g_motors, g_beacons;  // Sync's
std::map<UInt32, float> g_angle;          // how far each motor has turned
UInt32 g_onAir = 0;                       // the beacon the station stands on
int g_updates = 0;                        // tests

void Spin(float dt)
{
    for (UInt32 id : g_motors)
    {
        void* r = LookupForm(id);
        void* root = r && !build::IsGone(r) && Works(id) ? Get3D(r) : nullptr;
        if (!root)
            continue;
        const bool fan = FormID(BaseForm(r)) == Own(kFan);
        float& a = g_angle[id];
        a = fmodf(a + dt * (fan ? 6.f : 1.f), 6.2831853f);
        const char* part = fan ? "FanBlades" : "Ball";
        const size_t n = strlen(part);
        WalkNiTree((char*)root, 0, [&](char* o) {
            const char* name = *(const char**)(o + 0x08);
            if (!name || strncmp(name, part, n) || (name[n] && name[n] != ':'))
                return;
            const float c = cosf(a), s = sinf(a), m[9] = {c, -s, 0.f, s, c, 0.f, 0.f, 0.f, 1.f};
            memcpy(o + 0x34, m, sizeof m);  // its rotation in the piece; it turns about the piece's own middle
            UInt32 data[3] = {0, 0, 0};     // NiUpdateData
            ((void(__thiscall*)(void*, void*))0x00A59C60)(o, data);
            ++g_updates;
        });
    }
}

// the radio station on the nearest working beacon, or off
void Station()
{
    void *st = LookupForm(Own(kStation)), *p = Player();
    if (!st || !p || (FormType(st) != kFormType_Reference))
        return;
    void* best = nullptr;
    float bd = 1e9f;
    for (UInt32 id : g_beacons)
    {
        void* r = LookupForm(id);
        if (!r || build::IsGone(r) || !Works(id) || !settlers::SameWorld(p, r))
            continue;
        const float d = power::Dist(RefPos(r), RefPos(p));
        if (d < bd)
            bd = d, best = r;
    }
    const bool on = !(build::FormFlags(st) & build::kFlagDisabled);
    if (!best)
    {
        void* pc = ParentCell(p);
        if (on && pc && !wsdaily::CellInterior(pc))  // indoors it stays as it was
        {
            RunCmd(st, "Disable");
            RunCmd(st, "MoveTo %08X", Own(kStationHome));  // (indoors the radio takes a disabled station as well, 0x004ff1a0)
            Log("devices: no beacon on the air");
        }
        if (!on)
            g_onAir = 0;
        return;
    }
    if (FormID(best) != g_onAir || power::Dist(RefPos(st), RefPos(best)) > 8.f)
    {
        RunCmd(st, "MoveTo %08X", FormID(best));
        g_onAir = FormID(best);
        Log("devices: the beacon %08X is on the air", g_onAir);
    }
    if (!on)
        RunCmd(st, "Enable");
}

void Sparks()  // a live wire in hand
{
    void* r = power::g_pending && Works(power::g_pending) ? LookupForm(power::g_pending) : nullptr;
    if (r && build::IsGone(r))
        r = nullptr;
    const UInt32 want = r ? FormID(r) : 0;
    if (want == g_sparkAt)
        return;
    Drop(g_sparks);
    g_sparkAt = want;
    if (!r)
        return;
    float at[3];
    power::WirePoint(r, at);
    if (void* s = power::PlaceAt(Own(kSparks), at))
        g_sparks = FormID(s);
}

void Sync()
{
    g_motors.clear(), g_beacons.clear();
    build::ForEachPlaced([](void* f) {
        const UInt32 bid = BaseForm(f) ? FormID(BaseForm(f)) : 0;
        if ((bid == Own(kFan) || bid == Own(kBall)) && !build::IsGone(f))
            g_motors.push_back(FormID(f));
        if (bid == Own(kBeacon) && !build::IsGone(f))
            g_beacons.push_back(FormID(f));
        const Kind k = KindOf(f);
        if (k == kNone || build::IsGone(f))
            return;
        Dev& d = g_dev[FormID(f)];
        if (d.kind != k)  // new, or another piece's id now
        {
            Drop(d.over), Drop(d.guns[0]), Drop(d.guns[1]);
            d = Dev();
            d.kind = k, d.order = ++g_seq;
        }
        if (!d.known)
        {
            d.known = true;
            if (k == kSiren)  // WorkshopStartUnpoweredOff
                power::SetSwitch(f, false);
        }
    });
    for (auto it = g_dev.begin(); it != g_dev.end();)
    {
        void* r = LookupForm(it->first);
        if (r && !build::IsGone(r) && KindOf(r) == it->second.kind)
        {
            ++it;
            continue;
        }
        Drop(it->second.over), Drop(it->second.guns[0]), Drop(it->second.guns[1]);
        it = g_dev.erase(it);
    }
}

// the settlers' hand on the sirens (F4's AO_WorkshopAlarm and AO_WorkshopAlarmTurnOff)
void Alarm()
{
    const float kSee = 2000.f, kRun = 300.f, kReach = 130.f;  // WorkshopAlarmRule's radius; a settler's pace; at arm's length
    for (auto& kv : g_dev)
    {
        Dev& d = kv.second;
        void* r = d.kind == kSiren ? LookupForm(kv.first) : nullptr;
        if (!r || !Get3D(r))
        {
            d.hand = 0;
            continue;
        }
        const bool off = power::g_off.count(kv.first) != 0;
        if (off)
            d.autoOn = false;
        auto grid = power::g_grid.find(kv.first);
        const bool live = grid != power::g_grid.end() && grid->second.first > 0.f && grid->second.second <= grid->second.first;
        float fight = 1e9f, calm = 1e9f;
        UInt32 hand = 0;
        for (const auto& s : settlers::g_settlers)
        {
            void* a = LookupForm(s.ref);
            if (!a || !Get3D(a) || build::IsGone(a) || settlers::IsDead(a))
                continue;
            const float dist = power::Dist(RefPos(a), RefPos(r));
            if (settle::Cond(settle::InCombat(), a) != 0)
                fight = std::min(fight, dist);
            else if (dist < calm && !(settlers::g_aiOwnedBy && settlers::g_aiOwnedBy(s.ref)))
                calm = dist, hand = s.ref;
        }
        const bool on = off && live && fight < kSee && !wsdaily::g_damage.count(kv.first);
        const bool stop = !off && d.autoOn && fight >= kSee && calm < kSee;
        if (!on && !stop)
        {
            d.handAt = 0, d.hand = 0;
            continue;
        }
        if (d.handAt == 0)
            d.handAt = g_now + (calm < kSee ? 25.0 : 1.0 + fight / kRun);
        d.hand = calm < kSee ? hand : 0;
        if (g_now < d.handAt && !(d.hand && calm < kReach))
            continue;
        d.hand = 0;
        d.handAt = 0, d.autoOn = on;
        power::SetSwitch(r, on);
        Sound(r, kOnSound);
        Log("devices: siren %08X switched %s by a settler", kv.first, on ? "on" : "off");
    }
}

// the siren a settlement's settlers go to, or 0
UInt32 CalledTo(int site)
{
    for (const auto& kv : g_dev)
        if (kv.second.kind == kSiren && kv.second.p && g_now - kv.second.since >= kGather)
        {
            void* r = LookupForm(kv.first);
            if (r && settlers::SiteOfRef(r) == site)
                return kv.first;
        }
    return 0;
}

// ---------------------------------------------------------------------------------------------------
// the fast travel mat

// PlayerCharacter's pending fast travel (0x0093bea0) asks the map marker for the ref it arrives at (its linked ref,
// 0x00569b80), else the marker itself. A settlement with a mat: the mat. F4 moves the marker's linked ref to it.
void* (__fastcall* g_arrivalOrig)(void*, void*) = nullptr;
void* __fastcall Arrival(void* marker, void* edx)
{
    int best = 0;
    g_arrive = 0;
    if (marker)
        for (const auto& kv : g_dev)
        {
            if (kv.second.kind != kMat || kv.second.order <= best)
                continue;
            void* r = LookupForm(kv.first);
            const settle::Settlement* s = r && !build::IsGone(r) ? settle::Get(settlers::SiteOfRef(r)) : nullptr;
            if (s && s->marker == FormID(marker))
                best = kv.second.order, g_arrive = kv.first;
        }
    if (g_arrive)
    {
        Log("devices: fast travel arrives at the mat %08X", g_arrive);
        return LookupForm(g_arrive);
    }
    return g_arrivalOrig(marker, edx);
}
void HookArrival()
{
    patches::Call(0x0093BEF3, 0x00569B80, (void*)&Arrival, (void**)&g_arrivalOrig, "fast travel does not end at a fast travel mat");
}

// ---------------------------------------------------------------------------------------------------
// by hand

std::vector<UInt32> OnGrid(UInt32 terminal, Kind a, Kind b = kNone)
{
    std::vector<UInt32> out;
    auto g = power::g_gridOf.find(terminal);
    if (g != power::g_gridOf.end())
        for (const auto& kv : g_dev)
        {
            auto h = power::g_gridOf.find(kv.first);
            if ((kv.second.kind == a || kv.second.kind == b) && h != power::g_gridOf.end() && h->second == g->second)
                out.push_back(kv.first);
        }
    return out;
}
void Switches(UInt32 terminal, bool on)
{
    auto g = power::g_gridOf.find(terminal);
    if (g == power::g_gridOf.end())
        return;
    const int grid = g->second;
    std::vector<UInt32> ids;
    for (const auto& kv : power::g_gridOf)
        if (kv.second == grid)
            if (const power::Info* in = power::InfoOf(LookupForm(kv.first)))
                if (in->sw && !in->recv && in->made <= 0.f)
                    ids.push_back(kv.first);
    for (UInt32 id : ids)
        power::SetSwitch(LookupForm(id), on);
}

const char* kColours[7] = {"Red", "Orange", "Yellow", "Green", "Blue", "Purple", "White"};
void Terminal(UInt32 id, int page);

// a page's button: does `fn` to each device, then shows the page again
trade::Btn Set(const char* label, UInt32 term, int page, const std::vector<UInt32>& ids, std::function<void(Dev&)> fn)
{
    return {label, [=]() {
                for (UInt32 i : ids)
                    if (Dev* d = Of(i))
                        fn(*d);
                Pass();
                Terminal(term, page);
            }};
}

void Terminal(UInt32 id, int page)
{
    auto go = [id](const char* label, int to) { return trade::Btn{label, [=]() { Terminal(id, to); }}; };
    std::vector<trade::Btn> b;
    std::string text;
    char s[256];
    const std::vector<UInt32> delay = OnGrid(id, kDelayOn, kDelayOff), turns = OnGrid(id, kInterval), count = OnGrid(id, kCounter),
                              box = OnGrid(id, kLightbox), horn = OnGrid(id, kSpeaker), wire = OnGrid(id, kTripwire);
    switch (page)
    {
    case 0:
        snprintf(s, sizeof s, "On this grid: %d delay switches, %d interval switches, %d power counters, %d light boxes, "
                 "%d loudspeakers, %d laser tripwires.", (int)delay.size(), (int)turns.size(), (int)count.size(),
                 (int)box.size(), (int)horn.size(), (int)wire.size());
        text = s;
        b.push_back({"All switches on", [id]() { Switches(id, true), Terminal(id, 0); }});
        b.push_back({"All switches off", [id]() { Switches(id, false), Terminal(id, 0); }});
        if (!delay.empty())
            b.push_back(go("Delay switches", 1));
        if (!turns.empty())
            b.push_back(go("Interval switches", 2));
        if (!count.empty())
            b.push_back(go("Power counters", 4));
        if (!box.empty())
            b.push_back(go("Light boxes", 5));
        if (!horn.empty())
            b.push_back(go("Loudspeakers", 7));
        if (!wire.empty())
            b.push_back(go("Laser tripwires", 8));
        b.push_back({"Log off", nullptr});
        trade::Ask("terminal", text, b);
        return;
    case 1:
    {
        static const char* n[9] = {"1/8 second", "1/4 second", "1/2 second", "1 second", "2 seconds", "3 seconds", "4 seconds",
                                   "5 seconds", "10 seconds"};
        text = std::string("Delay switches: ") + (delay.empty() ? "none" : n[Of(delay[0])->delay - 1]) + ".";
        for (int i = 1; i <= 9; ++i)
            b.push_back(Set(n[i - 1], id, 1, delay, [i](Dev& d) { d.delay = i, d.since = g_now; }));
        break;
    }
    case 2:
    case 3:
    {
        const Dev* d = turns.empty() ? nullptr : Of(turns[0]);
        snprintf(s, sizeof s, "Interval switches: on for %d s, off for %d s. Set the time %s:", d ? d->on : 0, d ? d->off : 0,
                 page == 2 ? "on" : "off");
        text = s;
        static const char* n[8] = {"1 second", "2 seconds", "3 seconds", "4 seconds", "5 seconds", "6 seconds", "8 seconds", "10 seconds"};
        static const int v[8] = {1, 2, 3, 4, 5, 6, 8, 10};
        for (int i = 0; i < 8; ++i)
            b.push_back(Set(n[i], id, page, turns, [i, page](Dev& x) { (page == 2 ? x.on : x.off) = v[i]; }));
        b.push_back(go(page == 2 ? "Time off" : "Time on", 5 - page));
        break;
    }
    case 4:
        snprintf(s, sizeof s, "Power counters: a pulse after %d.", count.empty() ? 0 : Of(count[0])->max + 1);
        text = s;
        for (int i = 1; i <= 9; ++i)
        {
            snprintf(s, sizeof s, "%d", i + 1);
            b.push_back(Set(s, id, 4, count, [i](Dev& d) { d.max = i, d.count = 0; }));
        }
        break;
    case 5:
        text = std::string("Light boxes: ") + (box.empty() ? "none" : kColours[Of(box[0])->colour]) + ".";
        for (int i = 0; i < 7; ++i)
            b.push_back(Set(kColours[i], id, 5, box, [i](Dev& d) { d.colour = i, d.cycle = 0; }));
        b.push_back(go("Change by themselves", 6));
        break;
    case 6:
        text = "Light boxes: a new colour every";
        for (int i : {1, 2, 5, 10, 0})
        {
            snprintf(s, sizeof s, i ? "%d s" : "Never", i);
            b.push_back(Set(s, id, 6, box, [i](Dev& d) { d.cycle = i, d.next = g_now + i; }));
        }
        break;
    case 7:
    {
        static const char* n[12] = {"C", "C sharp", "D", "D sharp", "E", "F", "F sharp", "G", "G sharp", "A", "A sharp", "B"};
        const int k = horn.empty() ? 12 : Of(horn[0])->note;
        text = std::string("Loudspeakers: ") + n[k % 12] + " " + std::to_string(3 + k / 12) + ".";
        auto step = [&](const char* label, int by) {
            b.push_back(Set(label, id, 7, horn, [by](Dev& d) { d.note = std::max(0, std::min(24, d.note + by)); }));
        };
        step("Up a note", 1), step("Down a note", -1), step("Up an octave", 12), step("Down an octave", -12);
        b.push_back({"Play it", [=]() {
                         for (UInt32 i : horn)
                             if (Dev* d = Of(i))
                                 Sound(LookupForm(i), Own(kNote + d->note));
                         Terminal(id, 7);
                     }});
        break;
    }
    default:
    {
        const Dev* d = wire.empty() ? nullptr : Of(wire[0]);
        text = std::string("Laser tripwires: ") + (!d ? "none" : !d->armed ? "disarmed" : d->tripped ? "tripped" : "armed") +
               (d && d->enemies ? ", for enemies only." : ".");
        b.push_back(Set("Arm", id, 8, wire, [](Dev& x) { x.armed = true, x.tripped = false; }));
        b.push_back(Set("Disarm", id, 8, wire, [](Dev& x) { x.armed = x.tripped = false; }));
        b.push_back(Set("Enemies trip them", id, 8, wire, [](Dev& x) { x.enemies = true; }));
        b.push_back(Set("Anyone trips them", id, 8, wire, [](Dev& x) { x.enemies = false; }));
    }
    }
    b.push_back(go("Back", 0));
    trade::Ask("terminal", text, b);
}

// the player used it: true when nothing is left for the game to do
bool OnActivate(void* ref)
{
    const Kind k = ref && !g_hold.active && !build::g_mode ? KindOf(ref) : kNone;
    if (!Prompted(k))
        return false;
    const UInt32 id = FormID(ref);
    if (wsdaily::g_damage.count(id))
    {
        clutter::HudMessage("Damaged: repair it in build mode.", false, 2.f);
        return true;
    }
    Dev* d = Of(id);
    auto p = power::g_powered.find(id);
    const bool off = power::g_off.count(id) != 0, on = p != power::g_powered.end() && p->second;
    if (!d || (!on && !off))
    {
        clutter::HudMessage("It has no power.", false, 2.f);
        return true;
    }
    if (k == kSiren || k == kToggle)
        d->autoOn = false, power::SetSwitch(ref, off), Sound(ref, kOnSound);
    else if (k == kLightbox)
    {
        d->cycle = 0;
        if (++d->bright > 2)
            d->bright = 0, d->colour = (d->colour + 1) % 7;
        Sound(ref, kOnSound), Pass();
    }
    else if (k == kDelayOn || k == kDelayOff)
        d->since = g_now, Sound(ref, kOnSound);
    else if (k == kTripwire)
    {
        if (d->armed && !d->tripped)
            d->tripped = true, Sound(ref, kTripSound);
        else
            d->armed = true, d->tripped = false, Sound(ref, kTripOff);
    }
    else if (k == kTerminal)
        Terminal(id, 0);
    return true;
}

// ---------------------------------------------------------------------------------------------------

// a piece made again at its spot (ws_build.inc RemadeHere): what it was set to goes with it
void Remade(UInt32 was, UInt32 made)
{
    auto it = g_dev.find(was);
    if (it == g_dev.end())
        return;
    const Dev d = it->second;
    g_dev.erase(it);
    g_dev[made] = d;
}

void Placed(void* ref)  // built or put down again
{
    if (KindOf(ref) == kNone)
        return;
    Sync();
    if (Dev* d = Of(FormID(ref)))
        d->order = ++g_seq;
}

#ifdef NVWS_TESTBUS
std::string g_hover;            // the tile a test's mouse looks for
float g_hoverAt[2] = {-1, -1};  // where the cursor was on it
const char* ActiveTile()        // the tile under the cursor (InterfaceManager +0xCC), by name
{
    char* im = *(char**)0x011D8A80;
    char* t = im ? *(char**)(im + 0xCC) : nullptr;
    const char* n = t ? *(const char**)(t + 0x20) : nullptr;
    return n ? n : "";
}
#endif

void Tick()
{
#ifdef NVWS_TESTBUS
    if (!g_hover.empty() && !g_hover.compare(ActiveTile()))
    {
        char* im = *(char**)0x011D8A80;
        g_hoverAt[0] = *(float*)(im + 0x38), g_hoverAt[1] = *(float*)(im + 0x40);
    }
#endif
    static bool hooked = false;
    if (!hooked)
    {
        hooked = true;
        build::AddPlacedHook(Placed);
        build::AddRemadeHook(Remade);
    }
    static DWORD last = 0, sync = 0, show = 0, loose = 0;
    const DWORD now = GetTickCount();
    const DWORD dt = last ? now - last : 0;
    last = now;
    if (*(UInt8*)0x011DEA2B != 0 || settlers::g_rebuild)  // menu mode: the devices wait
        return;
    if (settle::LoadSettling())  // 51j: nothing deleted or placed until a load's cells settle
    {
        g_quiet = g_now + 3.0;
        return;
    }
    g_now += std::min<DWORD>(dt, 200) / 1000.0;
    if (now - sync >= 1000)
    {
        sync = now;
        Sync();
        Alarm();
        if (settle::MsSinceCellChange() > 3000)
            Station();
    }
    if (now - loose >= 250)
        loose = now, Loose();
    Spin(std::min<DWORD>(dt, 200) / 1000.f);
    Sparks();
    const UInt32 held = g_hold.active ? g_hold.refID : 0;
    const bool shows = now - show >= 50;
    if (shows)
        show = now;
    for (auto& kv : g_dev)
    {
        void* r = LookupForm(kv.first);
        if (!r || build::IsGone(r) || !Get3D(r))
            continue;
        const bool h = kv.first == held || HoldCarries(kv.first);
        if (!h)
            Step(kv.first, kv.second, r);
        if (shows)
            Overlay(kv.second, r, h);
    }
    if (sync == now)  // after the steps: they say what each shows
        Sweep();
}

// the save's section "devices": a line per device
void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_SaveGame)
    {
        auto f = savefile::Begin("devices");
        for (const auto& kv : g_dev)
        {
            const Dev& d = kv.second;
            f.Put("%08X %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n", kv.first, d.kind, d.order, d.open, d.armed, d.tripped,
                  d.enemies, d.autoOn, d.count, d.max, d.colour, d.bright, d.cycle, d.delay, d.on, d.off, d.note);
        }
        return;
    }
    if (msg->type != kMessage_PreLoadGame && msg->type != kMessage_NewGame && msg->type != kMessage_ExitToMainMenu)
        return;
    g_dev.clear(), g_loose.clear();
    g_motors.clear(), g_beacons.clear(), g_angle.clear();
    g_onAir = g_sparks = g_sparkAt = 0;
    g_quiet = g_now + 3.0;
    g_seq = 0;
    auto f = savefile::Get("devices");
    char line[256];
    unsigned id;
    int k, open, armed, trip, foes, autoOn;
    Dev d;
    while (f.Line(line, sizeof line))
        if (sscanf(line, "%x %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d", &id, &k, &d.order, &open, &armed, &trip, &foes,
                   &autoOn, &d.count, &d.max, &d.colour, &d.bright, &d.cycle, &d.delay, &d.on, &d.off, &d.note) == 17)
        {
            d.kind = (Kind)k, d.open = open != 0, d.armed = armed != 0, d.tripped = trip != 0, d.enemies = foes != 0;
            d.autoOn = autoOn != 0, d.known = true;
            d.colour = std::max(0, std::min(6, d.colour)), d.bright = std::max(0, std::min(2, d.bright));
            d.delay = std::max(1, std::min(9, d.delay)), d.note = std::max(0, std::min(24, d.note));
            d.open = d.open && d.kind != kCounter;
            g_seq = std::max(g_seq, d.order);
            g_dev[id] = d;
        }
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string& line, void*, DWORD)
{
    if (t[0] == "ws_dev" && t.size() > 1)  // a device's state
    {
        void* r = ResolveRefToken(t[1]);
        Dev none, *d = r ? Of(FormID(r)) : nullptr;
        const Dev& x = d ? *d : none;
        void* o = x.over ? LookupForm(x.over) : nullptr;
        const UInt32 lit = r && power::g_lights.count(FormID(r)) ? power::g_lights[FormID(r)] : 0;
        void* l = lit ? LookupForm(lit) : nullptr;
        modlab::Out("ws_dev: kind %d powered %d open %d armed %d tripped %d count %d/%d colour %d bright %d delay %d on %d off %d note %d "
                    "phase %d shows %08X light %08X", (int)x.kind, x.p, x.open, x.armed, x.tripped, x.count, x.max, x.colour,
                    x.bright, x.delay, x.on, x.off, x.note, x.phase, o ? FormID(BaseForm(o)) : 0, l ? FormID(BaseForm(l)) : 0);
        const std::pair<const char*, float> v[] = {
            {"kind", (float)x.kind}, {"powered", x.p}, {"open", x.open}, {"tripped", x.tripped}, {"count", (float)x.count},
            {"max", (float)x.max}, {"colour", (float)x.colour}, {"bright", (float)x.bright}, {"delay", (float)x.delay},
            {"onT", (float)x.on}, {"offT", (float)x.off}, {"note", (float)x.note}, {"phase", (float)x.phase},
            {"enemies", x.enemies}, {"armed", x.armed},
            {"shows", o && Get3D(o) ? (float)(FormID(BaseForm(o)) & 0xFFFFu) : 0.f},
            {"turn", o ? fabsf(RefRot(o)[2] - RefRot(r)[2]) : -1.f},
            {"light", l ? (float)(FormID(BaseForm(l)) & 0xFFFFu) : 0.f},
            {"sound", r && power::g_sounds.count(FormID(r)) ? 1.f : 0.f},
            {"off", r && power::g_off.count(FormID(r)) ? 1.f : 0.f},
            {"damaged", r && wsdaily::g_damage.count(FormID(r)) ? 1.f : 0.f},
            {"fires", (float)g_fires}, {"shots", (float)g_shots}, {"notes", (float)g_notes}, {"adopted", (float)g_adopted}, {"dropped", (float)g_dropped}, {"over", (float)(x.over & 0xFFFFFFu)}, {"rads", GetAV(Player(), 54)}, {"recipes", *(UInt32*)0x011D8E90 ? 1.f : 0.f}, {"now", (float)g_now}};
        for (const auto& p : v)
            modlab::Value((std::string("ws_dev_") + p.first).c_str(), p.second);
        return 1;
    }
    if (t[0] == "ws_dev_set" && t.size() > 3)  // ws_dev_set REF enemies|armed|tripped N: as a terminal sets it
    {
        void* r = ResolveRefToken(t[1]);
        if (Dev* d = r ? Of(FormID(r)) : nullptr)
        {
            (t[2] == "enemies" ? d->enemies : t[2] == "armed" ? d->armed : d->tripped) = atoi(t[3].c_str()) != 0;
            modlab::Out("ws_dev_set: ok");
        }
        return 1;
    }
    if (t[0] == "ws_dev_stage" && t.size() > 1)
    {
        void* r = ResolveRefToken(t[1]);
        void* f = r ? ((void*(__cdecl*)(void*))0x00475400)(BaseForm(r)) : nullptr;
        void* d = f ? *(void**)((char*)f + 4) : nullptr;
        modlab::Out("ws_dev_stage: destructible %d, health %g of %d", r ? (build::FormFlags(r) >> 24) & 1 : -1,
                    r ? ((float(__thiscall*)(void*))0x0041b6b0)((char*)r + 0x44) : -99.f, d ? *(int*)d : -1);
        return 1;
    }
    if (t[0] == "ws_dev_newest" && t.size() > 1)  // the newest ref made of a base
    {
        const UInt32 base = modlab::Hex(t[1]);
        UInt32 id = 0;
        build::ForEachDynRef([&](void* f) {
            if (FormID(BaseForm(f)) == base && !build::IsGone(f))
                id = FormID(f);
        });
        modlab::Out("ws_dev_newest: %08X", id);
        return 1;
    }
    if (t[0] == "ws_dev_near" && t.size() > 3)  // ws_dev_near REF BASE UNITS: refs made in play of that base about it
    {
        void* r = ResolveRefToken(t[1]);
        const UInt32 base = modlab::Hex(t[2]);
        int n = 0;
        build::ForEachDynRef([&](void* f) {
            n += r && FormID(BaseForm(f)) == base && !build::IsGone(f) && power::Dist(RefPos(f), RefPos(r)) < atof(t[3].c_str());
        });
        modlab::Value("ws_dev_near", (float)n);
        modlab::Out("ws_dev_near: %d", n);
        return 1;
    }
    if (t[0] == "ws_dev_damage" && t.size() > 1)  // on the damage list, as an attack or a break puts it
    {
        if (void* r = ResolveRefToken(t[1]))
            Break(r);
        return 1;
    }
    if (t[0] == "ws_dev_who" && t.size() > 1)  // what the traps and tripwires know of an actor
    {
        void* a = ResolveRefToken(t[1]);
        if (!a || !IsActorRef(a))
            return 1;
        const float whole = ((float(__thiscall*)(void*, UInt32))(*(void***)((char*)a + 0xA4))[1])((char*)a + 0xA4, 16);
        const float* p = RefPos(a);
        const std::pair<const char*, float> v[] = {{"hostile", Hostile(a)}, {"mate", (float)settle::Cond(settle::Teammate(), a)},
            {"health", GetAV(a, 16)}, {"whole", whole}, {"rads", GetAV(a, 54)}, {"dead", settlers::IsDead(a)}, {"x", p[0]},
            {"y", p[1]}, {"fight", (float)settle::Cond(settle::InCombat(), a)}};
        for (const auto& x : v)
            modlab::Value((std::string("ws_dev_who_") + x.first).c_str(), x.second);
        return 1;
    }
    if (t[0] == "ws_dev_travel" && t.size() > 1)  // ws_dev_travel SITE: the map's own fast travel to it (0x00798a00's call)
    {
        settle::Load();
        for (const settle::Settlement& s : settle::g_all)
            if (s.id == t[1])
            {
                void* req = ((void*(__cdecl*)(UInt32))0x00401000)(0x34);
                req = ((void*(__thiscall*)(void*))0x00456540)(req);
                *(void**)((char*)req + 0x30) = LookupForm(s.marker);
                ((void(__thiscall*)(void*, void*))0x0093be30)(Player(), req);
                return 1;
            }
        return 1;
    }
    if (t[0] == "ws_dev_hover")  // ws_dev_hover [NAME]: the tile under the cursor; with a name, where the cursor met it
    {
        if (t.size() > 1)
            g_hover = line.substr(line.find(t[1], t[0].size())), g_hoverAt[0] = g_hoverAt[1] = -1.f;
        char* im = *(char**)0x011D8A80;
        char* map = *(char**)0x011DA368;  // MapMenu; its page at +0x80: 0x21 the world map
        modlab::Value("ws_dev_hover_x", im ? *(float*)(im + 0x38) : -1.f);
        modlab::Value("ws_dev_hover_y", im ? *(float*)(im + 0x40) : -1.f);
        modlab::Value("ws_dev_hover_atx", g_hoverAt[0]);
        modlab::Value("ws_dev_hover_aty", g_hoverAt[1]);
        modlab::Value("ws_dev_hover_page", map ? (float)*(int*)(map + 0x80) : -1.f);
        modlab::Value("ws_dev_hover_on", !g_hover.empty() && !g_hover.compare(ActiveTile()) ? 1.f : 0.f);
        modlab::Out("ws_dev_hover: '%s' looking for '%s'", ActiveTile(), g_hover.c_str());
        return 1;
    }
    if (t[0] == "ws_dev_air")  // the beacons' station, the stations the player's radio takes, the sparks
    {
        void* st = LookupForm(Own(kStation));
        struct Node
        {
            void* ref;
            Node* next;
        } list = {nullptr, nullptr};
        ((void(__cdecl*)(void*, void*, void*))0x004ff1a0)(Player(), &list, nullptr);
        bool heard = false;
        for (Node* n = &list; n; n = n->next)
            heard = heard || (st && n->ref == st);
        const float none[3] = {}, *p = st ? RefPos(st) : none;
        modlab::Value("ws_dev_air_there", st ? 1.f : 0.f);
        modlab::Value("ws_dev_air_on", st && !(build::FormFlags(st) & build::kFlagDisabled) ? 1.f : 0.f);
        modlab::Value("ws_dev_air_heard", heard ? 1.f : 0.f);
        modlab::Value("ws_dev_air_3d", st && Get3D(st) ? 1.f : 0.f);  // it has no model: nothing of it to see
        modlab::Value("ws_dev_air_x", p[0]);
        modlab::Value("ws_dev_air_y", p[1]);
        modlab::Value("ws_dev_air_sparks", g_sparks && LookupForm(g_sparks) && Get3D(LookupForm(g_sparks)) ? 1.f : 0.f);
        modlab::Out("ws_dev_air: on the beacon %08X, sparks %08X at %08X", g_onAir, g_sparks, g_sparkAt);
        return 1;
    }
    if (t[0] == "ws_dev_turned" && t.size() > 1)  // a motor's part: how it stands in the world (its matrix), as drawn
    {
        void* r = ResolveRefToken(t[1]);
        float deg = -1.f;
        if (void* root = r ? Get3D(r) : nullptr)
            WalkNiTree((char*)root, 0, [&](char* o) {
                const char* n = *(const char**)(o + 0x08);
                if (n && (!strncmp(n, "FanBlades", 9) || !strncmp(n, "Ball", 4)))
                {
                    const float* w = (const float*)(o + 0x68);
                    deg = atan2f(w[3], w[0]) * 57.29578f;
                    deg += deg < 0 ? 360.f : 0.f;
                }
            });
        modlab::Value("ws_dev_turned", deg);
        modlab::Value("ws_dev_turned_now", (float)g_now);
        modlab::Out("ws_dev_turned: %.1f", deg);
        return 1;
    }
    if (t[0] == "ws_dev_arrive")
    {
        modlab::Out("ws_dev_arrive: %08X", g_arrive);
        return 1;
    }
    return 0;
}
#endif
}  // namespace devices

bool power::Broken(UInt32 id) { return wsdaily::g_damage.count(id) != 0; }
bool power::HandUsed(void* ref) { return use::KindOf(ref) != use::kNone || devices::Prompted(devices::KindOf(ref)); }
UInt32 settlers::SentTo(UInt32 settler)
{
    for (const auto& kv : devices::g_dev)
        if (kv.second.hand == settler && settler)
            return kv.first;
    return 0;
}
UInt32 settlers::CalledTo(int site, UInt32 settler, UInt32* pkg)
{
    if (UInt32 bell = use::CalledTo(site, settler, pkg))
        return bell;
    const UInt32 siren = devices::CalledTo(site);
    if (siren && pkg)
        *pkg = kPkgPost;
    return siren;
}
namespace racks
{
bool OnActivate(void* ref);  // ws_racks.inc
}
bool trade::PieceUsed(void* ref) { return use::OnActivate(ref) || devices::OnActivate(ref) || racks::OnActivate(ref); }
