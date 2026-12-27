// ws_wirehand.inc: a wire while it is strung, and one that hangs already under the crosshair (25 Dec). Fallout 4 shows the
// wire from the first press on: it hangs from the first end to where the player looks (Workshop::Update 0x1401ef4e0), in the
// "can't" colour when it is too long, is there already or goes through something (IsSplineValid 0x1401fbf00), and every power
// connection it could reach is lit (HighlightPowerConnections 0x140208b30). The wire here is drawn with the outlines' own
// bars (ghost_esp.py's bar.nif), so no ref is made and a save holds nothing of it.
// A wire that hangs can be aimed at in Fallout 4 ("Wire: A to B", UpdateDisplayName 0x140bf28f0) and scrapped: X here, too.
// OURS(wire-aim): it can't be picked up by its far end and strung again: X, then T on the two pieces.
namespace wirehand
{
const int kParts = 14;            // straight parts of the drawn curve
const float kWide = 1.8f;         // the drawn wire's width
const float kAimNear = 4.f;       // the look passes a hanging wire this close: it is aimed at (its mesh has no collision)
struct Bars
{
    void* parent = nullptr;       // what the bars hang on: the first piece's own parent node
    std::vector<void*> node;
} g_bars;
std::set<UInt32> g_lit;           // connections lit while a wire is in hand
UInt32 g_aimed = 0;               // the wire ref under the crosshair
float g_from[3], g_end[3];        // tests: where its ends are, and the state shown (0 no wire, 1 it can go there, 2 it can't)
int g_shown = 0;
int g_taken = 0;                  // tests: wires taken off with X

void Clear()
{
    for (void*& n : g_bars.node)
        ghost::Detach(n);
    g_bars.node.clear();
    g_bars.parent = nullptr;
    g_shown = 0;
}
void Unlight()
{
    for (UInt32 id : g_lit)
        if (id != build::g_targetID)  // (the aimed-at piece keeps its own lines)
            build::Outline(LookupForm(id), 0);
    g_lit.clear();
    if (void* t = build::g_mode && build::g_targetID ? LookupForm(build::g_targetID) : nullptr)
        build::Outline(t, 3);  // its look again: it stayed red after a wire refused or taken off
}
// the bars along the wire's curve from a to b (power::WireAlong), hung on the first piece's parent
bool Draw(void* piece, const float a[3], const float b[3], bool ok)
{
    char* root = (char*)Get3D(piece);
    char* parent = root ? *(char**)(root + 0x18) : nullptr;
    if (!parent)
        return false;
    if (g_bars.parent != parent)
        Clear();
    while ((int)g_bars.node.size() < kParts)
    {
        void* n = ghost::Attach(parent, "nvws\\ghost\\bar.nif");
        if (!n)
            return false;
        g_bars.node.push_back(n);
        g_bars.parent = parent;
    }
    const ghost::Xf pw = *(const ghost::Xf*)(parent + 0x68);
    float h[3], d[3], u[3];
    const float D[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    power::WireAxes(D, h, d, u);
    float p[3], q[3];
    power::WireAlong(a, b, 0.f, p);
    for (int i = 0; i < kParts; ++i)
    {
        power::WireAlong(a, b, (float)(i + 1) / kParts, q);
        // the bar is one unit long on its x: that axis is this part of the curve, the other two are the wire's width
        float ax[3][3] = {{q[0] - p[0], q[1] - p[1], q[2] - p[2]}, {}, {}};
        const float len = std::max(0.01f, sqrtf(ax[0][0] * ax[0][0] + ax[0][1] * ax[0][1] + ax[0][2] * ax[0][2]));
        const float e[3] = {ax[0][0] / len, ax[0][1] / len, ax[0][2] / len};
        const float up[3] = {h[1] * e[2] - h[2] * e[1], h[2] * e[0] - h[0] * e[2], h[0] * e[1] - h[1] * e[0]};
        for (int k = 0; k < 3; ++k)
            ax[1][k] = h[k] * kWide, ax[2][k] = up[k] * kWide;
        ghost::Xf w = {};
        w.s = 1.f;
        const float mid[3] = {(p[0] + q[0]) / 2 - pw.t[0], (p[1] + q[1]) / 2 - pw.t[1], (p[2] + q[2]) / 2 - pw.t[2]};
        const float s = pw.s > 0.f ? pw.s : 1.f;
        for (int r = 0; r < 3; ++r)
        {
            w.t[r] = (pw.r[0][r] * mid[0] + pw.r[1][r] * mid[1] + pw.r[2][r] * mid[2]) / s;
            for (int c = 0; c < 3; ++c)
                w.r[r][c] = (pw.r[0][r] * ax[c][0] + pw.r[1][r] * ax[c][1] + pw.r[2][r] * ax[c][2]) / s;
        }
        ghost::Put(g_bars.node[i], w);
        ghost::PaintNode(g_bars.node[i], ok ? 1 : 2);
        memcpy(p, q, sizeof p);
    }
    memcpy(g_from, a, sizeof g_from), memcpy(g_end, b, sizeof g_end);
    g_shown = ok ? 1 : 2;
    return true;
}

// The wire the look passes, before what it met: its ref, or 0
UInt32 Find(const float eye[3], const float to[3])
{
    const float R[3] = {to[0] - eye[0], to[1] - eye[1], to[2] - eye[2]};
    const float rl = sqrtf(R[0] * R[0] + R[1] * R[1] + R[2] * R[2]);
    if (rl < 1.f)
        return 0;
    const float r[3] = {R[0] / rl, R[1] / rl, R[2] / rl};
    UInt32 best = 0;
    float bestT = rl;
    for (const power::Wire& w : power::g_wires)
    {
        void* wr = LookupForm(w.ref);
        if (!wr || build::IsGone(wr) || power::Dist(eye, w.pa) > rl + power::kMaxWire)
            continue;
        for (int i = 0; i <= 4 * kParts; ++i)  // points along the curve, at most some 20 units apart: then between the two nearest
        {
            float p[3], q[3];
            power::WireAlong(w.pa, w.pb, (float)i / (4 * kParts + 1), p);
            power::WireAlong(w.pa, w.pb, (float)(i + 1) / (4 * kParts + 1), q);
            // nearest distance between the look (from the eye along r) and this part p-q
            const float s[3] = {q[0] - p[0], q[1] - p[1], q[2] - p[2]}, o[3] = {p[0] - eye[0], p[1] - eye[1], p[2] - eye[2]};
            const float ss = s[0] * s[0] + s[1] * s[1] + s[2] * s[2], rs = r[0] * s[0] + r[1] * s[1] + r[2] * s[2],
                        ro = r[0] * o[0] + r[1] * o[1] + r[2] * o[2], so = s[0] * o[0] + s[1] * o[1] + s[2] * o[2];
            const float den = ss - rs * rs;
            float f = den > 1e-4f ? (rs * ro - so) / den : 0.f;
            f = std::max(0.f, std::min(1.f, f));
            const float t = ro + f * rs;
            if (t < 0.f || t >= bestT)
                continue;
            float dd = 0.f;
            for (int k = 0; k < 3; ++k)
            {
                const float g = o[k] + s[k] * f - r[k] * t;
                dd += g * g;
            }
            if (dd < kAimNear * kAimNear)
                best = w.ref, bestT = t;
        }
    }
    return best;
}

// build mode's look, ten times a second: true while a hanging wire is what is aimed at (then no piece is)
bool Look(const float eye[3], const float to[3])
{
    const UInt32 now = power::g_pending ? 0 : Find(eye, to);
    if (now == g_aimed)
        return now != 0;
    if (void* was = g_aimed ? LookupForm(g_aimed) : nullptr)
        build::Outline(was, 0);
    g_aimed = now;
    if (now)
    {
        build::Outline(LookupForm(now), 1);
        for (const power::Wire& w : power::g_wires)
            if (w.ref == now)
            {
                void *a = LookupForm(w.a), *b = LookupForm(w.b);
                const std::string an = a ? menu::PieceName(FormID(BaseForm(a))) : "", bn = b ? menu::PieceName(FormID(BaseForm(b))) : "";
                clutter::HudMessage(("X) Take off the wire: " + an + " to " + bn).c_str(), true);
            }
    }
    else
        clutter::HudDropPrompt();
    return now != 0;
}
// X in build mode with a wire aimed at; true: the key was the wire's
bool TakeKey()
{
    if (!g_aimed)
        return false;
    for (const power::Wire& w : power::g_wires)
        if (w.ref == g_aimed)
        {
            const UInt32 a = w.a, b = w.b;
            build::Outline(LookupForm(g_aimed), 0);
            g_aimed = 0;
            clutter::HudDropPrompt();
            if (power::RemoveWire(a, b))
                ++g_taken, build::Cue(build::kCueScrap), build::Msg("Wire removed.");
            return true;
        }
    g_aimed = 0;
    return false;
}

void Frame()
{
    if (g_aimed && (!build::g_mode || build::g_b.kind != build::kNone || g_hold.active))
        Look(g_end, g_end);  // (no look at all: the aimed wire is let go)
    if (g_aimed)
        clutter::HudKeepPrompt();
    void* ra = power::g_pending ? LookupForm(power::g_pending) : nullptr;
    if (!ra || build::IsGone(ra) || !build::g_mode || build::g_b.kind != build::kNone || !Get3D(ra))
    {
        if (!g_bars.node.empty())
            Clear();
        if (!g_lit.empty())
            Unlight();
        return;
    }
    float a[3], b[3];
    power::WirePoint(ra, a);
    // the far end: the wire point of the piece aimed at, else where the look ends (turned with the view every frame, its
    // distance the last look's)
    void* t = build::g_targetID ? LookupForm(build::g_targetID) : nullptr;
    const power::Info* in = t && t != ra ? power::InfoOf(t) : nullptr;
    const bool conn = in && in->conn;
    if (conn)
        power::WirePoint(t, b);
    else
    {
        void* p = Player();
        const float *rot = RefRot(p), reach = power::Dist(build::g_aimEye, build::g_aimTo), cp = cosf(rot[0]);
        float eye[3];
        EyePos(p, eye);
        b[0] = eye[0] + sinf(rot[2]) * cp * reach, b[1] = eye[1] + cosf(rot[2]) * cp * reach, b[2] = eye[2] - sinf(rot[0]) * reach;
    }
    static DWORD at = 0;
    static UInt32 asked = 0;
    static bool can = true;
    const DWORD now = GetTickCount();
    if (now - at >= 200 || asked != (conn ? build::g_targetID : 0))  // (what is in the wire's way takes sixteen rays)
    {
        at = now, asked = conn ? build::g_targetID : 0;
        // (on one it is wired to, T takes the wire off: not refused)
        can = conn ? power::WireIndex(FormID(ra), build::g_targetID) >= 0 || power::WhyNoWire(ra, t).empty() : power::WireThrough(ra, nullptr, a, b).empty();
        std::vector<std::pair<float, UInt32>> inReach;
        build::ForEachPlaced([&](void* f) {
            const power::Info* i = power::InfoOf(f);
            if (!i || !i->conn || build::IsGone(f) || !Get3D(f))
                return;
            float q[3];
            power::WirePoint(f, q);
            if (const float d = power::Dist(a, q); d <= power::kMaxWire)
                inReach.push_back({d, FormID(f)});
        });
        std::sort(inReach.begin(), inReach.end());  // eight new ones a look, the nearest first: each takes two meshes, and a
        std::set<UInt32> want;                // settlement's sixty lamps at once held the frame up
        int fresh = 8;
        for (const auto& n : inReach)
            if (g_lit.count(n.second) || fresh-- > 0)
                want.insert(n.second);
        for (UInt32 id : g_lit)
            if (!want.count(id) && id != build::g_targetID)
                build::Outline(LookupForm(id), 0);
        g_lit.swap(want);
        for (UInt32 id : g_lit)
            if (id != build::g_targetID)
                build::Outline(LookupForm(id), 1);
        if (conn)
            build::Outline(t, can ? 3 : 2);
    }
    Draw(ra, a, b, can && power::Dist(a, b) <= power::kMaxWire);
}

void OnMsg(NVSEMessage* msg)
{
    if (msg->type != kMessage_PreLoadGame && msg->type != kMessage_NewGame && msg->type != kMessage_ExitToMainMenu)
        return;
    Clear();
    g_lit.clear();
    g_aimed = 0;
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t)
{
    if (t[0] != "ws_wirehand")
        return 0;
    modlab::Out("ws_wirehand: shown %d bars %u lit %u aimed %08X taken %d from %.1f %.1f %.1f end %.1f %.1f %.1f", g_shown,
                (unsigned)g_bars.node.size(), (unsigned)g_lit.size(), g_aimed, g_taken, g_from[0], g_from[1], g_from[2], g_end[0], g_end[1], g_end[2]);
    modlab::Value("ws_wirehand_shown", (float)g_shown);
    return 1;
}
#endif
}  // namespace wirehand
