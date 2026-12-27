// ws_stamp.inc: is what the setup built whole, and for this DLL? Data\NVWorkshop\build.txt, which the setup writes last
// (tools/stamp.py): its version, the data's version, every file with its size. Read once at the main menu; Problem() is one text in
// plain words, or empty.
namespace clutter { void HudMessage(const char* text, bool prompt, float secs); }  // ws_clutter.inc
namespace stamp
{
const int kDataVersion = 1;  // raise it when this DLL needs files an older setup didn't build (stamp.py reads the number here)

std::string lower(std::string s)
{
    for (char& c : s)
        c = (char)tolower((unsigned char)c);
    return s;
}

// every file below a folder, lower case, with its size
void Walk(const std::string& dir, const std::string& rel, std::unordered_map<std::string, UInt32>& out)
{
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + rel + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        std::string n = fd.cFileName;
        if (n == "." || n == "..")
            continue;
        n = rel + "\\" + n;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            Walk(dir, n, out);
        else
            out[lower(n)] = fd.nFileSizeLow;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

// a plugin that ends where its last group does (someone may have cleaned or translated it: any size is right)
bool WholeEsp(const std::string& path, UInt32 size)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f)
        return false;
    UInt32 at = 0, head[2];
    int groups = 0;
    while (at < size && !fseek(f, at, SEEK_SET) && fread(head, 4, 2, f) == 2)
    {
        const bool group = !memcmp(head, "GRUP", 4);  // its size counts its header; the first record's doesn't
        if (group ? head[1] < 24 : at || memcmp(head, "TES4", 4))
            break;
        groups += group;
        const UInt32 n = head[1] + (group ? 0 : 24);
        if (n > size - at)
            break;
        at += n;
    }
    fclose(f);
    return groups && at == size;
}

std::string Problem()
{
    const std::string data = g_dir + "Data\\";
    const char* const again = "Close the game and run NVWorkshopSetup.exe, the program that came with this version of the mod.";
    std::vector<std::string> l;
    if (!menu::ReadLines(data + "NVWorkshop\\build.txt", l) || l.size() < 5 || l.back() != "end")
        return std::string("NV Workshop isn't set up yet: its settlement pieces aren't in the game.\n\nIf the setup has built them into a folder of "
                           "their own, turn that mod on in your mod manager. If not: ") + (char)tolower(again[0]) + (again + 1);
    char setup[32] = "?";
    int version = 0;
    sscanf(l[1].c_str(), "setup %31s", setup);
    sscanf(l[2].c_str(), "data %d", &version);
    if (version != kDataVersion)
        return std::string("NV Workshop's settlement pieces were built by the setup of version ") + setup + ". This is version " + kVersionText +
               (version < kDataVersion ? ", which needs them built again.\n\n" : ", which is older: update NVWorkshop.dll too, or build them again.\n\n") + again;
    std::unordered_map<std::string, UInt32> have;
    for (const char* d : {"meshes\\nvws", "textures\\nvws", "Sound\\Voice\\NVWorkshop.esp", "NVWorkshop"})
        Walk(data, d, have);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((data + "NVWorkshop.esp").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        have["nvworkshop.esp"] = fd.nFileSizeLow;
        FindClose(h);
    }
    int bad = 0;
    std::string first;
    for (size_t i = 4; i + 1 < l.size(); ++i)
    {
        const size_t sp = l[i].find(' ');
        if (sp == std::string::npos)
            continue;
        const std::string name = l[i].substr(sp + 1), key = lower(name);
        auto it = have.find(key);
        // a mesh or a texture may be another mod's version of it: there, and not empty; the tables and the plugin whole
        const bool table = key.compare(0, 11, "nvworkshop\\") == 0;
        if (it != have.end() && it->second >= (table ? strtoul(l[i].c_str(), nullptr, 10) : 1) &&
            (key != "nvworkshop.esp" || WholeEsp(data + "NVWorkshop.esp", it->second)))
            continue;
        if (!bad++)
            first = name;
    }
    if (!bad)
        return "";
    return std::to_string(bad) + " of the files NV Workshop's setup built are missing or cut short (Data\\" + first + (bad > 1 ? " and others" : "") +
           ").\n\n" + again;
}

int g_state = 0;  // 1 fine, 2 the box was shown, 3 it is to be shown

// at the main menu, once; the changes to the game that couldn't be made have a box of their own after it (patches::Tick)
void Tick()
{
    auto open = (bool(__cdecl*)(UInt32))0x00702450;  // IsMenuActive
#ifdef NVWS_TESTBUS
    if (patches::g_noMenu)
        return;
#endif
    if (g_state == 1 || g_state == 2 || !open(menu::kStartMenuID) || open(1001))  // (another mod's box: after it)
        return;
    static std::string why;
    if (!g_state)
    {
        why = Problem();
        Log("setup: %s", why.empty() ? "all of its files are there" : why.c_str());
        g_state = why.empty() ? 1 : 3;
    }
    if (g_state == 3 && ((menu::ShowButtonDialogFn)0x00703e80)(why.c_str(), nullptr, nullptr, [] {}, 0, 0x17, 0.f, 0.f, "OK", nullptr))
        g_state = 2;
}

// a game started straight into a save never has the main menu up: one line at the corner then, a while after the first load
void WorldTick()
{
    static DWORD since = 0;
    static bool done = false;
    if (done)
        return;
    const DWORD now = GetTickCount();
    if (!since)
        since = now | 1;
    if (now - since < 8000)
        return;
    done = true;
    patches::LookAgain();
    const std::string files = g_state == 0 || g_state == 3 ? Problem() : "", code = patches::g_shown ? "" : patches::Problem();
    if (files.empty() && code.empty())
        return;
    Log("setup: no main menu to say it at: %s%s", files.c_str(), code.c_str());
    clutter::HudMessage("NV Workshop has a problem. NVWorkshop.log in the game's folder says which.", false, 6.f);
}
}  // namespace stamp
