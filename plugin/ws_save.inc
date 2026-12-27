// ws_save.inc: the mod's one file beside a save, <save>.nvws (its form and rules: ws_save_map.h). OnMessage calls Before
// ahead of the modules and After behind them; a module writes its section with Begin and reads it with Get.
//
// The save message comes from the end of SaveGame (xNVSE at 0x00847C45 in 0x00847850): the .fos is still <save>.fos.tmp, which
// the game holds open for itself alone (error 32), and the <save>.fos beside it is the one before, about to become .fos.bak
// (0x00850100). So our file is written at once without a stamp, the one before kept as <save>.nvws.bak, and written again
// with the stamp of the finished .fos on the next frame, or before the next save or load (Finish).
namespace savefile
{
namespace sv = nvws::save;
sv::Sections g_out;
std::string g_saved;        // the save just made, still to be stamped, and when the .fos before it was written (0: none)
uint64_t g_before = 0;
bool g_kept = false;        // it had a file of ours before, now its .nvws.bak
sv::Sections g_parts;       // what is in that file
DWORD g_savedAt = 0, g_tried = 0;
#ifdef NVWS_TESTBUS
DWORD g_blindFor = 0, g_blindUntil = 0;  // tests: no file can be read for so long after the next save, as if something had it open
#endif
sv::File g_in;
bool g_loading = false;     // between a load's message and the modules' end of it
std::string g_note, g_box;  // to be said in the world: at the corner, in a box
std::string g_how = "none", g_from;  // tests: where the last load's settlements came from

sv::Out Begin(const char* part) { return g_out.push_back({part, ""}), sv::Out{&g_out.back().second}; }
sv::In Get(const char* part) { return {g_loading ? sv::Find(g_in.has, part) : nullptr}; }

// The game's own saves folder (0x0084FF30: My Documents and sLocalSavePath, as xNVSE has it). Until 25 Dec it was the last
// co-save's, which at the first load after a start is none, then <user>\Documents\My Games\FalloutNV\Saves: not where
// the saves are when Documents is kept in OneDrive or a mod manager gives each profile its own.
std::string SavesDir()
{
    char b[260] = "";
    if (void* manager = *(void**)0x011DE134)
        ((void(__thiscall*)(void*, char*))0x0084FF30)(manager, b);
    return b;
}
// a message's save, with its folder, without ".fos" (nor ".bak"); *fos: the file itself
std::string Stem(const char* save, std::string* fos = nullptr)
{
    std::string s(save);
    if (s.find_last_of("\\/") == std::string::npos)
        s = SavesDir() + s;
    if (fos)
        *fos = s;
    const size_t file = s.find_last_of("\\/") + 1, bak = s.find(".bak", file);  // (in the name only: not C:\Users\j.baker)
    s = s.substr(0, bak);
    const size_t dot = s.rfind('.');
    return dot == std::string::npos || dot < file ? s : s.substr(0, dot);
}
std::string ReadFile(const std::string& path, size_t most = ~0u)
{
    std::string s;
#ifdef NVWS_TESTBUS
    if (g_blindUntil && (int)(GetTickCount() - g_blindUntil) < 0)
        return s;
#endif
    if (FILE* f = fopen(path.c_str(), "rb"))
    {
        fseek(f, 0, SEEK_END);
        s.resize(std::min(most, (size_t)std::max(0l, ftell(f))));
        fseek(f, 0, SEEK_SET);
        s.resize(fread(&s[0], 1, s.size(), f));
        fclose(f);
    }
    return s;
}
sv::Stamp StampOf(const std::string& fos)
{
    sv::Stamp s;
    if (!sv::StampOf(ReadFile(fos, sv::Enough(ReadFile(fos, 128))), &s))
        Log("save: %s has no stamp: it can't be read as a save", fos.c_str());
    return s;
}
const size_t kHead = 4096;  // the first lines are in it

sv::Sections Old(const std::string& stem)  // the files of the version before, as sections
{
    sv::Sections s;
    for (const sv::Part& p : sv::kParts)
    {
        const std::string path = stem + p.old;
        if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
            continue;
        std::string t = ReadFile(path);
        t.erase(std::remove(t.begin(), t.end(), '\r'), t.end());
        if (strcmp(p.old, ".nvws") != 0 || t.rfind("NVWorkshop clutter", 0) == 0)
            s.push_back({p.name, t});
    }
    return s;
}
bool Put(const std::string& path, const std::string& what, bool keep)
{
    FILE* f = SideOpen(path);
    if (f)
        fwrite(what.data(), 1, what.size(), f);
    return f && SideClose(f, path, keep);
}

uint64_t Written(const std::string& path)  // when the file was written last; 0: there is none
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    return GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &d)
               ? (uint64_t)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime : 0;
}

void Save(const char* save)
{
    const std::string stem = Stem(save), path = stem + ".nvws", fos = stem + ".fos";
    if (EspSlot() < 0)  // the plugin alone: nothing of ours is in this save, and what is beside it stays the last one's
        return Log("save: NVWorkshop.esp isn't loaded: %s is left as it is", path.c_str());
    const sv::File last = sv::Unpack(ReadFile(path, kHead)), bak = sv::Unpack(ReadFile(path + ".bak", kHead));
    const bool ours = last.version != 0, keep = ours && !(bak.version && Written(fos) && sv::KeepsBak(StampOf(fos), last.stamp, bak.stamp));
    bool ok = true;
    const sv::Sections old = Old(stem);
    if (!old.empty() && !ours)  // the save before was the last version's: its files as one, for its .fos.bak
        ok = Put(path + ".bak", sv::Pack(StampOf(fos), old), false);
    ok = Put(path, sv::Pack(sv::Stamp(), g_out), keep) && ok;
    if (ok)
        g_saved = stem, g_parts = g_out, g_before = Written(fos), g_kept = ours || !old.empty(), g_savedAt = GetTickCount(), g_tried = 0;
    if (ok)
        for (const sv::Part& p : sv::kParts)
            if (strcmp(p.old, ".nvws") != 0)
                remove((stem + p.old).c_str());
    if (!ok)
        g_note = "NV Workshop couldn't write this save's settlements. Is the disk full?";
    Log("save: %u sections -> %s%s", (unsigned)g_out.size(), path.c_str(), ok ? "" : ": FAILED");
#ifdef NVWS_TESTBUS
    if (g_blindFor)
        g_blindUntil = GetTickCount() + g_blindFor, g_blindFor = 0;
#endif
}
// The save just made: its stamp, now that the game is done with the .fos. Something else may have one of the two files open just
// then (a virus scanner, a backup): tried again for ten seconds, or until the next save or load (last).
void Finish(bool last)
{
    const DWORD now = GetTickCount();
    if (g_saved.empty() || (!last && g_tried && now - g_tried < 250))
        return;
    g_tried = now ? now : 1;
    const std::string stem = g_saved, path = stem + ".nvws";
    if (Written(stem + ".fos") == g_before)  // the game couldn't write it: the .fos is the one before still, and so is ours
    {
        const bool back = g_kept ? MoveFileExA((path + ".bak").c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) : DeleteFileA(path.c_str());
        Log("save: the game didn't write %s.fos: ours is the one before again%s", stem.c_str(), back ? "" : ": FAILED");
        g_saved.clear(), g_parts.clear();
        return;
    }
    const sv::Stamp st = StampOf(stem + ".fos");
    const bool ok = st.hash && Put(path, sv::Pack(st, g_parts), false);  // (from memory: read back, it could be less than was written)
    if (!ok && !last && now - g_savedAt < 10000)
        return;
    g_saved.clear(), g_parts.clear();
    Log("save: %s stamped %08X%08X%s", path.c_str(), (unsigned)(st.hash >> 32), (unsigned)st.hash, ok ? "" : ": FAILED, it goes by its name");
}

void Load(const char* save)
{
    std::string fos;
    const std::string stem = Stem(save, &fos), own = stem + ".nvws", file = own.substr(own.find_last_of("\\/") + 1);
    g_in = sv::File(), g_from.clear(), g_note.clear(), g_box.clear();
    if (EspSlot() < 0)  // nothing of ours is in the game (stamp::Problem says why)
    {
        g_how = "no esp";
        return;
    }
    const sv::Stamp st = StampOf(fos);
    std::vector<std::string> at = {own, own + ".bak"};
    std::vector<sv::File> files;
    for (const std::string& p : at)
        files.push_back(sv::Unpack(ReadFile(p, kHead)));
    const sv::Sections old = files[0].version ? sv::Sections() : Old(stem);
    if (!old.empty())
    {
        g_in.has = old, g_how = "old", g_from = own;
        Log("save: %u files of the version before, beside %s", (unsigned)old.size(), fos.c_str());
        return;
    }
    sv::Pick p = sv::Choose(st, files);
    if (st.hash && p.why != sv::kOwn && p.why != sv::kFound && (st.esp || files[0].version || files[1].version))
    {
        const std::string dir = own.substr(0, own.size() - file.size());
        WIN32_FIND_DATAA d;
        HANDLE h = FindFirstFileA((dir + "*.nvws*").c_str(), &d);
        for (bool more = h != INVALID_HANDLE_VALUE; more; more = FindNextFileA(h, &d))
        {
            const std::string n = dir + d.cFileName;
            const size_t dot = n.rfind(".nvws");
            if (dot != std::string::npos && (n.substr(dot) == ".nvws" || n.substr(dot) == ".nvws.bak") &&
                _stricmp(n.c_str(), at[0].c_str()) != 0 && _stricmp(n.c_str(), at[1].c_str()) != 0)
                at.push_back(n), files.push_back(sv::Unpack(ReadFile(n, kHead)));
        }
        if (h != INVALID_HANDLE_VALUE)
            FindClose(h);
        p = sv::Choose(st, files);
    }
    const char* const how[] = {"none", "own", "found", "unknown", "behind", "other"};
    g_how = how[p.why];
    if (p.file >= 0)
        g_from = at[p.file];
    if (p.file >= 0 && p.why != sv::kOther)
        g_in = sv::Unpack(ReadFile(g_from));
    const std::string from = g_from.substr(g_from.find_last_of("\\/") + 1);
    if (p.why == sv::kFound)
        g_note = "This save's settlements were found in " + from + ".";
    if (p.why == sv::kBehind)  // a piece in hand then may have been put down since
        g_in.has.erase(std::remove_if(g_in.has.begin(), g_in.has.end(), [](const auto& kv) { return kv.first == "held"; }), g_in.has.end());
    const bool there = GetFileAttributesA(own.c_str()) != INVALID_FILE_ATTRIBUTES;
    g_box = sv::Say(p, st, files, file, there);
    if (p.why == sv::kNone && there)
        g_how = "damaged";
    if (g_in.version > 1)  // (what is in it, and what of it is lost, isn't ours to say)
        g_in = sv::File(), g_how = "newer", g_note.clear(),
        g_box = "NV Workshop: " + from + " was written by a newer version of the mod.\n\nInstall that version again, or what is built "
                "stays and the rest starts over.";
    if (!g_in.lost.empty())
    {
        std::string what;
        for (const std::string& l : g_in.lost)
            what += (what.empty() ? "" : ", ") + std::string(sv::Words(l));
        g_box += (g_box.empty() ? "NV Workshop: " : "\n\n") + from + " is damaged. Lost: " + what + ". The rest is used.";
    }
    Log("save: <- %s: %s %s, %u sections, %u lost", fos.c_str(), g_how.c_str(), g_from.c_str(), (unsigned)g_in.has.size(),
        (unsigned)g_in.lost.size());
}

const char* Name(NVSEMessage* msg) { return msg->data ? (const char*)msg->data : ""; }
void Before(NVSEMessage* msg)
{
    if (msg->type == kMessage_MainGameLoop)
        Finish(false);
    else if (msg->type == kMessage_SaveGame || msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame ||
             msg->type == kMessage_ExitToMainMenu)  // (not a ref's 3D: that comes from other threads)
        Finish(true);
    if (msg->type == kMessage_SaveGame)
        g_out.clear();
    else if (msg->type == kMessage_PreLoadGame && *Name(msg))
        Load(Name(msg)), g_loading = true;
    else if (msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu)
        g_note.clear(), g_box.clear();
}
void After(NVSEMessage* msg)
{
    // (only these two: a ref's 3D can send a message of its own while a module is at one of them, from here or another thread)
    if (msg->type == kMessage_SaveGame && *Name(msg))
        Save(Name(msg)), g_out.clear();
    else if (msg->type == kMessage_PreLoadGame)
        g_in.has.clear(), g_loading = false;
}

void Tick()  // in the world: what there is to say, once a load's own messages are over
{
    if (settle::MsSinceLoad() < 3000 || ((bool(__cdecl*)(UInt32))0x00702450)(1007))  // LoadingMenu
        return;
    if (!g_note.empty())
        build::Msg("%s", g_note.c_str()), Log("save: note: %s", g_note.c_str()), g_note.clear();
    if (!g_box.empty() && patches::Box(g_box))
    {
        std::replace(g_box.begin(), g_box.end(), '\n', ' ');
        Log("save: said: %s", g_box.c_str()), g_box.clear();
    }
}

#ifdef NVWS_TESTBUS
int Verb(const std::vector<std::string>& t)  // ws_save [blind MS]: where the last load's settlements came from, and what is still to be said
{
    if (t[0] != "ws_save")
        return 0;
    if (t.size() > 2 && t[1] == "blind")
        g_blindFor = atoi(t[2].c_str());
    std::string lost, box = g_box;
    for (const std::string& l : g_in.lost)
        lost += (lost.empty() ? "" : ",") + l;
    std::replace(box.begin(), box.end(), '\n', ' ');
    modlab::Out("ws_save: how %s lost [%s] from [%s]", g_how.c_str(), lost.c_str(), g_from.c_str());
    modlab::Out("ws_save_say: note [%s] box [%s]", g_note.c_str(), box.c_str());
    return 1;
}
#endif
}  // namespace savefile
