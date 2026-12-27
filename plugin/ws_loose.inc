// ws_loose.inc: a loose thing (a gun, a bottle, a toy) in build mode: moved, stored in the workbench, scrapped (24 Dec,
// the code review's row 4). Included after ws_racks.inc, inside nvworkshop.cpp's anonymous namespace.
//
// Fallout 4: the crosshair takes anything a container can hold (FindWorkshopEditItem::IsValid 0x140244ce0, IsInventoryItem
// 0x1401f2e80); it may be stored (CanStoreRef 0x140213720) and, when it holds components, scrapped (WorkshopCanScrapRef
// 0x1401f4a60: armour, misc items, weapons). A dead body is none of these: it can't be moved or scrapped, nor here.
//
// - G picks it up and sets it down with New Vegas's own grab: PlayerCharacter's 0x0095f930 starts it, its update carries
//   it (0x0095f6c0, while 0x011e0d5c is set) and 0x00961280 lets go, as the grab key does. The game keeps where it lies in
//   its saves, as it does for anything the player carried. APPROX(loose-grab): it hangs in front of the player and falls
//   when let go; F4 sets it on what the crosshair is on.
// - Z: the player's own pick up (its condition and mods with it), and from the bag into this settlement's workbench.
// - X: broken down by the junk table (ws_stock.inc Holds), after the box. APPROX(loose-guns): New Vegas has no such table
//   for weapons and armour, so those can only be stored.
// - Never a quest item, nor what isn't the player's to take (0x005785e0, what turns the game's own prompt to "Steal").
// - The grab key is Z too: it is taken from the game while a loose thing is under the crosshair.
namespace loose
{
UInt32 g_target = 0, g_held = 0;
bool g_down[3] = {}, g_keyTaken = false;
int g_moved = 0, g_stored = 0, g_scrapped = 0, g_refused = 0;  // tests

UInt32 Target() { return g_target; }
bool Holdable(int type)  // what lies about and can be carried: ContainerCanHoldForm without the ones never loose
{
    return type == 0x18 || type == 0x19 || type == 0x1A || type == 0x1D || type == 0x1F || type == 0x28 || type == 0x29 ||
           type == 0x2F || type == 0x67;  // ARMO BOOK CLOT INGR MISC WEAP AMMO ALCH IMOD
}
bool Ok(void* r)
{
    void* b = r && FormType(r) == kFormType_Reference ? BaseForm(r) : nullptr;
    return b && Holdable(FormType(b)) && !(build::FormFlags(b) & stock::kQuestItem) && !build::IsGone(r) && Get3D(r) &&
           settle::At(RefPos(r)) == menu::OpenSite();
}
bool Mine(void* r) { return ((bool(__thiscall*)(void*, void*, bool))0x005785e0)(r, Player(), true); }
std::string Name(void* r)
{
    const char* n = ((const char*(__thiscall*)(void*))0x0055d520)(r);
    return n && *n ? n : "it";
}
void* Aimed()
{
    void* p = Player();
    const float *rot = RefRot(p), cp = cosf(rot[0]), far_ = 300.f;
    float eye[3], hit[3];
    EyePos(p, eye);
    const float to[3] = {eye[0] + sinf(rot[2]) * cp * far_, eye[1] + cosf(rot[2]) * cp * far_, eye[2] - sinf(rot[0]) * far_};
    void* col = nullptr;
    if (!Raycast(p, eye, to, hit, nullptr, &col))
        return nullptr;
    void* r = clutter::RefFromCollidable(col);
    return r && LookupForm(FormID(r)) == r && Ok(r) ? r : nullptr;
}

void* Grabbed() { return *(void**)((char*)Player() + 0x638); }
void LetGo()
{
    if (void* r = Grabbed())
    {
        Log("loose: %08X set down", FormID(r));
        ((void(__thiscall*)(void*))0x00961280)(Player());
        *(UInt8*)0x011e0d5c = 0;
    }
    g_held = 0;
}
DWORD g_lostAt = 0;  // when the game let go of one by itself
// (and for a second after that: the G that was to set it down took up the floor behind it, 24 Dec)
bool Holding() { return g_held || (g_lostAt && GetTickCount() - g_lostAt < 1000); }
void PickUp(void* r)
{
    ((void(__thiscall*)(void*, void*, int, float))0x0095f930)(Player(), r, 1, *(float*)0x01013974);
    if (Grabbed() != r)
        return clutter::HudMessage("It can't be moved.", false, 2.f);
    *(UInt8*)0x011e0d5c = 1;
    ((void(__thiscall*)(void*, UInt32))(*(void***)r)[0x48 / 4])(r, 4);  // MarkChanged(havok moved), as the grab key
    g_held = FormID(r), ++g_moved;
    Log("loose: %08X in hand", g_held);
}

// the stacks of an item the player has that carry data of their own (condition, mods)
std::set<void*> Stacks(UInt32 item)
{
    std::set<void*> v;
    struct Node
    {
        void* it;
        Node* next;
    };
    char* x = (char*)((void*(__thiscall*)(void*, UInt8))0x00410220)(trade::ExtraList(Player()), 0x15);
    char* changes = x ? *(char**)(x + 0x0C) : nullptr;
    for (Node* n = changes ? *(Node**)changes : nullptr; n; n = n->next)
    {
        char* e = (char*)n->it;
        void* f = e ? *(void**)(e + 8) : nullptr;
        if (f && FormID(f) == item)
            for (Node* s = *(Node**)e; s; s = s->next)
                if (s->it)
                    v.insert(s->it);
    }
    return v;
}
bool Store(void* r)
{
    if (!Ok(r) || !Mine(r))
        return false;
    LetGo();
    void *b = BaseForm(r), *bench = build::BenchRef(menu::OpenSite(), true);
    const UInt32 item = FormID(b);
    const std::string name = Name(r);
    const int had = build::ItemCount(Player(), item);
    const std::set<void*> was = Stacks(item);
    if (bench)
        ((bool(__thiscall*)(void*, void*, char, void*, int))0x00573170)(r, Player(), 0, nullptr, 1);
    const int n = build::ItemCount(Player(), item) - had;
    if (n <= 0)
    {
        clutter::HudMessage("It can't be stored.", false, 2.f);
        return false;
    }
    void* own = nullptr;
    for (void* s : Stacks(item))
        if (!was.count(s))
            own = s;
    // TESObjectREFR::RemoveItem (vtable 0x17C), as the container menu moves a thing (0x0075d6b0)
    typedef void*(__thiscall* RemoveFn)(void*, void*, void*, int, bool, bool, void*, void*, void*, bool, bool);
    ((RemoveFn)(*(void***)Player())[0x17C / 4])(Player(), b, own, n, false, false, bench, nullptr, nullptr, true, false);
    stock::Changed(), ++g_stored;
    clutter::HudMessage((name + " stored in the workbench.").c_str(), false, 2.f);
    Log("loose: %08X x %d stored, %s", item, n, own ? "with its own data" : "plain");
    return true;
}
std::string YieldText(void* r)
{
    const auto* h = stock::Holds(FormID(BaseForm(r)));
    std::string s;
    for (const auto& c : h ? *h : stock::sm::Items())
        s += "\n" + build::ItemName(c.first) + " (" + std::to_string(c.second) + ")";
    return s;
}
bool Scrap(void* r)
{
    const auto* h = Ok(r) && Mine(r) ? stock::Holds(FormID(BaseForm(r))) : nullptr;
    void* bench = h ? build::BenchRef(menu::OpenSite(), true) : nullptr;
    if (!bench)
        return false;
    LetGo();
    int n = 1;
    if (char* x = (char*)((void*(__thiscall*)(void*, UInt8))0x00410220)(trade::ExtraList(r), 0x24))  // ExtraCount
        n = std::max<int>(1, *(short*)(x + 0x0C));
    for (const auto& c : *h)
        RunCmd(bench, "AddItem %08X %d 1", c.first, c.second * n);
    Log("loose: %08X (%s) scrapped", FormID(r), Name(r).c_str());
    clutter::HudMessage((Name(r) + " scrapped.").c_str(), false, 2.f);
    clutter::WakeAbove(r);
    const bool ours = FormID(r) >= 0xFF000000u;
    build::ForgetInPackages(r);
    RunCmd(r, "Disable");
    if (ours)
        RunCmd(r, "MarkForDelete");
    stock::Changed(), ++g_scrapped;
    return true;
}

// the bar's name and keys over one ("" when there is none)
std::string Title()
{
    void* r = g_held ? LookupForm(g_held) : g_target ? LookupForm(g_target) : nullptr;
    return r ? Name(r) : "";
}
std::string Hint()
{
    if (g_held)
        return "G) SET DOWN   TAB) LEAVE";
    void* r = g_target ? LookupForm(g_target) : nullptr;
    if (!r)
        return "";
    const bool mine = Mine(r);
    return std::string(mine ? "" : "~") + "G) MOVE   " + (mine ? "" : "~") + "Z) STORE   " +
           (mine && (stock::Holds(FormID(BaseForm(r))) || clutter::Scrappable(FormID(r))) ? "" : "~") + "X) SCRAP   TAB) LEAVE";
}

void Tick()
{
    const DWORD now = GetTickCount();
    static const int keys[3] = {'G', 'Z', 'X'};
    bool press[3];
    for (int i = 0; i < 3; ++i)
    {
        const bool d = RawKeyDown(keys[i]);
        press[i] = d && !g_down[i], g_down[i] = d;
    }
    if (g_held && (!Grabbed() || FormID(Grabbed()) != g_held))  // the game let go of it (a hard turn, something in the way)
    {
        Log("loose: %08X slipped out of the hand", g_held);
        g_held = 0, g_lostAt = now;
        if (!Grabbed())
            *(UInt8*)0x011e0d5c = 0;  // left on, the next thing taken with the game's own key stays in the hand (0x0095f6c0)
    }
    const bool on = build::g_mode && !g_hold.active && build::g_b.kind == build::kNone && !page::MenuMode() &&
                    !menu::ConfirmBusy() && !menu::KeysElsewhere();
    if (!build::g_mode && g_held)
        LetGo();
    static DWORD last = 0;
    if (!on || build::g_targetID || g_held)
        g_target = 0;
    else if (now - last >= 100)
    {
        last = now;
        void* r = Aimed();
        g_target = r ? FormID(r) : 0;
    }
    const bool take = g_target != 0;
    if (take != g_keyTaken && !g_down[1])
        g_keyTaken = take, RunCmd(nullptr, take ? "DisableKey %d" : "EnableKey %d", InputIndex('Z'));  // the key RawKeyDown reads, on any layout
    if (!on)
        return;
    if (g_held)
    {
        if (press[0])
            LetGo();
        return;
    }
    void* r = g_target ? LookupForm(g_target) : nullptr;
    if (!r || !(press[0] || press[1] || press[2]) || !Ok(r) || Holding())
        return;
    if (!Mine(r))
    {
        ++g_refused;
        clutter::HudMessage((Name(r) + " isn't yours.").c_str(), false, 2.f);
    }
    else if (press[0])
        PickUp(r);
    else if (press[1])
        Store(r);
    else if (clutter::Scrappable(FormID(r)))
        return;  // the settlement's own junk: ws_clutter.inc has taken the key
    else if (!stock::Holds(FormID(BaseForm(r))))
        clutter::HudMessage((Name(r) + " has nothing to scrap.").c_str(), false, 2.f);
    else if (!menu::ConfirmAsk(4, r))
        Scrap(r);
}
void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu)
        g_target = g_held = 0, g_lostAt = 0;
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t)
{
    if (t[0] != "ws_loose")
        return 0;
    if (t.size() >= 2 && t[1] == "drop")  // ws_loose drop: the game's own letting go of what is in the hand
        ((void(__thiscall*)(void*))0x00961280)(Player());
    else if (t.size() >= 2)  // ws_loose why: what the look meets and what each condition says of it
    {
        void* p = Player();
        const float *rot = RefRot(p), cp = cosf(rot[0]);
        float eye[3], hit[3] = {};
        EyePos(p, eye);
        const float to[3] = {eye[0] + sinf(rot[2]) * cp * 300.f, eye[1] + cosf(rot[2]) * cp * 300.f, eye[2] - sinf(rot[0]) * 300.f};
        void* col = nullptr;
        const bool met = Raycast(p, eye, to, hit, nullptr, &col);
        void* r = met ? clutter::RefFromCollidable(col) : nullptr;
        void* b = r && LookupForm(FormID(r)) == r ? BaseForm(r) : nullptr;
        modlab::Out("ws_loose why: met %d at %.0f %.0f %.0f ref %08X type %02X base %08X type %02X gone %d 3d %d site %d open %d; mode %d hold %d kind %d menu %d "
                    "confirm %d keys %d piece %08X", met, hit[0], hit[1], hit[2], r ? FormID(r) : 0, b ? FormType(r) : 0, b ? FormID(b) : 0,
                    b ? FormType(b) : 0, b ? build::IsGone(r) : -1, b ? Get3D(r) != nullptr : -1, b ? settle::At(RefPos(r)) : -2, menu::OpenSite(),
                    build::g_mode, g_hold.active, (int)build::g_b.kind, page::MenuMode(), menu::ConfirmBusy(), menu::KeysElsewhere(), build::g_targetID);
    }
    modlab::Out("ws_loose: target %08X held %08X '%s' moved %d stored %d scrapped %d refused %d", g_target, g_held,
                Title().c_str(), g_moved, g_stored, g_scrapped, g_refused);
    return 1;
}
#endif
}  // namespace loose
