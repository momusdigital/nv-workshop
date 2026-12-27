// ws_menuinfo.inc: the bar's texts: the stat bar's values, what a piece makes or uses, the held piece's HUD line.
// Included into nvworkshop.cpp's anonymous namespace after ws_settlers.inc and ws_power.inc, so it reads their tables
// and totals; ws_menu.inc calls it through the declarations above its code.
namespace menuinfo
{
std::string Num(float v)
{
    char b[32];
    if (fabsf(v - roundf(v)) < 0.05f)
        snprintf(b, sizeof b, "%.0f", v);
    else
        snprintf(b, sizeof b, "%.1f", v);
    return b;
}

struct Sum
{
    float food = 0, foodIdle = 0, water = 0, waterPower = 0, safety = 0, safetyIdle = 0, beds = 0, shelteredBeds = 0,
          happyBonus = 0;
    float made = 0, needed = 0;  // power: what the generators make, what powered pieces use (placed pieces)
    int pop = 0, unpowered = 0;
};

Sum Collect()
{
    Sum s;
    settlers::Recalculate();
    const settlers::Totals& t = settlers::g_tot;
    s.food = t.food, s.foodIdle = t.foodIdle, s.water = t.water, s.waterPower = t.waterPower, s.safety = t.safety;
    s.safetyIdle = t.safetyIdle, s.beds = t.beds, s.shelteredBeds = t.shelteredBeds, s.happyBonus = t.happy, s.pop = t.pop;
    power::LoadTable();
    build::ForEachPlaced([&](void* f) {
        const power::Info* in = power::InfoOf(f);
        if (!in)
            return;
        s.made += in->made;
        s.needed += in->needed;
        UInt32 id = FormID(f);
        if (in->needed > 0 && !(power::g_powered.count(id) && power::g_powered[id]))
            ++s.unpowered;
    });
    return s;
}

// The stat bar (menu::F4Place), F4's workshop bar: the settlement's people, food, water, power, defense, beds and
// happiness, and its size. A shortage gets "!" (F4's red marker, by its rules: ws_hud_map.h, as settlers::Header's
// "Needs" line), happiness its arrow while the whole numbers of today's and the target differ (F4's), size the share
// of the settlement's budget (build::SizeOf: F4's draws and triangles, the larger).
const char* const kStatNames[8] = {"PEOPLE", "FOOD", "WATER", "POWER", "DEFENSE", "BEDS", "HAPPINESS", "SIZE"};
StatLine Stats()
{
    Sum s = Collect();  // (settlers::Recalculate too)
    const settlers::Totals& t = settlers::g_tot;
    int storedFood = 0, storedWater = 0;
    settlers::PortStores(storedFood, storedWater);
    StatLine r;
    auto mark = [](const std::string& v, bool short_) { return short_ ? v + "!" : v; };
    r.value[0] = std::to_string(s.pop);
    r.value[1] = mark(Num(s.food), nvws::hud::ShortFood(t.pop, t.food, storedFood));
    r.value[2] = mark(Num(s.water), nvws::hud::ShortWater(t.pop, t.water, storedWater));
    r.value[3] = mark(Num(t.powerMade), nvws::hud::ShortPower(power::g_gridSums, settlers::g_site));
    r.value[4] = mark(Num(s.safety), nvws::hud::ShortDefense(t.pop, t.safety));
    r.value[5] = mark(Num(s.beds), nvws::hud::ShortBeds(t.pop, t.beds));
    r.value[6] = t.pop > 0 ? Num(floorf(settlers::g_happy)) : std::string("-");
    r.trend = t.pop > 0 ? nvws::hud::Trend(settlers::g_happy, t.target) : 0;
    r.size = build::SizeOf(menu::CurrentSettlement()).Frac();
    return r;
}

// The selected piece's line and its header: its power if it has any, else its settlement ratings.
const power::Info* PowerOf(UInt32 pieceBase)
{
    if (!pieceBase)
        return nullptr;
    power::LoadTable();
    auto it = power::g_info.find(pieceBase & 0xFFFFFFu);
    return it == power::g_info.end() ? nullptr : &it->second;
}
const settlers::Rating* RatingOf(UInt32 pieceBase)
{
    if (!pieceBase)
        return nullptr;
    settlers::LoadRatings();
    auto it = settlers::g_rate.find(pieceBase & 0xFFFFFFu);
    return it == settlers::g_rate.end() ? nullptr : &it->second;
}

std::string PieceHeader(UInt32 pieceBase)
{
    if (PowerOf(pieceBase))
        return "Power";
    if (RatingOf(pieceBase))
        return "Settlement";
    return "";
}

std::string PieceLine(UInt32 pieceBase)
{
    std::string s;
    if (const power::Info* in = PowerOf(pieceBase))
    {
        if (in->made > 0)
            s = "Makes " + Num(in->made);
        else if (in->needed > 0)
            s = "Uses " + Num(in->needed);
        else if (in->reach > 0)
            s = "Carries power, reach " + Num(in->reach);
        else
            s = "No power";
        return s;  // (stats only, as F4's box: the wire key is on the key bar, T) CONNECT OUTPUT and the rest)
    }
    if (const settlers::Rating* r = RatingOf(pieceBase))
    {
        auto add = [&](const char* name, float v) {
            if (v != 0)
                s += (s.empty() ? "" : "  ") + std::string(name) + " " + Num(v);
        };
        add("Food", r->food);
        add("Water", r->water);
        add("Defense", r->safety);
        add("Beds", r->beds);
        add("Happiness", r->happy);
        if (r->work)
            s += s.empty() ? "Needs a settler" : ", needs a settler";
        return s;
    }
    return "";
}

// Free build mode's keys (menu::WorldTick, every frame), as one of the HUD's corner messages the way clutter shows its
// R prompt (clutter::HudMessage): kept up while nothing else wants the corner. Clutter's prompt is written over it when
// the crosshair finds clutter and taken down when it leaves; build's and power's reports queue behind it as usual. The
// line comes back once the corner is empty.
std::string g_freeHud;  // the line on screen, "" for none
int g_freeHudShows = 0; // tests
std::string g_freeWant;  // the line free build mode means now (tests: ws_menu_hud), drawn only with g_freeHudDraw
int g_freeHudDraw = 0;   // ws_menu_freehud 1: drawn in the HUD's corner again. F4 shows nothing there in workshop mode
                         // (its button bar lists the keys: ws_menu.inc's FreeHint), so 0 since 12 Dec
std::string HudText()
{
    char* head = clutter::HudHead();
    return head ? std::string(head, strnlen(head, 0x103)) : std::string();
}
// what the corner says now, or free build mode's line when it shows nothing (the line it would draw)
std::string HudOrLine()
{
    std::string h = HudText();
    return h.empty() ? g_freeWant : h;
}
void FreeHud(const std::string& line)
{
    g_freeWant = line;
    char* hud = clutter::HudMenu();
    if (!hud)
        return;
    char* head = clutter::HudHead();
    bool ours = head && !g_freeHud.empty() && !strncmp(head, g_freeHud.c_str(), 0x103);
    if (!g_freeHudDraw)
    {
        if (ours)
            *(UInt32*)(hud + 0x194) = 1;  // one drawn before: down next frame
        g_freeHud.clear();
        return;
    }
    if (line.empty())
    {
        if (ours)
            *(UInt32*)(hud + 0x194) = 1;  // long past: the HUD takes it down next frame
        g_freeHud.clear();
        return;
    }
    if (ours && line == g_freeHud)
        *(UInt32*)(hud + 0x194) = 0;  // up again from this frame: it stays
    else if (ours)
    {
        // our line showing, another wanted (a piece picked up, placed, a wire started): rewritten in place, as clutter
        // does for its own prompt. A new message (clutter::HudMessage) went to the queue's front and the old line came
        // back after it, kept up by nobody and in the way (menu_world_test's wiring line, 10 Dec)
        void* tile = *(void**)(hud + 0x28 + 26 * 4);
        if (tile)
        {
            strncpy(head, line.c_str(), 0x103);
            head[0x103] = 0;
            ((void(__thiscall*)(void*, int, const char*, bool))0x00a01350)(tile, 0xFC4, head, true);  // Tile::SetString
            *(UInt32*)(hud + 0x194) = 0;
            g_freeHud = line;
            g_freeHudShows++;
        }
    }
    else if (!head)
    {
        clutter::HudMessage(line.c_str(), true, 2.f);
        g_freeHud = line;
        g_freeHudShows++;
    }
}

// The held piece's name for the HUD line: the recipe it came from (the menu's last pick or Return), else the first menu
// entry that makes it, else "the piece".
std::string HeldName(UInt32 baseID)
{
    const UInt32 low = baseID & 0xFFFFFFu;
    auto makes = [&](const menu::Entry& e) {
        for (UInt32 p : e.pieces)
            if ((p & 0xFFFFFFu) == low)
                return true;
        return false;
    };
    if (menu::g.lastEntry >= 0 && menu::g.lastEntry < (int)menu::g_entries.size() &&
        makes(menu::g_entries[menu::g.lastEntry]))
        return menu::g_entries[menu::g.lastEntry].label;
    for (const menu::Entry& e : menu::g_entries)
        if (makes(e) && !e.label.empty())
            return e.label;
    return "the piece";
}

// Free build mode's HUD line while a piece is held (place, rotate, put back) or a wire is started (power's T); "" in
// plain free mode, where menu::FreeHudLine's keys show. menu::WorldTick sends it to FreeHud every frame, so the line
// changes the moment a piece is picked up, placed or put back. Build's own messages ("Can't place it: ...") take the
// corner over while they show, as before.
std::string HoldHudLine()
{
    if (build::g_b.kind != build::kNone)
    {
        const bool moving = build::g_b.kind == build::kMove;
        // on the walking bar its own hint lists the keys, and a longer line ran four deep over the bar's categories
        // (the HUD message wraps at about 22 characters, three lines fit above the bar)
        if (menu::g_walk.up)
            return g_hold.adjust ? std::string("Adjusting: mouse moves, C + mouse lifts, Q recenters")
                                 : std::string(moving ? "Moving " : "Placing ") + HeldName(build::g_b.baseID);
        // F4's adjust mode (E held, g_hold.adjust): the mouse moves the piece
        if (g_hold.adjust)
            return std::string("Adjusting ") + HeldName(build::g_b.baseID) +
                   ": mouse push, pull and pan, C + mouse up and down, Q recenter, let go of E to finish";
        // a new piece placed leaves another in hand (build's HoldAnother, as F4): the line says so
        return std::string(moving ? "Moving " : "Placing ") + HeldName(build::g_b.baseID) +
               (moving ? ": E place, hold E adjust, Q/C rotate, Tab put back"
                       : ": E place (another stays in hand), hold E adjust, Q/C rotate, Tab put back");
    }
    if (g_hold.active)
        return "Holding a piece: E place, Q/C rotate, Tab put back";
    if (power::g_pending)
        return "Wiring: T at another connection, T at nothing to cancel, Tab exit";
    return "";
}
}  // namespace menuinfo

namespace build
{
// the piece build holds (the live preview's hold is taken once build has adopted the core's capture: ws_menu.inc)
UInt32 HeldRef() { return g_b.kind != kNone ? g_b.refID : 0; }
int HeldKind() { return g_b.kind == kMove ? 2 : g_b.kind == kNew ? 1 : 0; }
UInt32 TargetRef() { return g_b.kind == kNone ? g_targetID : 0; }
bool HeldCanPlace() { return g_b.kind != kNone && g_b.valid && g_b.affordable; }
}  // namespace build

namespace menuinfo
{
// the key bar's REPAIR (F4's a6 ItemNeedsRepair, a16 can't afford it): ws_daily's damage list and its quote
int RepairState(void* ref)
{
    if (!ref || !wsdaily::g_damage.count(FormID(ref)))
        return 0;
    wsdaily::RepairQuote q = wsdaily::Quote(ref, settlers::SiteOfRef(ref));
    return q.ok ? 1 : 2;
}
// the key bar's wire hint (F4's a11 a power item, a23 its label: CONNECT INPUT, CONNECT OUTPUT, ATTACH WIRE)
int WireKind(void* ref)
{
    const power::Info* in = ref ? power::InfoOf(ref) : nullptr;
    if (!in || !in->conn)
        return 0;
    return in->made > 0 ? 2 : in->needed > 0 ? 1 : 3;
}
}  // namespace menuinfo
