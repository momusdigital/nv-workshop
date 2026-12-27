// ws_power.inc: power (10 Dec), Fallout 4's generators, wires and powered pieces, the smallest version that works.
// Included into nvworkshop.cpp's anonymous namespace after ws_build.inc (it uses build's pieces, keys and messages).
//
// - The table: Data\NVWorkshop\power.txt (tools/powerfile.py, from F4's values): per piece, power made, needed, the
//   reach of a conduit or pylon, whether it takes wires (F4's WorkshopPowerConnection keyword) and whether it is a light.
// - Wires join two pieces that take them, at their P-WS-Snap connect points (F4's wire point; the converter keeps it in
//   snap.txt), up to kMaxWire units apart. A wire is a placed static, NVWS_WireNN (components_esp.py / wiremesh.py): a
//   sagging tube along +Y, the shortest mesh at least as long as the gap, scaled to fit and turned from one point to
//   the other (all three angles, its X level: see SetAngles). In build mode, T on a piece starts a wire, T on another
//   ends it (T on a wired pair takes the wire away, T on the first piece or on nothing cancels).
// - Grids: pieces joined by wires; a piece that needs power but takes no wire (a hanging bulb) joins the grid of the
//   nearest conduit or pylon with power whose reach covers it, else of the nearest without (24 Dec: so does one that uses
//   none, Fallout 4's light fixtures: ItemIsPowerReceiver 0x1401fc140, Info::Takes). A wire costs 1 copper's stand-in
//   (CanWire). A grid is powered when its generators make at least what its users need. A powered light piece has a New
//   Vegas light (NVWS_PowerLight) at its P-AttachLight point (P-WS-AttachLight, LoadSnap; else the top of its box); an
//   unpowered one has none.
// - Saving: wires and lights are ordinary placed refs, saved by the game. Nothing else is kept: on load (and whenever
//   a cell with them loads) each wire ref is matched back to the two pieces whose wire points sit at its ends, and each
//   light to its piece; one that matches nothing is deleted.
// - Kept up when something it reads has changed (Look, asked every 250 ms; at once when a wire, switch or device asks): a
//   wire whose piece moved is laid again (or removed if now too long), one whose piece was stored or scrapped is removed;
//   lights follow their grid. With nothing built nothing runs (until 25 Dec a pass four times a second, 4 ms each).
//
// 12 Dec, the port audit (audit/AUDIT.md "Power"), mapped from F4 1.10.163 first:
// - Who is powered (PowerUtils::PowerGrid::GatherPowered 0x140242360, open, read from the exe): a grid's capacity is
//   its generators' output; a walk goes out from the generators along the grid's connections, and each piece it
//   reaches adds what it needs to the load and is powered while the load is still within the capacity (once over, every
//   piece reached after is off, as the load only grows); a piece that interrupts power (ItemInterruptsPower 0x1401fc360:
//   an open switch, not a receiver) is reached but passes nothing on. So a turbine making 3 with two turrets needing 2
//   powers the first turret the walk reaches and not the second. Walk order: GatherPowered (decompiled 20 Dec) seeds its
//   queue by visiting the grid's AdjacencyMap (0x140224e50), a hash table keyed by ref pointers, so F4's own order
//   follows where the refs sit in memory and differs from game to game: there is no fixed order to port. Ours goes
//   breadth first in the order the pieces and wires were found (was APPROX(walk-order); now a documented difference
//   with no exact form). Its logic gates (LOGIC_OPERATION, LOGIC_OUTPUT) aren't ported: none of our pieces is one.
// - What being unpowered does (PowerUtils::UpdateReferencePower 0x1402038f0, open, read from the exe): sends the
//   piece's animation graph "Powered" or "Unpowered", switches its light (TESObjectLIGH::SwitchLight), and a turret
//   (an immobile actor, alive) that can be powered is set unconscious while unpowered (Actor::SetUnconscious): it
//   holds fire, its head down. Placing one (Workshop::MakeReferenceStatic 0x1401fb390) wakes it only if it needs no
//   power or is powered; Repair (0x1401eed60) the same. Ours: SetUnconscious, the console's, on our turret creatures
//   (checked in the lab 12 Dec: an unconscious laser turret left a nightstalker alone 20 s; awake, killed it in 2 s).
//   APPROX(graph-events): the converted pieces carry no behaviour graphs, so a generator shows no run animation.
// - Build mode (WorkshopMenu's icon card, 0x140bf3d80): the piece under the crosshair that needs power and is off
//   shows its power icon in the warning colour; ours says it on the HUD (APPROX(icon-card): text, with the grid).
// - Sound and glow (23 Dec, the creator: "the generators don't make any noise"): a running generator has one of New
//   Vegas's generator sounds at it (@sound), and the light a powered lamp switches on carries a glow (components_esp.py).
// - Switches (TESObjectACTI::IsSwitch 0x140328a80: WorkshopSwitchActivatorKeyword): open (off), a switch that is not a
//   receiver interrupts its grid. Ours: the pylon switches, the breaker box and the generators (power.txt's sw column),
//   flipped with E outside build mode (APPROX(switch-prompt): a HUD line, not an activation prompt); their levers
//   move (ws_levers.inc). Off is kept in the save by an XMarker under the piece (kOffDz), matched back on load as the
//   wires are. The delay, interval and pressure switches and the tripwires open and close by their own timers and
//   triggers: ws_devices.inc (23 Dec), Blocks().
// - Snapped pieces share power with no wire (Workshop::CheckSnappedPowerConnections 0x140218740, open):
//   two pieces snapped together join when both transmit power when snapped (PowerUtils::TransmitsPowerWhenSnapped
//   0x1401fc320: built-in AV WorkshopSnapTransmitsPower, index 152, form 0x354), and a wire between them goes
//   (sWorkshopRedundantWiresRemoved). No base in Fallout4.esm carries that value (PRPS scan, 12 Dec: it is the DLC
//   pieces'), so power.txt's snap column is 0 for every piece and this stays idle unless a piece gets it.
// - Wire length: fWorkshopWireMaxLength 1100 (SplineUtils::UpdateSpline 0x140200b50); its slack (sag) by length:
//   components_esp.wire_sag.

namespace settlers
{
double ScriptFn(UInt32 addr, void* ref);  // ws_settlers.inc: a script condition function's own evaluator
int SiteOfRef(void* ref);                 // ws_settlers.inc: the settlement a ref stands in
}

namespace devices  // ws_devices.inc: sirens, delay switches, plates, tripwires, traps, televisions, light boxes
{
bool Blocks(void* ref);                     // passes no power on now
UInt32 LightBase(void* ref, UInt32 usual);  // the light it shows while it has power
bool LightAt(void* ref, float out[3]);
bool IsLight(UInt32 bid);
bool IsSound(UInt32 bid);
}

namespace power
{
const float kMaxWire = 1100.f;  // longest wire: fWorkshopWireMaxLength (the meshes reach 1,203)
const float kTouch = 2.f;       // wire points closer than this are joined without a wire
const UInt32 kWireLow = 0xF100, kLightLow = 0xF0F0;
const UInt32 kOffMarker = 0x0000003B;  // XMarker (STAT): a switch that is off has one kOffDz under its origin
const float kOffDz = -32.f;

struct Info
{
    float made = 0, needed = 0, reach = 0;
    bool conn = false, light = false;
    bool snap = false;  // transmits power when snapped (WorkshopSnapTransmitsPower)
    bool sw = false;    // flipped with E: a switch or generator, which interrupts its grid while off, or a receiver
    bool recv = false;  // a receiver (the radio beacon, the jukebox: power.txt sw 2): off, only it is without power
    UInt32 sound = 0;   // a generator's running sound (@sound; a SOUN of ours, low 24 bits)
    // PowerUtils::ItemIsPowerReceiver 0x1401fc140: anything that can be powered takes it from a conduit in reach, also
    // one that uses none of it (Fallout 4's light fixtures and televisions: the grid's load doesn't count them)
    bool Takes() const { return needed > 0.f || light || recv; }
};
std::map<UInt32, Info> g_info;  // piece fid (low 24 bits) -> its power
std::vector<float> g_wireLen;   // mesh k's length
bool g_loaded = false;

void LoadTable()
{
    if (g_loaded)
        return;
    g_loaded = true;
    std::vector<std::string> lines;
    if (!menu::ReadLines(g_dir + "Data\\NVWorkshop\\power.txt", lines))
    {
        Log("power: no power.txt");
        return;
    }
    for (const std::string& l : lines)
    {
        char a[32];
        float made, need, reach, len;
        int conn, light, k, snap = 0, sw = 0;
        if (sscanf(l.c_str(), "@wire %d %f", &k, &len) == 2)
        {
            if (k < 0 || k > 0x3F)  // (kWireLow's forms end before 0xF140, build::IsWireRef; a bad line wrote outside the list)
                continue;
            if ((int)g_wireLen.size() <= k)
                g_wireLen.resize(k + 1);
            g_wireLen[k] = len;
        }
        else if (unsigned pc, snd; sscanf(l.c_str(), "@sound %x %x", &pc, &snd) == 2)
            g_info[pc & 0xFFFFFFu].sound = snd & 0xFFFFFFu;  // (after its piece's line)
        else if (int got = sscanf(l.c_str(), "%31s %f %f %f %d %d %d %d", a, &made, &need, &reach, &conn, &light, &snap, &sw);
                 got >= 6 && a[0] != '#' && a[0] != '@')
        {
            Info in;
            in.made = made, in.needed = need, in.reach = reach, in.conn = conn != 0, in.light = light != 0;
            in.snap = got >= 7 && snap != 0, in.sw = got >= 8 && (sw == 1 || sw == 2), in.recv = got >= 8 && sw >= 2;  // (a power.txt from before 12 Dec has neither)
            g_info[strtoul(a, nullptr, 16) & 0xFFFFFFu] = in;
        }
    }
    Log("power: %u pieces, %u wire meshes", (unsigned)g_info.size(), (unsigned)g_wireLen.size());
}

UInt32 Low(void* f) { return f ? FormID(f) & 0xFFFFFFu : 0; }

const Info* InfoOf(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    if (!b || !build::IsPieceBase(b))
        return nullptr;
    LoadTable();
    auto it = g_info.find(Low(b));
    return it == g_info.end() ? nullptr : &it->second;
}

// A named connect point of the piece in world space, or false: where the piece is, or at another pose (yaw in radians).
bool PointAt(void* ref, const float* pos, float yaw, const char* name, float out[3])
{
    LoadSnap();
    if (const std::vector<SnapPt>* sp = SnapOf(ref))
        for (const SnapPt& s : *sp)
            if (_stricmp(s.name.c_str(), name) == 0)
            {
                SnapWorld(pos, yaw, s, out);
                return true;
            }
    return false;
}
bool PointOf(void* ref, const char* name, float out[3]) { return PointAt(ref, RefPos(ref), RefRot(ref)[2], name, out); }

// The top middle of its box (pieces without the point).
void TopAt(void* ref, const float* p, float yaw, float out[3], float down)
{
    out[0] = p[0], out[1] = p[1], out[2] = p[2] + 64.f;
    if (const std::vector<float>* bb = BoundsOf(ref))
    {
        const std::vector<float>& B = *bb;
        SnapPt c{"", (B[0] + B[3]) / 2, (B[1] + B[4]) / 2, B[5] - down, 0.f};
        SnapWorld(p, yaw, c, out);
    }
}
void TopOf(void* ref, float out[3], float down) { TopAt(ref, RefPos(ref), RefRot(ref)[2], out, down); }

void WirePointAt(void* ref, const float* pos, float yaw, float out[3])
{
    if (!PointAt(ref, pos, yaw, "P-WS-Snap", out))
        TopAt(ref, pos, yaw, out, 4.f);
}
void WirePoint(void* ref, float out[3]) { WirePointAt(ref, RefPos(ref), RefRot(ref)[2], out); }

void LightPoint(void* ref, float out[3])
{
    if (!devices::LightAt(ref, out) && !PointOf(ref, "P-WS-AttachLight", out))
        TopOf(ref, out, 12.f);
}

inline float Dist(const float* a, const float* b)
{
    float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

// ---------------------------------------------------------------------------------------------------
// Placing and removing our refs

// where a generator's sound comes from: the middle of its height
void SoundPoint(void* ref, float out[3])
{
    TopOf(ref, out, 0.f);
    out[2] = (out[2] + RefPos(ref)[2]) / 2.f;
}

// Places a ref of base at a point (PlaceAtMe through the placer, turned to the player's yaw, level: 51m) and returns it: the ref of that base that wasn't there before.
void* PlaceAt(UInt32 baseID, const float at[3])
{
    void* p = Player();
    if (!p || !LookupForm(baseID))
        return nullptr;
    std::vector<UInt32> before;
    build::ForEachDynRef([&](void* f) {
        if (BaseForm(f) && FormID(BaseForm(f)) == baseID)
            before.push_back(FormID(f));
    });
    placer::PlaceAtMe(baseID, at, RefRot(p)[2]);
    void* found = nullptr;
    build::ForEachDynRef([&](void* f) {
        if (!found && BaseForm(f) && FormID(BaseForm(f)) == baseID && !build::IsGone(f) &&
            std::find(before.begin(), before.end(), FormID(f)) == before.end())
            found = f;
    });
    build::Persist(found);  // with the pieces it belongs to: in memory away from the settlement, in every save
    return found;
}

const UInt32 kSoundLow = 0xF0E0;  // the generators' running sounds (components_esp.py SOUNDS), 16 ids up to the light's
inline bool IsSound(UInt32 bid) { return bid >= ModID(0xFE000000u | kSoundLow) && bid < ModID(0xFE000000u | kLightLow); }

// a wire, light or sound by its stored id: deleted only while the id still names a ref of one of those bases (52d)
// A placed sound (SOUN ref) starts and stops playing by 0x00579AC0, which the game calls when the sound's cell comes in. It
// doesn't for one placed by PlaceAtMe: a generator switched off and on again stayed silent (the creator, 26 Dec: "they're on
// right now, but they're not making any noise"). Its handle is the ref's extra data 0x4F.
void Play(void* sound, bool on) { ((void(__thiscall*)(void*, bool))0x00579AC0)(sound, on); }
bool Plays(void* sound)
{
    UInt32 h[8] = {0xFFFFFFFFu};
    ((void(__thiscall*)(void*, void*))0x00418890)((char*)sound + 0x44, h);
    return ((bool(__thiscall*)(void*))0x00AD8CE0)(h) && ((bool(__thiscall*)(void*))0x00AD8930)(h);  // valid, playing
}

void Remove(UInt32 id)
{
    LoadTable();  // the wire bases' count
    auto ours = [](void*, void* b) {
        const UInt32 bid = FormID(b), wire0 = ModID(0xFE000000u | kWireLow);
        return (bid >= wire0 && bid < wire0 + (UInt32)g_wireLen.size()) || bid == ModID(0xFE000000u | kLightLow) || IsSound(bid) ||
               devices::IsLight(bid) || devices::IsSound(bid);
    };
    void* r = StoredRef(id, "power: wire, light or sound", ours);
    if (!r || build::IsGone(r))
        return;
    if (const UInt32 bid = FormID(BaseForm(r)); IsSound(bid) || devices::IsSound(bid))
        Play(r, false);
    build::DeleteRef(r);
}

// A ref's angles turn its model Z first (yaw, clockwise), then Y, then X (pitch, positive: down), each about the
// world's axes: its 3D's rotation is Rx * Ry * Rz (found 10 Dec from a wire's drawn ends: a pitch after a south-west
// yaw tilted it about the world X axis). kYSign: which way a positive Y angle tips +X (checked in game).
const float kYSign = 1.f;

inline void SetAngles(void* ref, float xDeg, float yDeg, float zDeg)
{
    auto setAngle = (void(__cdecl*)(void*, char, float))0x005c0b10;  // as MoveStaticRef
    setAngle(ref, 'X', xDeg);
    setAngle(ref, 'Y', yDeg);
    setAngle(ref, 'Z', zDeg < 0.f ? zDeg + 360.f : zDeg);
}

inline float RefScale(void* ref) { return *(float*)((char*)ref + 0x3C); }  // TESObjectREFR +0x3C

// The direction a ref's model +Y runs for its angles (radians): the second column of Rx * Ry * Rz.
inline void WireDir(const float* rot, float d[3])
{
    float ca = cosf(rot[0]), sa = sinf(rot[0]), cb = cosf(rot[1]), sb = kYSign * sinf(rot[1]), cc = cosf(rot[2]),
          sc = sinf(rot[2]);
    d[0] = cb * sc;
    d[1] = ca * cc + sa * sb * sc;
    d[2] = -sa * cc + ca * sb * sc;
}

// The angles (degrees) that run a wire's +Y along d with its X level, so its sag (model -Z) hangs down: the model's
// axes go to h = level, across d; d; u = h x d (up-ish). Rx * Ry * Rz's first row is (cb cc, cb sc, -sb) = (h.x, d.x,
// u.x) and its third column (-sb, sa cb, ca cb) = u.
void WireAxes(const float dIn[3], float h[3], float d[3], float u[3])
{
    float n = sqrtf(dIn[0] * dIn[0] + dIn[1] * dIn[1] + dIn[2] * dIn[2]);
    d[0] = dIn[0] / n, d[1] = dIn[1] / n, d[2] = dIn[2] / n;
    float hl = sqrtf(d[0] * d[0] + d[1] * d[1]);
    h[0] = hl > 1e-4f ? d[1] / hl : 1.f, h[1] = hl > 1e-4f ? -d[0] / hl : 0.f, h[2] = 0.f;
    u[0] = h[1] * d[2] - h[2] * d[1], u[1] = h[2] * d[0] - h[0] * d[2], u[2] = h[0] * d[1] - h[1] * d[0];
}
void WireAngles(const float dIn[3], float out[3])
{
    float h[3], d[3], u[3];
    WireAxes(dIn, h, d, u);
    float sb = -u[0];
    sb = sb > 1.f ? 1.f : sb < -1.f ? -1.f : sb;
    out[0] = atan2f(u[1], u[2]) * 57.29578f;
    out[1] = kYSign * asinf(sb) * 57.29578f;
    out[2] = atan2f(d[0], h[0]) * 57.29578f;
}

// The wire's two ends as the game draws it: its 3D's world transform applied to the mesh's ends (0, 0, 0) and (0, L, 0).
bool DrawnEnds(void* r, float s[3], float e[3], float* up = nullptr)
{
    char* n = (char*)Get3D(r);
    if (!n || EspSlot() < 0)
        return false;
    int k = (int)(FormID(BaseForm(r)) - ModID(0xFE000000u | kWireLow));
    if (k < 0 || k >= (int)g_wireLen.size())
        return false;
    const float* R = (const float*)(n + 0x68);  // NiAVObject world transform: rotate 3x3 (row-major), translate, scale
    const float* T = (const float*)(n + 0x8C);
    float sc = *(const float*)(n + 0x98), L = g_wireLen[k];
    for (int i = 0; i < 3; ++i)
        s[i] = T[i], e[i] = T[i] + sc * R[i * 3 + 1] * L;
    if (up)
        *up = R[2 * 3 + 2];  // world z of the model's +Z: the sag hangs down while it is near 1
    return true;
}

// Turns a wire ref at a towards b. A ref placed this frame has no 3D yet, and its 3D then comes up facing the way
// the player did; Pass aims it again until the drawn ends meet the points.
// Turns, scales and moves a wire ref onto a -> b. The scale is set here too, not only when the wire is laid: a new ref's
// 3D can come up after its SetScale and then draws at scale 1 (the far end 9% long, power_test 10 Dec), so the re-aim
// that fixes its turn fixes its length as well.
void Aim(void* r, const float a[3], const float b[3])
{
    float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, ang[3];
    WireAngles(d, ang);
    SetAngles(r, ang[0], ang[1], ang[2]);
    void* base = BaseForm(r);
    int k = base ? (int)(FormID(base) & 0xFFFFFFu) - (int)kWireLow : -1;
    if (k >= 0 && k < (int)g_wireLen.size())
        RunCmd(r, "SetScale %.4f", Dist(a, b) / g_wireLen[k]);
    RunCmd(r, "SetPos X %.3f", a[0]);
    RunCmd(r, "SetPos Y %.3f", a[1]);
    RunCmd(r, "SetPos Z %.3f", a[2]);
}

// Lays a wire mesh from a to b; returns the ref (0 if too long or no mesh).
UInt32 LayWire(const float a[3], const float b[3])
{
    LoadTable();
    float d = Dist(a, b);
    int k = 0;
    while (k < (int)g_wireLen.size() && g_wireLen[k] < d)
        ++k;
    if (d < 1.f || k >= (int)g_wireLen.size() || EspSlot() < 0)
        return 0;
    UInt32 base = ModID(0xFE000000u | (kWireLow + k));
    void* r = PlaceAt(base, a);
    if (!r)
        return 0;
    Aim(r, a, b);
    return FormID(r);
}

// ---------------------------------------------------------------------------------------------------
// Wires and grids

struct Wire
{
    UInt32 a, b, ref;
    float pa[3], pb[3];  // the wire points it was laid between
    int aims = 0;        // times turned again after its 3D came up
};
std::vector<Wire> g_wires;
std::map<UInt32, UInt32> g_lights;  // light piece -> its light ref
std::map<UInt32, UInt32> g_sounds;  // generator running -> its sound ref
std::map<UInt32, bool> g_powered;    // piece -> powered (last pass)
std::map<UInt32, int> g_gridOf;      // piece -> its grid (a number good until the next pass)
std::map<UInt32, std::pair<float, float>> g_grid;  // piece -> its grid's made, needed (last pass)
std::vector<nvws::hud::Grid> g_gridSums;            // each grid with a generator: made, needed (the totals' marker)
UInt32 g_pending = 0;                // T pressed on this piece: the wire's first end
bool g_ask = false;                  // a pass now, not at the next look
bool g_again = false;                // the last pass left something it must do again (a wire not turned yet, nothing placed)
int g_adopted = 0, g_orphans = 0;
std::map<UInt32, int> g_unc;            // turret -> the SetUnconscious last sent (1 unpowered), while loaded and alive
std::map<UInt32, bool> g_off;           // switches that are off (open)
std::map<UInt32, UInt32> g_offMarker;   // switch that is off -> its XMarker (the save keeps it)
std::map<UInt32, bool> g_snapForce;     // tests: pieces taken to transmit power when snapped (no F4 base does)
int g_flips = 0;                        // tests: switches flipped

// where a switch that is off keeps its marker: kOffDz under its origin
void OffPoint(void* piece, float out[3])
{
    float* p = RefPos(piece);
    out[0] = p[0], out[1] = p[1], out[2] = p[2] + kOffDz;
}

// a switch's marker by its stored id: deleted only while the id still names an XMarker
void RemoveMarker(UInt32 id)
{
    void* r = StoredRef(id, "power: switch marker", [](void*, void* b) { return FormID(b) == kOffMarker; });
    if (r && !build::IsGone(r))
        build::DeleteRef(r);
}

// two pieces snapped together (GetSnappedReference): a connect point of one on a connect point of the other
bool Snapped(UInt32 a, UInt32 b)
{
    void* ra = LookupForm(a);
    void* rb = LookupForm(b);
    const std::vector<SnapPt>* sa = ra ? SnapOf(ra) : nullptr;
    const std::vector<SnapPt>* sb = rb ? SnapOf(rb) : nullptr;
    if (!sa || !sb)
        return false;
    for (const SnapPt& x : *sa)
    {
        float wa[3];
        SnapWorld(RefPos(ra), RefRot(ra)[2], x, wa);
        for (const SnapPt& y : *sb)
        {
            float wb[3];
            SnapWorld(RefPos(rb), RefRot(rb)[2], y, wb);
            if (Dist(wa, wb) < kTouch)
                return true;
        }
    }
    return false;
}

// flips a switch: off puts its marker under it, on takes the marker away
bool SetSwitch(void* piece, bool on)
{
    const Info* in = InfoOf(piece);
    if (!piece || !in || !in->sw)
        return false;
    UInt32 id = FormID(piece);
    if (on == !g_off.count(id))
        return true;
    if (on)
    {
        if (g_offMarker.count(id))
            RemoveMarker(g_offMarker[id]);
        g_offMarker.erase(id);
        g_off.erase(id);
    }
    else
    {
        float at[3];
        OffPoint(piece, at);
        void* m = PlaceAt(kOffMarker, at);
        g_off[id] = true;
        if (m)
            g_offMarker[id] = FormID(m);
    }
    ++g_flips;
    Log("power: switch %08X %s", id, on ? "on" : "off");
    g_ask = true;
    return true;
}

int WireIndex(UInt32 a, UInt32 b)
{
    for (size_t i = 0; i < g_wires.size(); ++i)
        if ((g_wires[i].a == a && g_wires[i].b == b) || (g_wires[i].a == b && g_wires[i].b == a))
            return (int)i;
    return -1;
}

// What a new wire hung from a to b would pass through, as the prompt names it; "" for nothing.
// Workshop::CheckSplineIntersections 0x1401fb870 asks the world for what the wire's own shape goes into: the layers of its
// filter 0x20000616 (statics, moving statics, clutter, trees, props; not the ground, glass and fences, people), and not
// the wire, its two ends, other wires, grass and plants (the collector's addHit 0x140251c50). APPROX(wire-rays): eight
// rays along the drawn wire's curve (wiremesh.py's), not its tube, so what it only grazes doesn't stop it. OURS(wire-ends): what an end
// stands on or hangs from doesn't either, nor anything within 8 units of an end: a wire point can sit in the face of what
// its piece is on, New Vegas's own wall too.
// The point at share f of the way along the wire hung from a to b (its sag: components_esp.py wire_sag)
void WireAlong(const float a[3], const float b[3], float f, float out[3])
{
    const float D[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, len = Dist(a, b), part = std::min(len / kMaxWire, 1.f);
    const float sag = (0.05f + 0.10f * part * part) * len;
    float h[3], d[3], u[3];
    WireAxes(D, h, d, u);
    for (int k = 0; k < 3; ++k)
        out[k] = a[k] + D[k] * f - u[k] * 4.f * sag * f * (1.f - f);
}
const int kWireRays = 8;
int g_wireHits = 0;  // tests: wires refused for this
// rb: null for a wire still in hand, asked again and again: nothing logged or counted
std::string WireThrough(void* ra, void* rb, const float a[3], const float b[3])
{
    auto at = [&](float f, float out[3]) { WireAlong(a, b, f, out); };
    void* const skip[4] = {ra, rb, build::StackParentOf(ra), rb ? build::StackParentOf(rb) : nullptr};
    for (int i = 0; i < 2 * kWireRays; ++i)  // each part there and back: a ray that starts inside something doesn't meet it
    {
        float from[3], to[3], hit[3];
        at((float)(i / 2 + i % 2) / kWireRays, from), at((float)(i / 2 + 1 - i % 2) / kWireRays, to);
        for (int step = 0; step < 64; ++step)  // past what doesn't count, 2 units on from its face
        {
            int layer = -1;
            void* col = nullptr;
            if (!Raycast(Player(), from, to, hit, &layer, &col))
                break;
            void* r = clutter::RefFromCollidable(col);
            void* base = r ? BaseForm(r) : nullptr;
            const int type = base ? FormType(base) : 0;
            // rubble (a clutter body with no ref) and what a hand can take up don't stop a wire: a raid's fallen boards would
            const bool goods = type == 0x18 || type == 0x19 || type == 0x1A || type == 0x1D || type == 0x1F || type == 0x28 || type == 0x29 ||
                               type == 0x2E || type == 0x2F || type == 0x31;
            const bool counts = layer == 1 || layer == 2 || (layer == 4 && r && !goods) || layer == 9 || layer == 10;
            const bool plant = type == 0x24 || type == 0x26;  // GRAS, FLOR (Fallout 4's 0x27 and 0x29)
            const bool atEnd = Dist(hit, a) < 8.f || Dist(hit, b) < 8.f;
            if (counts && !plant && !atEnd && !IsActorRef(r) && std::find(skip, skip + 4, r) == skip + 4)
            {
                if (!rb)
                    return "something";
                ++g_wireHits;
                Log("power: a wire from %08X to %08X would pass through %08X (layer %d) at %.0f %.0f %.0f", FormID(ra),
                    FormID(rb), r ? FormID(r) : 0, layer, hit[0], hit[1], hit[2]);
                const std::string name = r && build::IsPiece(r) ? menu::PieceName(FormID(base)) : "";
                return name.empty() ? "something" : name;
            }
            const float left = Dist(hit, to);
            if (left <= 2.f)
                break;
            for (int k = 0; k < 3; ++k)
                from[k] = hit[k] + (to[k] - hit[k]) * 2.f / left;
        }
    }
    return "";
}

// Can the held piece's wires, and those of what it carries, go with it to (pos, yaw in degrees)? "" or why not (part of
// build::Evaluate). Workshop::Update 0x1401ef4e0 lays the held piece's wires again each frame (UpdateAttachedSplines
// 0x14020d930: UpdateAllSplinesFunc 0x14023d2f0, SplineUtils::UpdateSpline 0x140200b50) and refuses the placing, status 9,
// while IsSplineValid 0x1401fbf00 finds one longer than fWorkshopWireMaxLength.
// APPROX(moved-wires): Fallout 4 also refuses while one passes through something; here only a new wire is tested for that
// (WireThrough). OURS(carried-wires): a carried piece's wires count too: UpdateMovingStackedItems 0x14020f640 moves those pieces without
// asking, and the wire would be gone after the drop.
std::string WiresRefuse(void* held, const float pos[3], float yawDeg)
{
    auto pointOf = [&](UInt32 id, float out[3]) {  // where the wire on this piece will be; true if it moves with the hold
        void* r = LookupForm(id);
        if (!r)
            return -1;
        if (r == held)
            return WirePointAt(r, pos, yawDeg / 57.29578f, out), 1;
        for (const build::Carried& k : build::g_carry)
            if (k.id == id)
            {
                float q[4];
                build::CarriedPose(k, pos[0], pos[1], pos[2], yawDeg, q);
                return WirePointAt(r, q, q[3] / 57.29578f, out), 1;
            }
        return WirePoint(r, out), 0;
    };
    for (const Wire& w : g_wires)
    {
        float a[3], b[3];
        const int ma = pointOf(w.a, a), mb = pointOf(w.b, b);
        if (ma < 0 || mb < 0 || ma + mb == 0 || Dist(a, b) <= kMaxWire)
            continue;
        char t[80];
        snprintf(t, sizeof t, "a wire would be too long (%.0f units, %.0f at most)", Dist(a, b), kMaxWire);
        return t;
    }
    return "";
}

// Why these two can't be joined; "" if they can
std::string WhyNoWire(void* ra, void* rb)
{
    const Info* ia = InfoOf(ra);
    const Info* ib = InfoOf(rb);
    if (!ia || !ib || !ia->conn || !ib->conn)
        return "that doesn't take wires";
    if (ra == rb)
        return "the same piece";
    if (WireIndex(FormID(ra), FormID(rb)) >= 0)
        return "already wired";
    float pa[3], pb[3];
    WirePoint(ra, pa);
    WirePoint(rb, pb);
    const float d = Dist(pa, pb);
    if (d < kTouch)
        return "their wire points touch: they're already connected";
    if (d > kMaxWire)
    {
        char b[64];
        snprintf(b, sizeof b, "too far (%.0f units, %.0f at most)", d, kMaxWire);
        return b;
    }
    const std::string through = WireThrough(ra, rb, pa, pb);
    return through.empty() ? "" : through + " is in the way";
}
// Joins two pieces; "" or why not.
std::string AddWire(void* ra, void* rb)
{
    const std::string why = WhyNoWire(ra, rb);
    if (!why.empty())
        return why;
    Wire w{FormID(ra), FormID(rb), 0, {}, {}, 0};
    WirePoint(ra, w.pa);
    WirePoint(rb, w.pb);
    const float d = Dist(w.pa, w.pb);
    w.ref = LayWire(w.pa, w.pb);
    if (!w.ref)
        return "no wire mesh";
    g_wires.push_back(w);
    Log("power: wire %08X between %08X and %08X (%.0f units)", w.ref, w.a, w.b, d);
    g_ask = true;
    return "";
}

bool RemoveWire(UInt32 a, UInt32 b)
{
    int i = WireIndex(a, b);
    if (i < 0)
        return false;
    Remove(g_wires[i].ref);
    Log("power: removed wire %08X (%08X - %08X)", g_wires[i].ref, a, b);
    g_wires.erase(g_wires.begin() + i);
    g_ask = true;
    return true;
}

// One ref of ours per piece that is on (a lamp's light, a generator's sound): refs a save kept go back to the piece they
// sit at, a ref whose piece is off or gone is removed, a moved piece's follows it. baseOf: the ref's base for a piece, 0
// for one that has none; on: is it on now.
template <class Node, class BaseOf, class On>
void Follow(const char* what, std::map<UInt32, UInt32>& mine, const std::vector<void*>& refs, const std::vector<Node>& nodes,
            UInt32 held, void (*pointOf)(void*, float*), BaseOf&& baseOf, On&& on)
{
    for (void* r : refs)
    {
        UInt32 id = FormID(r);
        bool known = false;
        for (auto& kv : mine)
            known = known || kv.second == id;
        if (known)
            continue;
        int best = -1;
        float bd = 4.f;
        for (size_t i = 0; i < nodes.size(); ++i)
            if (baseOf(nodes[i]) == FormID(BaseForm(r)) && !mine.count(nodes[i].id))
            {
                float lp[3];
                pointOf(LookupForm(nodes[i].id), lp);
                float d = Dist(lp, RefPos(r));
                if (d < bd)
                    bd = d, best = (int)i;
            }
        if (best >= 0)
            mine[nodes[best].id] = id;
        else if (!settle::LoadSettling())  // 51j: no delete until the save's cells settle; looked at again next pass
        {
            Remove(id);
            ++g_orphans;
        }
    }
    for (auto it = mine.begin(); it != mine.end();)
    {
        void* piece = LookupForm(it->first);
        void* lr = LookupForm(it->second);
        if (!lr || !piece)  // unloaded with its cell, or gone from a load: forget it
        {
            it = mine.erase(it);
            continue;
        }
        if (build::IsGone(lr) || build::IsGone(piece) || !on(it->first))  // off
        {
            if (settle::LoadSettling())  // 51j, as above
            {
                ++it;
                continue;
            }
            Remove(it->second);
            Log("power: %s %08X off for %08X", what, it->second, it->first);
            it = mine.erase(it);
            continue;
        }
        float lp[3];
        pointOf(piece, lp);
        if (Dist(lp, RefPos(lr)) > 2.f)  // its piece moved
        {
            RunCmd(lr, "SetPos X %.3f", lp[0]);
            RunCmd(lr, "SetPos Y %.3f", lp[1]);
            RunCmd(lr, "SetPos Z %.3f", lp[2]);
        }
        ++it;
    }
    if (settle::LoadSettling())  // 51j: nothing placed either; the next pass does it
        return;
    for (const Node& n : nodes)
        if (baseOf(n) && on(n.id) && !mine.count(n.id) && n.id != held)
        {
            float lp[3];
            pointOf(LookupForm(n.id), lp);
            if (void* lr = PlaceAt(baseOf(n), lp))
            {
                mine[n.id] = FormID(lr);
                if (IsSound(baseOf(n)) || devices::IsSound(baseOf(n)))
                    Play(lr, true);
                Log("power: %s %08X on for %08X", what, FormID(lr), n.id);
            }
            else
                g_again = true;
        }
}

// One pass: adopt wire and light refs (a load, a cell loaded), keep wires on their pieces, work out the grids, switch
// the lights.
float MadeNow(UInt32 piece, float made);  // ws_daily.inc: a damaged generator makes nothing until repaired

bool Broken(UInt32 id);  // ws_devices.inc: on the damage list: it neither shines nor sounds until it is repaired
// What a ref is to the power: what Look and Pass both go through.
enum Part { kNoPart, kNode, kWire, kLight, kSound, kMarker };
Part PartOf(void* f, const Info** in)
{
    const UInt32 bid = FormID(BaseForm(f)), wire0 = ModID(0xFE000000u | kWireLow);
    if (bid >= wire0 && bid < wire0 + (UInt32)g_wireLen.size())
        return kWire;
    if (bid == ModID(0xFE000000u | kLightLow) || devices::IsLight(bid))
        return kLight;
    if (IsSound(bid) || devices::IsSound(bid))
        return kSound;
    if (bid == kOffMarker)
        return kMarker;  // a switch's, if it sits under one (other features place XMarkers too)
    return (*in = InfoOf(f)) ? kNode : kNoPart;
}

// Everything a pass reads, in one number: which refs there are, where, drawn or not, gone or not; each piece's switch,
// damage, device and light; what is in hand; whether a load is settling. The same number: a pass would find nothing new.
const uint64_t kNothing = 1469598103934665603ull;
uint64_t Look()
{
    const perf::Span span(perf::kLook);
    uint64_t h = kNothing;
    auto add = [&h](uint64_t v) { h = (h ^ v) * 1099511628211ull, h ^= h >> 29; };
    auto addF = [&add](const float* f, int n) {
        for (int i = 0; i < n; ++i)
            add(((const UInt32*)f)[i]);
    };
    static std::vector<void*> markers;
    static std::vector<std::array<float, 3>> under;  // where each switch's marker stands, or would
    markers.clear(), under.clear();
    refs::Walk(refs::kOurs, [&](void* f) {
        const Info* in = nullptr;
        const Part part = PartOf(f, &in);
        if (part == kNoPart)
            return;
        if (part == kMarker)
            return markers.push_back(f);
        const UInt32 id = FormID(f);
        add((uint64_t)id << 32 | part << 16 | (build::FormFlags(f) & (build::kFlagDeleted | build::kFlagDisabled)));
        add((uint64_t)FormID(BaseForm(f)) << 32 | (UInt32)Get3D(f));
        addF(RefPos(f), 3);
        if (part == kWire)
            addF(RefRot(f), 3), add((uint64_t)(RefScale(f) * 1000.f));
        if (part != kNode)
            return;
        const bool actor = IsActorRef(f);
        float wp[3];
        if (actor)  // a turret turns as it aims: only where its wire goes counts
            WirePoint(f, wp), addF(wp, 3);
        else
            addF(RefRot(f), 3);
        add(g_off.count(id) | Broken(id) << 1 | devices::Blocks(f) << 2 | HoldCarries(id) << 3 |
            (actor && settlers::ScriptFn(0x005c6a50, f) != 0) << 4);  // (GetDead)
        if (in->light)
            add(devices::LightBase(f, 0));
        if (in->sw)
            under.emplace_back(), OffPoint(f, under.back().data());
    });
    for (void* f : markers)  // a switch's only: a marker another mod moves about is nothing to the grid
    {
        const UInt32 id = FormID(f);
        if (std::any_of(g_offMarker.begin(), g_offMarker.end(), [id](const auto& kv) { return kv.second == id; }) ||
            std::any_of(under.begin(), under.end(), [f](const auto& at) { return Dist(at.data(), RefPos(f)) < 2.f; }))
            add((uint64_t)id << 32 | (build::FormFlags(f) & (build::kFlagDeleted | build::kFlagDisabled))), addF(RefPos(f), 3);
    }
    if (h != kNothing)
        add((uint64_t)(g_hold.active ? g_hold.refID : 0) << 1 | settle::LoadSettling());
    return h;
}

// What a pass keeps for itself. One that changed it is followed by another: a wire whose piece was freed at once is only
// forgotten by the first, and its ref, matching no pieces now, taken away by the second (25 Dec: it was left standing).
uint64_t Books()
{
    uint64_t h = kNothing;
    auto add = [&h](UInt32 a, UInt32 b) { h = (h ^ ((uint64_t)a << 32 | b)) * 1099511628211ull, h ^= h >> 29; };
    for (const Wire& w : g_wires)
        add(w.a, w.b), add(w.ref, 0);
    for (const auto* m : {&g_lights, &g_sounds, &g_offMarker})
        for (const auto& kv : *m)
            add(kv.first, kv.second);
    for (const auto& kv : g_unc)
        add(kv.first, (UInt32)kv.second);
    return h;
}

void Pass()
{
    const perf::Span span(perf::kPass);
    g_ask = g_again = false;
    if (EspSlot() < 0)
        return;
    const uint64_t books = Books();
    UInt32 wire0 = ModID(0xFE000000u | kWireLow);
    UInt32 lightBase = ModID(0xFE000000u | kLightLow);
    struct Node
    {
        UInt32 id;
        const Info* in;
        float wp[3], pos[3];
        float half;  // half its bounds' diagonal (0x140325170)
    };
    std::vector<Node> nodes;
    std::vector<void*> wireRefs, lightRefs, soundRefs, markerRefs;
    UInt32 held = g_hold.active ? g_hold.refID : 0;
    refs::Walk(refs::kOurs, [&](void* f) {
        if (build::IsGone(f))
            return;
        const Info* in = nullptr;
        const Part part = PartOf(f, &in);
        if (part == kWire)
            wireRefs.push_back(f), build::Persist(f);  // (laid before persistence: from now on)
        else if (part == kLight)
            lightRefs.push_back(f), build::Persist(f);
        else if (part == kSound)
            soundRefs.push_back(f), build::Persist(f);
        else if (part == kMarker)
            markerRefs.push_back(f);
        else if (part == kNode)
        {
            Node n{FormID(f), in, {}, {}, 0.f};
            if (const std::vector<float>* B = BoundsOf(f))
                n.half = Dist(&(*B)[0], &(*B)[3]) / 2;
            WirePoint(f, n.wp);
            float* p = RefPos(f);
            n.pos[0] = p[0], n.pos[1] = p[1], n.pos[2] = p[2];
            nodes.push_back(n);
        }
    });
    auto nodeAt = [&](const float* p, float tol) -> int {
        int best = -1;
        float bd = tol;
        for (size_t i = 0; i < nodes.size(); ++i)
            if (nodes[i].in->conn)
            {
                float d = Dist(nodes[i].wp, p);
                if (d < bd)
                    bd = d, best = (int)i;
            }
        return best;
    };
    auto nodeIndex = [&](UInt32 id) -> int {
        for (size_t i = 0; i < nodes.size(); ++i)
            if (nodes[i].id == id)
                return (int)i;
        return -1;
    };

    // adopt wire refs we don't know (from a save): their ends back to the pieces there
    for (void* r : wireRefs)
    {
        UInt32 id = FormID(r);
        if (std::find_if(g_wires.begin(), g_wires.end(), [&](const Wire& w) { return w.ref == id; }) != g_wires.end())
            continue;
        int k = (int)(FormID(BaseForm(r)) - wire0);
        float* p = RefPos(r);
        float dir[3], e[3];
        WireDir(RefRot(r), dir);
        float L = g_wireLen[k] * RefScale(r);
        e[0] = p[0] + dir[0] * L, e[1] = p[1] + dir[1] * L, e[2] = p[2] + dir[2] * L;
        int ia = nodeAt(p, 4.f), ib = nodeAt(e, 12.f);
        if (ia < 0 || ib < 0 || ia == ib)
        {
            if (Get3D(r) && !settle::LoadSettling())  // its pieces should be loaded with it: an orphan (51j)
            {
                Log("power: wire %08X matches no pieces (ends %d %d): removed", id, ia, ib);
                Remove(id);
                ++g_orphans;
            }
            continue;
        }
        Wire w{nodes[ia].id, nodes[ib].id, id, {}, {}, 0};
        memcpy(w.pa, p, sizeof w.pa);  // its own ends: a piece moved since (or a near match) lays it again below
        memcpy(w.pb, e, sizeof w.pb);
        g_wires.push_back(w);
        ++g_adopted;
        Log("power: adopted wire %08X between %08X and %08X", id, w.a, w.b);
    }

    // adopt the markers of switches that are off (from a save): one exactly under a switch; any other XMarker is not ours
    for (void* r : markerRefs)
    {
        UInt32 id = FormID(r);
        bool known = false;
        for (auto& kv : g_offMarker)
            known = known || kv.second == id;
        if (known)
            continue;
        for (const Node& n : nodes)
            if (n.in->sw && !g_off.count(n.id))
            {
                float at[3];
                OffPoint(LookupForm(n.id), at);
                if (Dist(at, RefPos(r)) < 1.5f)
                {
                    g_off[n.id] = true;
                    g_offMarker[n.id] = id;
                    Log("power: switch %08X is off (its marker %08X)", n.id, id);
                    break;
                }
            }
    }

    // keep the wires on their pieces
    for (size_t i = 0; i < g_wires.size();)
    {
        Wire& w = g_wires[i];
        void* ra = LookupForm(w.a);
        void* rb = LookupForm(w.b);
        void* wr = LookupForm(w.ref);
        if (!wr || !ra || !rb)  // unloaded with its cell (or gone from a load): forget, keep the ref
        {
            g_wires.erase(g_wires.begin() + i);
            continue;
        }
        if (build::IsGone(ra) || build::IsGone(rb) || build::IsGone(wr))  // stored or scrapped: the wire goes
        {
            Remove(w.ref);
            Log("power: wire %08X removed with its piece", w.ref);
            g_wires.erase(g_wires.begin() + i);
            continue;
        }
        // the wires of a piece in hand, and of what it carries, wait for the drop (the review, 21 Dec: those on a carried
        // piece were laid again four times a second, and one stretched too far on the way was gone for good)
        if (w.a != held && w.b != held && !HoldCarries(w.a) && !HoldCarries(w.b))
        {
            float a[3], b[3];
            WirePoint(ra, a);
            WirePoint(rb, b);
            if (Dist(a, w.pa) > 1.f || Dist(b, w.pb) > 1.f)  // a piece moved: lay it again
            {
                Remove(w.ref);
                w.ref = Dist(a, b) <= kMaxWire ? LayWire(a, b) : 0;
                w.aims = 0;
                memcpy(w.pa, a, sizeof a);
                memcpy(w.pb, b, sizeof b);
                Log("power: wire %08X-%08X laid again (%s)", w.a, w.b,
                    w.ref ? "moved" : Dist(a, b) < 1.f ? "its points now touch: removed" : "now too long: removed");
                if (!w.ref)
                {
                    g_wires.erase(g_wires.begin() + i);
                    continue;
                }
            }
        }
        float ds[3], de[3];
        if (w.aims < 20 && (wr = LookupForm(w.ref)) && DrawnEnds(wr, ds, de) && (Dist(ds, w.pa) > 1.f || Dist(de, w.pb) > 1.f))
        {
            Aim(wr, w.pa, w.pb);  // its 3D came up after the turn (a new ref): turn it again
            g_again = true;       // and see whether it worked
            if (++w.aims == 20)
                Log("power: wire %08X still drawn off its points (%.1f, %.1f)", w.ref, Dist(ds, w.pa), Dist(de, w.pb));
        }
        ++i;
    }

    // the grid's connections: wires; wire points that touch (two pieces built side by side connect with no wire, as in
    // F4: found again from the pieces' positions on every pass, nothing to save); snapped pieces that both transmit
    // power when snapped (CheckSnappedPowerConnections); a wireless user to a conduit or pylon reaching it (below)
    std::vector<std::vector<int>> adj(nodes.size());
    auto link = [&](int a, int b) {
        if (a >= 0 && b >= 0 && a != b)
            adj[a].push_back(b), adj[b].push_back(a);
    };
    for (const Wire& w : g_wires)
        link(nodeIndex(w.a), nodeIndex(w.b));
    for (size_t i = 0; i < nodes.size(); ++i)
        for (size_t j = i + 1; j < nodes.size(); ++j)
            if (nodes[i].in->conn && nodes[j].in->conn && Dist(nodes[i].wp, nodes[j].wp) < kTouch)
                link((int)i, (int)j);
    auto transmits = [&](const Node& n) { return n.in->snap || g_snapForce.count(n.id) != 0; };
    std::vector<std::pair<UInt32, UInt32>> snapped;  // pairs joined by a snap: a wire between them is redundant
    for (size_t i = 0; i < nodes.size(); ++i)
        for (size_t j = i + 1; j < nodes.size(); ++j)
            if (transmits(nodes[i]) && transmits(nodes[j]) && Snapped(nodes[i].id, nodes[j].id))
                link((int)i, (int)j), snapped.push_back({nodes[i].id, nodes[j].id});
    // a wire between two pieces a snap joins goes, once, as F4 removes it when the snap is made
    for (const auto& pr : snapped)
        if (RemoveWire(pr.first, pr.second))
            build::Msg("Redundant wires removed.");  // sWorkshopRedundantWiresRemoved

    // grids: the pieces the connections join, switches open or closed (F4's PowerGrid holds them all); a grid's made
    // and needed are its totals (the totals' marker and the menu read them)
    std::vector<int> up(nodes.size());
    auto root = [&](int i) {
        while (up[i] != i)
            i = up[i] = up[up[i]];
        return i;
    };
    std::vector<char> blocked(nodes.size());  // a delay switch, plate or tripwire that holds power back (ws_devices.inc)
    for (size_t i = 0; i < nodes.size(); ++i)
        blocked[i] = devices::Blocks(LookupForm(nodes[i].id));
    auto interrupts = [&](size_t i) { return blocked[i] || (nodes[i].in->sw && !nodes[i].in->recv && g_off.count(nodes[i].id) != 0); };
    auto makes = [&](size_t i) { return interrupts(i) ? 0.f : MadeNow(nodes[i].id, nodes[i].in->made); };  // an off generator makes nothing
    std::map<int, std::pair<float, float>> sum;
    std::vector<char> on;
    auto work = [&] {
        for (size_t i = 0; i < up.size(); ++i)
            up[i] = (int)i;
        for (size_t i = 0; i < nodes.size(); ++i)
            for (int j : adj[i])
                up[root((int)i)] = root(j);
        sum.clear();
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            auto& s = sum[root((int)i)];
            s.first += makes(i);
            s.second += nodes[i].in->needed;
        }
        // who is powered (GatherPowered): out from each grid's generators, breadth first; each piece reached adds its need
        // to the grid's load and is powered while the load is within the grid's capacity; an open switch passes nothing on
        on.assign(nodes.size(), 0);
        std::map<int, float> load;
        std::vector<char> seen(nodes.size(), 0);
        std::vector<int> queue;
        for (size_t g = 0; g < nodes.size(); ++g)
            if (nodes[g].in->made > 0.f && !interrupts(g) && !seen[g])
                seen[g] = 1, queue.push_back((int)g);
        for (size_t q = 0; q < queue.size(); ++q)
        {
            int i = queue[q];
            const float cap = sum[root(i)].first;
            float& l = load[root(i)];
            l += nodes[i].in->needed;
            on[i] = cap > 0.f && l <= cap && !(nodes[i].in->recv && g_off.count(nodes[i].id));
            if (interrupts(i))
                continue;
            for (int j : adj[i])
                if (!seen[j])
                    seen[j] = 1, queue.push_back(j);
        }
    };
    work();
    // the wireless users (Workshop::ExtraData::UpdateWirelessConnection 0x1401f7a90): a conduit or pylon with power that
    // reaches it (FindRadiatorToPowerItem 0x140242040), else one without; asked again each pass, so it leaves one that goes
    // dead. OURS(nearest-conduit): the nearest of them, Fallout 4 takes the first in its list. Reach: its radius and half
    // the user's own diagonal, from origin to origin (IsWithinRadiatorRange 0x140201930)
    bool joined = false;
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        if (nodes[i].in->conn || !nodes[i].in->Takes())
            continue;
        int best = -1;
        float bd = 0.f;
        for (size_t j = 0; j < nodes.size(); ++j)
        {
            if (j == i || nodes[j].in->reach <= 0.f || !nodes[j].in->conn)
                continue;
            const float d = Dist(nodes[i].pos, nodes[j].pos);
            if (d <= nodes[j].in->reach + nodes[i].half && (best < 0 || (on[j] != on[best] ? on[j] != 0 : d < bd)))
                bd = d, best = (int)j;
        }
        if (best >= 0)
            link((int)i, best), joined = true;
    }
    if (joined)
        work();
    std::map<int, int> generator;  // F4's grids hold a generator (here its piece); a user on its own is off-grid, not short
    for (size_t i = 0; i < nodes.size(); ++i)
        if (nodes[i].in->made > 0.f)
            generator[root((int)i)] = (int)i;  // a damaged one too: its grid is short until it is repaired
    g_powered.clear();
    g_grid.clear();
    g_gridOf.clear();
    g_gridSums.clear();
    for (const auto& kv : sum)
        if (auto g = generator.find(kv.first); g != generator.end())
            g_gridSums.push_back(nvws::hud::Grid{kv.second.first, kv.second.second, settlers::SiteOfRef(LookupForm(nodes[g->second].id))});
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        g_grid[nodes[i].id] = sum[root((int)i)];
        g_gridOf[nodes[i].id] = root((int)i);
        g_powered[nodes[i].id] = on[i] != 0;
    }

    // turrets (UpdateReferencePower): one that needs power and is alive is unconscious while unpowered
    for (const Node& n : nodes)
    {
        void* r = n.in->needed > 0.f ? LookupForm(n.id) : nullptr;
        if (!r || !IsActorRef(r))
            continue;
        if (n.id == held || !Get3D(r) || settlers::ScriptFn(0x005c6a50, r) != 0)  // held, unloaded or dead (GetDead)
        {
            g_unc.erase(n.id);  // looked at again once it is placed, loaded or repaired (Repair: the same rule)
            continue;
        }
        const int want = g_powered[n.id] ? 0 : 1;
        auto it = g_unc.find(n.id);
        if (it == g_unc.end() || it->second != want)
        {
            RunCmd(r, "SetUnconscious %d", want);
            g_unc[n.id] = want;
            Log("power: turret %08X %s (grid %g/%g)", n.id, want ? "unpowered: unconscious" : "powered: awake",
                g_grid[n.id].first, g_grid[n.id].second);
        }
    }

    // switches that are off: their markers (adopted from a save above) follow them; a stored or scrapped one's goes
    for (auto it = g_offMarker.begin(); it != g_offMarker.end();)
    {
        void* piece = LookupForm(it->first);
        void* mr = LookupForm(it->second);
        if (!piece || !mr)  // unloaded with its cell, or gone from a load: forget it (the marker stays in the save)
        {
            g_off.erase(it->first);
            it = g_offMarker.erase(it);
            continue;
        }
        if (build::IsGone(piece) || build::IsGone(mr))
        {
            RemoveMarker(it->second);
            g_off.erase(it->first);
            it = g_offMarker.erase(it);
            continue;
        }
        float at[3];
        OffPoint(piece, at);
        if (Dist(at, RefPos(mr)) > 2.f)
        {
            RunCmd(mr, "SetPos X %.3f", at[0]);
            RunCmd(mr, "SetPos Y %.3f", at[1]);
            RunCmd(mr, "SetPos Z %.3f", at[2]);
        }
        ++it;
    }

    // lights and running sounds: adopt ours from a save, then one per piece that is on
    auto running = [&](UInt32 id) {
        const Info* in = InfoOf(LookupForm(id));
        return in && !g_off.count(id) && !Broken(id) && (in->made > 0.f ? MadeNow(id, in->made) > 0.f : g_powered[id]);
    };
    Follow("light", g_lights, lightRefs, nodes, held, LightPoint,
           [&](const auto& n) { return n.in->light ? devices::LightBase(LookupForm(n.id), lightBase) : 0; },
           [&](UInt32 id) {  // (a light box that changed colour: the old light goes, the new one comes)
               void* lr = g_lights.count(id) ? LookupForm(g_lights[id]) : nullptr;
               return g_powered[id] && !Broken(id) && (!lr || !BaseForm(lr) || FormID(BaseForm(lr)) == devices::LightBase(LookupForm(id), lightBase));
           });
    Follow("sound", g_sounds, soundRefs, nodes, held, SoundPoint,
           [&](const auto& n) { return n.in->sound ? ModID(0xFE000000u | n.in->sound) : 0; }, running);
    g_again = g_again || Books() != books;
}

#ifdef NVWS_TESTBUS
// What Pass reads, Look must read too, or a change would go unseen: every 5 s a pass nothing asked for, which must change nothing.
void Unasked(DWORD now)
{
    static DWORD last = 0;
    if (now - last < 5000)
        return;
    last = now;
    const auto powered = g_powered;
    const auto sums = g_gridSums;
    const uint64_t books = Books();
    const perf::Count passes = perf::g_count[perf::kPass];
    Pass();
    perf::g_count[perf::kPass] = passes;
    bool same = powered == g_powered && books == Books() && sums.size() == g_gridSums.size();
    for (size_t i = 0; same && i < sums.size(); ++i)
        same = sums[i].made == g_gridSums[i].made && sums[i].needed == g_gridSums[i].needed;
    if (!same)
        Log("power: WRONG: a pass nothing had asked for changed something: Look misses what it reads");
}
#endif

// ---------------------------------------------------------------------------------------------------
// The T key in build mode

std::string g_keyMsg;  // the last thing it said since the test asked

template <typename... A>
void Say(const char* fmt, A... a)
{
    char b[256];
    snprintf(b, sizeof b, fmt, a...);
    g_keyMsg = b;
    build::Msg("%s", b);
}

// A wire takes what its Fallout 4 recipe does (workshop_co_SplineEndpoint 0005A0CB: 1 copper, here what stands for copper
// in the pieces' recipes; costs.txt's wire line), once it is strung. Without it the wire isn't started and the line
// WorkshopMenu::HandleEvent 0x140befe80 shows (sWorkshopNotEnoughCopper) is given. A wire taken off gives nothing back:
// half of one copper is none. The key takes off wires too, so a piece that has one can still be begun from.
bool CanWire()
{
    build::LoadCosts();
    if (menu::HaveAll(build::g_wireCost))
        return true;
    std::string what;
    for (const auto& it : build::g_wireCost)
        what += (what.empty() ? "" : ", ") + build::ItemName(it.first);
    Say("You lack the required %s to string wire.", what.c_str());
    return false;
}

void WireKey(void* t)
{
    const Info* in = InfoOf(t);
    if (!g_pending)
    {
        if (!t)
            return;
        if (!in || !in->conn)
        {
            Say("That doesn't take wires.");
            return;
        }
        bool wired = false;
        for (const Wire& w : g_wires)
            wired = wired || w.a == FormID(t) || w.b == FormID(t);
        if (!wired && !CanWire())
            return;
        g_pending = FormID(t);
        build::Cue(build::kCueWire);
        Say(wired ? "Wire from here: T on another connection. On one it is wired to, T takes the wire off."
                  : "Wire from here: look at another power connection and press T.");
        return;
    }
    UInt32 a = g_pending;
    g_pending = 0;
    void* ra = LookupForm(a);
    if (!t || FormID(t) == a || !ra)
    {
        Say("Wire cancelled.");
        return;
    }
    if (RemoveWire(a, FormID(t)))
    {
        Say("Wire removed.");
        return;
    }
    if (!CanWire())
        return;
    std::string why = AddWire(ra, t);
    if (why.empty())
    {
        menu::Pay(build::g_wireCost);
        build::Cue(build::kCueWire);
        Say("Wired.");
    }
    else
        build::Cue(build::kCueNo), Say("Can't wire: %s.", why.c_str());
}

bool RepairPromptUp();  // ws_daily.inc: a damaged piece's repair offer is up (it comes first)

// Build mode: the piece under the crosshair that needs power and has none says so once (F4's icon card shows its
// power icon in the warning colour, WorkshopMenu 0x140bf3d80: !QNewItemMode && power required && !IsPowered).
UInt32 g_warned = 0;    // the piece the warning was last given for
std::string g_warnMsg;  // the warning it was given (tests); again when it changes (the icon card is live in F4)
DWORD g_warnAt = 0;     // when it was given: shown again every 2.5 s while the crosshair stays on the piece (F4's card
                        // stays up as long as the piece is targeted; ours is a 2.5 s HUD line, so a long look outlived
                        // it: power_audit_test read an empty corner on the lead's 12 Dec runs)

void PowerWarning()
{
    UInt32 id = build::g_mode && build::g_b.kind == build::kNone ? build::g_targetID : 0;
    void* t = id ? LookupForm(id) : nullptr;
    const Info* in = InfoOf(t);
    std::string msg;
    if (in && in->Takes() && !(g_powered.count(id) && g_powered[id]) && !RepairPromptUp())
    {
        auto g = g_grid.count(id) ? g_grid[id] : std::make_pair(0.f, 0.f);
        char b[160];
        if (in->needed <= 0.f)
            snprintf(b, sizeof b, "Unpowered: needs a conduit or pylon with power in reach.");
        else if (g.first > 0.f)
            snprintf(b, sizeof b, "Unpowered: needs %g power. Its grid makes %g, its pieces need %g.", in->needed, g.first, g.second);
        else
            snprintf(b, sizeof b, "Unpowered: needs %g power. Wire it to a generator.", in->needed);
        msg = b;
    }
    const DWORD now = GetTickCount();
    if (id == g_warned && (msg.empty() || (msg == g_warnMsg && now - g_warnAt < 2400)))
        return;
    const bool again = id == g_warned && msg == g_warnMsg;
    g_warned = id;
    if (msg.empty())
        return;
    g_warnMsg = msg;
    g_warnAt = now;
    if (again)  // the same line kept up, no log line each time
    {
        clutter::HudMessage(msg.c_str(), true, 2.5f);
        return;
    }
    clutter::HudMessage(msg.c_str(), true, 2.5f);
    char* head = clutter::HudHead();
    Log("power: warning for %08X: '%s' (the HUD's corner now '%.60s')", id, msg.c_str(), head ? head : "");
}

bool HandUsed(void* ref);  // ws_use.inc: the game's own prompt is on it (the jukebox)

// Outside build mode: a switch under the crosshair, within reach, is flipped with E (F4 activates it).
UInt32 g_switchTarget = 0;
DWORD g_switchLook = 0;

void SwitchKeys(DWORD now)
{
    const bool menuMode = *(UInt8*)0x011DEA2B != 0;  // InterfaceManager's menu mode (the clock's gate too)
    if (build::g_mode || menuMode)
    {
        g_switchTarget = 0;
        return;
    }
    if (now - g_switchLook >= 100)
    {
        g_switchLook = now;
        UInt32 was = g_switchTarget;
        g_switchTarget = 0;
        void* p = Player();
        bool close = false;  // a ray only while a switch is near
        for (const auto& kv : g_powered)
            if (const Info* in = kv.first ? InfoOf(LookupForm(kv.first)) : nullptr)
                if (in->sw && !HandUsed(LookupForm(kv.first)) && p && Dist(RefPos(LookupForm(kv.first)), RefPos(p)) < 400.f)
                    close = true;
        void* t = close ? build::CrosshairPiece(220.f) : nullptr;
        const Info* in = InfoOf(t);
        if (in && in->sw && !HandUsed(t))
            g_switchTarget = FormID(t);
        if (g_switchTarget && g_switchTarget != was)
            clutter::HudMessage(g_off.count(g_switchTarget) ? "E) Switch on" : "E) Switch off", true, 1.5f);
    }
    if (g_switchTarget && build::KeyPressed('E'))
        if (void* t = LookupForm(g_switchTarget))
        {
            bool on = g_off.count(g_switchTarget) != 0;
            SetSwitch(t, on);
            clutter::HudMessage(on ? "Switched on." : "Switched off.", false, 1.5f);
        }
}

#ifdef NVWS_TESTBUS
// Test labs hold the player's level (12 Dec): building gives XP (RewardBuildXP, F4's RewardWorkshopExperience), and New
// Vegas opens its level-up menu at once on reaching a level, which pauses the world: on the lead's merged run the
// turrets and attackers stood still behind "Welcome to level 2", attacks_test's fight timed out and its cold reload
// never came back. ws.py writes <game>\LLBus\holdlevels for every lab but the play copy (in the lab, play.sh), so the creator's
// game levels as New Vegas does. Held: iXPBase (200, the XP of level 2; iXPBumpBase adds per level) raised to 10000000
// before any XP comes in, as furn_test and stair_test do (e4a24974a7b): CloseAllMenus can't close the level-up menu, it
// opens the next level's. Set once per game process (a game setting isn't saved); ws_power_levels 1|0 gives levels back
// or holds them again for a test that wants them.
int g_levelsHeld = -1;  // -1 not looked at yet this process, 0 levels as the game has them, 1 held

void HoldLevels(bool hold)
{
    RunCmd(nullptr, "SetGS iXPBase %d", hold ? 10000000 : 200);
    g_levelsHeld = hold ? 1 : 0;
    Log("power: levels %s (iXPBase %d)", hold ? "held for the tests (LLBus\\holdlevels)" : "as the game has them",
        hold ? 10000000 : 200);
}
#endif

// a moved turret made again at its spot (build::RemadeHere): its wires end on the new ref, and its power is looked at
// again on the next pass (the new one isn't knocked out yet: g_unc is what was last sent)
void Remade(UInt32 was, UInt32 made)
{
    for (Wire& w : g_wires)
    {
        if (w.a == was)
            w.a = made;
        if (w.b == was)
            w.b = made;
    }
    if (g_powered.count(was))
        g_powered[made] = g_powered[was], g_powered.erase(was);
    if (g_grid.count(was))
        g_grid[made] = g_grid[was], g_grid.erase(was);
    g_unc.erase(was);
    if (g_pending == was)
        g_pending = made;
    g_ask = true;
}

bool g_remadeHooked = false;
uint64_t g_seen = kNothing;  // what the last look found

void Tick()
{
    DWORD now = GetTickCount();
    if (!g_remadeHooked)
        g_remadeHooked = true, build::AddRemadeHook(Remade);
#ifdef NVWS_TESTBUS
    if (g_levelsHeld < 0)
    {
        if (GetFileAttributesA((g_dir + "LLBus\\holdlevels").c_str()) != INVALID_FILE_ATTRIBUTES)
            HoldLevels(true);
        else
            g_levelsHeld = 0;
    }
#endif
    if (build::g_mode && build::g_b.kind == build::kNone && build::KeyPressed('T') &&
        !menu::KeysElsewhere())
        WireKey(build::g_targetID ? LookupForm(build::g_targetID) : nullptr);
    if (g_pending && !build::g_mode)
        g_pending = 0;  // a wire started and not finished goes with build mode (the next T, days later, ended it)
    static DWORD looked = 0;
    if (g_ask || now - looked >= 250)
    {
        looked = now;
        LoadTable();
        LoadSnap();
        const uint64_t is = Look();  // before the pass: what it changes itself is a change for the next look
        if (is != g_seen || g_ask || g_again)
            Pass();
#ifdef NVWS_TESTBUS
        else if (is != kNothing)
            Unasked(now);
#endif
        g_seen = is;
    }
    PowerWarning();
    SwitchKeys(now);
}

void OnMsg(NVSEMessage* msg)
{
    switch (msg->type)
    {
    case kMessage_PreLoadGame:
    case kMessage_NewGame:
    case kMessage_ExitToMainMenu:
        g_wires.clear();
        g_lights.clear();
        g_sounds.clear();
        g_powered.clear();
        g_grid.clear();
        g_gridSums.clear();
        g_pending = 0;
        g_unc.clear();
        g_off.clear();
        g_offMarker.clear();
        g_warned = g_switchTarget = 0;
        g_seen = kNothing;
        g_ask = g_again = false;
        break;
    }
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t, const std::string& line, void* a, DWORD now)
{
    (void)line, (void)a, (void)now;
    const std::string& c = t[0];
    if (c.compare(0, 9, "ws_power_") != 0)
        return 0;
    auto ref = [&](size_t i) -> void* { return i < t.size() ? LookupForm(modlab::Hex(t[i])) : nullptr; };
    if (c == "ws_power_wire" && t.size() >= 3)  // ws_power_wire A B
    {
        std::string why = AddWire(ref(1), ref(2));
        modlab::Out("ws_power_wire: %s", why.empty() ? "wired" : why.c_str());
        modlab::Value("ws_power_ok", why.empty() ? 1.f : 0.f);
        Pass();
        return 1;
    }
    if (c == "ws_power_unwire" && t.size() >= 3)  // ws_power_unwire A B
    {
        bool ok = RemoveWire(modlab::Hex(t[1]), modlab::Hex(t[2]));
        modlab::Out("ws_power_unwire: %s", ok ? "removed" : "no such wire");
        modlab::Value("ws_power_ok", ok ? 1.f : 0.f);
        Pass();
        return 1;
    }
    if (c == "ws_power_key")  // ws_power_key [REF]: the T key on REF (else the crosshair's piece)
    {
        void* r = t.size() >= 2 ? ref(1) : (build::g_targetID ? LookupForm(build::g_targetID) : nullptr);
        WireKey(r);
        modlab::Out("ws_power_key: on %08X, pending %08X", r ? FormID(r) : 0, g_pending);
        modlab::Value("ws_power_pending", (float)g_pending);
        return 1;
    }
    if (c == "ws_power_angles" && t.size() >= 5)  // ws_power_angles REF X Y Z: a ref's angles, raw (degrees)
    {
        if (void* r = ref(1))
            SetAngles(r, (float)atof(t[2].c_str()), (float)atof(t[3].c_str()), (float)atof(t[4].c_str()));
        modlab::Out("ws_power_angles: done");
        return 1;
    }
    if (c == "ws_power_key_last")
    {
        modlab::Out("ws_power_key_last: '%s'", g_keyMsg.c_str());
        g_keyMsg.clear();
        return 1;
    }
    if (c == "ws_power_pass")
    {
        Pass();
        modlab::Out("ws_power_pass: %u wires, %u lights", (unsigned)g_wires.size(), (unsigned)g_lights.size());
        return 1;
    }
#ifdef NVWS_TESTBUS
    if (c == "ws_power_levels")  // ws_power_levels [1|0]: levels as the game has them (1) or held (0); the state
    {
        if (t.size() >= 2)
            HoldLevels(t[1] == "0");
        modlab::Out("ws_power_levels: %s", g_levelsHeld == 1 ? "held" : "the game's");
        modlab::Value("ws_power_levelsheld", g_levelsHeld == 1 ? 1.f : 0.f);
        return 1;
    }
#endif
    if (c == "ws_power_state" && t.size() >= 2)  // ws_power_state REF
    {
        void* r = ref(1);
        UInt32 id = r ? FormID(r) : 0;
        const Info* in = InfoOf(r);
        int wires = 0;
        for (const Wire& w : g_wires)
            wires += w.a == id || w.b == id;
        auto g = g_grid.count(id) ? g_grid[id] : std::make_pair(0.f, 0.f);
        UInt32 lid = g_lights.count(id) ? g_lights[id] : 0;
        void* lr = lid ? LookupForm(lid) : nullptr;
        bool lit = lr && !build::IsGone(lr) && Get3D(lr);
        float lp[3] = {}, d = -1.f;
        if (lr)
            LightPoint(r, lp), d = Dist(lp, RefPos(lr));
        const int unc = r && IsActorRef(r) ? (int)settlers::ScriptFn(0x005d0900, r) : -1;  // GetUnconscious
        const int dead = r && IsActorRef(r) ? (settlers::ScriptFn(0x005c6a50, r) != 0 ? 1 : 0) : -1;           // GetDead
        modlab::Out("ws_power_state %08X: table %d made %g needed %g reach %g conn %d light %d; grid %g/%g powered %d; %d wires; light ref %08X lit %d (%.1f from its point); unconscious %d; switch %d off %d; dead %d",
                    id, in ? 1 : 0, in ? in->made : 0.f, in ? in->needed : 0.f, in ? in->reach : 0.f, in && in->conn,
                    in && in->light, g.first, g.second, g_powered.count(id) && g_powered[id] ? 1 : 0, wires, lid, lit ? 1 : 0, d,
                    unc, in && in->sw, g_off.count(id) ? 1 : 0, dead);
        modlab::Value("ws_power_unconscious", (float)unc);
        modlab::Value("ws_power_off", g_off.count(id) ? 1.f : 0.f);
        modlab::Value("ws_power_table", in ? 1.f : 0.f);
        modlab::Value("ws_power_powered", g_powered.count(id) && g_powered[id] ? 1.f : 0.f);
        modlab::Value("ws_power_made", g.first);
        modlab::Value("ws_power_needed", g.second);
        modlab::Value("ws_power_wires", (float)wires);
        modlab::Value("ws_power_light", (float)lid);
        modlab::Value("ws_power_lit", lit ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_power_list")
    {
        int drawnOk = 0;
        float worst = 0.f;
        for (const Wire& w : g_wires)
        {
            void* r = LookupForm(w.ref);
            float s[3], e[3], up = 0.f;
            if (r && DrawnEnds(r, s, e, &up))
            {
                float gap = std::max(Dist(s, w.pa), Dist(e, w.pb));
                worst = std::max(worst, gap);
                drawnOk += gap < 1.f && up > 0.5f;
                modlab::Out("ws_power_list: wire %08X %08X-%08X drawn ends off by %.1f / %.1f, up %.2f (scale %.3f; rot %.1f %.1f %.1f; "
                            "a %.1f %.1f %.1f b %.1f %.1f %.1f drawn b %.1f %.1f %.1f)", w.ref, w.a, w.b,
                            Dist(s, w.pa), Dist(e, w.pb), up, RefScale(r), RefRot(r)[0] * 57.29578f, RefRot(r)[1] * 57.29578f,
                            RefRot(r)[2] * 57.29578f, w.pa[0], w.pa[1], w.pa[2], w.pb[0], w.pb[1], w.pb[2], e[0], e[1], e[2]);
            }
            else
                modlab::Out("ws_power_list: wire %08X %08X-%08X (no 3D)", w.ref, w.a, w.b);
        }
        modlab::Out("ws_power_list: %u wires (%d drawn end to end), %u lights; adopted %d, orphans removed %d",
                    (unsigned)g_wires.size(), drawnOk, (unsigned)g_lights.size(), g_adopted, g_orphans);
        modlab::Value("ws_power_nwires", (float)g_wires.size());
        modlab::Value("ws_power_drawnok", (float)drawnOk);
        modlab::Value("ws_power_worstgap", worst);
        modlab::Value("ws_power_nlights", (float)g_lights.size());
        return 1;
    }
    if (c == "ws_power_through")  // every wire that is up, with both ends drawn: what it passes through (WireThrough)
    {
        int seen = 0, bad = 0;
        for (const Wire& w : g_wires)
        {
            void *ra = LookupForm(w.a), *rb = LookupForm(w.b);
            if (!ra || !rb || !Get3D(ra) || !Get3D(rb))
                continue;
            ++seen;
            const std::string what = WireThrough(ra, rb, w.pa, w.pb);
            if (!what.empty())
                ++bad, modlab::Out("ws_power_through: %08X-%08X (%.0f long): %s", w.a, w.b, Dist(w.pa, w.pb), what.c_str());
        }
        modlab::Out("ws_power_through: %d of %d wires pass through something", bad, seen);
        modlab::Value("ws_power_through", (float)bad);
        modlab::Value("ws_power_throughseen", (float)seen);
        return 1;
    }
    if (c == "ws_power_switch" && t.size() >= 2)  // ws_power_switch REF [1 on | 0 off]: else flips it
    {
        void* r = ref(1);
        bool on = t.size() >= 3 ? t[2] == "1" : (r && g_off.count(FormID(r)) != 0);
        bool ok = SetSwitch(r, on);
        Pass();
        modlab::Out("ws_power_switch: %s %s", ok ? "switched" : "not a switch", on ? "on" : "off");
        modlab::Value("ws_power_ok", ok ? 1.f : 0.f);
        return 1;
    }
    if (c == "ws_power_snaptx" && t.size() >= 3)  // ws_power_snaptx REF 1|0: take REF to transmit power when snapped
    {
        if (void* r = ref(1))
        {
            if (t[2] == "1")
                g_snapForce[FormID(r)] = true;
            else
                g_snapForce.erase(FormID(r));
        }
        Pass();
        g_ask = true;
        modlab::Out("ws_power_snaptx: %u pieces", (unsigned)g_snapForce.size());
        return 1;
    }
    if (c == "ws_power_xp")  // building XP (ws_build.inc RewardBuildXP); ws_power_xp BASE: what BASE gives
    {
        int of = t.size() >= 2 ? build::XpOf(modlab::Hex(t[1])) : -1;
        modlab::Out("ws_power_xp: given %d, last %d, base %d", build::g_xpGiven, build::g_xpLast, of);
        modlab::Value("ws_power_xpgiven", (float)build::g_xpGiven);
        modlab::Value("ws_power_xplast", (float)build::g_xpLast);
        modlab::Value("ws_power_xpof", (float)of);
        return 1;
    }
    if (c == "ws_power_warn_last")
    {
        modlab::Out("ws_power_warn_last: '%s'", g_warnMsg.c_str());
        return 1;
    }
    if (c == "ws_power_switch_target")  // the switch under the crosshair outside build mode (E flips it)
    {
        modlab::Out("ws_power_switch_target: %08X, flips %d", g_switchTarget, g_flips);
        modlab::Value("ws_power_switchtarget", (float)g_switchTarget);
        modlab::Value("ws_power_flips", (float)g_flips);
        return 1;
    }
    if (c == "ws_power_clear")  // every wire and light gone (tests)
    {
        for (const Wire& w : g_wires)
            Remove(w.ref);
        for (auto& kv : g_lights)
            Remove(kv.second);
        for (auto& kv : g_offMarker)
            RemoveMarker(kv.second);
        g_wires.clear();
        g_lights.clear();
        g_off.clear();
        g_offMarker.clear();
        g_snapForce.clear();
        g_pending = 0;
        g_ask = true;  // (a wire strung and cleared between two looks: the same number, another verb's pass in between)
        modlab::Out("ws_power_clear: done");
        return 1;
    }
    return 0;
}

bool Value(void* a, const std::string& prop, float& v)
{
    (void)a, (void)prop, (void)v;
    return false;
}
#endif
}  // namespace power
