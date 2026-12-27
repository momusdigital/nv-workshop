// ws_save_map.h: the mod's one file beside a save, <save>.nvws, without the game (host test: lanes/port/save_test.cpp).
//
//   NVWorkshop save 1
//   stamp 0123456789ABCDEF 12 001.22.33 Courier    the .fos it belongs to (StampOf); zeros: it couldn't be read
//   has scrapped settlements ...                   its sections
//   check 89ABCDEF                                 of the lines above
//   @@ scrapped 22 89ABCDEF                        a section: name, bytes, check; then its module's own text
//   ...
//   @@ end
//
// Until 25 Dec each module had a file of its own (kOld). They are read when a save has no .nvws of this kind yet; the next
// save over it writes this one, and takes them away once it is safely there.
#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace nvws { namespace save {

struct Part { const char *name, *old, *words; };  // a section, the old file's extension, what the player is told is lost
const Part kParts[] = {
    {"scrapped", ".nvws", "what was scrapped"},
    {"settlements", ".nvsettle", "which settlements are yours"},
    {"settlers", ".settlers", "the settlers, their work and who keeps the stores"},
    {"supply", ".supply", "the supply lines"},
    {"trade", ".trade", "the shops"},
    {"daily", ".nvwsdaily", "the stores, damage and happiness"},
    {"use", ".nvwsuse", "picked plants and radios"},
    {"loan", ".nvwsloan", "the workbench's goods you carry"},
    {"attack", ".nvwsattack", "an attack"},
    {"held", ".nvwsheld", "the piece in your hands"},
    {"caravan", ".nvwscar", "the caravan"},
    {"companions", ".nvwscomp", "companions living at settlements"},
    {"devices", ".nvwsdev", "switches and other devices"},
    {"merchants", ".nvwsmerch", "the special merchants"},
    {"tags", ".nvwstags", "tagged items"},
    {"tips", ".nvwstips", "the tips"},
};
inline const char* Words(const std::string& name)
{
    for (const Part& p : kParts)
        if (name == p.name)
            return p.words;
    return "data of another version";
}

using Sections = std::deque<std::pair<std::string, std::string>>;  // (a deque: a section stays put while others are added)
inline const std::string* Find(const Sections& s, const std::string& name)
{
    for (const auto& kv : s)
        if (kv.first == name)
            return &kv.second;
    return nullptr;
}

inline uint32_t Check(const char* p, size_t n)  // CRC-32
{
    uint32_t c = ~0u;
    for (size_t i = 0; i < n; ++i)
    {
        c ^= (unsigned char)p[i];
        for (int k = 0; k < 8; ++k)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

// Which .fos a file belongs to. Its header (save number, name, level, place, time played) and screenshot are the same bytes
// from when the game writes them until the save is written over, whatever the file is called or wherever it is copied.
struct Stamp
{
    uint64_t hash = 0;  // 0: not known
    unsigned number = 0;
    std::string played = "0.0.0", name;
    bool esp = false;  // NVWorkshop.esp is in the .fos's plugin list (not kept in our file)
    int Seconds() const
    {
        int h = 0, m = 0, s = 0;
        sscanf(played.c_str(), "%d.%d.%d", &h, &m, &s);
        return h * 3600 + m * 60 + s;
    }
};

// The .fos: "FO3SAVEGAME", u32 header size, u32 version, '|', language[64], '|', u32 width, '|', u32 height, '|',
// u32 number, '|', then name, title (each u16 length, '|', text, '|'; an empty one is its length and one '|'), u32 level,
// '|', place, time played; the screenshot, 3 bytes a pixel; a version byte, u32 size, the plugins.
inline size_t Enough(const std::string& first)  // how much of the .fos StampOf needs, by its first 94 bytes; 0: not a save
{
    auto u32 = [&](size_t at) {
        uint32_t v = 0;
        for (size_t i = 0; i < 4; ++i)
            v |= (uint32_t)(unsigned char)first[at + i] << 8 * i;
        return (uint64_t)v;
    };
    if (first.size() < 94 || first.compare(0, 11, "FO3SAVEGAME") != 0 || u32(11) > 65536 || u32(85) > 8192 || u32(90) > 8192)
        return 0;
    return (size_t)(15 + u32(11) + u32(85) * u32(90) * 3 + 65536);  // (and the plugins' names)
}
inline bool StampOf(const std::string& d, Stamp* out)
{
    size_t at = 0;
    bool ok = true;
    auto num = [&](size_t n) {
        uint32_t v = 0;
        if (at + n + 1 > d.size())
            return ok = false, 0u;
        for (size_t i = 0; i < n; ++i)
            v |= (uint32_t)(unsigned char)d[at + i] << 8 * i;
        at += n;
        return ok = ok && d[at] == '|', ++at, v;
    };
    auto text = [&]() -> std::string {
        const size_t n = num(2);
        if (!ok || !n)
            return "";
        if (at + n >= d.size() || d[at + n] != '|')
            return ok = false, "";
        at += n + 1;
        return d.substr(at - n - 1, n);
    };
    if (d.compare(0, 11, "FO3SAVEGAME") != 0 || d.size() < 100)
        return false;
    size_t head = 0;
    for (int i = 0; i < 4; ++i)
        head |= (size_t)(unsigned char)d[11 + i] << 8 * i;
    at = 15, num(4), at += 65;
    const uint64_t w = num(4), h = num(4);
    Stamp s;
    s.number = num(4), s.name = text(), text(), num(4), text(), s.played = text();
    const uint64_t end = 15 + head + w * h * 3;
    if (!ok || head > 65536 || w > 8192 || h > 8192 || end > d.size() || s.played.empty() ||
        s.played.find_first_not_of("0123456789.") != std::string::npos)
        return false;
    s.hash = 14695981039346656037ull;
    for (size_t i = 0; i < end; ++i)
        s.hash = (s.hash ^ (unsigned char)d[i]) * 1099511628211ull;
    std::string rest = d.substr((size_t)end, 65536);
    for (char& c : rest)
        c = c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
    s.esp = rest.find("|nvworkshop.esp|") != std::string::npos;
    *out = s;
    return true;
}

inline std::string Pack(const Stamp& st, const Sections& parts)
{
    char b[96];
    std::string name = st.name, s = "NVWorkshop save 1\n";
    for (char& c : name)
        c = c == '\n' || c == '\r' ? ' ' : c;
    snprintf(b, sizeof b, "stamp %08X%08X %u ", (unsigned)(st.hash >> 32), (unsigned)st.hash, st.number);
    s += b + st.played + " " + name + "\nhas";
    for (const auto& kv : parts)
        s += " " + kv.first;
    s += "\n";
    snprintf(b, sizeof b, "check %08X\n", (unsigned)Check(s.data(), s.size()));
    s += b;
    for (const auto& kv : parts)
    {
        snprintf(b, sizeof b, " %u %08X\n", (unsigned)kv.second.size(), (unsigned)Check(kv.second.data(), kv.second.size()));
        s += "@@ " + kv.first + b + kv.second + "\n";
    }
    return s + "@@ end\n";
}

struct File
{
    int version = 0;  // 0: not a file of this kind (none, an old one, or its first lines are damaged)
    Stamp stamp;
    Sections has;
    std::vector<std::string> lost;  // it should have these, and they are cut off or damaged
};
inline File Unpack(const std::string& s)
{
    File f;
    int version = 0, n = 0;
    unsigned hi = 0, lo = 0, crc = 0, bytes = 0;
    char word[64];
    if (sscanf(s.c_str(), "NVWorkshop save %d", &version) != 1)
        return f;
    const size_t check = s.find("\ncheck ");
    if (check == std::string::npos || sscanf(s.c_str() + check, "\ncheck %x", &crc) != 1 || Check(s.data(), check + 1) != crc)
        return f;
    size_t at = s.find('\n') + 1, end = s.find('\n', at);
    const std::string stamp = s.substr(at, end - at);
    if (sscanf(stamp.c_str(), "stamp %8x%8x %u %63s%n", &hi, &lo, &f.stamp.number, word, &n) != 4)
        return f;
    f.version = version, f.stamp.hash = (uint64_t)hi << 32 | lo, f.stamp.played = word;
    f.stamp.name = (size_t)n < stamp.size() ? stamp.substr(n + 1) : "";
    std::vector<std::string> has;
    for (const char* p = s.c_str() + end + 4; sscanf(p, " %63[^ \n]%n", word, &n) == 1 && p < s.c_str() + check; p += n)
        has.push_back(word);
    for (at = s.find("\n@@ ", check); at != std::string::npos; at = s.find("\n@@ ", at))
    {
        ++at;
        const size_t line = s.find('\n', at);
        if (line == std::string::npos || sscanf(s.c_str() + at, "@@ %63s %u %x", word, &bytes, &crc) != 3 ||
            bytes >= s.size() - line || Check(s.data() + line + 1, bytes) != crc)
            continue;  // the end, or damaged: on to the next line that begins one
        if (!Find(f.has, word))
            f.has.push_back({word, s.substr(line + 1, bytes)});
        at = line + bytes;
    }
    for (const std::string& h : has)
        if (!Find(f.has, h))
            f.lost.push_back(h);
    return f;
}

// Which file a save's settlements come from. files: <save>.nvws, <save>.nvws.bak, then every other one in the folder.
//   kOwn      its own
//   kFound    another's, made with this very .fos: the save was renamed, copied, or its .bak put back
//   kUnknown  one of the two can't be told: taken by its name, as before there was a stamp
//   kBehind   none is this save's, but one of its name is the same character's from earlier: the save was written over with
//             the mod off, or came back without its file. Used: whatever it names that is still there is what it was.
//   kOther    <save>.nvws is someone else's, or from later in the game: ids given out since are other things now, and a
//             piece "in hand" or goods "on loan" would be taken from the wrong one. Not used, not touched
//   kNone     there is none
enum Case { kNone, kOwn, kFound, kUnknown, kBehind, kOther };
struct Pick { Case why; int file; };
inline Pick Choose(const Stamp& fos, const std::vector<File>& files)
{
    const bool own = !files.empty() && files[0].version;
    for (size_t i = 0; fos.hash && i < files.size(); ++i)
        if (files[i].version && files[i].stamp.hash == fos.hash)
            return {i ? kFound : kOwn, (int)i};
    if (!fos.hash || (own && !files[0].stamp.hash))  // (without a stamp: the game went down between the save and its stamp)
        return own ? Pick{kUnknown, 0} : Pick{kNone, -1};
    int best = -1;
    for (int i = 0; i < 2 && i < (int)files.size(); ++i)
        if (files[i].version && files[i].stamp.hash && files[i].stamp.name == fos.name &&
            files[i].stamp.Seconds() <= fos.Seconds() &&
            (best < 0 || files[i].stamp.Seconds() > files[best].stamp.Seconds()))
            best = i;
    return best >= 0 ? Pick{kBehind, best} : own ? Pick{kOther, 0} : Pick{kNone, -1};
}

// What the player is told of it, in a box; "" when all is well. own: <save>.nvws, there: such a file is on the disk
inline std::string Say(const Pick& p, const Stamp& fos, const std::vector<File>& files, const std::string& own, bool there)
{
    const std::string head = "NV Workshop: ", fresh = "What is built stays, but who works where, the stores and what was scrapped start "
                                                      "over.\n\nIf you have the .nvws file saved with it, put it beside the save and load it "
                                                      "again before you save.";
    const bool damaged = there && !files.empty() && !files[0].version;
    if (p.why == kBehind)
    {
        const std::string then = files[p.file].stamp.played + " played";
        if (!fos.esp)  // (the game drops all that is ours from a save loaded without the esp)
            return head + "this save was made without the mod, so all you had built is gone from it, and the settlers.\n\nA save from before "
                          "still has them. The last one was at " + then + "; the game may have kept it here as " +
                   own.substr(0, own.size() - 5) + ".fos.bak.";
        return head + (damaged ? own + " is damaged. The one before it is used." : "this save was made without the mod, or its .nvws file "
                                                                                    "didn't come with it.") +
               "\n\nThe settlements are as they were at " + then + ". The save is at " + fos.played + ".";
    }
    if (p.why == kOther && fos.esp)
        return head + own + " doesn't belong to this save (it was made" + (files[0].stamp.name.empty() ? "" : " by " + files[0].stamp.name) +
               " at " + files[0].stamp.played + " played), so it isn't used.\n\n" + fresh;
    if (p.why == kNone && damaged)
        return head + own + " is damaged and can't be read.\n\n" + fresh;
    if (p.why == kNone && fos.esp)
        return head + "this save's settlements are missing. There is no " + own + " beside it.\n\n" + fresh;
    return "";
}
// Is the .nvws.bak the file of the .fos there now (its .fos.bak was put back)? Then it stays, as that .fos becomes the .fos.bak again.
inline bool KeepsBak(const Stamp& fos, const Stamp& own, const Stamp& bak) { return fos.hash && bak.hash == fos.hash && own.hash != fos.hash; }

// a module's side of its section: its lines, written and read as it did with a FILE
struct Out
{
    std::string* s;
#ifdef __GNUC__
    __attribute__((format(printf, 2, 3)))
#endif
    void Put(const char* fmt, ...)
    {
        va_list a, b;
        va_start(a, fmt);
        va_copy(b, a);
        const int n = vsnprintf(nullptr, 0, fmt, a);
        va_end(a);
        const size_t at = s->size();
        if (n > 0)
            s->resize(at + n + 1), vsnprintf(&(*s)[at], n + 1, fmt, b), s->resize(at + n);
        va_end(b);
    }
};
struct In
{
    const std::string* s;  // null: the save has none
    size_t at = 0;
    explicit operator bool() const { return s != nullptr; }
    bool Line(char* b, size_t n)  // as fgets
    {
        if (!s || at >= s->size() || n < 2)
            return false;
        size_t k = s->find('\n', at);
        k = (k == std::string::npos ? s->size() : k + 1) - at;
        k = k < n ? k : n - 1;
        memcpy(b, s->data() + at, k), b[k] = 0, at += k;
        return true;
    }
};

} }  // namespace nvws::save
