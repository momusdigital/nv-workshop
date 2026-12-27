// ws_levers.inc: a hand switch's lever moves (the review of 25 Dec: "stands still"). Included after ws_devices.inc.
//
// Fallout 4's switches play their sequences TurningOff and TurningOn when used, and hold On or Off between them (the
// graph GenericBehaviors\Workshop: the pylon switch, the lever, the switch box). levers.txt has those sequences, sampled
// from the player's own Fallout 4, and the piece's mesh has each moving part as a shape "lever <node>" (tools/lever_nif.py).
// Here: a switch flipped (power::g_off) moves over its sequence's time; one that comes in with its cell or a save stands
// at once as it is. With no levers.txt, or a mesh from before 25 Dec, nothing moves.
namespace lever
{
struct Way
{
    float seconds = 0;
    std::vector<float> at;  // for each sample: the angle about x, x, y, z
};
struct Part
{
    std::string name;  // the shape's
    Way way[2];        // off, on: how it goes there
};
struct Seen
{
    void* root = nullptr;  // its 3D when it was last set
    bool on = true;
    DWORD from = 0;  // moving since; 0: still
    DWORD came = 0;  // its 3D came in: a save's switches are known a moment later (power's markers), and don't move then
};
std::map<UInt32, std::vector<Part>> g_parts;  // piece (low 24 bits) -> its moving parts
std::map<UInt32, Seen> g_seen;
bool g_loaded = false;
int g_moves = 0;

void Load()
{
    if (g_loaded)
        return;
    g_loaded = true;
    std::vector<std::string> lines;
    if (!menu::ReadLines(g_dir + "Data\\NVWorkshop\\levers.txt", lines))
        return;
    for (const std::string& l : lines)
    {
        std::istringstream in(l);
        std::string piece, node, way;
        float seconds = 0.f, v;
        size_t n = 0;
        if (!(in >> piece >> node >> way >> seconds >> n) || n < 2 || n > 200 || seconds <= 0.f || (way != "off" && way != "on"))
            continue;
        std::vector<float> at;
        while (at.size() < n * 4 && in >> v)
            at.push_back(v);
        if (at.size() != n * 4)
            continue;
        auto& ps = g_parts[strtoul(piece.c_str(), nullptr, 16) & 0xFFFFFFu];
        auto p = std::find_if(ps.begin(), ps.end(), [&](const Part& q) { return q.name == "lever " + node; });
        if (p == ps.end())
            p = ps.insert(ps.end(), Part{"lever " + node, {}});
        p->way[way == "on"].seconds = seconds, p->way[way == "on"].at = at;
    }
    Log("levers: %d switches move", (int)g_parts.size());
}

// puts every moving part where its sequence has it t seconds in; true while one still moves
bool Pose(void* root, const std::vector<Part>& parts, bool on, float t)
{
    bool moving = false;
    WalkNiTree((char*)root, 0, [&](char* o) {
        const char* name = *(const char**)(o + 0x08);
        for (const Part& p : parts)
        {
            const Way& w = p.way[on];
            if (!name || p.name != name || w.at.empty())
                continue;
            const int last = (int)w.at.size() / 4 - 1;
            const float k = std::min(std::max(t / w.seconds, 0.f), 1.f) * last;
            const int i = std::min((int)k, last - 1);
            float v[4];
            for (int j = 0; j < 4; ++j)
                v[j] = w.at[i * 4 + j] + (w.at[i * 4 + 4 + j] - w.at[i * 4 + j]) * (k - i);
            const float c = cosf(v[0]), s = sinf(v[0]), m[9] = {1.f, 0.f, 0.f, 0.f, c, -s, 0.f, s, c};
            memcpy(o + 0x34, m, sizeof m);  // its rotation and its place in the piece
            memcpy(o + 0x58, v + 1, 3 * sizeof(float));
            UInt32 data[3] = {0, 0, 0};  // NiUpdateData
            ((void(__thiscall*)(void*, void*))0x00A59C60)(o, data);
            moving = moving || t < w.seconds;
        }
    });
    return moving;
}

void Tick()
{
    Load();
    if (g_parts.empty())
        return;
    const DWORD now = GetTickCount();
    static DWORD last = 0;
    if (now - last >= 250)
    {
        last = now;
        for (const auto& kv : power::g_powered)
            if (void* r = kv.first && !g_seen.count(kv.first) ? LookupForm(kv.first) : nullptr)
                if (BaseForm(r) && g_parts.count(FormID(BaseForm(r)) & 0xFFFFFFu))
                    g_seen[kv.first] = Seen();
    }
    for (auto it = g_seen.begin(); it != g_seen.end();)
    {
        void* r = LookupForm(it->first);
        void* base = r && !build::IsGone(r) ? BaseForm(r) : nullptr;
        auto parts = base ? g_parts.find(FormID(base) & 0xFFFFFFu) : g_parts.end();
        if (parts == g_parts.end())
        {
            it = g_seen.erase(it);
            continue;
        }
        Seen& s = it->second;
        ++it;
        void* root = Get3D(r);
        const bool on = !power::g_off.count(FormID(r));
        if (!root)
            s.root = nullptr;
        else if (root != s.root)  // it just came in: as it is, at once
            s.root = root, s.on = on, s.from = 0, s.came = now, Pose(root, parts->second, on, 1e6f);
        else if (on != s.on && now - s.came < 2000)
            s.on = on, Pose(root, parts->second, on, 1e6f);
        else if (on != s.on)
            s.on = on, s.from = now ? now : 1, ++g_moves;
        if (root && s.from && !Pose(root, parts->second, s.on, (now - s.from) / 1000.f))
            s.from = 0;
    }
}

void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu)
        g_seen.clear();
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t)
{
    if (t[0] != "ws_lever" || t.size() < 2)  // ws_lever REF: where its moving parts are now
        return 0;
    void* r = LookupForm(strtoul(t[1].c_str(), nullptr, 16));
    int n = 0;
    if (void* root = r ? Get3D(r) : nullptr)
        WalkNiTree((char*)root, 0, [&](char* o) {
            const char* name = *(const char**)(o + 0x08);
            if (!name || strncmp(name, "lever ", 6))
                return;
            const float* m = (const float*)(o + 0x34);
            const float* w = (const float*)(o + 0x68);  // its world rotation, place at +0x8C
            modlab::Out("ws_lever: %s angle %.4f z %.3f world %.4f %.3f", name + 6, atan2f(m[7], m[4]), *(float*)(o + 0x60), atan2f(w[7], w[8]),
                        *(float*)(o + 0x94));
            ++n;
        });
    modlab::Out("ws_lever: %d parts, moves %d", n, g_moves);
    modlab::Value("ws_lever_parts", (float)n);
    return 1;
}
#endif
}  // namespace lever
