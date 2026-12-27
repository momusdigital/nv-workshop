// ws_page.inc: the settlements page over the HUD, used by keyboard (phase 3; included after ws_supply.inc).
//
// F4's Pip-Boy Workshops page lists every workshop with its numbers. Here it is a panel drawn in New Vegas's own HUD
// menu (HUDMainMenu, menu 1004), so the game stays on screen under it:
// - The panel is a tile tree from our own XML, written by the plugin to Data\Menus\nvws\settlements_page.xml (our
//   file, no game data) and loaded into the HUD menu's tile by the engine's Tile::ReadXML (0x00a01b00, thiscall on the
//   parent tile: the call InterfaceManager makes for its own menus). The text goes in with Tile::SetString (0x00a01350,
//   trait 0xFC4 "string"); positions and visibility with Tile::SetFloat (0x00a012d0); trait ids by name through
//   0x00a01860. Every text is read back from its tile (Tile::GetString, 0x00a011f0) for the tests.
// - Two views. The list: one row per owned settlement, trade::Line's numbers (settlers, food, water, beds, defense,
//   happiness, attack), the selected row marked. The details: trade::Details plus the settlement's stores.
// - Keys, read once a frame while the page is open (edges; the core's RawKeyDown: the keyboard through the game's input,
//   before DisableKey): Up and Down move the selection, Page Up
//   and Page Down a page, Home and End the ends, Enter opens the details, Enter again the settlement's stores (its
//   workbench crate, stores::OpenCrate, only while the player is in that settlement, as F4 opens it at the bench; else
//   the details say to go there), Backspace goes back to the list, Esc or F7 closes. F7 opens it anywhere outside menus (as before), and so does the settler's dialog's Settlements button.
//   While it is open those keys are taken from the game with NVSE's DisableKey (Esc would open the pause menu), and
//   given back when it closes, at a load and at a new game.
// - Hidden while any other menu is up (the top of the interface manager's menu stack, as IsMenuActive 0x00702450 reads
//   it), or while the console is up (not on that stack: 0x00703d50): the Pip-Boy, the pause menu, a dialog, the barter
//   menu, the console. It shows again when they close. Keys count only while the game's window is in front.
// - Refreshed twice a second while open, so the numbers follow the game.

namespace page
{
// ---- the engine's tiles
typedef char Tile;
inline Tile* MenuTile(int id)
{
    Tile** tiles = *(Tile***)0x011F350C;  // the menus' tiles, by menu id - 1001 (as the limb mod's Pip-Boy code)
    return tiles ? tiles[id - 1001] : nullptr;
}
inline Tile* ReadXML(Tile* parent, const char* path) { return ((Tile*(__thiscall*)(Tile*, const char*))0x00a01b00)(parent, path); }
inline void SetString(Tile* t, UInt32 trait, const char* s) { ((void(__thiscall*)(Tile*, UInt32, const char*, bool))0x00a01350)(t, trait, s, true); }
inline void SetFloat(Tile* t, UInt32 trait, float f) { ((void(__thiscall*)(Tile*, UInt32, float, bool))0x00a012d0)(t, trait, f, true); }
inline float GetFloat(Tile* t, UInt32 trait) { return ((float(__thiscall*)(Tile*, UInt32))0x00a011b0)(t, trait); }
inline const char* GetString(Tile* t, UInt32 trait) { return ((const char*(__thiscall*)(Tile*, UInt32))0x00a011f0)(t, trait); }
inline UInt32 TraitID(const char* name) { return ((UInt32(__cdecl*)(const char*))0x00a01860)(name); }
inline const char* NameOf(Tile* t) { return t ? *(const char**)(t + 0x20) : nullptr; }  // Tile::name (BSString data)
const UInt32 kString = 0xFC4;

// a child tile by name, depth first (the children list at +0x04: nodes {next, prev, tile})
Tile* Child(Tile* t, const char* name, int depth = 0)
{
    if (!t || depth > 6)
        return nullptr;
    int n = 0;
    for (char** e = *(char***)(t + 0x04); e && n < 600; e = (char**)e[0], ++n)
    {
        Tile* c = (Tile*)e[2];
        const char* cn = NameOf(c);
        if (cn && !strcmp(cn, name))
            return c;
        if (Tile* r = Child(c, name, depth + 1))
            return r;
    }
    return nullptr;
}

// the menu on top of the interface manager's menu stack (InterfaceManager::GetTopEnterStackEntry, 0x00714f00, what
// IsMenuActive 0x00702450 compares): 0 with none, else its menu id
inline int TopMenu()
{
    void* im = *(void**)0x011D8A80;
    return im ? ((int(__thiscall*)(void*))0x00714f00)(im) : 0;
}
// the console is up (0x00703d50, the check InterfaceManager::IsInterfaceMenuActive 0x00717920 makes first): it is not
// on the menu stack
inline bool ConsoleOpen() { return ((bool(__cdecl*)())0x00703d50)(); }
// a menu other than the HUD, or the console, is up
inline bool MenuMode()
{
    int top = TopMenu();
    return (top != 0 && top != 1004) || ConsoleOpen();
}
// the game's window is the one in front: GetAsyncKeyState is global, so a key pressed in another window doesn't count
inline bool GameInFront()
{
    DWORD pid = 0;
    HWND w = GetForegroundWindow();
    return w && GetWindowThreadProcessId(w, &pid) && pid == GetCurrentProcessId();
}

// ---- the panel
const int kRows = 12;
const char* kXmlPath = "Data\\Menus\\nvws\\settlements_page.xml";
const char* kXml = R"XML(<!-- NVWorkshop: the settlements page (written by NVWorkshop.dll, ws_page.inc). The screen is 960 units high; a
     child's x and y are the screen's, so each is its parent's plus an offset. -->
<rect name="NVWSPage">
	<visible> &false; </visible>
	<depth> 40 </depth>
	<width> 1500 </width>
	<height> 600 </height>
	<x> <copy src="screen()" trait="width"/> <sub src="me()" trait="width"/> <div> 2 </div> </x>
	<y> 180 </y>
	<image name="NVWSPage_bg">
		<!-- the texture fades out over its edges: 70 more on every side -->
		<width> <copy src="parent()" trait="width"/> <add> 140 </add> </width>
		<height> <copy src="parent()" trait="height"/> <add> 140 </add> </height>
		<x> <copy src="parent()" trait="x"/> <sub> 70 </sub> </x> <y> <copy src="parent()" trait="y"/> <sub> 70 </sub> </y>
		<depth> 1 </depth>
		<filename> Interface\Shared\Background\solid_black.dds </filename>
		<zoom> &scale; </zoom>
		<systemcolor> &nosystemcolor; </systemcolor>
		<brightness> 128 </brightness>
		<alpha> 235 </alpha>
	</image>
	<text name="NVWSPage_title"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 18 </add> </y> <depth> 2 </depth> <font> 1 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r0"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 80 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r1"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 118 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r2"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 156 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r3"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 194 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r4"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 232 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r5"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 270 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r6"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 308 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r7"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 346 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r8"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 384 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r9"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 422 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r10"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 460 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_r11"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 498 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_details"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 80 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
	<text name="NVWSPage_hint"> <x> <copy src="parent()" trait="x"/> <add> 30 </add> </x> <y> <copy src="parent()" trait="y"/> <add> 556 </add> </y> <depth> 2 </depth> <font> 3 </font> <wrapwidth> 1440 </wrapwidth> <systemcolor> &hudmain; </systemcolor> <string> </string> </text>
</rect>
)XML";

struct Panel
{
    Tile* root = nullptr;
    Tile* title = nullptr;
    Tile* rows[kRows] = {};
    Tile* details = nullptr;
    Tile* hint = nullptr;
};
Panel g_p;
UInt32 g_visible = 0;     // trait ids, looked up once
int g_loads = 0;          // ReadXML calls (tests)
bool g_failed = false;    // the XML didn't load: logged once, F7 falls back to the old message-box page

// the page's state
bool g_open = false;
int g_view = 0;           // 0 the list, 1 a settlement's details
int g_sel = 0;            // the selected settlement, an index into Owned()
int g_detailOf = -1;      // the settlement (settle:: index) the details show
int g_keys = 0;           // keys handled (tests)
std::string g_note;       // the details view's last line after Enter (why the stores didn't open), "" none
int g_storeOpens = 0;     // Enter in the details opened the crate (tests)
DWORD g_refreshAt = 0;
// the list's lines, each with when it was worked out: a line adds up a whole settlement (every piece, the beds' roofs), so
// they are made again one a frame, when 3 s old, not all twelve twice a second
std::map<int, std::pair<DWORD, std::string>> g_lines;
int g_lineCalcs = 0;      // tests
bool g_keysTaken = false;
const int kTakeKeys[] = {1, 14, 28, 199, 200, 201, 207, 208, 209};  // DirectInput codes: Esc, Backspace, Enter, Home,
                                                                    // Up, Page Up, End, Down, Page Down

// a file of ours under Data\Menus\nvws, written when it differs
bool WriteFile(const char* path, const char* text)
{
    CreateDirectoryA("Data\\Menus", nullptr);
    CreateDirectoryA("Data\\Menus\\nvws", nullptr);
    std::string have;
    if (FILE* f = fopen(path, "rb"))
    {
        char b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof b, f)) > 0)
            have.append(b, n);
        fclose(f);
    }
    if (have == text)
        return true;
    FILE* f = fopen(path, "wb");
    if (!f)
    {
        Log("page: can't write %s", path);
        return false;
    }
    fwrite(text, 1, strlen(text), f);
    fclose(f);
    Log("page: wrote %s", path);
    return true;
}
bool WriteXml() { return WriteFile(kXmlPath, kXml); }

// our tiles under the HUD menu's tile, loaded the first time (the HUD menu lives for the whole session)
#ifdef NVWS_TESTBUS
bool g_forceFallback = false;  // ws_page_fallback 1: as if the panel couldn't load
#endif

bool Find()
{
#ifdef NVWS_TESTBUS
    if (g_forceFallback)
        return false;
#endif
    Tile* hud = MenuTile(1004);
    if (!hud)
        return false;
    Tile* root = Child(hud, "NVWSPage");
    if (!root && !g_failed)
    {
        if (!WriteXml())
        {
            g_failed = true;
            return false;
        }
        Tile* r = ReadXML(hud, kXmlPath);
        ++g_loads;
        root = Child(hud, "NVWSPage");
        Log("page: ReadXML %s: returned %p (%s), panel %s", kXmlPath, r, r && NameOf(r) ? NameOf(r) : "-",
            root ? "found" : "NOT found");
        if (!root)
        {
            g_failed = true;
            return false;
        }
    }
    if (!root)
        return false;
    if (root != g_p.root)
    {
        g_p = Panel();
        g_p.root = root;
        g_p.title = Child(root, "NVWSPage_title");
        g_p.details = Child(root, "NVWSPage_details");
        g_p.hint = Child(root, "NVWSPage_hint");
        for (int k = 0; k < kRows; ++k)
        {
            char n[32];
            snprintf(n, sizeof n, "NVWSPage_r%d", k);
            g_p.rows[k] = Child(root, n);
        }
        g_visible = TraitID("visible");
    }
    return true;
}

void Show(bool on)
{
    if (g_p.root && g_visible)
        SetFloat(g_p.root, g_visible, on ? 1.f : 0.f);
}

// the keys go back only once none of them is held: given back while Esc is still down, the game would see a new press
// of it and open the pause menu
bool AnyHeld()
{
    static const int vks[] = {VK_ESCAPE, VK_BACK, VK_RETURN, VK_HOME, VK_UP, VK_PRIOR, VK_END, VK_DOWN, VK_NEXT};
    for (int vk : vks)
        if (::RawKeyDown(vk))
            return true;
    return false;
}

void TakeKeys(bool take)
{
    if (take == g_keysTaken || (!take && AnyHeld()))
        return;
    g_keysTaken = take;
    for (int k : kTakeKeys)
        RunCmd(nullptr, take ? "DisableKey %d" : "EnableKey %d", k);
}

// the stores of a settlement, for the details: up to kStoresShown, so the text stays above the hint line (about 15
// lines fit; the details take 8 or 9 before the stores)
const int kStoresShown = 5;
// a row on one line: font 3 fits about 120 characters in the panel's width, so a longer one is cut with "..."
const size_t kRowChars = 118;
std::string OneLine(std::string t)
{
    if (t.size() > kRowChars)
        t = t.substr(0, kRowChars - 3) + "...";
    return t;
}
std::string StoresOf(int i)
{
    std::string s;
    int n = 0;
    for (const trade::Vendor& v : trade::g_vendors)
    {
        if (trade::SiteOfVendor(v) != i)  // the vendor count's own test (trade::SumsOf)
            continue;
        if (++n > kStoresShown)
            continue;
        char b[160];
        snprintf(b, sizeof b, "\n  %s, level %d", trade::kTypes[v.type].name, v.level + 1);
        s += b;
    }
    if (n > kStoresShown)
        s += "\n  and " + std::to_string(n - kStoresShown) + " more";
    return s.empty() ? s : "\nStores:" + s;
}

const std::string& LineOf(int site, bool again = false)
{
    auto it = g_lines.find(site);
    if (it == g_lines.end() || again)
        ++g_lineCalcs, it = g_lines.insert_or_assign(site, std::make_pair(GetTickCount(), trade::Line(site))).first;
    return it->second.second;
}

void Refresh()
{
    if (!g_open || !g_p.root)
        return;
    g_refreshAt = GetTickCount();
    std::vector<int> own = trade::Owned();
    if (g_sel >= (int)own.size())
        g_sel = own.empty() ? 0 : (int)own.size() - 1;
    if (g_sel < 0)
        g_sel = 0;
    char b[256];
    if (g_view == 1 && g_detailOf >= 0)
    {
        const settle::Settlement* s = settle::Get(g_detailOf);
        snprintf(b, sizeof b, "%s", s ? s->name.c_str() : "?");
        SetString(g_p.title, kString, b);
        for (Tile* r : g_p.rows)
            if (r)
                SetString(r, kString, "");
        std::string d = trade::Details(g_detailOf);
        size_t nl = d.find('\n');  // its first line is the name, already the title
        d = nl == std::string::npos ? "" : d.substr(nl + 1);
        SetString(g_p.details, kString, (d + StoresOf(g_detailOf) + (g_note.empty() ? "" : "\n\n" + g_note)).c_str());
        SetString(g_p.hint, kString, "Enter: open its stores (in the settlement)      Backspace: back      Esc or F7: close");
        return;
    }
    snprintf(b, sizeof b, "Settlements (%u)", (unsigned)own.size());
    SetString(g_p.title, kString, b);
    SetString(g_p.details, kString, own.empty() ? "None yet: claim one at its workbench." : "");
    int top = g_sel / kRows * kRows;
    for (int k = 0; k < kRows; ++k)
    {
        int n = top + k;
        std::string t = n < (int)own.size() ? OneLine((n == g_sel ? "> " : "   ") + LineOf(own[n])) : "";
        if (g_p.rows[k])
            SetString(g_p.rows[k], kString, t.c_str());
    }
    snprintf(b, sizeof b, "Up/Down: select      Page Up/Down, Home/End: move      Enter: details      Esc or F7: close%s",
             own.size() > (size_t)kRows ? "      (more below)" : "");
    SetString(g_p.hint, kString, b);
}

void Close()
{
    if (!g_open)
        return;
    g_open = false;
    Show(false);
    TakeKeys(false);
    Log("page: closed");
}

bool Open()
{
    if (!Find())
    {
        Log("page: no panel (the HUD menu's tile %s): the message-box page instead", MenuTile(1004) ? "is there" : "is missing");
        trade::ShowPage(0);
        return false;
    }
    g_open = true, g_view = 0, g_detailOf = -1, g_note.clear(), g_lines.clear();
    Refresh();
    Show(!MenuMode());
    TakeKeys(true);
    Log("page: opened (%u settlements)", (unsigned)trade::Owned().size());
    return true;
}

// a key, from the keyboard or the test verb
void Key(const std::string& k)
{
    if (!g_open)
        return;
    ++g_keys;
    int n = (int)trade::Owned().size();
    if (k == "esc" || k == "f7")
        return Close();
    if (g_view == 1)
    {
        if (k == "back")
            g_view = 0, g_detailOf = -1, g_note.clear();
        else if (k == "enter")  // the settlement's workbench crate (ws_stores.inc), as F4 opens it at the bench
        {
            void* p = Player();
            int at = p ? settle::At(RefPos(p)) : -1;
            const settle::Settlement* s = settle::Get(g_detailOf);
            if (stores::OpenCrate(g_detailOf))
                ++g_storeOpens, g_note.clear();  // the container menu hides the page; it is back when that closes
            else if (at != g_detailOf)
                g_note = std::string("Go to ") + (s ? s->name : "the settlement") + " to open its stores.";
            else
                g_note = "Its stores can't be opened right now.";
        }
    }
    else if (k == "up")
        g_sel = std::max(g_sel - 1, 0);
    else if (k == "down")
        g_sel = std::min(g_sel + 1, std::max(n - 1, 0));
    else if (k == "pgup")
        g_sel = std::max(g_sel - kRows, 0);
    else if (k == "pgdn")
        g_sel = std::min(g_sel + kRows, std::max(n - 1, 0));
    else if (k == "home")
        g_sel = 0;
    else if (k == "end")
        g_sel = std::max(n - 1, 0);
    else if (k == "enter" && g_sel < n)
        g_view = 1, g_detailOf = trade::Owned()[g_sel], g_note.clear();
    Refresh();
}

void Tick()
{
    // the keys: F7 anywhere outside menus; the page's own while it is open (edges, one read a frame)
    static const struct { int vk; const char* name; } kKeys[] = {
        {VK_F7, "f7"}, {VK_ESCAPE, "esc"}, {VK_UP, "up"}, {VK_DOWN, "down"}, {VK_PRIOR, "pgup"}, {VK_NEXT, "pgdn"},
        {VK_HOME, "home"}, {VK_END, "end"}, {VK_RETURN, "enter"}, {VK_BACK, "back"}};
    static bool was[sizeof kKeys / sizeof kKeys[0]] = {};
    bool menus = MenuMode();
    bool front = GameInFront();
    for (size_t k = 0; k < sizeof kKeys / sizeof kKeys[0]; ++k)
    {
        // the keyboard's state through the game's input (the core's RawKeyDown: GetAsyncKeyState sees nothing fullscreen,
        // and the game's own state shows the keys this page takes with DisableKey as up)
        bool down = ::RawKeyDown(kKeys[k].vk);
        bool edge = down && !was[k];
        was[k] = down;
        if (!edge || !front)
            continue;
        if (kKeys[k].vk == VK_F7 && !g_open)
        {
            if (!menus && !trade::DialogBusy())
                Open();
        }
        else if (g_open && !menus)
            Key(kKeys[k].name);
    }
    if (!g_open)
    {
        TakeKeys(false);  // once they are all up (Close may have left them taken)
        return;
    }
    // hidden under other menus, back when they close; the keys go back to the game meanwhile
    bool show = !menus;
    if (g_p.root && g_visible && (GetFloat(g_p.root, g_visible) != 0.f) != show)
        Show(show);
    TakeKeys(show);
    if (!show)
        return;
    const DWORD now = GetTickCount();
    if (g_view == 0)
        for (const auto& l : g_lines)
            if (now - l.second.first > 3000)
            {
                LineOf(l.first, true);
                break;
            }
    if (now - g_refreshAt > 500)
        Refresh();
}

void OnMsg(NVSEMessage* msg)
{
    if (msg && (msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu))
    {
        Close();
        g_keysTaken = true;  // given back whatever the game kept
        for (int k : kTakeKeys)
            RunCmd(nullptr, "EnableKey %d", k);
        g_keysTaken = false;
    }
}

#ifdef NVWS_TESTBUS
std::string TileText(Tile* t)
{
    const char* s = t ? GetString(t, kString) : nullptr;
    return s ? s : "";
}
#endif

int Verb(const std::vector<std::string>& t, const std::string& line, void* a, DWORD now)
{
#ifdef NVWS_TESTBUS
    const std::string& c = t[0];
    if (c == "ws_page_open")
    {
        modlab::Out("ws_page_open: %d", Open() ? 1 : 0);
        return 1;
    }
    if (c == "ws_page_fallback" && t.size() >= 2)  // 1: Open() acts as if the panel's XML didn't load; 0: normal
    {
        g_forceFallback = atoi(t[1].c_str()) != 0;
        modlab::Out("ws_page_fallback: %d", g_forceFallback ? 1 : 0);
        return 1;
    }
    if (c == "ws_page_close")
    {
        Close();
        modlab::Out("ws_page_close");
        return 1;
    }
    if (c == "ws_page_key" && t.size() >= 2)  // up, down, pgup, pgdn, home, end, enter, back, esc, f7
    {
        if (t[1] == "f7" && !g_open)
            Open();
        else
            Key(t[1]);
        modlab::Out("ws_page_key: %s", t[1].c_str());
        return 1;
    }
    if (c == "ws_page_state")  // the page as its tiles hold it
    {
        bool found = Find();
        modlab::Out("ws_page_state: open %d view %d sel %d tiles %d visible %d menumode %d keys %d loads %d", g_open ? 1 : 0,
                    g_view, g_sel, found ? 1 : 0, found && g_visible ? (int)GetFloat(g_p.root, g_visible) : -1,
                    MenuMode() ? 1 : 0, g_keys, g_loads);
        modlab::Out("ws_page_title: %s", TileText(g_p.title).c_str());
        for (int k = 0; k < kRows; ++k)
        {
            std::string s = TileText(g_p.rows[k]);
            if (!s.empty())
                modlab::Out("ws_page_row%d: %s", k, s.c_str());
        }
        std::string d = TileText(g_p.details);
        for (char& ch : d)
            if (ch == '\n')
                ch = '|';
        modlab::Out("ws_page_details: %s", d.c_str());
        modlab::Out("ws_page_hint: %s", TileText(g_p.hint).c_str());
        modlab::Value("ws_page_open", g_open ? 1.f : 0.f);
        modlab::Value("ws_page_view", (float)g_view);
        modlab::Value("ws_page_sel", (float)g_sel);
        modlab::Value("ws_page_tiles", found ? 1.f : 0.f);
        modlab::Value("ws_page_visible", found && g_visible ? GetFloat(g_p.root, g_visible) : -1.f);
        modlab::Value("ws_page_menumode", MenuMode() ? 1.f : 0.f);
        modlab::Value("ws_page_topmenu", (float)TopMenu());
        modlab::Value("ws_page_console", ConsoleOpen() ? 1.f : 0.f);
        modlab::Value("ws_page_storeopens", (float)g_storeOpens);
        modlab::Value("ws_page_linecalcs", (float)g_lineCalcs);
        modlab::Value("ws_page_front", GameInFront() ? 1.f : 0.f);
        if (found)  // the layout, as the tiles have it
        {
            Tile* hud = MenuTile(1004);
            const char* tr[] = {"x", "y", "width", "height"};
            for (const char* n : tr)
                modlab::Out("ws_page_layout: root %s %.1f, hud %s %.1f", n, GetFloat(g_p.root, TraitID(n)), n,
                            GetFloat(hud, TraitID(n)));
            modlab::Out("ws_page_layout: row0 x %.1f y %.1f width %.1f height %.1f", GetFloat(g_p.rows[0], TraitID("x")),
                        GetFloat(g_p.rows[0], TraitID("y")), GetFloat(g_p.rows[0], TraitID("width")),
                        GetFloat(g_p.rows[0], TraitID("height")));
        }
        modlab::Value("ws_page_keys", (float)g_keys);
        modlab::Value("ws_page_taken", g_keysTaken ? 1.f : 0.f);
        return 1;
    }
#endif
    return 0;
}
}  // namespace page
