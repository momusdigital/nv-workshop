// NVWorkshop: Fallout 4-style settlement building in Fallout: New Vegas. Core (engine helpers, snapping, placement
// hold, phase 0 spike verbs) here; phase 1 features in ws_menu.inc, ws_build.inc, ws_clutter.inc;
// the settlement's walking map in ws_navbuild.inc.
//
// Built with the shared mod lab harness (not in this repository) in test builds (-DNVWS_TESTBUS) to run
// Phase 0 feasibility spikes:
//   - Spike 1: NavMeshObstacleManager::AddObstacleReference (0x006c0f10) + layer check/override
//   - Spike 3: Save scale (placing 300 statics, counting across save/quit/load)
//   - Spike 4: Live crosshair placement loop (ground ray, look ray, rotate, drop)
//   - Spike 2: Collision test of converted Fallout 4 pieces
//
// Engine addresses are for FalloutNV.exe 1.4.0.525, verified from decomp/.

#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cmath>
#include <mutex>
#include <tlhelp32.h>
#include <string>
#include <sstream>
#include <vector>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <map>
#include <set>
#include <array>
#include <cstdlib>
#include <functional>
#include <memory>
#include <atomic>
#include <thread>

#ifdef NVWS_TESTBUS
#include "harness/modlab.h"
#endif
#include "port/settlement_math.h"  // F4's daily update, ported with float32 rounding (settlers)
#include "ws_daily_map.h"   // the exact Fallout 4 settlement port (lanes/port), mapped for the plugin; no engine types
#include "ws_unhappy_map.h" // when a settlement is lost; no engine types
#include "nvd_api.h"        // NV Destruction's interface (its file, copied)
#include "ws_attack_map.h"  // the live attack's rules (player present); no engine types
#include "ws_hud_map.h"     // the totals line's shortage markers and happiness arrow (F4's rules); no engine types
#include "ws_stock_map.h"   // what pays for a piece: Fallout 4's shared workshop container; no engine types
#include "ws_racks_map.h"   // where a thing goes on a bobblehead stand or a magazine rack; no engine types
#include "ws_stores_map.h"  // the workbench's real food, water and scrap (STORES_REAL); no engine types
#include "ws_benches_map.h"  // which settlement each workbench belongs to (BENCHES.md); no engine types
#include "ws_pack_map.h"     // the provisioner's pack brahmin's decisions (13; SUMMARY_13.md); no engine types
#include "ws_refs_map.h"     // which ref a PlaceAtMe made, with FF ids reused (20); no engine types
#include "ws_navbuild.h"     // what the settlement navmesh is made from and into; no engine types
#include "ws_navway.h"

#include "ws_navgate_map.h"  // when the navmesh patch may go in: every obstacle stage quiet (21); no engine types
#include "ws_motion_map.h"   // the player's motion from its frame positions (test builds: the drift); no engine types
#include "ws_hours_map.h"    // what a settler does at an hour (F4's workshop packages); no engine types
#include "ws_placer_map.h"   // when an automatic placing waits; the old placer markers in a save (51m); no engine types
#include "ws_companions_map.h"
#include "ws_save_map.h"     // the one file beside a save: its form, and which save it belongs to; no engine types
#include "port/vendor_math.h"      // F4's stores: income, tiers, services, restock (trade)
#include "port/provisioner_walk.h"  // supply lines: the network (supply_math.h) and the provisioners' legs

typedef uint8_t UInt8;
typedef uint16_t UInt16;
typedef uint32_t UInt32;
typedef int32_t SInt32;
struct TESObjectREFR;

// ---------------------------------------------------------------------------------------------------
// Minimal xNVSE 6.x Plugin API structs

struct PluginInfo
{
    UInt32 infoVersion;
    const char* name;
    UInt32 version;
};

struct NVSEInterface
{
    UInt32 nvseVersion;
    UInt32 runtimeVersion;
    UInt32 editorVersion;
    UInt32 isEditor;
    bool (*RegisterCommand)(void* info);
    void (*SetOpcodeBase)(UInt32 opcode);
    void* (*QueryInterface)(UInt32 id);
    UInt32 (*GetPluginHandle)();
    bool (*RegisterTypedCommand)(void* info, int retnType);
    const char* (*GetRuntimeDirectory)();
    UInt32 isNogore;
};

struct NVSEMessage
{
    const char* sender;
    UInt32 type;
    UInt32 dataLen;
    void* data;
};

struct NVSEMessagingInterface
{
    UInt32 version;
    bool (*RegisterListener)(UInt32 listener, const char* sender, void (*handler)(NVSEMessage*));
    bool (*Dispatch)(UInt32 sender, UInt32 type, void* data, UInt32 len, const char* receiver);
};

struct NVSEConsoleInterface
{
    UInt32 version;
    bool (*RunScriptLine)(const char* buf, TESObjectREFR* object);
    bool (*RunScriptLine2)(const char* buf, TESObjectREFR* callingRefr, bool suppressOutput);
};

enum
{
    kInterface_Console = 1,
    kInterface_Messaging = 2,
};

enum
{
    kMessage_PostLoad = 0,
    kMessage_ExitToMainMenu = 2,
    kMessage_LoadGame = 3,
    kMessage_SaveGame = 4,
    kMessage_PreLoadGame = 6,
    kMessage_PostLoadGame = 8,
    kMessage_NewGame = 14,
    kMessage_DeferredInit = 18,
    kMessage_MainGameLoop = 20,  // was 17 (wrong): no frame calls, no bus heartbeat (9 Dec); values from lostlimbs.cpp
    kMessage_OnRefSet3D = 26,    // was 20 (wrong); data: { TESObjectREFR* ref, NiNode* scene }
};

enum : UInt8
{
    kFormType_Static = 0x20,
    kFormType_Reference = 0x3A,
    kFormType_Character = 0x3B,
    kFormType_Creature = 0x3C,
};

namespace
{
const UInt32 kVersion = 1;
const char* const kVersionText = "0.1.0";  // the package is named after it (release.json)
const NVSEInterface* g_nvse = nullptr;
UInt32 g_handle = 0;
NVSEConsoleInterface* g_console = nullptr;
NVSEMessagingInterface* g_messaging = nullptr;
std::string g_dir;
FILE* g_log = nullptr;
std::mutex g_logLock;

void Log(const char* fmt, ...)
{
    std::lock_guard<std::mutex> lk(g_logLock);
    if (!g_log)
        return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(g_log, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

// ---------------------------------------------------------------------------------------------------
// Engine helpers (FalloutNV.exe 1.4.0.525)

inline UInt8 FormType(const void* form) { return *((const UInt8*)form + 0x04); }
// A placed workshop piece's ref type: an object (REFR), or a creature (ACRE: the turrets, turrets_esp.py, 11 Dec).
inline bool IsPieceRefType(UInt8 ft) { return ft == kFormType_Reference || ft == kFormType_Creature; }
inline UInt32 FormID(const void* form) { return *(const UInt32*)((const char*)form + 0x0C); }
// A reference's base form; nullptr for a null form or one that isn't a reference (24, review20 F1/F1b): a kept or
// scanned FF id can name a form of another type once its ref was freed, and +0x20 is then no base form.
inline void* BaseForm(void* ref)
{
    return ref && nvws::refs::IsRefType(FormType(ref)) ? *(void**)((char*)ref + 0x20) : nullptr;
}
inline void* ParentCell(void* ref) { return *(void**)((char*)ref + 0x40); }
inline float* RefRot(void* ref) { return (float*)((char*)ref + 0x24); }  // [0]=pitch X, [1]=Y, [2]=yaw Z (rad)
inline float* RefPos(void* ref) { return (float*)((char*)ref + 0x30); }  // [0]=x, [1]=y, [2]=z
inline void* Player() { return *(void**)0x011DEA3C; }
// The world camera: the world's SceneGraph (0x011DEB7C), its NiCamera (+0xAC); its place in the world is at +0x8C
// (NiAVObject's world transform), its NiFrustum at +0xDC.
inline const char* WorldCamera()
{
    const char* sg = *(const char**)0x011DEB7C;
    return sg ? *(const char**)(sg + 0xAC) : nullptr;
}

// The player's eye, from the feet: the world camera's place, so an aim is on the crosshair, crouched and in the third
// person too (until 21 Dec 110 up always; standing the camera is 118 to 119 up, so the aim ran 8 under the crosshair). In
// first person sideways nothing, and the height kept through the head's bob and breath (6 either way), else gliding to
// the camera's. EyeTick once a frame.
float g_eyeOff[3] = {0.f, 0.f, 118.f};
void EyeTick(void* p)
{
    const char* wc = WorldCamera();
    if (!wc || ((const UInt8*)p)[0x64D])  // +0x64D: the idle vanity camera's third person, no aim
        return;
    const float *pp = RefPos(p), *cam = (const float*)(wc + 0x8C);
    const float d[3] = {cam[0] - pp[0], cam[1] - pp[1], cam[2] - pp[2]};
    const float flat = d[0] * d[0] + d[1] * d[1];
    const bool third = *((const UInt8*)p + 0x64B) != 0;  // the byte UpdateActivatePick (0x0070bc20) asks (0x00524d10)
    // the camera is elsewhere (a load, a cutscene, a test's camera): as it was
    if (!(d[2] > 10.f && d[2] < (third ? 1000.f : 200.f)) || !(flat < (third ? 1000.f * 1000.f : 60.f * 60.f)))
        return;
    static bool gliding = true;
    if (third)
    {
        g_eyeOff[0] = d[0], g_eyeOff[1] = d[1], g_eyeOff[2] = d[2], gliding = true;
        return;
    }
    g_eyeOff[0] = g_eyeOff[1] = 0.f;
    const float off = d[2] - g_eyeOff[2];
    if (fabsf(off) > 6.f)
        gliding = true;
    if (gliding)
        g_eyeOff[2] += off * 0.25f, gliding = fabsf(off) > 0.5f;
}
inline void EyePos(void* p, float out[3])
{
    for (int i = 0; i < 3; ++i)
        out[i] = RefPos(p)[i] + g_eyeOff[i];
}

inline void* EngineLookupForm(UInt32 id) { return ((void* (*)(UInt32))0x004839C0)(id); }

// NVWorkshop.esp's own records (the components, tools/components_esp.py) are named in the data files with load slot FE
// (FE00F000...): New Vegas orders plugins by file date, so the esp's slot differs between installs. ModID turns FE into
// the slot the game gave the esp (FileSlotNow); LookupForm takes both. Other ids pass through.
int FileSlotNow(const char* name)
{
    void* dh = *(void**)0x011C3F2C;
    if (!dh || !name)
        return -1;
    const int n = (int)((UInt32(__thiscall*)(void*))0x0051f550)(dh);
    for (int i = 0; i < n && i < 255; ++i)
        if (const char* f = (const char*)((void*(__thiscall*)(void*, int))0x00465010)(dh, i))
            if (_stricmp(f + 0x20, name) == 0)
                return i;
    return -1;
}
inline int EspSlot()
{
    static int slot = -1;  // -2: the game has read its files and the esp isn't one of them (the list never changes after that)
    if (slot == -1)
    {
        slot = FileSlotNow("NVWorkshop.esp");
        if (void* dh = slot < 0 ? *(void**)0x011C3F2C : nullptr; dh && ((UInt32(__thiscall*)(void*))0x0051f550)(dh))
            slot = -2;
    }
    return slot < 0 ? -1 : slot;
}
inline UInt32 ModID(UInt32 id)
{
    if ((id >> 24) != 0xFE)
        return id;
    int s = EspSlot();
    return s < 0 ? id : ((UInt32)s << 24) | (id & 0xFFFFFFu);
}
// D9 (the creator, 20 Dec: the tables built on the player's machine, no patch required): a table names each file's forms
// by the slot the file had where the table was built; its "@file SLOT NAME" lines (tools/clutterfile.py) say which file
// that was. FileMap turns such an id into the slot the file has in this game (TESDataHandler 0x011C3F2C:
// GetCompiledFileCount 0x0051f550, GetCompiledFileByIndex 0x00465010; TESFile +0x20 its name), or 0 when the file
// isn't loaded: a row for a DLC or patch the player doesn't have is dropped, never read as another file's form. FE (the
// mod's own esp) goes through ModID. A table without @file lines keeps its ids as written.
// The mod's own file next to a save is written whole or not at all (the review, 21 Dec: opened with "w" in place, a
// crash or a full disk mid-save left one cut short, and the settlers after the cut belonged to nobody): written to
// <path>.tmp, then renamed over the old one, which stays when anything failed (keep: as <path>.bak also when it worked).
FILE* SideOpen(const std::string& path) { return fopen((path + ".tmp").c_str(), "wb"); }
bool SideClose(FILE* f, const std::string& path, bool keep = false)
{
    const bool bad = fflush(f) != 0 || ferror(f) != 0;
    const std::string tmp = path + ".tmp";
    if ((fclose(f) != 0) | bad)
    {
        Log("save: %s couldn't be written whole: the one before it is kept", path.c_str());
        remove(tmp.c_str());
        return false;
    }
    if (keep && !MoveFileExA(path.c_str(), (path + ".bak").c_str(), MOVEFILE_REPLACE_EXISTING))
        Log("save: %s couldn't be kept as .bak (error %lu)", path.c_str(), (unsigned long)GetLastError());
    if (MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    Log("save: %s couldn't replace the one before it (error %lu)", path.c_str(), (unsigned long)GetLastError());
    return false;
}

struct FileMap
{
    int slot[256];
    int files = 0, missing = 0;
    FileMap()
    {
        for (int i = 0; i < 256; ++i)
            slot[i] = i;
    }
    // "@file 0A YUP - Base Game + All DLC.esm": true when the line was one (the name may have spaces)
    bool Line(const std::string& s)
    {
        if (s.rfind("@file ", 0) != 0 || s.size() < 10)
            return false;
        const int from = (int)strtoul(s.substr(6, 2).c_str(), nullptr, 16);
        const std::string name = s.substr(9);
        const int now = FileSlotNow(name.c_str());
        if (from >= 0 && from < 0xFE)
            slot[from] = now;
        ++files;
        if (now < 0)
            ++missing;
        return true;
    }
    UInt32 operator()(UInt32 id) const
    {
        const UInt32 hi = id >> 24;
        if (hi == 0xFE)
            return ModID(id);
        if (hi == 0xFF)
            return id;
        return slot[hi] < 0 ? 0 : ((UInt32)slot[hi] << 24) | (id & 0xFFFFFFu);
    }
    UInt32 Hex(const std::string& t) const { return (*this)((UInt32)strtoul(t.c_str(), nullptr, 16)); }
};
// (12 to 25 Dec a created id's form counted only if its memory was readable, its vtable in the exe and its id its own: the
// form map named freed forms. What broke them was the game's marker bug, FixMarkerNode: no lookup has been turned away
// since that fix, audit/AUDIT.md "freed-ff-guard". The test build still looks for one: refs::Tick.)
// listcheck (test builds): the ring of recent steps, printed with the first freed form each check finds
namespace lchk
{
void Step(const char* fmt, ...);
void DumpSteps(const char* why);
void DumpActorFrees();
}  // namespace lchk

namespace ffguard
{
struct Span
{
    uintptr_t lo = 0, hi = 0;
    DWORD tick = 0;
};
thread_local Span t_ok[4];
thread_local int t_next = 0;

// [p, p+n) committed and readable: VirtualQuery, its answer kept for 50 ms
inline bool Readable(uintptr_t p, size_t n)
{
    if (p + n < p)  // past the top of the address space
        return false;
    const DWORD now = GetTickCount();
    for (const Span& s : t_ok)
        if (s.hi && p >= s.lo && p + n <= s.hi && now - s.tick < 50)
            return true;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void*)p, &mi, sizeof mi) || mi.State != MEM_COMMIT)
        return false;
    if (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS))
        return false;
    if (!(mi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                        PAGE_EXECUTE_WRITECOPY)))
        return false;
    const uintptr_t lo = (uintptr_t)mi.BaseAddress, hi = lo + mi.RegionSize;
    t_ok[t_next] = {lo, hi, now};
    t_next = (t_next + 1) & 3;
    return p + n <= hi || Readable(hi, p + n - hi);  // a form across two regions: the next one too
}

inline bool InExe(uintptr_t p)
{
    static uintptr_t lo = 0, size = 0;
    if (!size)
    {
        const char* b = (const char*)GetModuleHandleA(nullptr);
        lo = (uintptr_t)b, size = ((const IMAGE_NT_HEADERS*)(b + ((const IMAGE_DOS_HEADER*)b)->e_lfanew))->OptionalHeader.SizeOfImage;
    }
    return p - lo < size;
}
// a form's memory still holds it: a class of the game's own, and its id
inline bool Holds(const void* f, UInt32 id) { return InExe(*(const uintptr_t*)f) && FormID(f) == id; }
#ifdef NVWS_TESTBUS
std::mutex g_seenLock;
std::vector<UInt32> g_seen;
int g_skipped = 0;
inline bool Live(void* f, UInt32 id)
{
    const uintptr_t p = (uintptr_t)f;  // readable through a ref's position (+0x30) and cell (+0x40)
    return !(p & 3) && p >= 0x10000 && Readable(p, 0x48) && Holds(f, id);
}

void Skipped(UInt32 id, void* f)
{
    std::lock_guard<std::mutex> lk(g_seenLock);
    ++g_skipped;
    if (std::find(g_seen.begin(), g_seen.end(), id) != g_seen.end() || g_seen.size() >= 256)
        return;
    g_seen.push_back(id);
    Log("ffguard: %08X maps to %p, not a live form (freed or reused memory)", id, f);
    lchk::DumpSteps("ffguard");
}
#endif
}  // namespace ffguard

inline void* LookupForm(UInt32 id) { return EngineLookupForm(ModID(id)); }

// A kept ref id's form, only if it is still a reference (REFR..PFLA, 0x3A-0x40): a freed FF id can be given to a form
// of another type (Get3D below), whose +0x20 is no base form, so BaseForm on it reads anything (20).
inline void* RefByID(UInt32 id)
{
    void* f = id ? LookupForm(id) : nullptr;
    return f && nvws::refs::IsRefType(FormType(f)) ? f : nullptr;
}

// 52d (lead 2 of the load-crash audit, 11 Dec): the ref to delete by a stored form id. Once the engine frees a created
// ref (a non-persistent one a cell reset takes, a body it cleans up) its FF id goes to the next form it creates, so a
// Disable and MarkForDelete by the old id would delete a form someone else owns, whose 3D the engine then frees a
// second time. Returned only while the id still names what was stored: a reference (REFR..PFLA) carrying that id,
// whose base `ok(ref, base)` accepts (the base stored with the id, or the one kind of base that site ever places), not
// already deleted. A freed id that names nothing, and our own ref already deleted, give nullptr quietly. A form of
// another kind gives nullptr, is logged once per id and counted (ws_delete_mismatch). The caller drops the id either
// way. A helper every delete site needs, so it is here rather than in a feature's file.
int g_deleteMismatch = 0;
std::vector<UInt32> g_deleteMismatchLogged;
template <class Ok>
void* StoredRef(UInt32 id, const char* what, Ok&& ok)
{
    void* f = id ? LookupForm(id) : nullptr;
    if (!f)
        return nullptr;
    void* r = nvws::refs::IsRefType(FormType(f)) ? f : nullptr;
    void* b = r ? *(void**)((char*)r + 0x20) : nullptr;
    if (r && b && FormID(r) == id && ok(r, b))
        return (*(UInt32*)((char*)r + 0x08) & 0x20) ? nullptr : r;  // deleted already: nothing more to do
    ++g_deleteMismatch;
    if (std::find(g_deleteMismatchLogged.begin(), g_deleteMismatchLogged.end(), id) == g_deleteMismatchLogged.end())
    {
        g_deleteMismatchLogged.push_back(id);
        Log("delete guard: %s %08X not deleted: the id now names a form of type %02X, id %08X, base %08X (52d)", what,
            id, (unsigned)FormType(f), FormID(f), b ? FormID(b) : 0);
    }
    return nullptr;
}
// the same, for a site that stored the base's id (0: a record from before 52d, any base)
inline void* StoredRefOf(UInt32 id, UInt32 base, const char* what)
{
    return StoredRef(id, what, [base](void*, void* b) { return !base || FormID(b) == base; });
}

// nvws::refs::NewRef with a log line when more than one ref is new (24, review20 N2: never expected; the highest is
// kept, the others are left as they are). who: the caller, for the line. 27 (review22 N4): the line names every new id,
// since with reused ids the highest can be the wrong one.
inline UInt32 PickNewRef(const char* who, UInt32 base, const std::vector<unsigned>& before,
                         const std::vector<unsigned>& after)
{
    const std::vector<unsigned> n = nvws::refs::NewRefs(before, after);
    const UInt32 id = n.empty() ? 0 : n.back();
    if (n.size() > 1)
    {
        std::string ids;
        for (size_t i = 0; i < n.size() && i < 8; ++i)
        {
            char b[12];
            snprintf(b, sizeof b, "%s%08X", i ? ", " : "", n[i]);
            ids += b;
        }
        Log("%s: %d new refs of %08X (%s%s), not 1: kept %08X", who, (int)n.size(), base, ids.c_str(),
            n.size() > 8 ? ", ..." : "", id);
    }
    return id;
}

inline void* Get3D(void* ref)
{
    // References only (REFR, ACHR, ACRE, PMIS, PGRE, PBEA, PFLA: 0x3A-0x40). An id kept from a deleted ref (the lists of
    // placed refs keep them) can be given to a form of another type, whose vtable slot 116 is something else: one
    // returning a float left it on the x87 stack every frame, and the floating point after it (the held piece's box)
    // came out NaN (10 Dec).
    if (!ref || !nvws::refs::IsRefType(FormType(ref)))
        return nullptr;
    typedef void*(__thiscall * Fn)(void*);
    return ((Fn)(*(void***)ref)[116])(ref);  // vtable +0x1D0
}

// NavMeshObstacleManager
inline void* GetNavMeshObstacleManager() { return ((void*(__cdecl*)())0x006c0720)(); }
inline void AddObstacleReference(void* mgr, void* ref)
{
    ((void(__thiscall*)(void*, void*))0x006c0f10)(mgr, ref);
}
inline void RemoveObstacleReference(void* mgr, void* ref)
{
    ((void(__thiscall*)(void*, void*))0x006c0dc0)(mgr, ref);
}
inline void AddGeneralObstacleReference(void* mgr, void* ref)
{
    ((void(__thiscall*)(void*, void*))0x006c0c30)(mgr, ref);
}

// 52g (A's reading of the turret crash, 11 Dec): what the obstacle manager holds of a ref, read under the manager's own
// CRITICAL_SECTION (+0; its update on AI thread 1, 0x006c3640, holds it). +0x2C: the new-reference list (a BSSimpleList,
// head node inline: {ref, next}; 0x006c0c30 adds a ref once, after 0x005f65d0), which the update's ProcessAddedRefs
// (0x006c45e0) walks reading each ref's 3D until the ref has obstacle data: one never gets it (a creature) stays listed.
// +0x1C: the map of obstacles by form id (NiTMapBase::GetAt 0x006c62d0 hands back a NiPointer, its count put back).
// +0x34: form ids queued for removal at the next update (a BSSimpleList of ids). The engine takes a ref off itself (the
// destructor 0x0055aacf, Set3D(null)) only for a base with the obstacle flag 0x02000000, none of ours.
struct ObstacleState
{
    int listed = 0;      // entries on +0x2C (addresses compared, nothing read through them)
    bool mapped = false; // in the map +0x1C
    bool queued = false; // its id on +0x34
};
inline int CountOn(void* list, UInt32 item)
{
    int n = 0, k = 0;
    for (UInt32* node = (UInt32*)list; node && k < 65536; node = (UInt32*)(uintptr_t)node[1], ++k)
        n += item && node[0] == item;
    return n;
}
ObstacleState ObstacleOf(void* mgr, void* ref)
{
    ObstacleState s;
    if (!mgr || !ref)
        return s;
    EnterCriticalSection((CRITICAL_SECTION*)mgr);
    s.listed = CountOn((char*)mgr + 0x2C, (UInt32)(uintptr_t)ref);
    void* o = nullptr;
    s.mapped = ((bool(__thiscall*)(void*, UInt32, void**))0x006c62d0)((char*)mgr + 0x1C, FormID(ref), &o) && o;
    if (o)
        InterlockedDecrement((volatile LONG*)((char*)o + 4));
    s.queued = CountOn((char*)mgr + 0x34, FormID(ref)) > 0;
    LeaveCriticalSection((CRITICAL_SECTION*)mgr);
    return s;
}
// ref off the new-reference list with the engine's removal (0x006c0c80: the first match off +0x2C; it reads only the
// form id, so it works after Disable, and is a no-op for a ref that isn't listed), under the lock, while the list still
// holds it, at most 8 times. Logs and counts (ws_build_obs_unlisted) when it took anything off.
int g_obsUnlisted = 0;
int UnlistObstacle(void* ref)
{
    void* mgr = ref ? GetNavMeshObstacleManager() : nullptr;
    if (!mgr)
        return 0;
    EnterCriticalSection((CRITICAL_SECTION*)mgr);
    int n = 0;
    for (; n < 8 && CountOn((char*)mgr + 0x2C, (UInt32)(uintptr_t)ref) > 0; ++n)
        ((void(__thiscall*)(void*, void*))0x006c0c80)(mgr, ref);
    const int left = CountOn((char*)mgr + 0x2C, (UInt32)(uintptr_t)ref);
    LeaveCriticalSection((CRITICAL_SECTION*)mgr);
    if (n)
    {
        g_obsUnlisted += n;
        Log("obstacles: %08X was on the manager's new-reference list: taken off (%d call(s)%s) (52g)", FormID(ref), n,
            left ? ", still listed" : "");
    }
    return n;
}
inline bool IsActorRef(void* ref) { return ref && (FormType(ref) == 0x3B || FormType(ref) == 0x3C); }  // ACHR, ACRE

#include "ws_patches.inc"
#include "ws_refs.inc"

// Walk NiAVObject tree and inspect/modify all bhkCollisionObject collision layers.
// bhkCollisionObject+0x10 = bhkWorldObject*; bhkWorldObject+0x08 = hkpWorldObject*;
// hkpWorldObject+0x10 = hkpCollidable; hkpCollidable+0x1C = UInt32 collisionFilterInfo (layer = low 7 bits).
template <class Fn>
void WalkNiTree(char* obj, int depth, Fn&& fn)
{
    if (!obj || depth > 40)
        return;
    fn(obj);
    // Check NiNode via vtable slot 3 (GetAsNiNode, offset 0x0C)
    typedef void*(__thiscall * AsNodeFn)(void*);
    void* asNode = ((AsNodeFn)(*(void***)obj)[3])(obj);
    if (asNode)
    {
        char** kids = *(char***)(obj + 0xA0);
        UInt16 count = *(UInt16*)(obj + 0xA6);
        for (UInt16 i = 0; kids && i < count; ++i)
            WalkNiTree(kids[i], depth + 1, fn);
    }
}

struct ColStats
{
    int count = 0;
    int firstLayer = -1;
    int pickable = 0;  // bodies a pick ray (layer 6) meets: not TRANSPARENT 3 or NONCOLLIDABLE 15 (InitializeSelectionMasks
                       // 0x00c828f0, SetSelectionMask(6, 3, false)); review A3, 20 Dec: the water tank lid's only body is on 3
    int moving = 0;    // bodies on layer 2, the animated statics'
};

ColStats InspectOrSetLayers(void* ref, int newLayer = -1)
{
    ColStats st;
    void* root = Get3D(ref);
    if (!root)
        return st;
    WalkNiTree((char*)root, 0, [&](char* node) {
        // NiAVObject+0x1C = NiPointer<NiCollisionObject>
        char* col = *(char**)(node + 0x1C);
        if (!col)
            return;
        char* bhkWo = *(char**)(col + 0x10);
        if (!bhkWo)
            return;
        char* hkpWo = *(char**)(bhkWo + 0x08);
        if (!hkpWo)
            return;
        UInt32* filterPtr = (UInt32*)(hkpWo + 0x2C);
        int layer = (int)(*filterPtr & 0x7Fu);
        if (st.firstLayer < 0)
            st.firstLayer = layer;
        if (newLayer >= 0 && newLayer < 128)
            *filterPtr = (*filterPtr & ~0x7Fu) | (UInt32)(newLayer & 0x7F);
        st.count++;
        if (layer != 3 && layer != 15)
            st.pickable++;
        st.moving += layer == 2;
    });
    return st;
}

// What is held, and what goes along on it, has no collision meanwhile, as in Fallout 4: UpdateActiveEdit (0x14020b9e0)
// takes the held ref's bodies out of the world (RemoveObjects 0x141d70d60) and 0x14020efd0 those of what is stacked on it;
// MakeReferenceStatic (0x1401fb390) puts them back at the placing. With them on, a held turret pushed a built one (the
// creator's playtest, 21 Dec: "I can actually get it to like bump into and move the turret I already placed down"; the
// lab: 146 units in eight moves), and a held crate shoved a standing turret 193 units (25 Dec). Here by New Vegas's own
// switch for a body, 0x00c85d20 (its bullets' and grenades'): bit 0x4000 of the filter word, which the collision filter's
// compare (0x00c84740) refuses in any pair, and Havok goes over the pairs the body is in. The bodies: the 3D's own and an
// actor's character controller's (0x009306d0, +0x594: 0x0070c440 reads its filter there). Asked every frame of the hold
// (a ref's 3D may be made again); returns how many bodies.
int Collision(void* ref, bool on)
{
    int n = 0;
    auto body = [&](char* wo) {
        char* hkp = wo ? *(char**)(wo + 0x08) : nullptr;
        if (!hkp)
            return;
        if (!(*(UInt32*)(hkp + 0x2C) & 0x4000u) != on)
            ((void(__thiscall*)(void*, bool))0x00c85d20)(wo, on);
        ++n;
    };
    if (void* root = ref ? Get3D(ref) : nullptr)
        WalkNiTree((char*)root, 0, [&](char* node) {
            if (char* col = *(char**)(node + 0x1C))
                body(*(char**)(col + 0x10));
        });
    if (IsActorRef(ref))
        if (char* cc = (char*)((void*(__thiscall*)(void*))0x009306d0)(ref))
            body(*(char**)(cc + 0x594));
    return n;
}

// The last ray's hit: its hkpCollidable and the shape key inside it (hkpShapeRayCastOutput::m_shapeKeys[0], +0x20 of the
// output at +0x30 of the pick), for the material of what was hit (ws_surface.inc). Read right after the ray.
struct LastPick
{
    const void* collidable = nullptr;
    UInt32 shapeKey = 0xFFFFFFFFu;
};
LastPick g_lastPick;

float g_rayUp = 1.f;  // how level the last ray's hit is: its normal's z (hkpShapeRayCastOutput::m_normal, +0x30 of the pick)
// Havok raycast helper (exact same bhkPickData pattern as modlab.cpp::Ground)
bool Raycast(void* ignoreActor, const float from[3], const float to[3], float hitOut[3], int* layerOut = nullptr,
             void** hitCollidableOut = nullptr)
{
    void* tes = *(void**)0x011DEA10;
    if (!tes || !ignoreActor)
        return false;
    alignas(16) char pick[0xC0] = {};  // 16-aligned only because build.sh passes -mstackrealign (51l)
#ifdef NVWS_TESTBUS
    // 51l: the engine's SSE reads this buffer; off 16 it faults (NVAC, where installed, hides it). Read back through a
    // volatile: the compiler takes alignas at its word and would fold the test away.
    static bool s_rayTold = false;
    volatile UInt32 pickAt = (UInt32)pick;
    const UInt32 pickOff = pickAt & 15u;
    if (pickOff && !s_rayTold)
    {
        s_rayTold = true;
        Log("ray: buffer misaligned by %u (51l)", pickOff);
    }
#endif
    ((void*(__thiscall*)(void*))0x004a3c20)(pick);
    UInt32 own = 0;
    ((void*(__thiscall*)(void*, UInt32*))0x00931ed0)(ignoreActor, &own);
    *(UInt32*)(pick + 0x24) = (own & 0xFFFF0000u) | 6;
    ((void(__thiscall*)(void*, const float*))0x004a3da0)(pick, from);
    ((void(__thiscall*)(void*, const float*))0x004a3eb0)(pick, to);
    ((void(__thiscall*)(void*, void*))0x00458420)(tes, pick);
    float f = *(float*)(pick + 0x40);
    if (!(f >= 0.f && f < 1.f))
        return false;
    hitOut[0] = from[0] + (to[0] - from[0]) * f;
    hitOut[1] = from[1] + (to[1] - from[1]) * f;
    hitOut[2] = from[2] + (to[2] - from[2]) * f;
    g_rayUp = fabsf(*(const float*)(pick + 0x38));
    const char* hit = *(const char**)(pick + 0x80);
    g_lastPick.collidable = hit, g_lastPick.shapeKey = *(const UInt32*)(pick + 0x50);
    if (hitCollidableOut)
        *hitCollidableOut = (void*)hit;
    if (layerOut)
        *layerOut = hit ? (int)(*(const UInt32*)(hit + 0x1C) & 0x7F) : -1;
    return true;
}

// The ground at (x, y): a ray down from refZ + 2000. A land hit (layer 17) asks TES for the land height there
// (0x004572e0): just over it, the hit snaps down onto it (nvws::daily::SnapToLand); onLandOut (31, review25 R2): the
// hit is the land itself, not a rock mesh over it (nvws::daily::OnLand). snapLand false (31, R1): no land height,
// onLand false. That call faulted on cells away from the player (9898eedce37), so callers whose spot can be at the
// loaded area's edge pass false.
bool GroundAt(void* actor, float x, float y, float refZ, float* zOut, int* layerOut = nullptr,
              bool* onLandOut = nullptr, bool snapLand = true)
{
    if (onLandOut)
        *onLandOut = false;
    float from[3] = {x, y, refZ + 2000.f};
    float to[3] = {x, y, refZ - 4000.f};
    float hit[3] = {};
    int layer = -1;
    if (!Raycast(actor, from, to, hit, &layer))
        return false;
    void* tes = *(void**)0x011DEA10;
    float z = hit[2];
    float land = 0.f;
    const bool got = snapLand && layer == nvws::daily::kLayerLand && tes &&
                     ((bool(__thiscall*)(void*, const float*, float*))0x004572e0)(tes, hit, &land);
    if (onLandOut)
        *onLandOut = nvws::daily::OnLand(layer, got, z, land);
    if (nvws::daily::SnapToLand(layer, got, z, land))
        z = land;
    *zOut = z;
    if (layerOut)
        *layerOut = layer;
    return true;
}

// The refs a console command moved in the last few frames, and when (g_frame). With more than one hardware thread the
// game doesn't run SetPos, SetAngle, SetScale and MoveTo at once: it queues them by the ref's form id (0x0087a8b0) and
// the main loop runs the queue later in the frame (0x0087b990). The ref must still have its id by then: Stewie Tweaks
// hands a freed id out again at once (it replaces GetNextID 0x00469800), and on 23 Dec a turret's queued SetPos ran on
// the navmesh that had taken the id of its held ref, deleted in between (a crash). build::DeleteRef frees these later.
UInt32 g_frame = 0;
std::map<UInt32, UInt32> g_movedAt;
const UInt32 kMoveFrames = 4;
// A load doesn't empty that queue: a move asked for in the load's own frame runs after it, on whatever has the id now
// (24 Dec: a piece in hand while a quicksave loads; its id had gone to a person's record, and SetPos read a place that
// isn't there: a crash without New Vegas Anti Crash). Ids moved just before a load, until the queue has run after it.
std::map<UInt32, UInt32> g_staleMoves;  // id -> the frame it is let go at (build::Tick)
bool MovedLately(UInt32 id)
{
    auto it = g_movedAt.find(id);
    return it != g_movedAt.end() && g_frame - it->second < kMoveFrames;
}

// Console command helper
bool RunCmd(void* ref, const char* fmt, ...)
{
    if (!g_console || !g_console->RunScriptLine2)
        return false;
    if (ref && (!strncmp(fmt, "SetPos", 6) || !strncmp(fmt, "SetAngle", 8) || !strncmp(fmt, "SetScale", 8) ||
                !strncmp(fmt, "MoveTo", 6)))
        g_movedAt[FormID(ref)] = g_frame, g_staleMoves.erase(FormID(ref));
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    // JIP LN's SetLinkedRef with no reference takes a link off by putting back the one it first saw on that thing; after a
    // load that is the one the save kept, ours, and nothing changes (24 Dec: a companion hired again went on having the
    // workbench as its link), and asked again it does nothing at all. Then the game's own way: its extra data goes.
    void* const link = ref && !strcmp(fmt, "SetLinkedRef") ? ((void*(__thiscall*)(void*))0x00569b80)(ref) : nullptr;
    const bool ok = g_console->RunScriptLine2(buf, (TESObjectREFR*)ref, true);
    if (link && ((void*(__thiscall*)(void*))0x00569b80)(ref) == link)
        ((void(__thiscall*)(void*, UInt32))0x00410140)(((void*(__thiscall*)(void*))0x005d43c0)(ref), 0x51);  // ExtraLinkedRef
    return ok;
}

// Move a thing to (x, y, z) and yaw (degrees), upright, now: by what the console's SetPos and SetAngle end in, 0x005c0740
// (the ref's place, an actor's controller, its 3D, the bodies under it 0x00c6bd00, NiNode::Update) and 0x005c0b10 (the
// same for a turn), each called once with the other numbers set before it. The console itself only queues SetPos for later
// in the frame when there is more than one hardware thread (0x005c05f0; g_movedAt above). X and Y are levelled: PlaceAtMe
// gives a new ref the placer's whole rotation, pitch included.
void MoveStaticRef(void* ref, float x, float y, float z, float yawDeg)
{
    if (!ref)
        return;
    const float to[3] = {x, y, z};
    ((void(__thiscall*)(void*, const float*))0x00575830)(ref, to);
    ((void(__thiscall*)(void*, float))0x00575770)(ref, 0.f);  // X
    ((void(__thiscall*)(void*, float))0x005757a0)(ref, 0.f);  // Y
    ((void(__cdecl*)(void*, int, float))0x005c0740)(ref, 'Z', z);
    ((void(__cdecl*)(void*, int, float))0x005c0b10)(ref, 'Z', yawDeg);
}

// ---------------------------------------------------------------------------------------------------
// A bug of the game's own, fixed (21 Dec): every marker placed beside the player, or loaded there from a save, wrote over
// the memory next to it. PlaceObjectReference (0x004698a0) gives a ref of nine marker bases (XMarker 0x3B, XMarkerHeading
// 0x34, ...) in an attached cell a bare NiNode, 0xAC bytes (0x00469dc6), and Set3D (0x005702e0) then stores the ref's
// address at node+0xCC (0x0056c7d0): a BSFadeNode's field, 0x20 past that node's end, +0x18 of the next heap block. A
// save with a marker in it died in about one load of eight (a texture task's heap number was hit), with this mod or
// without. The node is given a BSFadeNode's room (0xE4), so the address lands in its own block. Our switches that are off
// and a settler's Move spot are XMarkers; other mods' markers are safe with it too. One byte, only over the game's own.
void FixMarkerNode()
{
#ifdef NVWS_TESTBUS
    for (const char* f : {"LLBus\\markerbug", "LLBus\\bare"})  // left as the game has it, for an A/B
        if (GetFileAttributesA((g_dir + f).c_str()) != INVALID_FILE_ATTRIBUTES)
            return Log("marker nodes: left as the game has them (%s)", f);
#endif
    static const UInt8 want[6] = {0x68, 0xAC, 0x00, 0x00, 0x00, 0xE8};  // push 0ACh; call operator new
    static const UInt8 put[6] = {0x68, 0xE4, 0x00, 0x00, 0x00, 0xE8};
    if (patches::Bytes(0x00469DC6, want, put, 6, "loading a save that has a switch turned off can crash the game"))
        Log("marker nodes: given the room Set3D writes in (0xE4)");
}

// ---------------------------------------------------------------------------------------------------
// A crash of the game's own, fixed (23 Dec): two actors chatting share one DialoguePackage (type 0x1C) that holds both by
// address. When the player leaves, ProcessLists::0x0096EB40 deletes the created actors of its list (+0x78) one by one, and
// an actor whose process went first doesn't end its talk (0x008B1070 does nothing without one), so its partner's
// destructor (0x0087DCB0, 0x00881680) ends it through freed memory (0x008B129A, 0x008B130B). Vanilla raiders do it too; a
// raid puts a dozen talkative ones in one place. The talks are ended first, by the same call, while both still exist.
int g_talksEnded = 0;
void EndTalk(void* a)
{
    if (!IsActorRef(a))  // DropRef comes here with every piece: a plain ref ends at +0x68, what follows isn't its own
        return;
    void* proc = *(void**)((char*)a + 0x68);
    if (!proc)
        return;
    auto talk = [proc](int slot) {  // its running package (+0x20C), or its own (+0x22C), as 0x008B1070 looks
        void* pkg = ((void*(__thiscall*)(void*))(*(void***)proc)[slot / 4])(proc);
        return pkg && *((signed char*)pkg + 0x20) == 0x1C;
    };
    if (!talk(0x20C) && !talk(0x22C))
        return;
    ((void(__thiscall*)(void*))(*(void***)a)[0x288 / 4])(a);
    ++g_talksEnded;
}
// ... and whoever still talks with a, from their side (25 Dec, edge_test: a settler freed while a stranger said hello; the
// stranger's update called through them, 0x008EC460 from 0x008F1313, and the game was gone, NVAC or not). A hello (topic
// 0xEF) ended from one side takes the package from that one alone and returns (0x008B1266): the other's still holds both,
// and the game's own clearing (0x0096F600) looks only at the one listened to (+0xB4), not the speaker (+0xB0). A
// settler whose own package was taken off first has no talk to end at all.
bool TalkOf(void* b, void* a)  // b's running package, or its own, is a talk with a
{
    void* proc = b ? *(void**)((char*)b + 0x68) : nullptr;
    for (int slot : {0x20C, 0x22C})
    {
        char* pkg = proc ? (char*)((void*(__thiscall*)(void*))(*(void***)proc)[slot / 4])(proc) : nullptr;
        if (pkg && *((signed char*)pkg + 0x20) == 0x1C && (*(void**)(pkg + 0xB0) == a || *(void**)(pkg + 0xB4) == a))
            return true;
    }
    return false;
}
template <class Fn> void ForEachInProcess(Fn&& fn)  // the game's process lists: the actors by how closely they are run, 0 high to 3 low
{
    char* arr = (char*)0x011E0E80 + 4;
    for (unsigned i = 0; i < ((unsigned(__thiscall*)(void*, int))0x005BE5C0)(arr, 3); ++i)
        if (void* b = ((void*(__thiscall*)(void*, unsigned))0x00968670)(arr, i))
            if (IsActorRef(b))
                fn(b);
}
int g_partners = 0;
void EndTalksWith(void* a)
{
#ifdef NVWS_TESTBUS
    if (GetFileAttributesA((g_dir + "LLBus\\talkbug").c_str()) != INVALID_FILE_ATTRIBUTES)
        return;  // for an A/B
#endif
    if (!IsActorRef(a))
        return;
    ForEachInProcess([a](void* b) {
        if (b == a || !TalkOf(b, a))
            return;
        ((void(__thiscall*)(void*))(*(void***)b)[0x288 / 4])(b);
        ++g_talksEnded, ++g_partners;
        const bool still = TalkOf(b, a);
        if (still)
            ((void(__thiscall*)(void*, int))0x00881680)(b, 0);  // its package ended as the game ends one when an actor goes
        Log("talkers: %08X was still talking with %08X, who goes: ended%s", FormID(b), FormID(a),
            !still ? "" : TalkOf(b, a) ? ", NOT gone" : " with its package");
    });
}
// The same when a save is loaded, or the game left for the main menu: BGSSaveLoadGame (0x00848E70, 0x0084A9F0) deletes the
// created actors one by one too (24 Dec: a load right after a raid, two raiders chatting; the lab's crash of 06:29:34).
void EndAllTalks()
{
    const int before = g_talksEnded;
#ifdef NVWS_TESTBUS
    if (GetFileAttributesA((g_dir + "LLBus\\talkbug").c_str()) != INVALID_FILE_ATTRIBUTES)
        return Log("talkers: left as the game has them (LLBus\\talkbug)");  // for an A/B
#endif
    char* arr = (char*)0x011E0E80 + 4;  // the actors by how closely they are run: 0 high to 3 low
    for (int level = 0; level < 4; ++level)
    {
        const unsigned head = ((unsigned(__thiscall*)(void*, int))0x005DE0F0)(arr, level);
        const unsigned tail = ((unsigned(__thiscall*)(void*, int))0x005BE5C0)(arr, level);
        for (unsigned i = head; i < tail; ++i)
            if (void* a = ((void*(__thiscall*)(void*, unsigned))0x00968670)(arr, i))
                EndTalk(a);
    }
    for (void** n = (void**)((char*)0x011E0E80 + 0x78); n && n[0]; n = (void**)n[1])
        if (FormType(n[0]) == kFormType_Character || FormType(n[0]) == kFormType_Creature)
            EndTalk(n[0]);
    if (g_talksEnded != before)
        Log("talkers: %d talks ended before the game deletes them", g_talksEnded - before);
}
typedef void(__thiscall* DropLeftFn)(void*);
DropLeftFn g_dropLeftOrig = nullptr;
void __fastcall DropLeftHook(void* lists, void*)
{
    void* p = Player();
    if (p && !((bool(__thiscall*)(void*))0x0094DF60)(p))  // (asleep or waiting: the game deletes nothing)
        for (void** n = (void**)((char*)lists + 0x78); n && n[0]; n = (void**)n[1])
        {
            const int t = FormType(n[0]);
            if ((t == kFormType_Character || t == kFormType_Creature) && (FormID(n[0]) >> 24) == 0xFF)
            {
                // an intercom's voice (+0x81, a created actor too) that still speaks: the game keeps it (0x0096EC77)
                const bool voice = *((UInt8*)n[0] + 0x81) != 0;
                if (voice && *(void**)((char*)n[0] + 0x68) && ((bool(__thiscall*)(void*))0x0092F160)(n[0]))
                    continue;
                EndTalk(n[0]);
                if (voice || (*(UInt32*)((char*)n[0] + 8) & 0x20))  // freed in this pass
                    EndTalksWith(n[0]);
            }
        }
    g_dropLeftOrig(lists);
}
// A freed container leaves the loaded cell's list of things with a script in them (24 Dec). A loaded cell lists every ref
// whose base has a script or whose inventory holds an item with one (its loaded data, cell+0xC4, +0x4C; added by
// 0x00574FA0 as the item goes in), and walks that list several times a second for their scripts (0x0054C740). A ref's
// destructor (0x0055A430) empties its extra data, the inventory with it, before it takes it out of its cell
// (0x0055AA80 -> 0x0054CA90), which asks again whether it holds such an item: no longer, so the entry stays, to freed
// memory. The game hardly ever frees a container in a loaded cell; a load in a settlement frees all of ours (a trader's
// box, a workbench, a chest), and the box of a trader who sells such an item was read 127 times after two loads
// (load_quiet_test, nvac.log 0055945A). Here every ref leaves that list first: nothing happens to one that isn't on it.
typedef void(__thiscall* LeaveCellFn)(void*, void*);
LeaveCellFn g_leaveCellOrig = nullptr;
volatile LONG g_leftScripted = 0;  // how many the game would have left behind
void __fastcall LeaveCell(void* cell, void*, void* ref)
{
    if (char* loaded = *(char**)((char*)cell + 0xC4))
    {
        ((void(__thiscall*)(void*))0x00541AC0)(cell);  // the cell's reference lock, as the walk takes it
        bool on = true;
        while (on)  // (a removal takes one entry)
        {
            on = false;
            for (void** n = (void**)(loaded + 0x4C); n && !on; n = (void**)n[1])
                on = n[0] == ref;
            if (on)
                InterlockedIncrement(&g_leftScripted), ((void(__thiscall*)(void*, void*))0x00545590)(cell, ref);
        }
        ((void(__thiscall*)(void*))0x00541AE0)(cell);
    }
    g_leaveCellOrig(cell, ref);
}
void FixFreedContainers()
{
#ifdef NVWS_TESTBUS
    if (GetFileAttributesA((g_dir + "LLBus\\boxbug").c_str()) != INVALID_FILE_ATTRIBUTES)
        return Log("freed containers: left as the game has them (LLBus\\boxbug)");  // for an A/B
#endif
    if (patches::Call(0x0055AA80, 0x0054CA90, (void*)LeaveCell, (void**)&g_leaveCellOrig,
                      "loading a save while in a settlement with a trader can crash the game"))
        Log("freed containers: taken off the cell's list of scripted things before they go");
}

// A thing deleted in the frame of a save is saved on the game's list of things to delete. Now and then it comes back from
// the save without its base, and the game's clean-up (0x005AA720 -> 0x00574400) asks that base for a flag without looking
// whether there is one: a crash without New Vegas Anti Crash (load_quiet_test, one load of thirty, 24 Dec: a trader's box).
// The destructor just after it does look (0x0055A54D). No base, no flag.
int __fastcall BaseHasTerrain(void* base) { return base && (*(UInt32*)((char*)base + 8) & 0x40) ? 1 : 0; }
void FixBaselessDeleted()
{
    if (patches::Own(0x005747B6, 0x00549580, (void*)BaseHasTerrain, "loading a save made just after scrapping something can crash the game"))
        Log("things without a base: the game's clean-up passes over them safely");
}

// The queue's own lookup of the thing to move, turn, scale or send (0x0087BA88, the game's GetFormByID): only a reference
// can be, and not by a move from before a load (g_staleMoves). Nothing found: the game passes over it (0x0087BA97).
void* __cdecl QueuedRef(UInt32 id)
{
    void* f = ((void*(__cdecl*)(UInt32))0x004839C0)(id);
    if (!f)
        return nullptr;
    const UInt8 t = FormType(f);
    const bool ref = t >= 0x3A && t <= 0x40;  // REFR, ACHR, ACRE and the four kinds of projectile (0x39 CELL, 0x41 WRLD)
    if (ref && !g_staleMoves.count(id))
        return f;
    Log("queued move: %08X %s: passed over", id, ref ? "was asked for before the load" : "is no thing in the world any more");
    return nullptr;
}
void FixQueuedMoves()
{
    if (patches::Own(0x0087BA88, 0x004839C0, (void*)QueuedRef, "loading a save with a piece in hand can crash the game"))
        Log("queued moves: none runs on what isn't there any more");
}
void FixLeftTalkers()
{
    static const UInt8 want[9] = {0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x88, 0x00, 0x00, 0x00};  // push ebp; ...; sub esp, 88h
    if (patches::Detour(0x0096EB40, want, sizeof want, (void*)DropLeftHook, (void**)&g_dropLeftOrig,
                        "walking away from raiders who are talking can crash the game"))
        Log("talkers left behind: their talks end before the game deletes them");
}

// Standing turrets pushed aside (the creator, 21 Dec: one turret shoved another; anything that walked into one moved it
// about 4 units). "Can't be pushed" (CREA ACBS 0x08000000, controller flags 0x10004000 at +0x414, 0x00930C70) is read
// only where the walker pushes (0x00C6F569). The turret's own contact callback (0x00C711D0) steps it away from whatever
// touches it, unless that can't be pushed (the test at 0x00C71EA7). Fallout 4's immobile actors have no such step at all
// (SetImmobile, 0x141D993F0). Here: an actor that can't be pushed ignores the contact as well. edi: its controller+0x410.
void FixPushedTurrets()
{
    static const UInt8 want[12] = {0xF7, 0x80, 0x14, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x74, 0x18};
    UInt8* c = (UInt8*)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!c)
        return;
    static const UInt8 body[34] = {0xF7, 0x80, 0x14, 0x04, 0, 0, 0, 0, 0, 0x08,  // test [eax+414h], 8000000h
                                   0x0F, 0x85, 0, 0, 0, 0,                       // jne 00C71EB3 (ignore the contact)
                                   0xF7, 0x47, 0x04, 0, 0, 0, 0x10,              // test [edi+4], 10000000h
                                   0x0F, 0x85, 0, 0, 0, 0,                       // jne 00C71EB3
                                   0xE9, 0, 0, 0, 0};                            // jmp 00C71ECB
    memcpy(c, body, sizeof body);
    *(DWORD*)(c + 12) = 0x00C71EB3 - (DWORD)(c + 16);
    *(DWORD*)(c + 25) = 0x00C71EB3 - (DWORD)(c + 29);
    *(DWORD*)(c + 30) = 0x00C71ECB - (DWORD)(c + 34);
    if (patches::Detour(0x00C71EA7, want, sizeof want, c, nullptr, "turrets can be pushed out of their place"))
        Log("standing turrets: not pushed by what touches them");
}

// ---------------------------------------------------------------------------------------------------
// The placer (51m; nvws::placer, ws_placer_map.h): every PlaceAtMe of ours at a spot lends the player's place and facing
// for the call, as before 51b and as 51d's held placings did. 51b's marker is gone: persistent (PlaceAtMe makes
// XMarkerHeading so), filed by its position and moved by raw writes, it was left filed under cells it wasn't in and
// kept by saves, and those saves crashed on loading. The test build takes the markers old saves hold out once their load
// has settled (Tick, below the features' includes); the release build leaves them (51n: only lab saves hold any, and
// another mod's marker looks much the same).
namespace placer
{
namespace pl = nvws::placer;
#ifdef NVWS_TESTBUS
bool g_sweepDue = false;  // a load whose kept markers haven't been looked for yet
#endif
pl::Hold Held(unsigned* ms, DWORD* key);  // after ws_settlements.inc (settle's clocks)

// PlaceAtMe of baseID at `at`, turned to yawRad, level. Returns RunCmd's result. The player isn't filed by its place,
// so nothing is left behind.
bool PlaceAtMe(UInt32 baseID, const float at[3], float yawRad)
{
    void* p = Player();
    if (!p)
        return false;
    float* pos = RefPos(p);
    float* rot = RefRot(p);
    float keep[3] = {pos[0], pos[1], pos[2]}, keepRot[3] = {rot[0], rot[1], rot[2]};
    pos[0] = at[0], pos[1] = at[1], pos[2] = at[2];
    rot[0] = rot[1] = 0.f, rot[2] = yawRad;
    const bool ok = RunCmd(p, "PlaceAtMe %08X 1", baseID);
#ifdef NVWS_TESTBUS
    lchk::Step("place base %08X at %.0f %.0f %.0f", baseID, at[0], at[1], at[2]);
#endif
    pos[0] = keep[0], pos[1] = keep[1], pos[2] = keep[2];
    rot[0] = keepRot[0], rot[1] = keepRot[1], rot[2] = keepRot[2];
    return ok;
}
}  // namespace placer

// ---------------------------------------------------------------------------------------------------
// Tracked runtime refs + Spike 4 placement hold state

std::mutex g_refLock;
UInt32 g_lastPlacedRefID = 0;
UInt32 g_lastPlacedBaseID = 0;
// 27 (review22 N1): while a hold's capture is pending, every OnRefSet3D of its base (any thread, under g_refLock), so
// the capture picks the id that wasn't there before from all of them, not from whichever event came last. 0: not
// collecting.
UInt32 g_holdSeenBase = 0;
std::vector<unsigned> g_holdSeen;

bool InsideRefBounds(void* ref, const float pt[3], float pad);  // below: a world point in a ref's @bounds box
const std::vector<float>* BoundsOf(void* ref);                    // below: a piece's @bounds (x0 y0 z0 x1 y1 z1)

// The pieces a moved piece carries (build::g_carry: what stands on it, Fallout 4's stacked items): the hold's rays go
// through them, as through the held piece, and FindSnap doesn't snap to them (they ride along with it)
std::vector<UInt32> g_holdCarried;
inline bool HoldCarries(UInt32 id)
{
    return !g_holdCarried.empty() && std::find(g_holdCarried.begin(), g_holdCarried.end(), id) != g_holdCarried.end();
}

// OURS(loose-things), the lead, 25 Dec: what can be picked up, and rubble (the boards NV Destruction lets fall: clutter that
// is no ref, or that names the thing it fell from while some of that still stands), neither carries a piece nor is in its
// way; the hold's rays go through it. Fallout 4 has its rubble on the debris
// layers (19, 20), which none of its workshop masks has; its loose things are clutter there, and a big one stops a piece.
bool LiesLoose(const char* col, void* ref);  // its body's collidable
namespace hold4 { int SnapPlace(void* ref, UInt32 to, float x, float y, float z, float psi); }  // ws_hold.inc

// The pair a hold snapped with last frame (FindSnap's stickiness)
struct SnapKeep
{
    UInt32 ref = 0;
    int a = -1, b = -1;  // the held piece's point, the target's
    // chosen with a turn key (SnapYaws): it stays, closer pairs or not, until the free pose is carried kSnapPinned from
    // where it was then (1: that place isn't noted yet, 2: at px py)
    int pinned = 0;
    float px = 0.f, py = 0.f;
};
// OURS(snap-hold-on) (the creator, 21 Dec: snapping floors "as I walked was really difficult"): a pair snapped with stays until its two
// points are this many times the reach apart, or another pair is within reach and closer by the 8 units. Fallout 4 lets
// go at the reach itself (68): at a run, 290 units a second, a floor carried past another was snapped 0.27 seconds.
const float kSnapHoldOn = 2.f;
const float kSnapPinned = 96.f;

// ws_build_holdfree X Y (tests): the hold's free pose pinned at x y, its height and the crosshair's poses as ever
struct
{
    bool on = false;
    float x = 0.f, y = 0.f;
} g_holdFree;
bool g_holdF4 = true;  // Fallout 4's hold, a fixed distance along the look (ws_build_holdmode 0: at the crosshair's hit)

struct HoldState
{
    bool active = false;
    bool pendingCapture = false;
    UInt32 pendingBaseID = 0;
    std::vector<unsigned> before;  // every ref of this base with 3D before: the new one is the id not in it (24, N3)
    UInt32 refID = 0;
    float dist = 280.f;
    float yawDeg = 0.f;
    float zOffset = 0.f;
    float lastX = 0.f, lastY = 0.f, lastZ = 0.f;
    float lastYaw = 0.f;       // degrees, after snapping
    UInt32 snapTarget = 0;     // ref snapped to on the last update (0 = free)
    bool moved = false;        // lastX.. are where it was put last frame (its collision may still be there)
    bool wasSnapped = false;   // snapped last frame
    bool hadCollision = false;
    int savedLayer = 1;
    DWORD lastTick = 0;
    SnapKeep snapKeep;         // the pair snapped with last frame (FindSnap)
    float snapGap = 0.f;       // how far the free pose's point was from the target's (the trace)
    bool snapUnder = false;    // snapped with all of it under the ground: not to be placed (hold4::SnapPlace)
    unsigned char snapFrom = 0;  // which free pose snapped: 1 on the ground, 2 at the crosshair's height, 3 its origin there
    DWORD turnAt = 0;            // the last frame a turn key turned it
    // Fallout 4's adjust mode (menu session, Wave 14; WorkshopMenu::HandleEvent 0x140befe80, its mouse moves 0x140bf18c0):
    // E held 0.25 s with a piece (build::PlaceKeyPressed) sets adjust; then mouse Y pushes or pulls the piece along the
    // view (UpdateItemHoldDistance), mouse X pans it sideways (UpdateItemPanDistance), C + mouse Y raises or lowers it
    // (UpdateItemVerticalDistance: zOffset, which build's support checks already read), Q recenters
    // (RecenterPlacementRef). The wheel pushes and pulls in or out of it. Reset at each hold's start (HoldBefore).
    bool adjust = false;
    float push = 0.f, pan = 0.f;  // units along the view and to its right, from where the crosshair puts the piece
    int adjusts = 0;              // tests: adjust mode entered
    int refusedSteps = 0;         // tests: push or pan steps taken back (outside the build area)
    float freeX = 0.f, freeY = 0.f, freeZ = 0.f;  // the free pose (on the ground) before snapping
    // Fallout 4's hold (UpdatePlacementHold's free pose): lift is its vertical offset of the held point; grabbed: a
    // placed piece's hold starts from where the piece is (0x14020a7d0)
    float lift = 0.f;
    bool grabbed = false;
    // height over the ground set by hand (adjust mode's C + mouse, ws_build_raise): zOffset counts, under 0 is sunk
    bool heightSet = false;
    float snapDrop = 0.f;    // ... while snapped: how far off the snapped height it stands (a stepped fence)
    float groundZ = 0.f;     // the ground's height the hold used, and whether there was one
    bool groundOk = false;
    float sunk = 0.f;        // how far under groundZ its base is (0 when on or over it)
    bool inEarth = false;    // it stands on or in the ground itself, no deeper than its sink allows (Fallout 4's SinkValid)
    float sinkLimit = 0.f;   // how deep it may be set by hand there (SinkLimitOf; 0 on a built piece)
    bool adjustUsed = false; // adjust mode moved something since E went down
    int noGround = 0;          // 49e: unsnapped, and the ground ray under the piece found nothing this frame; 49f: which
                               // (nvws::benches::NoGround: kNoGroundYet, kNoGroundReach)
    DWORD noGroundAt = 0;      // ... since then (its log line)
    bool noGroundLogged = false;  // 49f: its start was logged, so its end is too
    // Workshop::CastSelection (0x1402152a0, decompiled 20 Dec), its ClampUp branch: a ceiling piece hangs with its top
    // at the ceiling; ceilOk: one was found over the hold this frame, ceilRef what it is (0 a ray hit with no ref)
    bool clampUp = false, ceilOk = false;
    bool forward = false;  // a wall piece (P-WS-AutoPlace, PlacementItemData::Set: ForwardCast, never with ClampUp)
    bool onWall = false;   // ... CastSelection's ForwardCast branch put it on a wall this frame
    int wallHits = 0;      // ... how many of its four rays met something upright
    bool onDoor = false;   // ... but it is a door's leaf
    std::vector<UInt32> hungOn;  // the wall's refs its four rays met, or its ceiling: not in its way (CastSelection's list)
    float ceilZ = 0.f;
    UInt32 ceilRef = 0;
} g_hold;

// At the start of a hold of a new piece of baseID: the refs of the base already there, so the capture takes the one that
// wasn't (nvws::refs::NewRef; FF ids are reused: 20, 24 N3). From
// here the base's 3D events are collected (27, N1). Every start calls it before its PlaceAtMe.
namespace menu
{
bool InBuildArea(float x, float y);  // ws_menu.inc: within the open bench's build area (adjust mode's steps)
void Load();                         // ws_menu.inc: menu.tsv, once
bool KeysElsewhere();                // ws_menu.inc: the console or another menu has the keys
bool InStructures(UInt32 baseID);    // ws_menu.inc: a piece of the Structures menu (walls, floors, fences...)
bool WorkshopOpen();  // ws_menu.inc: workshop mode on (the bar or free build mode), F4's WorkshopMenu up
}
unsigned g_holdStarts = 0;  // every start of a hold counts one (build's late put-back is for one hold only)
void HoldBefore(UInt32 baseID)
{
    ++g_holdStarts;
    g_hold.push = g_hold.pan = g_hold.zOffset = g_hold.lift = g_hold.snapDrop = 0.f;  // the last hold's (HoldAnother
    g_hold.heightSet = false;                                                         // puts them back for a copy)
    g_hold.adjust = false;
    std::lock_guard<std::mutex> lk(g_refLock);
    g_hold.before.clear();
    refs::Walk(refs::kDyn, [&](void* r) {
        if (FormID(BaseForm(r)) == baseID)
            g_hold.before.push_back(FormID(r));
    });
    g_holdSeenBase = baseID, g_holdSeen.clear();
}
// 29 (review24 nit): the collection ends with its hold: captured, ended (EndHold) or replaced by a hold of a placed
// piece (StartHoldOn). Before 29 only the capture ended it, and each 3D event of that base was still scanned for
// until the next HoldBefore.
void HoldSeenStop()
{
    std::lock_guard<std::mutex> lk(g_refLock);
    g_holdSeenBase = 0, g_holdSeen.clear();
}

void* ResolveRefToken(const std::string& tok)
{
    if (tok == "last" || tok.empty())
    {
        std::lock_guard<std::mutex> lk(g_refLock);
        return g_lastPlacedRefID ? LookupForm(g_lastPlacedRefID) : nullptr;
    }
    if (tok == "held")
        return g_hold.refID ? LookupForm(g_hold.refID) : nullptr;
#ifdef NVWS_TESTBUS
    if (void* t = modlab::Target(tok))
        return t;
    UInt32 id = modlab::Hex(tok);
    return id ? LookupForm(id) : nullptr;
#else
    return nullptr;
#endif
}

// ---------------------------------------------------------------------------------------------------
// Snapping (phase 0, spike 4): F4 connect points per base form, from Data\NVWorkshop\snap.txt written by the converter.
// A line: <base form id, low 24 bits hex> <point name> <x> <y> <z> <facing deg, CCW from +Y, outward>.
// Two points snap when their names match: the held piece turns so the points face each other and moves so they meet.
// Data\NVWorkshop\connect.txt (the converter's sidecar, read from each F4 nif with the parent node applied) replaces a
// piece's points when it has them: its positions are exact where the index's were off by up to 5 units (doors, fences),
// and a tilted point's facing is the heading of its local +Y (the door frames' P-Door-Dif2 points lie on their side).

struct SnapPt
{
    std::string name;
    float x, y, z, a;  // a = facing in radians, CCW from +Y
};
std::map<UInt32, std::vector<SnapPt>> g_snap;
std::map<UInt32, std::vector<float>> g_bounds;  // low 24 bits -> x0 y0 z0 x1 y1 z1 (model space)
bool g_snapLoaded = false;
// Fallout 4's per-piece values (Data\NVWorkshop\snapprops.txt, tools/gen_snapprops.py from the pieces' PRPS): the snap
// radius (WorkshopSnapPointRadius, AV 0x33E), the overlap a snapped piece may have (WorkshopItemOverlap, 0x337) and
// whether its points take a snap though something is there (WorkshopIgnoreNonRefOccupiedSnap, 0x249E73); 0 = unset
struct SnapProps
{
    float radius = 0.f, overlap = 0.f, ignoreOccupied = 0.f;
    int restricted = 0;  // Workshop::GetRestrictedBuildRadius's kind from the esm: 2 flora (FLOR), 3 the keyword
                         // WorkshopUseMinimumBuildRadius (a turret, 1, is an actor: read in game)
    int unsupported = -1;  // Workshop::HandleUnsupportedItem's outcome from the esm's recipes (gen_snapprops.py): 1 scrap,
                           // 2 store, 3 drop, 0 delete; -1 no line (then a piece with a recipe drops)
    float clamp = 0.f;     // WorkshopItemClampDirection (hardcoded AV 0x339, index 0x7D: registered at 0x14069e657):
                           // > 0 is PlacementItemData::ClampUp (ceiling lights, chimes, strobes)
    int stacks = 0;        // WorkshopStacksWhenSnappedAV non-zero: PlacementItemData::StacksWhenSnapped (+0xBC)
    int surface = 0;       // Workshop::GetPlacementRestrictions 0x140217150: 3 soil only, 1 water only, 2 water allowed,
                           // 0 dry only (ws_surface.inc)
    int mustSnap = 0;      // the keyword WorkshopMustBeSnapped: PlacementItemData::MustSnap (17 doors)
    float bXY = 0.f, bXmin = 0.f, bXmax = 0.f, bYmin = 0.f, bYmax = 0.f, bZmin = 0.f, bZmax = 0.f;  // the snap overlap
                           // test's bound overrides (PlacementItemData::Set 0x14024b8a0), 0 = the piece's own
    int anyGround = 0;     // WorkshopAnythingIsGround (0x33F): any body the drop ray meets counts as ground
    int noSimple = 0;      // WorkshopIgnoreSimpleIntersections (0x34D): GetGroundInfo's crossed diagonals aren't asked
};
std::map<UInt32, SnapProps> g_snapProps;
// Workshop::HasSnapPoints (0x1401ff400, decompiled): a point whose parent is "WorkshopConnectPoints"; wall decor's
// lone P-WS-AutoPlace has an empty parent (gen_hassnap.py writes hassnap.txt from the F4 nifs). Absent: any point.
std::map<UInt32, bool> g_hasSnap;
// Fallout 4's ground markers in a piece's nif (PlacementItemData::Set 0x14024b8a0): P-WS-Origin's height is the base the
// piece stands on (what the mesh has under it is in the ground: junk walls 8 to 38), P-WS-SinkMax's how far up it the
// ground may come (SinkDepth: the foundation block 210, scrap walls 16, picket fences 25), P-WS-Rotation the point the
// hold keeps on the look's line in place of the bounds' middle (CenterPlacementItem 0x14020aae0)
struct GroundMarks
{
    bool origin = false, sink = false, rot = false;
    float originZ = 0.f, sinkZ = 0.f, r[3] = {0.f, 0.f, 0.f};
};
std::map<UInt32, GroundMarks> g_marks;
// Fallout 4's drop proxy (CreateDropProxy 0x1401fce50, decompiled 20 Dec): what of a piece touches the ground, its
// feet, as points in model space (x y z ...), from its collision (gen_dropproxy.py writes dropproxy.txt)
std::map<UInt32, std::vector<float>> g_dropProxy;
// a piece's collision, one box a part (x0 y0 z0 x1 y1 z1 ...), in its own space (gen_boxes.py writes boxes.txt)
std::map<UInt32, std::vector<float>> g_boxes;
// Fallout 4's radius (fWorkshopItemConnectPointQueryRadius, 48 by default: its setting at 0x1436dbdd8, read by
// Workshop::PlacementItemData::Clear 0x140241160 into SnapPointQueryRadius). ws_snapradius sets it (0: no snapping).
float g_snapRadius = 48.f;

void LoadSnap()
{
    if (g_snapLoaded)
        return;
    g_snapLoaded = true;
    std::string path = g_dir + "Data\\NVWorkshop\\snap.txt";
    FILE* f = fopen(path.c_str(), "r");
    if (!f)
    {
        Log("snap: no %s", path.c_str());
        return;
    }
    char line[256], name[64];
    unsigned id;
    float x, y, z, a;
    int n = 0;
    float b[6];
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "%x @bounds %f %f %f %f %f %f", &id, &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 7)
            g_bounds[id & 0xFFFFFFu] = std::vector<float>(b, b + 6);
        else if (sscanf(line, "%x %63s %f %f %f %f", &id, name, &x, &y, &z, &a) == 6)
        {
            g_snap[id & 0xFFFFFFu].push_back(SnapPt{name, x, y, z, a * 3.14159265f / 180.f});
            ++n;
        }
    fclose(f);
    int nc = 0;
    if (FILE* fc = fopen((g_dir + "Data\\NVWorkshop\\connect.txt").c_str(), "r"))
    {
        std::map<UInt32, std::vector<SnapPt>> con;
        float qw, qx, qy, qz, yaw;
        while (fgets(line, sizeof line, fc))
            if (line[0] != '#' &&
                sscanf(line, "%x %63s %f %f %f %f %f %f %f %f", &id, name, &x, &y, &z, &qw, &qx, &qy, &qz, &yaw) == 10)
            {
                GroundMarks* gm = !_stricmp(name, "P-WS-Origin") || !_stricmp(name, "P-WS-SinkMax") ||
                                          !_stricmp(name, "P-WS-Rotation")
                                      ? &g_marks[id & 0xFFFFFFu]
                                      : nullptr;
                if (gm && !_stricmp(name, "P-WS-SinkMax"))
                    gm->sink = true, gm->sinkZ = z;
                else if (gm && !_stricmp(name, "P-WS-Rotation"))
                    gm->rot = true, gm->r[0] = x, gm->r[1] = y, gm->r[2] = z;
                else if (gm)
                {
                    gm->origin = true, gm->originZ = z;
                    continue;  // (never a point that snaps)
                }
                // the heading of the point's local +Y: column 1 of the rotation, (2(xy - wz), 1 - 2(x^2 + z^2))
                float ry0 = 2.f * (qx * qy - qw * qz), ry1 = 1.f - 2.f * (qx * qx + qz * qz);
                con[id & 0xFFFFFFu].push_back(SnapPt{name, x, y, z, atan2f(-ry0, ry1)});
                ++nc;
            }
        fclose(fc);
        for (auto& kv : con)
            g_snap[kv.first] = kv.second;
        Log("snap: connect.txt: %d points for %u pieces replace snap.txt's", nc, (unsigned)con.size());
    }
    if (FILE* fp = fopen((g_dir + "Data\\NVWorkshop\\snapprops.txt").c_str(), "r"))
    {
        while (fgets(line, sizeof line, fp))
        {
            SnapProps sp;
            if (line[0] != '#' &&
                sscanf(line, "%x %f %f %f %d %d %f %d %d %d %f %f %f %f %f %f %f %d %d", &id, &sp.radius, &sp.overlap,
                       &sp.ignoreOccupied, &sp.restricted, &sp.unsupported, &sp.clamp, &sp.stacks, &sp.surface,
                       &sp.mustSnap, &sp.bXY, &sp.bXmin, &sp.bXmax, &sp.bYmin, &sp.bYmax, &sp.bZmin, &sp.bZmax,
                       &sp.anyGround, &sp.noSimple) >= 4)
                g_snapProps[id & 0xFFFFFFu] = sp;
        }
        fclose(fp);
    }
    if (FILE* fb = fopen((g_dir + "Data\\NVWorkshop\\boxes.txt").c_str(), "r"))
    {
        while (fgets(line, sizeof line, fb))
            if (line[0] != '#' && sscanf(line, "%x %f %f %f %f %f %f", &id, &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 7)
            {
                std::vector<float>& v = g_boxes[id & 0xFFFFFFu];
                v.insert(v.end(), b, b + 6);
            }
        fclose(fb);
    }
    if (FILE* fh = fopen((g_dir + "Data\\NVWorkshop\\hassnap.txt").c_str(), "r"))
    {
        int has = 0;
        while (fgets(line, sizeof line, fh))
            if (line[0] != '#' && sscanf(line, "%x %d", &id, &has) == 2)
                g_hasSnap[id & 0xFFFFFFu] = has != 0;
        fclose(fh);
        // the matcher only sees points of that parent (0x1401fc4e0): the two bulbs' P-AttachLight and the guard post's P-Floor-Dif
        // have none, and two bulbs held side by side snapped into each other. They become markers, P-WS-AttachLight (a bulb's
        // light is put there). The junk walls' are the converter's own (convert_all.py, junk_points) and stay
        for (auto& kv : g_snap)
            if (auto h = g_hasSnap.find(kv.first); h != g_hasSnap.end() && !h->second)
                for (SnapPt& p : kv.second)
                    if (_strnicmp(p.name.c_str(), "P-WS-", 5) && _stricmp(p.name.c_str(), "P-JunkWall"))
                        p.name.insert(2, "WS-");
    }
    if (FILE* fd = fopen((g_dir + "Data\\NVWorkshop\\dropproxy.txt").c_str(), "r"))
    {
        static char big[65536];
        while (fgets(big, sizeof big, fd))
        {
            char* e = nullptr;
            if (big[0] == '#')
                continue;
            const unsigned long pid = strtoul(big, &e, 16);
            std::vector<float> v;
            for (char* q = e; q && *q;)
            {
                char* e2 = nullptr;
                const float f = strtof(q, &e2);
                if (e2 == q)
                    break;
                v.push_back(f), q = e2;
            }
            if (v.size() >= 3)
                v.resize(v.size() / 3 * 3), g_dropProxy[(UInt32)pid & 0xFFFFFFu] = std::move(v);
        }
        fclose(fd);
    }
    Log("snap: %d points for %u pieces, bounds for %u, F4 values for %u, has-snap for %u, drop proxies for %u", n,
        (unsigned)g_snap.size(), (unsigned)g_bounds.size(), (unsigned)g_snapProps.size(), (unsigned)g_hasSnap.size(),
        (unsigned)g_dropProxy.size());
}

const SnapProps* SnapPropsOf(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    if (!b)
        return nullptr;
    auto it = g_snapProps.find(FormID(b) & 0xFFFFFFu);
    return it == g_snapProps.end() ? nullptr : &it->second;
}

const GroundMarks* MarksOf(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    auto it = b ? g_marks.find(FormID(b) & 0xFFFFFFu) : g_marks.end();
    return it == g_marks.end() ? nullptr : &it->second;
}
// the height (model space) of the base a piece stands on: its P-WS-Origin, else its mesh's bottom (APPROX(base-height): F4 has 0 for
// a piece without the point, its model's origin; ours of that kind have their origin elsewhere)
float BaseZ(void* ref)
{
    const GroundMarks* m = MarksOf(ref);
    const std::vector<float>* bb = BoundsOf(ref);
    return m && m->origin ? m->originZ : bb ? (*bb)[2] : 0.f;
}
// Fallout 4's SinkDepth: how far under the ground a held piece may be by the look alone
float SinkDepthOf(void* ref)
{
    const GroundMarks* m = MarksOf(ref);
    return m && m->sink ? fabsf(m->sinkZ - (m->origin ? m->originZ : 0.f)) : 0.f;
}
// How deep a piece may be set by hand (adjust mode, C + mouse down). OURS(sink-by-hand), beyond Fallout 4 (the creator, 21 Dec: "I
// need to essentially be able to move them into the earth"): half its height, at most 128, for the Structures menu's
// pieces, never less than Fallout 4's own depth. Everything else keeps Fallout 4's.
float SinkLimitOf(void* ref)
{
    const float f4 = SinkDepthOf(ref);
    void* b = ref ? BaseForm(ref) : nullptr;
    const std::vector<float>* bb = BoundsOf(ref);
    if (!b || !bb || IsActorRef(ref) || !menu::InStructures(FormID(b)))
        return f4;
    return std::max(f4, std::min(128.f, ((*bb)[5] - BaseZ(ref)) * 0.5f));
}

// How far a snapped piece may go into other pieces: its WorkshopItemOverlap when non-zero, else
// fWorkshopSnapIntersectTolerance (15); a piece thinner than that, half its smallest side (fMinIntersectToleranceMult,
// 0.5). Workshop::PlacementItemData::Set 0x14024b8a0 (+0x88), from the lead's port audit (12 Dec).
float SnapOverlapOf(void* ref)
{
    const SnapProps* sp = SnapPropsOf(ref);
    float tol = sp && sp->overlap != 0.f ? sp->overlap : 15.f;
    if (const std::vector<float>* bb = BoundsOf(ref))
    {
        const std::vector<float>& B = *bb;
        float side = std::min(B[3] - B[0], std::min(B[4] - B[1], B[5] - B[2]));
        if (side < tol)
            tol = 0.5f * side;
    }
    return tol;
}

// The held piece's snap radius: its WorkshopSnapPointRadius when > 0, else the setting (48; ws_snapradius). Workshop::
// PlacementItemData::Set 0x14024b8a0 (+0x8c), from the lead's port audit (12 Dec).
float SnapRadiusOf(void* ref)
{
    const SnapProps* sp = SnapPropsOf(ref);
    return sp && sp->radius > 0.f && g_snapRadius > 0.f ? sp->radius : g_snapRadius;
}

// F4 naming: a point is a name and a suffix, none, "-Dif" or "-Dif2". ConnectPointNamesMatch (PC_PDB_2019 0x1401fec90,
// decompiled): each name's suffix is found anywhere in it, case ignored ("-Dif2" first, then "-Dif"); with no suffix on
// either the names must be the same (strcmp: "P-Floor" to "P-Floor", floor to floor; balcony to balcony); otherwise the
// two must differ as whole names and agree up to the suffix, with the same length there: "-Dif" to the plain name (a
// wall's "P-Floor-Dif" onto a floor's "P-Floor", a floor's "P-Balcony01-Dif" taking stairs' "P-Balcony01"), "-Dif2" to
// the plain name (a railing onto a balcony floor) and "-Dif" to "-Dif2" (a door's "P-Door-Dif" into a frame's
// "P-Door-Dif2"); never a name to the same name with a suffix ("-Dif" to "-Dif").
inline const char* SnapDif(const char* n)
{
    auto find = [](const char* h, const char* nd) -> const char* {
        size_t k = strlen(nd);
        for (; *h; ++h)
            if (_strnicmp(h, nd, k) == 0)
                return h;
        return nullptr;
    };
    const char* d = find(n, "-Dif2");
    return d ? d : find(n, "-Dif");
}

inline bool SnapMatch(const std::string& a, const std::string& b)
{
    if (_strnicmp(a.c_str(), "P-WS-", 5) == 0 || _strnicmp(b.c_str(), "P-WS-", 5) == 0)
        return false;  // F4's workshop markers (origin, autoplace, rotation, sink, wire point): not WorkshopConnectPoints
    const char *parent = a.c_str(), *child = b.c_str();
    const char *parentDif = SnapDif(parent), *childDif = SnapDif(child);
    if (!parentDif && !childDif)
        return strcmp(parent, child) == 0;
    size_t parentLen = parentDif ? (size_t)(parentDif - parent) : strlen(parent);
    size_t childLen = childDif ? (size_t)(childDif - child) : strlen(child);
    if (strcmp(parent, child) != 0)
    {
        int diff = parentDif ? strncmp(parent, child, parentLen) : strncmp(child, parent, childLen);
        if (diff == 0 && parentLen == childLen)
            return true;
    }
    return false;
}

const std::vector<SnapPt>* SnapOf(void* ref)
{
    void* b = ref ? BaseForm(ref) : nullptr;
    if (!b)
        return nullptr;
    auto it = g_snap.find(FormID(b) & 0xFFFFFFu);
    return it == g_snap.end() ? nullptr : &it->second;
}

// Local point to world for a ref at pos with FNV yaw psi (radians, clockwise from +Y).
inline void SnapWorld(const float* pos, float psi, const SnapPt& s, float out[3])
{
    float c = cosf(psi), sn = sinf(psi);
    out[0] = pos[0] + s.x * c + s.y * sn;
    out[1] = pos[1] - s.x * sn + s.y * c;
    out[2] = pos[2] + s.z;
}

// Fallout 4's view test for a connect point (0x1401cf680: a sphere of fPointInFrustumRadius, 32, touching the camera's
// frustum; only points in view snap, the held piece's and the target's). Ours: from the hold's eye (EyePos) along the look,
// as wide and high as the world camera's frustum, unbounded far.
// The world camera's half width and height at distance 1: its NiFrustum (left, right, top, bottom). Left as given when they aren't a view's.
void ViewTangents(float* h, float* v)
{
    const char* cam = WorldCamera();
    if (!cam)
        return;
    const float* f = (const float*)(cam + 0xDC);
    if (f[1] > 0.2f && f[1] < 5.f && f[2] > 0.1f && f[2] < 5.f)
        *h = f[1], *v = f[2];
}

bool SnapPointInView(const float pt[3])
{
    void* p = Player();
    if (!p)
        return true;
    float* pp = RefPos(p);
    float* pr = RefRot(p);
    float cp = cosf(pr[0]), sp = sinf(pr[0]), cy = cosf(pr[2]), sy = sinf(pr[2]);
    float f[3] = {sy * cp, cy * cp, -sp};          // forward
    float r[3] = {cy, -sy, 0.f};                    // right
    float u[3] = {sy * sp, cy * sp, cp};            // up
    float eye[3];
    EyePos(p, eye);
    float v[3] = {pt[0] - eye[0], pt[1] - eye[1], pt[2] - eye[2]};
    float fz = v[0] * f[0] + v[1] * f[1] + v[2] * f[2];
    float rx = v[0] * r[0] + v[1] * r[1];
    float uy = v[0] * u[0] + v[1] * u[1] + v[2] * u[2];
    const float rad = 32.f;
    float tanH = 0.7673f, tanV = 0.4316f;  // tan 37.5, and that at 9:16
    ViewTangents(&tanH, &tanV);
    if (fz < -rad)
        return false;
    return fabsf(rx) <= fz * tanH + rad * sqrtf(1.f + tanH * tanH) && fabsf(uy) <= fz * tanV + rad * sqrtf(1.f + tanV * tanV);
}

// Best snap for a held piece whose free pose is (x, y, z) and yaw freeYawDeg. Returns the target ref or 0.
// Fallout 4's rule (the hold's driver 0x1401ef4e0 and the point matcher 0x1402142b0, both read from their disassembly:
// neither is decompiled yet): for each of the held piece's points in view (SetParentConnectPoint 0x14024c9c0, decompiled,
// takes the point where the free pose puts it), every placed piece's points of a matching name in view
// (ConnectPointNamesMatch) are measured from it, in 3D; a pair further apart than the query radius times sqrt(2) (the
// matcher's test: distance squared over twice the radius squared, 48: 67.9 units) is dropped, and the closest pair wins
// (hknpClosestConnectPointCollector's ClosestConnectPoint, getSnappedToPoint 0x140254390 with candidate 0); an exact
// tie keeps the first found. The held piece turns so the two points face each other and moves so they meet.
// APPROX(snap-hold-on) (no F4 counterpart found): the pair snapped with last frame (keep) stays while it is within 8 units of the
// closest (fWorkshopItemWouldBeSnappedDistance's 8), so an aim on the seam between two snaps doesn't flick between them.
// view: test the points against the player's view (the hold); ws_build_fit snaps without it.
UInt32 FindSnap(void* heldRef, float x, float y, float z, float freeYawDeg, float* ox, float* oy, float* oz,
                float* oyawDeg, float* gapOut = nullptr, bool view = false, SnapKeep* keep = nullptr,
                bool turning = false)
{
    float psiFree = freeYawDeg / 57.29578f, freePos[3] = {x, y, z};
    LoadSnap();
    const std::vector<SnapPt>* hp = SnapOf(heldRef);
    if (!hp || g_snapRadius <= 0.f)
        return 0;
    const float radius = SnapRadiusOf(heldRef);
    const std::vector<UInt32> refs = refs::Ours();
    // the held piece's points where the free pose puts them, and which are in view
    std::vector<std::array<float, 3>> wa(hp->size());
    std::vector<char> aIn(hp->size(), 1);
    for (size_t i = 0; i < hp->size(); ++i)
    {
        SnapWorld(freePos, psiFree, (*hp)[i], wa[i].data());
        if (view)
            aIn[i] = SnapPointInView(wa[i].data());
    }
    const float limit2 = 2.f * radius * radius;
    // the pieces near the free pose, for the occupied test below
    std::vector<void*> nearRefs;
    for (UInt32 id : refs)
        if (id != FormID(heldRef) && !HoldCarries(id))
            if (void* r = LookupForm(id))
                if (Get3D(r) && fabsf(RefPos(r)[0] - x) < 1000.f && fabsf(RefPos(r)[1] - y) < 1000.f)
                    nearRefs.push_back(r);
    // A target point another piece already has a snap point at doesn't take a snap. The matcher (0x1402142b0, from
    // its disassembly) asks GetSnappedReference (0x1401fee00) about the target point, leaving the target out: a ref
    // there with any valid snap point (IsValidSnapPoint 0x1401fc4e0: a WorkshopConnectPoints point, not the P-WS ones)
    // within 2 units of it (the closure 0x1401ff200, decompiled: distance squared under 4) rejects the pair, and so does
    // a body there that is no ref (its code 3), unless the AV WorkshopIgnoreNonRefOccupiedSnapPoint is set.
    // APPROX(snap-near): the refs asked are our placed pieces near the free pose (not a havok query round the point), world
    // statics aren't asked, and the AV is the one the esm names WorkshopIgnoreNonRefOccupiedSnap (0x249E73), read on
    // the target (the ref the matcher leaves out of the query).
    auto occupied = [&](void* target, const float wb[3]) {
        const SnapProps* tp = SnapPropsOf(target);
        if (tp && tp->ignoreOccupied != 0.f)
            return false;
        for (void* r : nearRefs)
        {
            if (r == target)
                continue;
            const std::vector<SnapPt>* rp = SnapOf(r);
            if (!rp)
                continue;
            const float away = hypotf(wb[0] - RefPos(r)[0], wb[1] - RefPos(r)[1]);
            for (const SnapPt& q : *rp)
            {
                // (as far from its origin as the place asked about, or it isn't there: no turning needed to see that)
                if (fabsf(hypotf(q.x, q.y) - away) > 2.5f || !_strnicmp(q.name.c_str(), "P-WS", 4))
                    continue;
                float wq[3];
                SnapWorld(RefPos(r), RefRot(r)[2], q, wq);
                float ex = wq[0] - wb[0], ey = wq[1] - wb[1], ez = wq[2] - wb[2];
                if (ex * ex + ey * ey + ez * ez < 4.f)
                    return true;
            }
        }
        return false;
    };
    UInt32 heldID = FormID(heldRef), best = 0;
    float bestD2 = limit2, keepD2 = -1.f;
    struct Pose { float x, y, z, yaw; } bestPose = {}, keepPose = {};
    int bestA = -1, bestB = -1;
    auto poseOf = [](const float* tpos, float psiT, const SnapPt& a, const SnapPt& b, const float wb[3]) {
        float psiH = psiT + a.a - b.a - 3.14159265f;
        float c = cosf(psiH), sn = sinf(psiH);
        float deg = psiH * 180.f / 3.14159265f;
        while (deg >= 360.f) deg -= 360.f;
        while (deg < 0.f) deg += 360.f;
        return Pose{wb[0] - (a.x * c + a.y * sn), wb[1] - (-a.x * sn + a.y * c), wb[2] - a.z, deg};
    };
    // Turning a snapped piece (Q or C held): it stays on the same target point and takes the orientation of whichever
    // of its own matching points comes nearest the turned yaw, a quarter turn of a floor about the same edge. APPROX(snap-turn):
    // not read in F4's code; our free pose turns about the piece's origin, which swings the snapped point 98 units off
    // the edge half way round a floor's quarter turn, and the hold came free for half a second (the first run, 12 Dec)
    if (turning && keep && keep->ref && keep->b >= 0)
        if (void* t = LookupForm(keep->ref))
            if (const std::vector<SnapPt>* tp = Get3D(t) ? SnapOf(t) : nullptr)
                if (keep->b < (int)tp->size())
                {
                    const SnapPt& b = (*tp)[keep->b];
                    float wb[3];
                    SnapWorld(RefPos(t), RefRot(t)[2], b, wb);
                    float bestDiff = 1e9f;
                    for (size_t ai = 0; ai < hp->size(); ++ai)
                    {
                        if (!SnapMatch(b.name, (*hp)[ai].name))
                            continue;
                        Pose pose = poseOf(RefPos(t), RefRot(t)[2], (*hp)[ai], b, wb);
                        float diff = fabsf(fmodf(pose.yaw - freeYawDeg + 540.f, 360.f) - 180.f);
                        float ox0 = pose.x - x, oy0 = pose.y - y;
                        if (diff < bestDiff && ox0 * ox0 + oy0 * oy0 < 9.f * radius * radius)
                            bestDiff = diff, bestPose = pose, bestA = (int)ai;
                    }
                    if (bestA >= 0)
                    {
                        keep->a = bestA;
                        *ox = bestPose.x, *oy = bestPose.y, *oz = bestPose.z, *oyawDeg = bestPose.yaw;
                        if (gapOut)
                            *gapOut = 0.f;
                        return keep->ref;
                    }
                }
    for (UInt32 id : refs)
    {
        if (id == heldID || HoldCarries(id))  // what the held piece carries rides with it: never a target
            continue;
        void* t = LookupForm(id);
        if (!t || !Get3D(t))
            continue;
        const std::vector<SnapPt>* tp = SnapOf(t);
        if (!tp)
            continue;
        float* tpos = RefPos(t);
        float psiT = RefRot(t)[2];
        if (fabsf(tpos[0] - x) > 900.f || fabsf(tpos[1] - y) > 900.f)  // (Balcony Stairs on the large metal house: 810 apart)
            continue;
        for (size_t bi = 0; bi < tp->size(); ++bi)
        {
            const SnapPt& b = (*tp)[bi];
            float wb[3];
            SnapWorld(tpos, psiT, b, wb);
            int bIn = view ? -1 : 1, bOcc = -1;  // in view, and occupied: asked once a pair with this point is close enough
            for (size_t ai = 0; ai < hp->size(); ++ai)
            {
                const SnapPt& a = (*hp)[ai];
                const bool isKeep = keep && keep->ref == id && keep->a == (int)ai && keep->b == (int)bi;
                float ddx = wa[ai][0] - wb[0], ddy = wa[ai][1] - wb[1], ddz = wa[ai][2] - wb[2];
                float d2 = ddx * ddx + ddy * ddy + ddz * ddz;
                if (!isKeep && (!(d2 < bestD2) || !aIn[ai]))  // the distance first: nearly every pair is out of reach
                    continue;
                if (!isKeep && bIn < 0)
                    bIn = SnapPointInView(wb);
                if ((!isKeep && !bIn) || !SnapMatch(b.name, a.name))
                    continue;
                if (isKeep && keep->pinned == 1)
                    keep->pinned = 2, keep->px = x, keep->py = y;
                const bool pin = isKeep && keep->pinned && (x - keep->px) * (x - keep->px) + (y - keep->py) * (y - keep->py) <
                                                               kSnapPinned * kSnapPinned;
                const bool stays = isKeep && (pin || d2 <= limit2 * kSnapHoldOn * kSnapHoldOn);
                if (!(d2 < bestD2) && !stays)
                    continue;
                if (bOcc < 0)
                    bOcc = occupied(t, wb) ? 1 : 0;
                if (bOcc)
                    continue;
                Pose pose = poseOf(tpos, psiT, a, b, wb);
                if (stays)
                    keepD2 = pin ? 0.f : d2, keepPose = pose;
                if (d2 < bestD2)
                    bestD2 = d2, best = id, bestPose = pose, bestA = (int)ai, bestB = (int)bi;
            }
        }
    }
    if (keep && keepD2 >= 0.f &&
        (!best || ((best != keep->ref || bestA != keep->a || bestB != keep->b) && sqrtf(keepD2) - sqrtf(bestD2) < 8.f)))
        best = keep->ref, bestD2 = keepD2, bestPose = keepPose, bestA = keep->a, bestB = keep->b;
    if (keep && (best != keep->ref || bestA != keep->a || bestB != keep->b))
        keep->pinned = 0;
    if (keep)
        keep->ref = best, keep->a = best ? bestA : -1, keep->b = best ? bestB : -1;
    if (best)
        *ox = bestPose.x, *oy = bestPose.y, *oz = bestPose.z, *oyawDeg = bestPose.yaw;
    if (gapOut)
        *gapOut = best ? sqrtf(bestD2) : 0.f;
    return best;
}

// Fallout 4's Update (0x1401ef4e0) plays UIWorkshopModeItemSnapSuccess when a piece snaps, once until one is held free
// again. New Vegas has no such sound: its menus' own short click, UIMenuFocus. [Build] bSnapSound=0 turns it off.
int g_snapClicks = 0;  // tests
void SnapClick(bool snapped)
{
    static bool said = false;
    static const bool on =
        GetPrivateProfileIntA("Build", "bSnapSound", 1, (g_dir + "Data\\NVSE\\Plugins\\NVWorkshop.ini").c_str()) != 0;
    if (snapped && !said && on)
        RunCmd(nullptr, "PlaySound UIMenuFocus"), ++g_snapClicks;
    said = snapped;
}

// The ways a snapped piece can sit on the target point it is on: each of its own points of a matching name, one per yaw,
// by yaw (with the point). UpdateItemZRot (0x140218210): with more than one, a press of a turn key takes the next, and
// holding it does nothing more; with one the piece turns freely and comes off.
std::vector<std::pair<float, int>> SnapYaws(void* ref, const SnapKeep& keep)
{
    std::vector<std::pair<float, int>> out;
    void* t = keep.ref ? LookupForm(keep.ref) : nullptr;
    const std::vector<SnapPt>* hp = SnapOf(ref);
    const std::vector<SnapPt>* tp = t && Get3D(t) ? SnapOf(t) : nullptr;
    if (!hp || !tp || keep.b < 0 || keep.b >= (int)tp->size() || keep.a < 0 || keep.a >= (int)hp->size())
        return out;
    const SnapPt& b = (*tp)[keep.b];
    auto yawOf = [&](int ai) {
        return fmodf((RefRot(t)[2] + (*hp)[ai].a - b.a - 3.14159265f) * 57.29578f + 1080.f, 360.f);
    };
    out.push_back({yawOf(keep.a), keep.a});  // the one it has now first: another at the same yaw isn't a choice
    for (int ai = 0; ai < (int)hp->size(); ++ai)
    {
        if (!SnapMatch(b.name, (*hp)[ai].name))
            continue;
        const float y = yawOf(ai);
        bool have = false;
        for (const auto& o : out)
            have = have || fabsf(remainderf(o.first - y, 360.f)) < 5.f;
        if (!have)
            out.push_back({y, ai});
    }
    std::sort(out.begin(), out.end());
    return out;
}

// ... and whether the piece can sit so: not where something of New Vegas's own is in its way (hold4::SnapPlace). Fallout 4 keeps the
// way chosen and leaves the snap out while the place is taken (0x1401ef4e0); here a press goes on to the next way that is free
bool SitsThere(void* ref, const SnapKeep& keep, const std::pair<float, int>& sit)
{
    void* t = keep.ref ? LookupForm(keep.ref) : nullptr;
    const std::vector<SnapPt>* hp = SnapOf(ref);
    const std::vector<SnapPt>* tp = t && Get3D(t) ? SnapOf(t) : nullptr;
    if (!hp || !tp || keep.b < 0 || keep.b >= (int)tp->size() || g_hold.forward)
        return true;
    const SnapPt& a = (*hp)[sit.second];
    float wb[3];
    SnapWorld(RefPos(t), RefRot(t)[2], (*tp)[keep.b], wb);
    const float psi = sit.first / 57.29578f, c = cosf(psi), sn = sinf(psi);
    return hold4::SnapPlace(ref, keep.ref, wb[0] - (a.x * c + a.y * sn), wb[1] - (-a.x * sn + a.y * c), wb[2] - a.z + g_hold.snapDrop, psi) != 1;
}

// Smallest distance between same-named snap points of two placed refs (the gap after a snap).
float SnapGap(void* r1, void* r2, std::string* which)
{
    LoadSnap();
    const std::vector<SnapPt>* p1 = SnapOf(r1);
    const std::vector<SnapPt>* p2 = SnapOf(r2);
    float best = 1e9f;
    if (!p1 || !p2)
        return best;
    for (const SnapPt& a : *p1)
        for (const SnapPt& b : *p2)
        {
            if (!SnapMatch(a.name, b.name))
                continue;
            float wa[3], wb[3];
            SnapWorld(RefPos(r1), RefRot(r1)[2], a, wa);
            SnapWorld(RefPos(r2), RefRot(r2)[2], b, wb);
            float d = sqrtf((wa[0] - wb[0]) * (wa[0] - wb[0]) + (wa[1] - wb[1]) * (wa[1] - wb[1]) + (wa[2] - wb[2]) * (wa[2] - wb[2]));
            if (d < best)
            {
                best = d;
                if (which)
                {
                    char buf[160];
                    snprintf(buf, sizeof buf, "%s (%.2f %.2f %.2f) / (%.2f %.2f %.2f)", a.name.c_str(), wa[0], wa[1], wa[2], wb[0], wb[1], wb[2]);
                    *which = buf;
                }
            }
        }
    return best;
}

// ---------------------------------------------------------------------------------------------------
// Keys and mouse buttons from the game's own input state (a helper every feature uses: KeyPressed, KeyDown).
// GetAsyncKeyState never sees a key while the game runs fullscreen under Proton (10 Dec playtest: Return didn't place,
// R didn't scrap; windowed the same keys worked), while the game's DirectInput does. The game keeps what DirectInput
// gives it in OSInputGlobals (the pointer at 0x011F35CC): the keyboard by scan code (DIK_*) at +0x18F8 this frame and
// +0x19F8 last frame, bit 0x80 down (0x00A24180, the engine's own key test, reads exactly these), and the mouse buttons
// from +0x1B30 (0x00A24280 sets them; the layout is OSInputGlobals in the decomp's fallout/ai/playercharacter.cpp).
// InputFrame copies the state once at the frame's start, so every feature's KeyPressed in one frame agrees; the edge is
// this frame against our own copy of the last (the engine's last-frame array is rewritten by its own poll).
// Keeping a key from the game isn't done here: clearing its byte after we read it (as the engine's own consuming call
// 0x00A25410 does) was tried on 10 Dec and the game still walked on a cleared W, so the game reads its input after our
// frame handler. Features use DisablePlayerControls for that instead (build: fighting in build mode).
const UInt32 kInputGlobalsPtr = 0x011F35CC;
const UInt32 kInKeysNow = 0x18F8, kInMouseNow = 0x1B30;
const int kInMouseL = 256, kInMouseR = 257;
bool g_inNow[258], g_inPrev[258];

int InputIndex(int vk)
{
    switch (vk)
    {
    case VK_LBUTTON: return kInMouseL;
    case VK_RBUTTON: return kInMouseR;
    case VK_RETURN: return 0x1C;
    case VK_BACK: return 0x0E;
    case VK_TAB: return 0x0F;
    case VK_ESCAPE: return 0x01;
    case VK_SPACE: return 0x39;
    case VK_OEM_4: return 0x1A;  // [
    case VK_OEM_6: return 0x1B;  // ]
    case VK_UP: return 0xC8;
    case VK_DOWN: return 0xD0;
    case VK_LEFT: return 0xCB;
    case VK_RIGHT: return 0xCD;
    case VK_HOME: return 0xC7;
    case VK_END: return 0xCF;
    case VK_PRIOR: return 0xC9;  // Page Up
    case VK_NEXT: return 0xD1;   // Page Down
    case VK_INSERT: return 0xD2;
    case VK_DELETE: return 0xD3;
    case VK_F11: return 0x57;
    case VK_F12: return 0x58;
    case VK_SHIFT: case VK_LSHIFT: return 0x2A;
    case VK_CONTROL: case VK_LCONTROL: return 0x1D;
    }
    if (vk >= VK_F1 && vk <= VK_F10)
        return 0x3B + (vk - VK_F1);  // DIK_F1 0x3B .. DIK_F10 0x44
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))
    {
        // DIK codes are the keyboard's set 1 scan codes for these (DIK_A 0x1E, DIK_Q 0x10, DIK_1 0x02, ...)
        UINT sc = MapVirtualKeyA((UINT)vk, 0 /* MAPVK_VK_TO_VSC */);
        if (sc && sc < 0x80)
            return (int)sc;
        static const unsigned char letters[26] = {0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
                                                  0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C};
        if (vk >= 'A')
            return letters[vk - 'A'];
        return vk == '0' ? 0x0B : 0x02 + (vk - '1');
    }
    return -1;
}

void InputFrame()
{
    memcpy(g_inPrev, g_inNow, sizeof g_inNow);
    unsigned char* g = *(unsigned char**)kInputGlobalsPtr;
    if (!g)
    {
        memset(g_inNow, 0, sizeof g_inNow);
        return;
    }
    for (int i = 0; i < 256; ++i)
        g_inNow[i] = (g[kInKeysNow + i] & 0x80) != 0;
    g_inNow[kInMouseL] = (g[kInMouseNow] & 0x80) != 0;
    g_inNow[kInMouseR] = (g[kInMouseNow + 1] & 0x80) != 0;
}

bool KeyDown(int vk)
{
    int i = InputIndex(vk);
    return i >= 0 && g_inNow[i];
}

bool KeyPressed(int vk)  // down this frame, up the last
{
    int i = InputIndex(vk);
    return i >= 0 && g_inNow[i] && !g_inPrev[i];
}

// A key's state as the keyboard has it, before xNVSE's DisableKey: the game's input (KeyDown) shows a disabled key as
// up, so a feature that takes keys from the game with DisableKey (the settlements page: Esc would open the pause menu)
// reads them here. xNVSE's DIHookControl (data interface 7, singleton 1): a vtable, then 7 bytes a key by DirectInput
// code, the first the raw state (probed in the lab on xNVSE's data interface version 4, 10 Dec: Up held while disabled
// reads raw 1, game 0; DisableKey sets bytes 5 and 6). Without xNVSE's interface, the game's state.
bool RawKeyDown(int vk)
{
    static const unsigned char* ctl = nullptr;
    static bool looked = false;
    if (!looked)
    {
        looked = true;
        struct DataIf { UInt32 version; void* (*GetSingleton)(UInt32); };
        DataIf* di = g_nvse && g_nvse->QueryInterface ? (DataIf*)g_nvse->QueryInterface(7) : nullptr;
        ctl = di && di->version >= 1 && di->GetSingleton ? (const unsigned char*)di->GetSingleton(1) : nullptr;
        Log("input: xNVSE DIHookControl %p", (const void*)ctl);
    }
    int i = InputIndex(vk);
    if (i < 0)
        return false;
    if (ctl && i < 256)
        return ctl[4 + 7 * i] != 0;
    return g_inNow[i];
}

const std::vector<float>* BoundsOf(void* ref)
{
    LoadSnap();
    void* b = ref ? BaseForm(ref) : nullptr;
    if (!b)
        return nullptr;
    auto it = g_bounds.find(FormID(b) & 0xFFFFFFu);
    return it == g_bounds.end() ? nullptr : &it->second;
}

// Is world point pt inside ref's model bounds (grown by pad)? Uses the ref's position and yaw only (pieces stand upright).
bool InsideRefBounds(void* ref, const float pt[3], float pad)
{
    const std::vector<float>* bb = BoundsOf(ref);
    if (!bb)
        return false;
    float* pos = RefPos(ref);
    float psi = RefRot(ref)[2], c = cosf(psi), sn = sinf(psi);
    float dx = pt[0] - pos[0], dy = pt[1] - pos[1], dz = pt[2] - pos[2];
    // inverse of SnapWorld's rotation
    float lx = dx * c - dy * sn, ly = dx * sn + dy * c;
    const std::vector<float>& B = *bb;
    return lx >= B[0] - pad && lx <= B[3] + pad && ly >= B[1] - pad && ly <= B[4] + pad && dz >= B[2] - pad && dz <= B[5] + pad;
}

namespace build
{
bool IsPiece(void* ref);  // ws_build.inc
}
namespace brk
{
void* Aimed(const float from[3], const float to[3], bool small, bool rugs = false);  // ws_break.inc: the box under the crosshair, a broken piece's or a small thing's
void Whole(UInt32 id);                                // ws_break.inc: a damaged piece is whole again
std::map<unsigned, nvws::daily::DamageRec> ToSave();  // ws_break.inc: the broken pieces, and their damage before that
void Loaded(const std::map<unsigned, nvws::daily::DamageRec>& broken);  // ... as a save has them
}
namespace power
{
std::string WiresRefuse(void* held, const float pos[3], float yawDeg);  // ws_power.inc: the held piece's wires, too long there
}
namespace loose  // ws_loose.inc: a loose thing in build mode
{
bool Holdable(int type);
bool Holding();
}
namespace ghost  // ws_ghost.inc: a piece's outline: on the one aimed at, and where one was destroyed
{
bool Is(void* ref);
void Standing(const std::vector<UInt32>& ids);
bool Wear(void* ref);
void Paint(UInt32 id, int st);
void TakeOff(UInt32 id);
void* Before(void* piece, const float from[3], const float to[3]);
void Keys();
std::string Hint();
}
namespace trade  // ws_trade.inc
{
bool HoldsAny(void* container);
}
namespace wirehand  // ws_wirehand.inc: a wire while it is strung, and a hanging one aimed at
{
extern UInt32 g_aimed;
bool Look(const float eye[3], const float to[3]);
bool TakeKey();
}
namespace health  // ws_health.inc: pieces destroyed by hits
{
bool ByHits(UInt32 id);
void Whole(UInt32 id);
std::map<unsigned, float> ToSave();
void Loaded(const std::map<unsigned, float>& left);
}
namespace clutter
{
void* RefFromCollidable(void* col);  // ws_clutter.inc: hkpCollidable -> its NiAVObject -> its ref
void* Scrappable(UInt32 id);         // ws_clutter.inc: New Vegas's own scrap in an owned settlement, or null
void HudMessage(const char* text, bool prompt, float secs);  // ws_clutter.inc (its defaults: false, 1.5 s)
}

// A world point and direction in ref's own frame (its position and yaw, as InsideRefBounds), for the held piece's box
void RefLocal(void* ref, const float pt[3], const float dir[3], float l[3], float ld[3])
{
    float* pos = RefPos(ref);
    float psi = RefRot(ref)[2], c = cosf(psi), sn = sinf(psi);
    float dx = pt[0] - pos[0], dy = pt[1] - pos[1];
    l[0] = dx * c - dy * sn, l[1] = dx * sn + dy * c, l[2] = pt[2] - pos[2];
    ld[0] = dir[0] * c - dir[1] * sn, ld[1] = dir[0] * sn + dir[1] * c, ld[2] = dir[2];
}

// Raycast that passes through one ref (the held piece): its collision stays on (changing its layer changed every copy
// of the model, phase 0), so a hit inside its bounds is skipped and the ray goes on from just past it.
// 49: a hit on the ref's own collision is skipped too, wherever it is. The pump's collision top stands about 6 over its
// drawn bounds (snap.txt), just past the 6 pad: the hold's ground ray took its own top for the ground and stood it on
// itself, one height (144) a frame, up to 13 (the ray's start), then back down; the drop placed it wherever that was
// (rounds 26, 37 and 44: 0 to 13 steps of 143.97 over the ground).
// 49b: the box no longer grows under the piece's bottom (the ground it stands on was skipped as its own: the hold went
// between two heights every frame), and after an own hit the ray goes on from just past the box, not 4 on, so the six
// tries aren't used up on one piece's faces (nvws::benches::InsideHeld, HeldExit, SkipStep). A step past `to` ends it.
// 49c: the piece's hits by identity first; the box (6 under the bottom again) only for unmapped hits, never land.
// 49f: ownCapOut (optional) says the miss came from the six-hit cap on the held piece's own hits, not an empty ray
// 49g (review49 K1): six skips is the budget running out, not the ground: one plain ray from just under the piece's
// box (or past the last skipped hit) to `to` decides (nvws::benches::HeldLeave, CapRayStart, CapGround). Its hit is the
// ground unless it is the piece's own by identity; only with none is the cap reported
bool RaycastSkip(void* actor, const float from[3], const float to[3], float hitOut[3], int* layerOut, void* skipRef,
                 bool* ownCapOut = nullptr, void** hitRefOut = nullptr)
{
    if (ownCapOut)
        *ownCapOut = false;
    if (hitRefOut)
        *hitRefOut = nullptr;
    float a[3] = {from[0], from[1], from[2]};
    float d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
    float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len < 1e-3f)
        return false;
    for (int k = 0; k < 3; ++k)
        d[k] /= len;
    const std::vector<float>* bb = skipRef ? BoundsOf(skipRef) : nullptr;
    float gone = 0.f;  // how far along the ray a starts
    int actorSteps = 0;
    int ownSteps = 0;  // the held static's own hits stepped past 2 at a time (below), not counted in the six tries
    int looseSteps = 0;  // ... and a loose thing's
    for (int i = 0; i < 6; ++i)
    {
        void* col = nullptr;
        if (!Raycast(actor, a, to, hitOut, layerOut, &col))
            return false;
        void* hitRef = clutter::RefFromCollidable(col);
        if (hitRef && hitRef == skipRef && IsActorRef(skipRef))
        {
            // A held actor (a turret): the same ray again with the actor's own bodies filtered out (the collision
            // filter's system group, as the player's are), not a jump past its box. Its biped bodies follow the ref a
            // few frames late, so they were met outside its box, over a floor the piece had sunk into, and the jump to
            // the box's bottom went under that floor: the creator's turrets on Shack Stairwell Floor's upper floor
            // (13 Dec, "face to the ground", lifted by hand and placed floating). In the lab: a machine gun turret held
            // 110 into that floor, its biped met at 6583.7, the floor at 6581.3, the jump to 6472 and the land at
            // 6358.6 every other frame, the piece gliding between the two and staying in the floor.
            // From the hit on: nothing was met before it, and the player's bodies (filtered out by the first ray, not
            // by this one) are left behind it (from the ray's start, the crosshair's ray met the player's own biped at
            // the eye).
            const float from2[3] = {hitOut[0], hitOut[1], hitOut[2]};
            if (!Raycast(skipRef, from2, to, hitOut, layerOut, &col))
                return false;
            hitRef = clutter::RefFromCollidable(col);
        }
        if (hitRef && hitRef == skipRef && !IsActorRef(skipRef) && ownSteps < 16)
        {
            // (17 Dec) the held static's own surface: on past it 2 units from the hit, as past a carried piece, not to
            // the box's far side. A piece held lower than a floor's top (a table on a built floor, New Vegas's end
            // table: held at the land 12 under Shack Mid Floor's top, "overlaps piece") then jumped under the floor
            // every frame and stayed there; stepping past its own faces meets the floor between them. The box's jump
            // stays for unmapped hits and when 16 steps run out.
            ++ownSteps, --i;
            const float at = (hitOut[0] - from[0]) * d[0] + (hitOut[1] - from[1]) * d[1] + (hitOut[2] - from[2]) * d[2];
            gone = std::max(gone, at) + 2.f;
            if (gone >= len)
                return false;
            for (int k = 0; k < 3; ++k)
                a[k] = from[k] + d[k] * gone;
            continue;
        }
        if (hitRef && hitRef != skipRef && skipRef && IsActorRef(hitRef) && !build::IsPiece(hitRef) && actorSteps < 8)
        {
            // someone in the way (a settler, a raider): past them, 24 units at a time, so the held piece doesn't stand
            // on a passer-by (F4's workshop casts ask its own filter)
            ++actorSteps, --i;
            const float at = (hitOut[0] - from[0]) * d[0] + (hitOut[1] - from[1]) * d[1] + (hitOut[2] - from[2]) * d[2];
            gone = std::max(gone, at) + 24.f;
            if (gone >= len)
                return false;
            for (int k = 0; k < 3; ++k)
                a[k] = from[k] + d[k] * gone;
            continue;
        }
        const bool lies = skipRef && col && looseSteps < 64 && LiesLoose((const char*)col, hitRef);
        if (lies || (hitRef && HoldCarries(FormID(hitRef))))
        {
            // a carried piece or a loose thing: on past it, 2 units at a time from the hit (the next ray starts beyond its
            // surface)
            if (lies)
                ++looseSteps, --i;
            const float at = (hitOut[0] - from[0]) * d[0] + (hitOut[1] - from[1]) * d[1] + (hitOut[2] - from[2]) * d[2];
            gone = std::max(gone, at) + 2.f;
            if (gone >= len)
                return false;
            for (int k = 0; k < 3; ++k)
                a[k] = from[k] + d[k] * gone;
            continue;
        }
        float l[3] = {}, ld[3] = {};
        if (bb)
            RefLocal(skipRef, hitOut, d, l, ld);
        const bool inside = bb && nvws::benches::InsideHeld(l, bb->data(), 6.f);
        // 49c (review42 R1): identity first, the box only for an unmapped hit that isn't land
        const bool land = layerOut && *layerOut == nvws::daily::kLayerLand;
        if (!nvws::benches::SkipOwnHit(skipRef, inside, skipRef ? hitRef : nullptr, land))
        {
            if (hitRefOut)
                *hitRefOut = hitRef;
            return true;
        }
        const float step = nvws::benches::SkipStep(bb ? nvws::benches::HeldExit(l, ld, bb->data(), 6.f) : 0.f);
        const float at = (hitOut[0] - from[0]) * d[0] + (hitOut[1] - from[1]) * d[1] + (hitOut[2] - from[2]) * d[2];
        gone = std::max(gone, at) + step;
        if (gone >= len)
            return false;
        for (int k = 0; k < 3; ++k)
            a[k] = from[k] + d[k] * gone;
    }
    // 49g: one plain ray past the box and the skipped hits (skipRef is set: without it the first hit returned)
    float start = gone;
    if (bb)
    {
        float l0[3] = {}, ld0[3] = {};
        RefLocal(skipRef, from, d, l0, ld0);
        start = nvws::benches::CapRayStart(gone, nvws::benches::HeldLeave(l0, ld0, bb->data(), 6.f));
    }
    if (start < len)
    {
        for (int k = 0; k < 3; ++k)
            a[k] = from[k] + d[k] * start;
        void* col = nullptr;
        const bool hit = Raycast(actor, a, to, hitOut, layerOut, &col);
        if (nvws::benches::CapGround(hit, hit && clutter::RefFromCollidable(col) == skipRef))
        {
            if (hitRefOut)
                *hitRefOut = clutter::RefFromCollidable(col);
            return true;
        }
    }
    if (ownCapOut)
        *ownCapOut = true;  // 49f: six skipped hits (the held piece's own, or unmapped non-land inside its box: 49c);
                            // 49g: and the plain ray past them found no ground
    return false;
}

bool LiesLoose(const char* col, void* ref)
{
    const bool clutter = (*(const UInt32*)(col + 0x1C) & 0x7F) == 4;
    if (!ref)
        return clutter;
    void* base = !IsActorRef(ref) ? BaseForm(ref) : nullptr;
    if (!base || loose::Holdable(FormType(base)))
        return base != nullptr;
    // what still stands is fixed, on the statics' layer; what fell can move (hkpRigidBody +0x1AC: 1 / its mass, 0 when fixed).
    // New Vegas's own movable statics (0x22: barrels) stay in the way
    return clutter && FormType(base) != 0x22 && *(const float*)(col + *(const signed char*)(col + 0x10) + 0x1AC) > 0.f;
}

bool GroundAtSkip(void* actor, float x, float y, float refZ, float* zOut, void* skipRef, bool* ownCapOut = nullptr,
                  int* layerOut = nullptr, void** refOut = nullptr)
{
    float from[3] = {x, y, refZ + 2000.f};
    float to[3] = {x, y, refZ - 4000.f};
    float hit[3] = {};
    int layer = -1;
    if (!RaycastSkip(actor, from, to, hit, &layer, skipRef, ownCapOut, refOut))
        return false;
    if (layerOut)
        *layerOut = layer;
    *zOut = hit[2];
    return true;
}

// The hold's per-frame trace (tests: ws_build_holdtrace N, then ws_build_holddump): what each frame's rays found and
// where the piece went, to measure jitter from the game's own state.
struct HoldFrame
{
    DWORD t;
    float aimZ, groundZ, outZ, yaw;
    unsigned char aimHit, groundHit, snapped;
    signed char aimLayer, groundLayer;
    float firstZ = 0.f, footZ = 0.f;  // the ground ray's own hit; the footprint's highest land (FootLandMax)
    unsigned char path = 0;           // 32 F4's hold, 64 sunk; 1 a ceiling, 2 the ray again from 64 over the aim's hit, 4 lifted to footZ, 8 hung from a ceiling (ClampUp), 16 on a wall
    float outX = 0.f, outY = 0.f, snapGap = 0.f;  // where it went; the snapped pair's distance at the free pose
    UInt32 snapRef = 0;                           // what it snapped to
    unsigned char snapFrom = 0;                   // 1 the free pose on the ground, 2 at the crosshair's height
    signed char snapA = -1, snapB = -1;           // the pair: the held piece's point, the target's
};
std::vector<HoldFrame> g_holdTrace;
size_t g_holdTraceWant = 0;

// The land's height at (x, y) near the player (TES::GetLandHeight; within 1,500 of the player, 4,000 under to 2,000 over)
bool LandNearPlayer(float x, float y, float* out)
{
    void* tes = *(void**)0x011DEA10;
    void* p = Player();
    if (!tes || !p)
        return false;
    const float* pp = RefPos(p);
    const float ddx = x - pp[0], ddy = y - pp[1];
    if (ddx * ddx + ddy * ddy > 1500.f * 1500.f)
        return false;
    float at[3] = {x, y, pp[2] + 2000.f}, z = 0.f;
    if (!((bool(__thiscall*)(void*, const float*, float*))0x004572e0)(tes, at, &z) || !std::isfinite(z) ||
        z < pp[2] - 4000.f || z > pp[2] + 2000.f)
        return false;
    *out = z;
    return true;
}

// The highest land under a piece's footprint at (x, y) turned by psi (radians, MakeBox's turn): the terrain's height
// (TES::GetLandHeight, objects don't count) at its four corners, four edge middles and middle. Points more than 1,500
// from the player are left out (it faulted on cells away from the player, TopZ, 10 Dec). False when none was read
// (an interior: no land). The hold lifts a piece to it and Evaluate measures the ground against it (the creator's
// playtest on 7987a62bad1, 12 Dec: floors, balconies, a moved Wind Turbine and a Small Wood Shack held toward
// Wolfhorn's slopes stood on the land under their origin, and their uphill half went into the hill).
// With a drop proxy (CreateDropProxy, 20 Dec): the land under the piece's feet instead, each foot by its own height over
// the bottom (a foot 10 over the bottom on land 10 higher asks no lift), so an empty corner of the box (a turbine's open
// frame, a balcony's overhang) lifts nothing. At most 81 of its points (every k-th; F4's grid is 17.5 units).
// APPROX(drop-proxy-use): F4 casts the proxy itself down in GetGroundInfo (0x1402058d0); this samples the
// land under its points. Feet are measured over the proxy's lowest, so on flat land a piece stands as before.
// a piece's drop proxy and its lowest foot's height (nullptr: none, the bounds' box stands in)
const std::vector<float>* DropProxyOf(void* ref, float* pmin)
{
    void* base = ref ? BaseForm(ref) : nullptr;
    if (!base)
        return nullptr;
    auto it = g_dropProxy.find(FormID(base) & 0xFFFFFFu);
    if (it == g_dropProxy.end() || it->second.size() < 3)
        return nullptr;
    const std::vector<float>& P = it->second;
    float m = P[2];
    for (size_t k = 2; k < P.size(); k += 3)
        m = std::min(m, P[k]);
    *pmin = m;
    return &P;
}

bool FootLandMax(void* ref, float x, float y, float psi, float* out)
{
    const std::vector<float>* bb = ref ? BoundsOf(ref) : nullptr;
    if (!bb)
        return false;
    const std::vector<float>& B = *bb;
    const float c = cosf(psi), s = sinf(psi);
    bool any = false;
    float pmin = 0.f;
    if (const std::vector<float>* PP = DropProxyOf(ref, &pmin))
    {
        // heights over the proxy's own lowest foot, which stands where the bounds' bottom did (a collision that
        // reaches under the mesh, as a shack floor's 12.7, must not raise the piece on flat land: stack_test 20 Dec)
        const std::vector<float>& P = *PP;
        const size_t n = P.size() / 3, step = n > 81 ? (n + 80) / 81 : 1;
        for (size_t k = 0; k < n; k += step)
        {
            const float lx = P[3 * k], ly = P[3 * k + 1], up = P[3 * k + 2] - pmin;
            float z = 0.f;
            if (!LandNearPlayer(x + lx * c + ly * s, y - lx * s + ly * c, &z))
                continue;
            *out = any ? std::max(*out, z - up) : z - up;
            any = true;
        }
        if (any)
            return true;
    }
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
        {
            const float lx = B[0] + (B[3] - B[0]) * 0.5f * i, ly = B[1] + (B[4] - B[1]) * 0.5f * j;
            float z = 0.f;
            if (!LandNearPlayer(x + lx * c + ly * s, y - lx * s + ly * c, &z))
                continue;
            *out = any ? std::max(*out, z) : z;
            any = true;
        }
    return any;
}

void UpdatePlacementHold()
{
    if (!g_hold.active)
        return;
    void* p = Player();
    if (!p)
        return;
    if (g_hold.pendingCapture)
    {
        UInt32 found = 0;
        {
            // every 3D event of the base since the hold's start, still a ref of it, and not one there before (27,
            // review22 N1; was: the last event alone, so an old piece's first 3D load after the new one's was taken)
            std::vector<unsigned> seen;
            {
                std::lock_guard<std::mutex> lk(g_refLock);
                if (g_holdSeenBase == g_hold.pendingBaseID)
                    seen = g_holdSeen;
            }
            seen.erase(std::remove_if(seen.begin(), seen.end(),
                                      [](unsigned id) {
                                          void* r = RefByID(id);
                                          void* b = r ? BaseForm(r) : nullptr;
                                          return !b || FormID(b) != g_hold.pendingBaseID;
                                      }),
                       seen.end());
            found = PickNewRef("ws_hold", g_hold.pendingBaseID, g_hold.before, seen);
        }
        if (!found)
        {
            // the fallback: the ref of the base with 3D that wasn't there before (was: the highest above skipRefID,
            // which misses a freed id given to the new piece: 24, review20 N3)
            std::vector<unsigned> after;
            refs::Walk(refs::kDyn, [&](void* f) {
                if (FormID(BaseForm(f)) == g_hold.pendingBaseID && Get3D(f))
                    after.push_back(FormID(f));
            });
            found = PickNewRef("ws_hold (scan)", g_hold.pendingBaseID, g_hold.before, after);
        }
        if (found)
        {
            g_hold.refID = found;
            g_hold.pendingCapture = false;
            HoldSeenStop();
            Log("ws_hold captured ref %08X (base %08X)", g_hold.refID, g_hold.pendingBaseID);
            if (void* r = LookupForm(g_hold.refID))
            {
                // (no layer swap: the layer lives in the model's shared collision, so it changed every copy; the hold's
                // rays skip the held piece by its bounds instead, RaycastSkip)
                ColStats st = InspectOrSetLayers(r);
                g_hold.savedLayer = st.count > 0 ? st.firstLayer : 1;
                Collision(r, false);
            }
        }
        return;
    }
    void* ref = g_hold.refID ? LookupForm(g_hold.refID) : nullptr;
    if (!ref || !Get3D(ref))
        return;

    Collision(ref, false);
    DWORD now = GetTickCount();
    float dt = g_hold.lastTick ? std::min((now - g_hold.lastTick) / 1000.f, 0.1f) : 0.016f;
    g_hold.lastTick = now;

    // Turning: Q or [ one way, C or ] the other (the game's own key state, KeyDown). E was the other turn key until
    // 10 Dec; it places now, as Fallout 4's activate key does (build::Tick). APPROX(turn-rate) Fallout 4's rate: UpdateItemZRot
    // turns 5 degrees an update while the turn input is held, about 300 a second at 60 frames (was 90 a second); A
    // snapped piece with more than one way to sit steps to the next instead, once a press (SnapYaws, 21 Dec). In adjust mode Q recenters and C is the vertical
    // modifier instead (F4's RShoulder / LShoulder there).
    const float kTurnDegPerSec = 300.f;
    const bool turnKeys = !g_hold.adjust && !menu::KeysElsewhere();
    const std::vector<std::pair<float, int>> sits =
        turnKeys && g_hold.snapTarget ? SnapYaws(ref, g_hold.snapKeep) : std::vector<std::pair<float, int>>();
    if (sits.size() > 1)
    {
        const int dir = KeyPressed('Q') || KeyPressed(VK_OEM_4) ? 1 : KeyPressed('C') || KeyPressed(VK_OEM_6) ? -1 : 0;
        for (size_t i = 0; dir && i < sits.size(); ++i)
            if (sits[i].second == g_hold.snapKeep.a)
            {
                size_t to = i;
                do
                    to = (to + sits.size() + dir) % sits.size();
                while (to != i && !SitsThere(ref, g_hold.snapKeep, sits[to]));
                if (to != i)
                    g_hold.yawDeg = sits[to].first, g_hold.snapKeep.a = sits[to].second, g_hold.snapKeep.pinned = 1;
                break;
            }
    }
    else if (turnKeys && (KeyDown('Q') || KeyDown(VK_OEM_4)))
        g_hold.yawDeg += kTurnDegPerSec * dt, g_hold.turnAt = now;
    else if (turnKeys && (KeyDown('C') || KeyDown(VK_OEM_6)))
        g_hold.yawDeg -= kTurnDegPerSec * dt, g_hold.turnAt = now;
    // Adjust mode's mouse and the wheel (DIMOUSESTATE2 in OSInputGlobals: lX +0x1B24, lY +0x1B28, lZ +0x1B2C, this
    // frame's motion), only while no menu is up and the console is closed.
    // F4's steps (UpdateItemHoldDistance 0x14020b290, UpdateItemPanDistance 0x14020b310, UpdateItemVerticalDistance
    // 0x14020b370) each put the new offset in, ask CheckFreeMovePosition (0x14021ab90) and put the old one back if it
    // says no. It refuses a step down that takes the piece's bottom under the ground (ours stands on the ground at lift
    // 0, so lift stays at 0 or more) and a point outside the workshop's buildable area (IsLocationWithinBuildableArea;
    // ours: menu::InBuildArea, the bench's radius, below once the point is known).
    const float push0 = g_hold.push, pan0 = g_hold.pan;
    bool stepped = false;
    {
        void* im = *(void**)0x011D8A80;
        const int top = im ? ((int(__thiscall*)(void*))0x00714f00)(im) : 0;  // InterfaceManager::GetTopEnterStackEntry
        const bool free = (top == 0 || top == 1004) && !((bool(__cdecl*)())0x00703d50)();
        unsigned char* in = *(unsigned char**)kInputGlobalsPtr;
        if (free && in)
        {
            const int mx = *(int*)(in + 0x1B24), my = *(int*)(in + 0x1B28), mz = *(int*)(in + 0x1B2C);
            // APPROX(adjust-speeds) speeds: a unit a mickey, 32 units a wheel notch (120); F4's limits: fMaxPushAwayDistance (750 in
            // Fallout4.esm), the rest ours
            if (mz)
                g_hold.push += mz / 120.f * 32.f, stepped = true, g_hold.adjustUsed = true;
            if (g_hold.adjust)
            {
                if (KeyPressed('Q'))
                {
                    g_hold.push = g_hold.pan = g_hold.zOffset = g_hold.lift = g_hold.snapDrop = 0.f;
                    g_hold.heightSet = false, g_hold.adjustUsed = true;
                }
                else if (KeyDown('C'))
                {
                    if (my && g_hold.snapTarget && g_hold.sinkLimit > 0.f)
                    {
                        // snapped: off the snapped height by hand, up or down (OURS(snap-step): a fence line stepped down a slope)
                        const float m = g_hold.sinkLimit;
                        g_hold.snapDrop = std::max(-m, std::min(m, g_hold.snapDrop - my * 0.5f));
                    }
                    else if (my && !g_hold.snapTarget)
                    {
                        // from where it stands now; down to how deep it may go (F4's CheckFreeMovePosition refuses a
                        // step under the ground: OURS(sink-by-hand), SinkLimitOf)
                        if (!g_hold.heightSet)
                            g_hold.zOffset = g_hold.groundOk ? g_hold.lastZ + BaseZ(ref) - g_hold.groundZ : 0.f;
                        g_hold.heightSet = true;
                        g_hold.zOffset = std::max(-g_hold.sinkLimit, std::min(400.f, g_hold.zOffset - my * 0.5f));
                    }
                    g_hold.adjustUsed = g_hold.adjustUsed || abs(my) > 1;
                }
                else if (mx || my)
                {
                    g_hold.push -= my * 1.f, g_hold.pan += mx * 1.f, stepped = true;
                    g_hold.adjustUsed = g_hold.adjustUsed || abs(mx) + abs(my) > 2;
                }
            }
            if (stepped)
            {
                g_hold.push = std::max(-300.f, std::min(750.f, g_hold.push));
                g_hold.pan = std::max(-400.f, std::min(400.f, g_hold.pan));
            }
        }
    }
    const bool turning = g_hold.turnAt && now - g_hold.turnAt < 250;
    while (g_hold.yawDeg >= 360.f)
        g_hold.yawDeg -= 360.f;
    while (g_hold.yawDeg < 0.f)
        g_hold.yawDeg += 360.f;

    float* ppos = RefPos(p);
    float* prot = RefRot(p);  // prot[0] = pitch (rad, + = looking down in FNV), prot[2] = yaw (rad, 0 = +Y north, CW)
    float pitch = prot[0];
    float yaw = prot[2];
    float cp = cosf(pitch);
    float dx = sinf(yaw) * cp;
    float dy = cosf(yaw) * cp;
    float dz = -sinf(pitch);

    float eye[3];
    EyePos(p, eye);
    float farPt[3] = {eye[0] + dx * 600.f, eye[1] + dy * 600.f, eye[2] + dz * 600.f};
    const std::vector<float>* bb = BoundsOf(ref);
    const float baseZ = BaseZ(ref);  // the height of the base it stands on (P-WS-Origin, else the mesh's bottom)
    bool& fwd = g_hold.forward = g_hold.onDoor = false;
    g_hold.wallHits = 0;
    float fwdYaw = 0.f;  // the marker's own turn (ForwardCastZRot): four shelves are made side on to the wall, five back to front
    g_hold.hungOn.clear();
    {
        if (const std::vector<SnapPt>* sp = SnapOf(ref))
            for (const SnapPt& q : *sp)
                if (!_stricmp(q.name.c_str(), "P-WS-AutoPlace"))
                    fwd = true, fwdYaw = q.a * 57.29578f;
        const SnapProps* spf = SnapPropsOf(ref);
        g_hold.clampUp = spf && spf->clamp > 0.f;
        fwd = fwd && !g_hold.clampUp;
    }
    // Fallout 4's hold (Workshop::Update 0x1401ef4e0, UpdateItemHoldDistance 0x14020b290, RecenterPlacementRef
    // 0x1401f4e50, CenterPlacementItem 0x14020aae0): the piece's middle (P-WS-Rotation, else its bounds' middle) rides
    // on the look's line at a fixed distance, max(300, twice its bound radius) and at most fMaxPushAwayDistance (750),
    // so it moves as evenly as the player walks and looks. Until 21 Dec it stood where the crosshair's ray hit: walking
    // along a floor's edge, or crossing 10.6 degrees under level, threw it up to 310 units and out of the snap (reach
    // 68): "trying to snap floorboards together as I walked was really difficult". Not for wall and ceiling pieces
    // (they go to what the crosshair is on) nor a test's pinned pose; ws_build_holdmode 0 is the old hold.
    const bool f4hold = g_holdF4 && bb && !g_holdFree.on && !fwd && !g_hold.clampUp;
    float hit[3] = {};
    int layer = -1;
    float tx, ty, tz;
    const bool aimHit = RaycastSkip(p, eye, farPt, hit, &layer, ref);
    if (aimHit)
    {
        // Clamp distance between 120 and 500 units
        float vx = hit[0] - eye[0], vy = hit[1] - eye[1];
        float d = sqrtf(vx * vx + vy * vy);
        if (d < 120.f)
        {
            tx = ppos[0] + sinf(yaw) * 180.f;
            ty = ppos[1] + cosf(yaw) * 180.f;
        }
        else
        {
            tx = hit[0];
            ty = hit[1];
        }
        tz = hit[2];
    }
    else
    {
        tx = ppos[0] + sinf(yaw) * g_hold.dist;
        ty = ppos[1] + cosf(yaw) * g_hold.dist;
        tz = ppos[2];
    }
    // Footprint: the piece stands beyond the crosshair point, its nearest corner there (held by its origin, a wall
    // up close was half inside the camera), and its bottom on the ground under its own origin.
    float zBottom = 0.f;
    if (bb)
        zBottom = baseZ;
    float freeZ = 0.f;  // F4's hold: the origin's height before the ground
    if (f4hold)
    {
        const std::vector<float>& B = *bb;
        const GroundMarks* gm = MarksOf(ref);
        const float mid[3] = {gm && gm->rot ? gm->r[0] : (B[0] + B[3]) * 0.5f, gm && gm->rot ? gm->r[1] : (B[1] + B[4]) * 0.5f,
                              gm && gm->rot ? gm->r[2] : (B[2] + B[5]) * 0.5f};
        const float ex = B[3] - B[0], ey = B[4] - B[1], ez = B[5] - B[2];
        const float radius = 0.5f * sqrtf(ex * ex + ey * ey + ez * ez);
        const float maxD = 750.f, minD = std::min(0.5f * radius, maxD);
        const float rest = std::min(maxD, std::max(300.f, 2.f * radius));
        const float fx = sinf(yaw), fy = cosf(yaw);
        if (g_hold.grabbed)
        {
            // a placed piece starts from where it is: its middle along the look, to its right and over it (0x14020a7d0)
            g_hold.grabbed = false;
            const float psi = g_hold.lastYaw / 57.29578f, c = cosf(psi), sn = sinf(psi);
            const float v[3] = {g_hold.lastX + mid[0] * c + mid[1] * sn - eye[0], g_hold.lastY - mid[0] * sn + mid[1] * c - eye[1],
                                g_hold.lastZ + mid[2] - eye[2]};
            const float ahead = v[0] * fx + v[1] * fy;
            const float along = std::max(minD, std::min(maxD, cp > 0.2f ? ahead / cp : sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])));
            g_hold.push = along - rest;
            g_hold.pan = v[0] * fy - v[1] * fx;
            g_hold.lift = v[2] - along * dz;
        }
        auto at = [&](float push, float pan, float o[3]) {
            const float d = std::max(minD, std::min(maxD, rest + push));
            const float psi = g_hold.yawDeg / 57.29578f, c = cosf(psi), sn = sinf(psi);
            o[0] = eye[0] + dx * d + fy * pan - (mid[0] * c + mid[1] * sn);
            o[1] = eye[1] + dy * d - fx * pan - (-mid[0] * sn + mid[1] * c);
            o[2] = eye[2] + dz * d + g_hold.lift - mid[2];
        };
        g_hold.push = std::max(minD - rest, std::min(maxD - rest, g_hold.push));
        float o[3];
        at(g_hold.push, g_hold.pan, o);
        if (stepped && !menu::InBuildArea(o[0], o[1]))  // CheckFreeMovePosition said no: the step is taken back
            g_hold.push = push0, g_hold.pan = pan0, g_hold.refusedSteps++, at(push0, pan0, o);
        tx = o[0], ty = o[1], freeZ = o[2], tz = freeZ + baseZ;
    }
    else if (bb)
    {
        const std::vector<float>& B = *bb;
        float ux = sinf(yaw), uy = cosf(yaw);
        float psi = g_hold.yawDeg / 57.29578f, c = cosf(psi), sn = sinf(psi);
        float minp = 1e9f;
        for (int i = 0; i < 4; ++i)
        {
            float cx = (i & 1) ? B[3] : B[0], cy = (i & 2) ? B[4] : B[1];
            float wx = cx * c + cy * sn, wy = -cx * sn + cy * c;
            minp = std::min(minp, wx * ux + wy * uy);
        }
        tx -= ux * minp;
        ty -= uy * minp;
    }
    if (f4hold)
        ;  // (its offsets are in already)
    else if (g_hold.push != 0.f || g_hold.pan != 0.f || stepped)  // adjust mode's offsets: along the view, to its right
    {
        const float fx = sinf(yaw), fy = cosf(yaw);
        float nx = tx + fx * g_hold.push + fy * g_hold.pan, ny = ty + fy * g_hold.push - fx * g_hold.pan;
        if (stepped && !menu::InBuildArea(nx, ny))  // CheckFreeMovePosition said no: the step is taken back
        {
            g_hold.push = push0, g_hold.pan = pan0, g_hold.refusedSteps++;
            nx = tx + fx * g_hold.push + fy * g_hold.pan, ny = ty + fy * g_hold.push - fx * g_hold.pan;
        }
        tx = nx, ty = ny;
    }
    if (g_holdFree.on)  // the tests' ws_build_holdfree: the free pose's x y pinned (the crosshair still aims)
        tx = g_holdFree.x, ty = g_holdFree.y;
    // Workshop::CastSelection's ForwardCast branch (0x1402152a0, decompiled 20 Dec), for a piece with a P-WS-AutoPlace
    // point (PlacementItemData::Set: ForwardCast, never with ClampUp): four rays from the corners of the box's face on
    // the look's side (its x and z extremes, each capped at fWorkshopForwardCastMaxXYBound 0.75 Havok units, 52.5),
    // turned to the look's yaw, each started back toward the viewer by the piece's XY distance from it and cast that far
    // plus 4 cast vectors. Three hits or more on a plane within 0.2 of upright (getBestFitPlane), and no edge between
    // hits changed by more than 4 times the longest edge squared: the piece turns so its -y faces out of the wall and
    // goes to the hits' centre, turned by the marker's own turn too. APPROX(forward-cast): the cast vector (Update, open) is
    // the view's level direction times fDropModeCastDist (1 Havok unit, 70), from the crosshair's height; z is the hits' centre (Update's clamps
    // after it, open, aren't applied: a piece on a wall isn't stood on the ground under it).
    // With no wall it is held as any piece is, and Evaluate refuses it (one or two hits: Unsupported there; none, or no
    // plane: false)
    bool wallHit = false;
    float wallZ = 0.f;  // the origin's z on the wall: the hits' centre
    if (bb && !g_holdFree.on)
    {
        static const float kCap = 0.75f * 69.99125f, kCast = 69.99125f;
        if (fwd)
        {
            const std::vector<float>& B = *bb;
            const float cap = kCap;
            const float x0 = std::max(B[0], -cap), x1 = std::min(B[3], cap), z0 = std::max(B[2], -cap),
                        z1 = std::min(B[5], cap), fy = std::min(B[4], cap);  // the look's side: +y, away from the player
            const float lx[4] = {x1, x1, x0, x0}, lz[4] = {z1, z0, z0, z1};
            const float c = cosf(yaw), sn = sinf(yaw), dx = sn, dy = c;
            const float dist = sqrtf((tx - ppos[0]) * (tx - ppos[0]) + (ty - ppos[1]) * (ty - ppos[1]));
            float hx[4], hy[4], hz[4], sx[4], sy[4], sz[4];
            int got = 0;
            bool hitAll[4] = {}, door = false;
            for (int i = 0; i < 4; ++i)
            {
                sx[i] = tx + lx[i] * c + fy * sn, sy[i] = ty - lx[i] * sn + fy * c, sz[i] = tz + lz[i];
                float from[3] = {sx[i] - dx * dist, sy[i] - dy * dist, sz[i]};
                float to[3] = {from[0] + dx * (dist + 4.f * kCast), from[1] + dy * (dist + 4.f * kCast), sz[i]}, h[3] = {};
                int hl = -1;
                void* on = nullptr;
                if (!RaycastSkip(p, from, to, h, &hl, ref, nullptr, &on))
                    continue;
                hx[i] = h[0], hy[i] = h[1], hz[i] = h[2], hitAll[i] = true, ++got;
                g_hold.wallHits += fabsf(g_rayUp) < 0.8f;  // (the ground in front of the player is no wall)
                if (on)
                    g_hold.hungOn.push_back(FormID(on));
                // a door's moving part is a bad surface: a body on layer 2, or any when it has none there (0x14022b6f0,
                // 0x140216b10; New Vegas's own are one body on layer 1)
                if (on && !IsActorRef(on) && FormType(BaseForm(on)) == 0x1C)
                    door = door || hl == 2 || !InspectOrSetLayers(on).moving;
            }
            if (got > 2)
            {
                // the plane through the hits (Newell's normal over the hit corners, in order)
                float nx = 0.f, ny = 0.f, nz = 0.f, cx = 0.f, cy = 0.f, cz = 0.f;
                int idx[4], m = 0;
                for (int i = 0; i < 4; ++i)
                    if (hitAll[i])
                        idx[m++] = i;
                for (int a = 0; a < m; ++a)
                {
                    const int i = idx[a], j = idx[(a + 1) % m];
                    nx += (hy[i] - hy[j]) * (hz[i] + hz[j]);
                    ny += (hz[i] - hz[j]) * (hx[i] + hx[j]);
                    nz += (hx[i] - hx[j]) * (hy[i] + hy[j]);
                    cx += hx[i], cy += hy[i], cz += hz[i];
                }
                const float nl = sqrtf(nx * nx + ny * ny + nz * nz);
                bool distorted = false;
                float longest = 0.f, d0[4];
                for (int i = 0; i < 4; ++i)
                {
                    const int j = (i + 1) & 3;
                    d0[i] = (sx[i] - sx[j]) * (sx[i] - sx[j]) + (sz[i] - sz[j]) * (sz[i] - sz[j]) +
                            (sy[i] - sy[j]) * (sy[i] - sy[j]);
                    longest = std::max(longest, d0[i]);
                }
                for (int i = 0; i < 4 && got == 4; ++i)
                {
                    const int j = (i + 1) & 3;
                    const float d = (hx[i] - hx[j]) * (hx[i] - hx[j]) + (hy[i] - hy[j]) * (hy[i] - hy[j]) +
                                    (hz[i] - hz[j]) * (hz[i] - hz[j]);
                    distorted = distorted || fabsf(d - d0[i]) > 4.f * longest;
                }
                if (nl > 1e-3f && fabsf(nz / nl) <= 0.2f && !distorted)
                {
                    nx /= nl, ny /= nl;
                    if (nx * dx + ny * dy > 0.f)  // facing the viewer
                        nx = -nx, ny = -ny;
                    // local -y, (-sin psi, -cos psi) in the world, along the normal
                    g_hold.yawDeg = atan2f(-nx, -ny) * 57.29578f + fwdYaw;
                    tx = cx / m, ty = cy / m, wallZ = cz / m;
                    wallHit = true, g_hold.onDoor = door;
                }
            }
        }
    }
    HoldFrame tf = {GetTickCount(), tz, 0.f, 0.f, 0.f, 0, 0, 0, (signed char)layer, -1};
    tf.aimHit = aimHit;
    if (wallHit)
        tf.path |= 16;  // 16 on a wall (ForwardCast)
    float gz = tz;
    bool ownCap = false;
    int glayer = -1;
    void* gref = nullptr;  // what the ground is (nullptr: the land, or a hit with no ref)
    // F4's hold: the ground is looked for from the piece's own height (GetGroundInfo 0x1402058d0): the cast starts at
    // the held base plus the piece's height (at most 128), or the eye when that is higher, under any ceiling between
    // the eye and there (not looked for with a piece that sinks). So a floor over the player is met only when the piece
    // is held up there, and a roof never.
    float castTop = 0.f, castCeil = 0.f;
    bool castUnder = false;
    if (f4hold)
    {
        castTop = std::max(tz + std::min((*bb)[5] - baseZ, 128.f), eye[2]);
        float up0[3] = {tx, ty, eye[2]}, up1[3] = {tx, ty, castTop + 4.f}, ch[3] = {};
        int cl = -1;
        if (castTop > eye[2] + 1.f && SinkDepthOf(ref) <= 0.f && RaycastSkip(p, up0, up1, ch, &cl, ref) &&
            cl != nvws::daily::kLayerLand)
            castTop = ch[2] - 2.f, castCeil = ch[2], castUnder = true;
    }
    bool groundHit = !f4hold && GroundAtSkip(p, tx, ty, ppos[2], &gz, ref, &ownCap, &glayer, &gref);
    if (f4hold)
    {
        float f0[3] = {tx, ty, castTop}, f1[3] = {tx, ty, ppos[2] - 4000.f}, h[3] = {};
        groundHit = RaycastSkip(p, f0, f1, h, &glayer, ref, &ownCap, &gref);
        if (groundHit)
            gz = h[2];
    }
    tf.firstZ = groundHit ? gz : 0.f;
    if (!groundHit)
    {
        // the land when the ray missed: a tall piece held low at a hill's foot met its own top first, and the skip past
        // its box started the ray again under the hill's surface, which isn't hit from below (the creator's playtest on
        // 31e57ddfb4b: turning a Shack Corner toward the hill by Wolfhorn's house, "no ground here yet" over and over,
        // once for 4.1 s, and the piece kept its low height inside the hill). The terrain's height under the origin
        // (TES::GetLandHeight, as supply's ground does after a miss under bodies), near the player only: it faulted
        // on cells away from the player (TopZ, 10 Dec). The land, not the floor of a house over it: only on a miss.
        float landZ = 0.f;
        if (LandNearPlayer(tx, ty, &landZ))
            gref = nullptr, gz = landZ, glayer = nvws::daily::kLayerLand, groundHit = true, ownCap = false;
    }
    bool ceiling = castUnder;
    float ceilZ = castCeil;  // the ceiling's underside when ceiling (FootLandMax lifts only under it)
    // APPROX(hold-height-thin): the ground under a ceiling or a roof is the lowest of five rays down, the origin's and
    // four 8 units round it, so a strip narrower than that under the origin is not stood on (hold_test's wall at
    // Wolfhorn's porch, 12 Dec: a strip of the ranch house under 4 wide, 38 over the porch floor, and a sill 5 over it,
    // each met for about 100 ms while turning, lifted the wall and dropped it again: 3 hops, then 1). A stand-in for
    // F4's per-frame hold height, not mapped yet (UpdateActiveEdit 0x14020b9e0, open, and what runs each frame:
    // audit/AUDIT.md, "Holding and turning"). The origin's ray decides; the four only lower its hit, by 48 at most (a
    // strip's height), so on the turbine ridge's slope a ray 8 units downhill, or one started inside the hill that met
    // something buried, doesn't take the piece under the land (hill_ride_test, 12 Dec: a balcony 34 into the hill).
    void* lowRef = nullptr;
    auto lowestDown = [&](float z0, float* out, int* layer, float* originZ) {
        static const float kRing[4][2] = {{8.f, 0.f}, {-8.f, 0.f}, {0.f, 8.f}, {0.f, -8.f}};
        float from[3] = {tx, ty, z0}, to[3] = {tx, ty, ppos[2] - 4000.f}, low[3] = {};
        int ll = -1;
        if (!RaycastSkip(p, from, to, low, &ll, ref, nullptr, &lowRef))
            return false;
        *out = *originZ = low[2], *layer = ll;
        for (const auto& o : kRing)
        {
            float f2[3] = {tx + o[0], ty + o[1], z0}, t2[3] = {tx + o[0], ty + o[1], ppos[2] - 4000.f}, h2[3] = {};
            int l2 = -1;
            void* r2 = nullptr;
            if (RaycastSkip(p, f2, t2, h2, &l2, ref, nullptr, &r2) && h2[2] < *out && h2[2] >= *originZ - 48.f)
                *out = h2[2], *layer = l2, lowRef = r2;
        }
        return true;
    };
    if (f4hold && groundHit && castUnder)
    {
        float lz = 0.f, oz = 0.f;  // under a ceiling: not a strip narrower than 8 under the origin (above)
        int ll = -1;
        if (lowestDown(castTop, &lz, &ll, &oz))
            gz = lz, glayer = ll, gref = lowRef;
    }
    else if (f4hold && groundHit && gref && glayer != nvws::daily::kLayerLand && !build::IsPiece(gref))
    {
        // APPROX(hold-height-thin), F4's hold: a strip of the world narrower than 24 under the origin (a sill, a board on
        // edge, a post, a piece of litter: lower by 2 to 128 on two opposite sides, 8 or 12 out) is not stood on; a slope
        // is lower on one side only (hold_test spots 3 and 4, 21 Dec: a workbench and a wall turned past Wolfhorn's porch,
        // its post, 91 high, and the boards beside it hopped two and three times)
        float to = gz;
        for (float r : {8.f, 12.f})
            for (int axis = 0; axis < 4; ++axis)  // x, y and the two diagonals
            {
                static const float kAxis[4][2] = {{1.f, 0.f}, {0.f, 1.f}, {0.7071f, 0.7071f}, {0.7071f, -0.7071f}};
                float h[2] = {};
                bool lower = true;
                for (int side = 0; side < 2 && lower; ++side)
                {
                    const float d = side ? -r : r;
                    float f2[3] = {tx + kAxis[axis][0] * d, ty + kAxis[axis][1] * d, castTop}, h2[3] = {},
                          t2[3] = {f2[0], f2[1], ppos[2] - 4000.f};
                    int l2 = -1;
                    lower = RaycastSkip(p, f2, t2, h2, &l2, ref) && h2[2] < gz - 2.f && h2[2] >= gz - 128.f;
                    h[side] = h2[2];
                }
                if (lower)
                    to = std::min(to, std::max(h[0], h[1]));
            }
        gz = to;
    }
    else if (!f4hold && groundHit && gz > tz)
    {
        // the ground by what the crosshair is on: the ray above starts 2,000 over the player, so under a roof it found
        // the roof (Wolfhorn's house, 11 Dec: the crosshair on the land at 10312, the piece at 10637), and an aim
        // sweeping past the eaves threw the piece up and down 325 units ("jumps up and down", the 10 Dec playtest).
        // Ground more than 64 over the aim's hit: the ray again from 64 over that hit, and its ground if it finds any.
        // Rising land (a slope up past the crosshair) is under that start only from below, where the ray finds no land,
        // so the first hit stands. (64 plus the way to the piece's origin let a sloping eave 120 over the land through:
        // 7 hops at Wolfhorn's porch.)
        // A ceiling first: a roof only a little over the crosshair (the farmstead house, 11 Dec: the crosshair on its
        // wall at 8536 from outside, the roof's top at 8572, the floor at 8348 under the piece's origin) is under 64, so
        // the ray took the roof, or the floor when the piece had risen into the roof (its box skips its own hits), and
        // the piece settled between them, 80 over the floor: "not on the ground". A ray up from just over the
        // crosshair's height that meets something other than land under the first hit is a ceiling over the spot: the
        // ground is under it, from just below it, when there is room under it.
        // Only from over the land there: on a slope rising past the crosshair (the turbine ridge at Wolfhorn, 12 Dec) the
        // crosshair's height is under the land at the piece's origin, the ray up started inside the hill, met something
        // buried in it, and the "room" under that was 370 under the land: the piece stood there, valid, inside the hill.
        float landO = 0.f;
        if (gz > tz + 8.f && !(LandNearPlayer(tx, ty, &landO) && tz + 8.f < landO - 4.f))
        {
            float up0[3] = {tx, ty, tz + 8.f}, up1[3] = {tx, ty, gz + 4.f}, ch[3] = {};
            int cl = -1;
            if (RaycastSkip(p, up0, up1, ch, &cl, ref) && cl != nvws::daily::kLayerLand && ch[2] <= gz + 1.f)
            {
                float lz = 0.f, oz = 0.f;
                int ll = -1;
                // a room under it (48 at least), not the inside of a solid whose top the up ray met from within
                if (lowestDown(ch[2] - 2.f, &lz, &ll, &oz) && oz < ch[2] - 48.f)
                    gz = lz, glayer = ll, gref = lowRef, ceiling = true, ceilZ = ch[2], tf.path |= 1;
            }
        }
        if (!ceiling && gz > tz + 64.f)
        {
            float lz = 0.f, oz = 0.f;
            int ll = -1;
            if (lowestDown(tz + 64.f, &lz, &ll, &oz))
                gz = lz, glayer = ll, gref = lowRef, tf.path |= 2;
        }
    }
    // The land under the whole footprint, not just its origin: rising ground under any part of it lifts the piece so
    // its base sits on the highest land under it, as in Fallout 4 (the downhill side stands off the slope; Evaluate's
    // ground check measures against the same land). Under a ceiling too, while that land is under it (20 Dec, hill_ride:
    // a vanilla overhang 145 over Wolfhorn's ranch house slope, 001012FC, made a "ceiling", and the Wind Turbine stood
    // on the land at its origin, 108 into the slope uphill): indoors the floor is the ground and the land is under it,
    // so it never lifts there.
    float footLand = 0.f;
    if (groundHit && bb && FootLandMax(ref, tx, ty, g_hold.yawDeg / 57.29578f, &footLand) &&
        (!ceiling || footLand < ceilZ - 8.f))
    {
        tf.footZ = footLand;
        if (footLand > gz)
            gz = footLand, glayer = nvws::daily::kLayerLand, gref = nullptr, tf.path |= 4;
    }
    // CastSelection's ClampUp branch (decompiled 20 Dec): with GroundInfo's CeilingHeight found, the piece's z is
    // CeilingHeight - (bound max z - bound min z) + ZOffset (its origin over its bottom), x and y rotation 0, and the
    // ceiling's ref goes on the clamped list. APPROX(ceiling-find): CeilingHeight comes from GetGroundInfo; ours
    // is the first thing a ray meets straight up from the crosshair's height (from 4 under its hit, up to
    // kClampUpReach), not the land. No ceiling: F4's shape cast along the cast vector (Update, open: up for ClampUp, as
    // its drop proxy) has no hit and CastSelection returns false; Evaluate refuses it ("needs a ceiling")
    {
        g_hold.ceilOk = false, g_hold.ceilRef = 0;
        if (g_hold.clampUp && bb)
        {
            const float kClampUpReach = 512.f;
            const float z0 = aimHit ? hit[2] - 4.f : ppos[2] + 64.f;
            float up0[3] = {tx, ty, z0}, up1[3] = {tx, ty, z0 + kClampUpReach}, ch[3] = {};
            int cl = -1;
            void* cref = nullptr;
            if (RaycastSkip(p, up0, up1, ch, &cl, ref, nullptr, &cref) && cl != nvws::daily::kLayerLand)
            {
                if (cref)
                    g_hold.hungOn.push_back(FormID(cref));
                const std::vector<float>& B = *bb;
                g_hold.ceilOk = true, g_hold.ceilZ = ch[2], g_hold.ceilRef = cref ? FormID(cref) : 0;
                gz = ch[2] - (B[5] - B[2]), glayer = cl, groundHit = true;  // the bottom; tz below adds the origin
                ceiling = true, ceilZ = ch[2], tf.path |= 8;
            }
        }
    }
    // How far under the ground it may be: Fallout 4's SinkValid needs the ground to be ground (isGround: the land, a
    // tree or grass base, or a ground material). APPROX(is-ground): anything that isn't a piece of ours, as Wolfhorn's
    // hills are rock meshes
    const bool earth = groundHit && !(gref && build::IsPiece(gref)) && !g_hold.clampUp && !fwd;
    g_hold.sinkLimit = earth || g_hold.snapTarget ? SinkLimitOf(ref) : 0.f;
    if (g_hold.zOffset < 0.f)
        g_hold.zOffset = std::max(g_hold.zOffset, earth ? -g_hold.sinkLimit : g_hold.snapTarget ? g_hold.zOffset : 0.f);
    g_hold.groundOk = groundHit, g_hold.groundZ = gz;
    if (f4hold)
    {
        tf.groundHit = groundHit, tf.groundZ = groundHit ? gz : 0.f, tf.groundLayer = (signed char)glayer, tf.path |= 32;
        // CorrectZLocation (0x1402419b0) and ClampToGround (0x140240360): under the ground it is raised onto it, a
        // piece that sinks only as far as its SinkDepth (so looking lower lowers it into the earth); over it by at most
        // fWorkshopItemClampToGround's 70 it comes down, when that is by 10 or less or its middle is still in view
        // there; higher, it hangs where it is held (not placeable: Evaluate). A height set by hand (adjust mode) is
        // kept over whatever ground there is.
        float base = freeZ + baseZ;
        if (g_hold.heightSet && groundHit)
            base = gz + g_hold.zOffset;
        else if (groundHit && base < gz)
            base = std::max(base, gz - (earth ? SinkDepthOf(ref) : 0.f));
        else if (groundHit && base - gz <= 70.f)
        {
            const float mz = gz + ((*bb)[2] + (*bb)[5]) * 0.5f - baseZ, at[3] = {tx, ty, mz};
            if (base - gz <= 10.f || SnapPointInView(at))
                base = gz;
        }
        tz = base - baseZ;
    }
    else if (groundHit)
        tz = gz, tf.groundHit = 1, tf.groundZ = gz, tf.groundLayer = (signed char)glayer;
    else if (g_hold.moved && !g_hold.wasSnapped)
        // no ground this frame: the height it had, not the crosshair's hit (a ray that missed for one frame between two
        // that hit hopped the workbench toward the aim's height and back, hold_test 11 Dec). 49e refuses it meanwhile
        tz = g_hold.lastZ - (g_hold.zOffset - zBottom);
    if (!f4hold)
        tz += g_hold.zOffset - zBottom;
    if (wallHit)  // CastSelection's ForwardCast: on the wall at the hits' centre
        tz = wallZ;
    g_hold.onWall = wallHit;

    float yawOut = g_hold.yawDeg;
    float sx = 0.f, sy = 0.f, sz = 0.f, syaw = 0.f;
    perf::Part("the hold's ground");
    // Two free poses are tried: the one on the ground under the piece and one at the height of what the crosshair is on
    // (Fallout 4 holds a piece at the crosshair's point, so a floor aimed at a stairwell's top, 224 up, or a roof aimed
    // at a wall's top meets the points up there; our free pose stands on the ground under the piece's origin, which
    // past a wall's top is the land below, 200 and more under those points and out of the 68 units' reach). The
    // closer pair wins; the pair held last frame keeps its 8 units' grace in each (FindSnap).
    // A third, the piece's origin at the crosshair's point (APPROX(aimed-body): F4 holds a piece by its origin there, which a roof's
    // origin, 200 under its body, takes to the floor of the room the player looks into, its ceiling points at the
    // walls' tops; ours stands the body on the point)
    g_hold.freeX = tx, g_hold.freeY = ty, g_hold.freeZ = tz;
    SnapKeep keep0 = g_hold.snapKeep;
    struct Try { UInt32 to = 0; float x = 0.f, y = 0.f, z = 0.f, yaw = 0.f, gap = 0.f; SnapKeep keep; bool kept = false, under = false; };
    Try tries[3];
    // F4's hold tries the pose the ground left it at, as Fallout 4 does; the two others are OURS(snap-three-poses): where it is held before
    // the ground, and standing on the ground when it is sunk (a block sunk by the look still finds its neighbour)
    const bool try1 = f4hold ? true : aimHit, try2 = f4hold ? groundHit : aimHit;
    const float aimZs[3] = {tz, f4hold ? freeZ : aimHit ? hit[2] + g_hold.zOffset - zBottom : 0.f,
                            f4hold ? gz - baseZ : aimHit ? hit[2] + g_hold.zOffset : 0.f};
    int bestTry = -1;
    for (int k = 0; k < 3; ++k)
    {
        if (k && (!(k == 1 ? try1 : try2) || fabsf(aimZs[k] - tz) <= 4.f || (k == 2 && fabsf(aimZs[2] - aimZs[1]) <= 4.f)))
            continue;
        Try& tr = tries[k];
        tr.keep = keep0;
        tr.to = FindSnap(ref, tx, ty, aimZs[k], g_hold.yawDeg, &tr.x, &tr.y, &tr.z, &tr.yaw, &tr.gap, true, &tr.keep,
                         turning);
        // a snap into something of New Vegas's isn't made, the piece stays free
        if (const int is = tr.to && !fwd ? hold4::SnapPlace(ref, tr.to, tr.x, tr.y, tr.z + g_hold.snapDrop, tr.yaw / 57.29578f) : 0)
            tr.to = is == 1 ? 0 : tr.to, tr.under = is == 2;
        tr.kept = tr.to && keep0.ref && tr.keep.ref == keep0.ref && tr.keep.b == keep0.b &&
                  (turning || tr.keep.a == keep0.a) &&
                  (tr.keep.pinned || tr.gap <= SnapRadiusOf(ref) * 1.4143f);  // (one past the reach yields to a close one)
        if (!tr.to)
            continue;
        // the pair held last frame first, then the closer pair
        if (bestTry < 0 || (tr.kept && !tries[bestTry].kept) || (tr.kept == tries[bestTry].kept && tr.gap < tries[bestTry].gap))
            bestTry = k;
    }
    perf::Part("the hold's snap search");
    g_hold.snapTarget = bestTry >= 0 ? tries[bestTry].to : 0;
    g_hold.snapKeep = bestTry >= 0 ? tries[bestTry].keep : SnapKeep();
    g_hold.snapFrom = (unsigned char)(bestTry + 1);
    g_hold.snapGap = bestTry >= 0 ? tries[bestTry].gap : 0.f;
    g_hold.snapUnder = bestTry >= 0 && tries[bestTry].under;
    if (bestTry >= 0)
        sx = tries[bestTry].x, sy = tries[bestTry].y, sz = tries[bestTry].z, syaw = tries[bestTry].yaw;
    if (g_hold.snapTarget)
    {
        tx = sx;
        ty = sy;
        tz = sz + g_hold.snapDrop;
        yawOut = syaw;
    }
    else if (g_hold.moved && !g_hold.wasSnapped)
    {
        // free and free last frame: the height glides (at most 10 units a frame at 60 fps) instead of jumping, so a ray
        // that once meets something else for a frame doesn't throw the piece up and down. A real step (the crosshair onto
        // a foundation's top) still gets there in a few frames.
        float step = 600.f * dt, dz = tz - g_hold.lastZ;
        if (fabsf(dz) > step)
            tz = g_hold.lastZ + (dz > 0 ? step : -step);
        if (fabsf(tz - g_hold.lastZ) < 0.25f)
            tz = g_hold.lastZ;
    }
    g_hold.wasSnapped = g_hold.snapTarget != 0;
    SnapClick(g_hold.wasSnapped);
    g_hold.sunk = groundHit ? std::max(0.f, gz - (tz + baseZ)) : 0.f;
    g_hold.inEarth = earth && groundHit && tz + baseZ <= gz + 0.5f && g_hold.sunk <= SinkLimitOf(ref) + 0.5f;
    if (g_hold.sunk > 0.5f)
        tf.path |= 64;
    // 49e: no ground under an unsnapped piece: Evaluate refuses it until the ray finds some. 49f (review46 N3): which
    // refusal: ground found 4,000 to 20,000 under the player by a second ray (a drop: a cliff's edge), or the held
    // piece's own hits used up the ray's six steps, is "no ground within reach"; nothing at all, the cells' collision
    // not there yet at arrival, stays "no ground here yet"
    bool deep = false;
    if (!groundHit && !g_hold.snapTarget && !ownCap)
    {
        float from[3] = {tx, ty, ppos[2] - 4000.f}, to[3] = {tx, ty, ppos[2] - 20000.f}, hit[3] = {};
        deep = Raycast(p, from, to, hit);
    }
    const int noGround = nvws::benches::NoGroundKind(g_hold.snapTarget != 0, groundHit, ownCap, deep);
    // one line when it starts (at most one a second: a ray that comes and goes) and, 49f (review46 N2), always one
    // when a logged one ends, so the log never shows a refusal with no end; a change of kind while logged, its own
    // line at most once a second
    if (noGround != g_hold.noGround)
    {
        static DWORD lastStart = 0, lastKind = 0;
        if (noGround && !g_hold.noGround)
        {
            g_hold.noGroundAt = now;
            if (now - lastStart >= 1000)
            {
                lastStart = now;
                g_hold.noGroundLogged = true;
                Log("build: hold: no ground under %08X at %.0f %.0f: refused, %s (49e)", g_hold.refID, tx, ty,
                    nvws::benches::NoGroundWhy(noGround));
            }
        }
        else if (!noGround)
        {
            if (g_hold.noGroundLogged)
                Log("build: hold: ground under %08X again after %u ms (49e)", g_hold.refID, now - g_hold.noGroundAt);
            g_hold.noGroundLogged = false;
        }
        else if (g_hold.noGroundLogged && now - lastKind >= 1000)
        {
            lastKind = now;
            Log("build: hold: no ground under %08X now: %s (49f)", g_hold.refID, nvws::benches::NoGroundWhy(noGround));
        }
    }
    g_hold.noGround = noGround;
    g_hold.lastX = tx;
    g_hold.lastY = ty;
    g_hold.lastZ = tz;
    g_hold.lastYaw = yawOut;
    g_hold.moved = true;
    if (g_holdTrace.size() < g_holdTraceWant)
    {
        tf.outZ = tz, tf.yaw = yawOut, tf.snapped = g_hold.snapTarget != 0;
        tf.outX = tx, tf.outY = ty, tf.snapRef = g_hold.snapTarget, tf.snapFrom = g_hold.snapFrom, tf.snapGap = g_hold.snapGap;
        tf.snapA = (signed char)g_hold.snapKeep.a, tf.snapB = (signed char)g_hold.snapKeep.b;
        g_holdTrace.push_back(tf);
    }
    perf::Part("the hold's rest");
    MoveStaticRef(ref, tx, ty, tz, yawOut);
}

// ---------------------------------------------------------------------------------------------------
// x87 guard. Engine calls made through a pointer of the wrong return type can leave values on the x87 register stack (a
// float return nobody pops). A few frames of that and the floating point after it runs out of registers and gives NaN
// from finite inputs: a held piece's box (always "in the way") and its slope (90 degrees) did (10 Dec). The frame's
// handler starts with the stack empty, so after each feature's tick anything left is a leak: emptied here (the control
// word kept) and logged once per place with its count.
int X87Depth()
{
    unsigned char env[28];
    asm volatile("fnstenv %0\n\tfldenv %0" : "=m"(env));
    unsigned tag = env[8] | (env[9] << 8);
    int n = 0;
    for (int i = 0; i < 8; ++i)
        n += ((tag >> (2 * i)) & 3) != 3;
    return n;
}

void X87Guard(const char* after)
{
    perf::Part(after);
    int n = X87Depth();
    if (!n)
        return;
    unsigned char env[28];
    asm volatile("fnstenv %0" : "=m"(env));
    env[4] = 0, env[5] &= ~0x38;      // status word: exception flags cleared (stack fault), TOP = 0
    env[8] = env[9] = 0xFF;           // tag word: all empty
    asm volatile("fldenv %0" : : "m"(env));
    static std::map<std::string, int> seen;
    if (seen[after]++ == 0)
        Log("x87: %d value(s) left on the stack after %s: emptied (logged once)", n, after);
}

// ---------------------------------------------------------------------------------------------------
// Features, one file each (parallel sessions each own one): workbench + menu, place/move/store/scrap, NV clutter.
namespace build { void Msg(const char* fmt, ...); }
namespace settle { unsigned MsSinceLoad(); }
#include "ws_save.inc"         // the one file beside a save; every feature below keeps its section in it
#include "ws_settlements.inc"  // the settlements table (clutter.txt), shared by every feature below
// 51d: the placer's hold, from settle's clocks (declared in namespace placer, above settle)
nvws::placer::Hold placer::Held(unsigned* ms, DWORD* key)
{
    const unsigned landed = settle::MsSinceGotoLanded(), cell = settle::MsSinceCellChange();
    const nvws::placer::Hold h = nvws::placer::HoldNow(settle::GotoOn(), landed, cell);
    if (ms)
        *ms = h == nvws::placer::kHoldLanded ? landed : h == nvws::placer::kHoldCell ? cell : 0u;
    if (key)  // one held line per goto, snap or clock restart
        *key = settle::CellChangedAt() * 3u + settle::GotoLandedAt() * 5u + (DWORD)h * 7u + (settle::GotoOn() ? 11u : 0u);
    return h;
}
// 51j: from a load until its cells settle (called from the features' ticks, after settle::Tick's clock)
bool settle::LoadSettling()
{
    if (g_loadWaits && !nvws::placer::LoadWaits(placer::Held(nullptr, nullptr), MsSinceLoad()))
        g_loadWaits = false;
    return g_loadWaits;
}
namespace command  // ws_command.inc (D3: F4's command mode in build mode), included after supply
{
std::string Hint();
bool TakeE();
bool TakeKey(int vk);
void Frame();
void Light(bool on);
bool Talking();
}
namespace clutter
{
std::string ScrapQuestion(UInt32 base);     // ws_clutter.inc: the confirm box's text for a piece of clutter
bool ScrapByKey(UInt32 id);                 // ws_clutter.inc: its yes
}
#include "ws_menu.inc"
#include "ws_stamp.inc"  // after menu: what the setup built, checked at the main menu
#include "ws_undo.inc"  // after menu: more than 100 of our pieces cut into one navmesh (the game's own array ends there)
#include "ws_surface.inc"  // before build: where a piece may stand by water and soil (IsLocationValid)
#include "ws_solid.inc"  // a shape against the Havok world: what it meets, what it is in
#include "ws_hold.inc"   // what a held piece stands on and cuts into, as Fallout 4 asks it
#include "ws_build.inc"
#include "ws_border.inc"  // after build: the settlement's border in free build mode
#ifdef NVWS_TESTBUS
// 51m: the old placer's markers in a save (51b to 51l: XMarkerHeadings, persistent, filed in their worldspace's map by
// a position written over since), taken out once a load has settled. 51n: the test build only.
namespace placer
{
struct Markers
{
    std::vector<std::pair<UInt32, void*>> ours, others;  // created XMarkerHeadings, not deleted: the id looked up, the ref
    int bad = 0;                                         // skipped: not good refs (logged)
};

inline void* World(void* r) { return ((void*(__thiscall*)(void*))0x00575d70)(r); }  // TESObjectREFR's worldspace

// a bench or crate of NVWorkshop.esp's, never the game's own base that stands in for it without the esp (51n)
bool BenchOrCrate(UInt32 base)
{
    return (base == menu::OwnBenchBase() && base != menu::kBenchBase) ||
           (base == build::CrateBase() && base != build::kBenchStubBase);
}

// 51n: f, the form looked up by id, is a live TESObjectREFR that carries that id. The load crash frees a marker's
// memory while the game still lists it: its first two dwords (the vtable and the form type) are the pool's links then.
const UInt32 kRefVt = 0x0102F55C;  // TESObjectREFR's vtable
bool Good(void* f, UInt32 id)
{
    return f && !IsBadReadPtr(f, 0x68) && *(UInt32*)f == kRefVt && FormType(f) == kFormType_Reference && FormID(f) == id;
}

// Logs a form that isn't a good ref, when it is a marker's (the base's pointer, not read through) or carries another id
// than the one that names it. True: logged.
bool SayBad(void* f, UInt32 id, void* markerBase)
{
    if (IsBadReadPtr(f, 0x24))
    {
        Log("placer: skipped: %08X isn't a good ref: its memory can't be read (51n)", id);
        return true;
    }
    const bool marker = *(void**)((char*)f + 0x20) == markerBase;
    if (Good(f, id) || (!marker && FormID(f) == id))
        return false;
    Log("placer: skipped: %s%08X isn't a good ref: first dword %08X, type %02X, id %08X (51n)", marker ? "marker " : "", id,
        *(UInt32*)f, (unsigned)FormType(f), FormID(f));
    return true;
}

// Which are ours: nvws::placer::Kept
Markers Find()
{
    Markers k;
    std::vector<std::pair<UInt32, void*>> all;
    std::vector<void*> benches;
    void* const markerBase = LookupForm(pl::kBase);
    refs::Walk(refs::kDyn, [&](void* f) {
        const UInt32 id = FormID(f);
        if (!Good(f, id))
        {
            k.bad += SayBad(f, id, markerBase);
            return;
        }
        void* b = BaseForm(f);
        const UInt32 base = b ? FormID(b) : 0;
        if (!base || (build::FormFlags(f) & build::kFlagDeleted))
            return;
        if (base == pl::kBase)
            all.emplace_back(id, f);
        else if (BenchOrCrate(base))
            benches.push_back(f);
    });
    for (const auto& m : all)
    {
        void* f = m.second;
        void* n = LookupForm(m.first + 1);
        void* nb = n && FormID(n) == m.first + 1 && IsPieceRefType(FormType(n)) ? BaseForm(n) : nullptr;
        const bool nextOurs = nb && (BenchOrCrate(FormID(nb)) || build::IsPieceBase(nb));
        float best = -1.f;
        void* w = World(f);
        for (void* b : benches)
        {
            const float dx = RefPos(f)[0] - RefPos(b)[0], dy = RefPos(f)[1] - RefPos(b)[1];
            const float d = sqrtf(dx * dx + dy * dy);
            if (w && World(b) == w && (best < 0.f || d < best))
                best = d;
        }
        (pl::Kept(pl::kBase, RefPersists(f), nextOurs, best) ? k.ours : k.others).push_back(m);
    }
    return k;
}

// The cells ref is filed under in world's map of persistent statics (+0x50, a NiTPointerMap: +4 the table's size, +8
// the table, an item {next, key, list}; a list's node {ref, next}), read under the engine's lock on it (0x011CA60C)
std::vector<UInt32> FiledUnder(char* world, void* ref)
{
    std::vector<UInt32> keys;
    ((void(__thiscall*)(void*, int))0x004538a0)((void*)0x011CA60C, 0);
    const UInt32 size = *(UInt32*)(world + 0x54);
    void*** table = *(void****)(world + 0x58);
    for (UInt32 i = 0; table && i < size; ++i)
        for (void** it = table[i]; it; it = (void**)it[0])
            for (void** n = (void**)it[2]; n; n = (void**)n[1])
                if (n[0] == ref)
                    keys.push_back((UInt32)(uintptr_t)it[1]);
    ((void(__thiscall*)(void*))0x004538c0)((void*)0x011CA60C);
    return keys;
}

// Takes ref out of the map wherever it is filed: the engine's own removal (TESWorldSpace 0x00587e40) looks under the
// cell of the ref's position, so for each call the position is a point of the cell it is filed under.
void Unfile(void* ref)
{
    char* world = (char*)World(ref);
    if (!world)
        return;
    float* pos = RefPos(ref);
    const float keep[3] = {pos[0], pos[1], pos[2]};
    int wrong = 0;
    std::vector<UInt32> keys = FiledUnder(world, ref);
    const int n = (int)keys.size();
    for (UInt32 key : keys)
    {
        wrong += key != pl::KeyAt(keep[0], keep[1]);
        pos[0] = pl::KeyMid(pl::KeyX(key)), pos[1] = pl::KeyMid(pl::KeyY(key));
        ((void(__thiscall*)(void*, void*))0x00587e40)(world, ref);
    }
    pos[0] = keep[0], pos[1] = keep[1], pos[2] = keep[2];
    const int left = (int)FiledUnder(world, ref).size();
    Log("placer: marker %08X was filed under %d cell(s), %d of them not its own; %d left", FormID(ref), n, wrong, left);
}

void Say(const char* what, void* f)
{
    const float* q = RefPos(f);
    Log("placer: %s marker %08X at %.0f %.0f %.0f (flags %08X) (51m)", what, FormID(f), q[0], q[1], q[2],
        build::FormFlags(f));
}

void Tick()
{
    if (!g_sweepDue || settle::LoadSettling())
        return;
    g_sweepDue = false;
    const Markers k = Find();
    for (const auto& m : k.others)
        Say("left alone:", m.second);
    void* const markerBase = LookupForm(pl::kBase);
    for (const auto& m : k.ours)
    {
        void* f = LookupForm(m.first);
        if (f != m.second || !Good(f, m.first))  // 51n: again, just before: the ones deleted before it ran engine code
        {
            if (!f || !SayBad(f, m.first, markerBase))
                Log("placer: skipped: marker %08X isn't a good ref: its id now names %08X, not %08X (51n)", m.first,
                    (UInt32)(uintptr_t)f, (UInt32)(uintptr_t)m.second);
            continue;
        }
        Say("removed: a save's old", f);
        Unfile(f);
        build::DeleteRef(f);
    }
}

// each save: the markers going into it (0 of ours wanted)
void CountAtSave()
{
    const Markers k = Find();
    Log("placer: this save holds %d marker(s) of ours, %d other(s)", (int)k.ours.size(), (int)k.others.size());
}
}  // namespace placer
#endif
#include "ws_clutter.inc"
#include "ws_navmesh.inc"
#include "ws_navbuild.inc"  // after navmesh: its engine helpers
#include "ws_power.inc"
#include "ws_settlers.inc"  // after power: the beacon and powered pieces read power::g_powered
#include "ws_brahmin.inc"   // after settlers, before daily: the settlements' brahmin (BRAHMIN.md); daily keeps the refs
namespace wsattack
{
void Begin(int site, int strength, const std::string& type);  // ws_attack.inc: an attack with the player near
int AttackerAt(int site, int strength);  // who comes to a site (am::AttackerCode)
}
#include "ws_daily.inc"     // after settlers: the exact daily update, assignment and greeting values it hooks
#include "ws_firstcall.inc" // after daily: the first beacon's settlers, the first settler's happiness
#include "ws_raidquest.inc"  // before attack: the map objective of a settlement under attack
#include "ws_unhappy.inc"   // after daily: a settlement whose people stay unhappy (@canlose) is lost
#include "ws_attack.inc"    // after daily: the live attack (player present) resolves through ws_daily's ResolveAway
#include "ws_trade.inc"     // after settlers: traders, the settler dialog, the settlements page (phase 3)
#include "ws_supply.inc"    // after trade: provisioners and supply lines (phase 3)
#include "ws_merchant.inc"  // after supply: the special merchant a top store in a big settlement draws
#include "ws_command.inc"   // after supply: F4's command mode in build mode (D3)
#include "ws_viewkey.inc"   // after command: the view key held in a settlement opens build mode
#include "ws_stores.inc"    // after trade and daily: the crate's food, water and scrap (STORES_REAL)
#include "ws_page.inc"      // after supply: the settlements page over the HUD, by keyboard (phase 3)
#include "ws_use.inc"       // after page: crops, pumps, bells and radios used by hand
#include "ws_people.inc"    // after use: how people talk and stand
#include "ws_stock.inc"     // after supply and page: what pays for a piece: linked workbenches, the bag, junk (F4's rules)
#include "ws_items.inc"     // after use: the workbench's R (what is in it); what items_test.py reads
#include "ws_racks.inc"     // after stock: the bobblehead stand and the magazine racks show what is on them
#include "ws_loose.inc"     // after stock: a loose gun, bottle or toy in build mode: moved, stored, scrapped
#include "ws_health.inc"    // after daily: crops, generators, water and shops destroyed by hits, as Fallout 4's
#include "ws_devices.inc"   // after use: sirens, televisions, delay switches, plates, tripwires, traps, the terminal, the mat
#include "ws_levers.inc"    // after power: a switch's lever moves
#include "ws_bodies.inc"    // after daily: corpses caught in a wall, dead turrets off their post, fallen boards in a new piece
#include "ws_ghost.inc"     // after daily and stock: pieces' outlines, and building a destroyed one again
#include "ws_wirehand.inc"  // after power and ghost: a wire while it is strung, and one aimed at
#include "ws_break.inc"     // after ghost: pieces broken by NV Destruction, their damage and repair
#include "ws_caravan.inc"   // after devices: the hitching post's caravans
#include "ws_ask.inc"       // after people: a settler's things, what they need, a new one asking for work
#include "ws_companions.inc"  // after ask: a companion sent home lives at a settlement
#include "ws_menuinfo.inc"  // the bar's texts: reads settlers:: and power::
#include "ws_tips.inc"      // Fallout 4's workshop lessons, each once
#include "ws_search.inc"    // after tips: tag for search
#ifdef NVWS_TESTBUS
#endif

// 44: build::DeleteRef's first step. Every actor the workshop links that is linked to ref moves before ref is disabled
// and marked for delete (MarkForDelete queues it for the per-frame cleanup to free, and an actor's package that still
// read the link exited the game: the builder's round on 40, page_test pt2, a settler's sandbox package at Raided
// Farmstead's deleted workbench). Settlers: their anchor without ref (Reanchor). Brahmin: their trough or anchor
// without ref (Link). Attackers: the attack's anchor without ref, else no package. Pack brahmin following a deleted
// provisioner: no link. settlers::g_going makes Anchor and the trough search skip ref meanwhile.
namespace links
{
int g_moved = 0;  // tests: ws_settle_reanchored's companion
// 44g (44f's MoveLinkHeld pattern, for the attackers and the pack brahmin): a delete while the player's cell settles
// (settle::CellClock; HoldAI's cell window: round 49's third exit was a package 0.73 s after a moveto back) moves the
// link at once (a link to the ref would point at freed memory), but the package work waits: what each actor is owed,
// done by PayOwed once the hold ends.
struct OwedPkg
{
    UInt32 ref = 0;
    UInt32 add = 0;       // AddScriptPackage this (the attack's post), 0: none
    bool remove = false;  // RemoveScriptPackage first (no anchor left)
    const char* who = "";
};
std::vector<OwedPkg> g_owed;
int g_paid = 0;  // tests: owed packages done
inline bool PkgHeld() { return nvws::navgate::HoldAI(false, settle::MsSinceCellChange()) != nvws::navgate::kAIGo; }
void Owe(UInt32 ref, UInt32 add, bool remove, const char* who)
{
    for (OwedPkg& o : g_owed)
        if (o.ref == ref)
        {
            o.add = add, o.remove = remove, o.who = who;  // the last delete's word stands
            return;
        }
    g_owed.push_back({ref, add, remove, who});
}
// every frame (the main loop, after the features' ticks): the packages owed, once the cell has settled
void PayOwed()
{
    if (g_owed.empty() || PkgHeld())
        return;
    for (const OwedPkg& o : g_owed)
    {
        void* a = LookupForm(o.ref);
        if (!a || (build::FormFlags(a) & build::kFlagDeleted))
            continue;
        if (o.remove)
            RunCmd(a, "RemoveScriptPackage");
        if (o.add)
            RunCmd(a, "AddScriptPackage %08X", o.add);
        RunCmd(a, "EvaluatePackage");
        ++g_paid;
        Log("links: %s %08X's package after the cell settled (%s)", o.who, o.ref,
            o.add ? "the attack's post" : o.remove ? "none" : "evaluated");
    }
    g_owed.clear();
}
void BeforeGone(void* ref)
{
    if (!ref)
        return;
    const UInt32 id = FormID(ref);
    settlers::g_going = ref;
    companion::BeforeGone(ref);
    int n = 0;
    for (settlers::Settler& s : settlers::g_settlers)
    {
        void* a = LookupForm(s.ref);
        const bool linkIsGone = a && a != ref && settlers::LinkedRef(a) == ref;
        // 44d (review38 S1): linked elsewhere (another feature drives it) but its record names the ref: forgotten
        if (a != ref && nvws::benches::ForgetGoneTarget(s.aiTarget, s.aiPtr, id, ref, linkIsGone))
        {
            s.aiTarget = 0, s.aiPtr = nullptr, s.aiPkg = 0;
            Log("settlers: %08X's last target %08X is going (its link is elsewhere): forgotten", s.ref, id);
        }
        if (linkIsGone)
            {
                // 44c: one another feature drives (a provisioner) or a test holds keeps its package, as Tick leaves it;
                // only its link moves (Relink), since a link to the ref would point at freed memory
                bool keep = settlers::g_aiOwnedBy && settlers::g_aiOwnedBy(s.ref);
#ifdef NVWS_TESTBUS
                keep = keep || settlers::Held(s.ref);
#endif
                if (keep)
                    settlers::Relink(s, a, ref, id, "deleted");
                else if (settlers::HoldFor(s) != nvws::navgate::kAIGo)  // 44f (review41 N1): the link only, as Tick
                    settlers::MoveLinkHeld(s, a, id, "deleted");
                else
                    settlers::Reanchor(s, a, ref, id, "deleted");
                ++n;
            }
    }
    for (size_t i = 0; i < wsdaily::g_sites.size(); ++i)
        for (unsigned b : wsdaily::g_sites[i].brahmin)
            if (void* a = LookupForm(b))
                if (a != ref && settlers::LinkedRef(a) == ref)
                    brahmin::Link(a, (int)i, true), ++n;  // 44f: moved even while the cell settles
    for (const wsattack::Attacker& at : wsattack::g_attackers)
        if (void* a = LookupForm(at.ref))
            if (a != ref && settlers::LinkedRef(a) == ref)
            {
                // 44c (review35 R2): the attack's own settlement, not the selected one (Anchor()'s default: Wolfhorn when
                // the player is outside every area, so a fight at another settlement sent its attackers to Wolfhorn)
                void* an = settlers::Anchor(wsattack::Site());
                const bool toAnchor = an && an != ref && an != Player();
                const bool held = PkgHeld();  // 44g: the link now, the package once the cell settles
                if (toAnchor)
                {
                    RunCmd(a, "SetLinkedRef %08X", FormID(an));
                    if (!held)
                        RunCmd(a, "AddScriptPackage %08X", settlers::kPkgPost);
                }
                else
                {
                    if (!held)
                        RunCmd(a, "RemoveScriptPackage");
                    RunCmd(a, "SetLinkedRef");
                }
                if (held)
                    Owe(at.ref, toAnchor ? settlers::kPkgPost : 0, !toAnchor, "attacker");
                else
                    RunCmd(a, "EvaluatePackage");
                Log("attack: %08X was linked to %08X (deleted): now %08X%s", at.ref, id, toAnchor ? FormID(an) : 0,
                    held ? ", its package once the player's cell settles" : "");
                ++n;
            }
    if (FormType(ref) == kFormType_Character)  // only a provisioner has followers (a scan of the FF ids: not per piece)
        supply::ForEachPack([&](void* f) {
            if (f != ref && settlers::LinkedRef(f) == ref)
            {
                RunCmd(f, "SetLinkedRef");
                const bool held = PkgHeld();  // 44g: the link now, EvaluatePackage once the cell settles
                if (held)
                    Owe(FormID(f), 0, false, "pack brahmin");
                else
                    RunCmd(f, "EvaluatePackage");
                Log("supply: pack brahmin %08X was linked to %08X (deleted): no link%s", FormID(f), id,
                    held ? ", its package once the player's cell settles" : "");
                ++n;
            }
        });
    caravan::BeforeGone(ref);
    settlers::g_going = nullptr;
    g_moved += n;
    if (n)
        Log("links: %08X deleted: %d linked actor(s) moved first", id, n);
}
}  // namespace links

// The settlements page's attack column for settlement i (trade::g_attackHook): the live fight or the pending one at the
// attack's settlement; at any settlement, an off-screen attack's damage waiting for the player's return, how its last
// attack went while its event holds (F4's DaysSinceLastAttack under 3), or its damaged pieces. Phase 2's wording
// (attacks_test.py reads it), per settlement since MULTI_DAILY.
namespace wsattack
{
std::string PageState(int i)
{
    if (i < 0 || !settle::Get(i))
        return "none";
    char b[96];
    if (i == Site() && g_state == kFighting)
    {
        int alive = 0;
        for (const Attacker& at : g_attackers)
            if (void* r = LookupForm(at.ref))
                alive += !(*(UInt32*)((char*)r + 0x08) & 0x820) && !settlers::IsDead(r);
        snprintf(b, sizeof b, "under attack (%d left)", alive);
        return b;
    }
    if (i == Site() && g_state == kPending)
        return "attackers coming";
    const nvws::daily::Carry c = wsdaily::CarryOf(i);
    if (c.pendingSpread)
        return "attacked while away: damage to see";
    if (c.lastAttack != nvws::dialogue::LastAttack::None && c.daysSinceLastAttack < 3)
        return c.lastAttack == nvws::dialogue::LastAttack::Lost ? "lost the last attack" : "held off the last attack";
    if (int n = wsdaily::DamagedPieces(i))
    {
        snprintf(b, sizeof b, "%d damaged pieces", n);
        return b;
    }
    return "none";
}
const bool g_pageHooked = (trade::g_attackHook = &PageState, true);
}  // namespace wsattack

#ifdef NVWS_TESTBUS
// The player's drift (settlers_test, rounds 44 and 50: a slide at 12-25 units a second in one world direction, through
// SetPos and a MoveTo onto the player). Test builds only, read-only: the player's position every frame (about 2 s),
// a line when a slide starts and when it ends (so the plugin log dates it against the hold's and the bench's lines),
// and ws_player_motion. nvws::motion (ws_motion_map.h) reads the samples.
namespace motion
{
namespace mo = nvws::motion;
const int kSamples = 128;
mo::Sample g_s[kSamples];
int g_n = 0, g_head = 0;  // ring: g_head is the next slot
bool g_sliding = false;
DWORD g_slideFrom = 0;
float g_slideTop = 0.f;
// 51c (round 50: other labs' launches on a test machine stalled this game 22 and 96 s, and each drift came after them): the
// last frame gap over kStallMs, how long, and when. The harness logs every gap over 80 ms; the tests read this one
// (ws_player_motion) to wait out a recent stall before reading or setting START.
const DWORD kStallMs = 1000;
DWORD g_lastFrame = 0, g_stallMs = 0, g_stallAt = 0;
int g_stalls = 0;

// the samples oldest first
int Ordered(mo::Sample* out)
{
    for (int i = 0; i < g_n; ++i)
        out[i] = g_s[(g_head - g_n + i + kSamples) % kSamples];
    return g_n;
}

mo::Motion Now(unsigned windowMs)
{
    mo::Sample v[kSamples];
    const int n = Ordered(v);
    return mo::Over(v, n, windowMs);
}

void Frame(DWORD now)
{
    if (g_lastFrame && now - g_lastFrame >= kStallMs)
        g_stallMs = now - g_lastFrame, g_stallAt = now, ++g_stalls;
    g_lastFrame = now;
    void* p = Player();
    if (!p)
        return;
    const float* pos = RefPos(p);
    g_s[g_head] = {now, pos[0], pos[1], pos[2]};
    g_head = (g_head + 1) % kSamples;
    if (g_n < kSamples)
        ++g_n;
    const mo::Motion m = Now(500);
    const bool sliding = mo::Sliding(m);
    if (sliding && !g_sliding)
    {
        g_slideFrom = now, g_slideTop = m.speed;
        Log("motion: the player moving %.1f units a second towards %.0f (over %u ms, dz %.1f) at %.0f %.0f %.0f", m.speed,
            m.heading, m.spanMs, m.dz, pos[0], pos[1], pos[2]);
    }
    else if (sliding)
        g_slideTop = std::max(g_slideTop, m.speed);
    else if (g_sliding && m.known && m.spanMs >= mo::kSlideSpanMs)
        Log("motion: the player still again after %lu ms of motion (top %.1f units a second) at %.0f %.0f %.0f",
            (unsigned long)(now - g_slideFrom), g_slideTop, pos[0], pos[1], pos[2]);
    if (sliding || (m.known && m.spanMs >= mo::kSlideSpanMs))
        g_sliding = sliding;
}

void Reset()
{
    g_n = g_head = 0, g_sliding = false;
    g_lastFrame = 0;  // 51c: a load or the menus isn't a stall
}

// ws_player_motion: the motion over 0.5 and 1 s, the character controller (MobileObject::GetPhysicsCharacterController
// 0x009306d0), the process's sit/sleep state (BaseProcess vtable slot 0x12F, +0x4BC: 0 normal, 4 sitting, 9 sleeping;
// decomp BaseProcess.h), what the player stands on (a ray from 50 over its feet to 400 under: the ref, its base,
// the layer, how far under the feet) and its cell. New Vegas has no ladder movement (its ladders are doors), so there
// is no ladder state to read. The controller's own velocity isn't read: its layout isn't in the decomp; the frames'
// positions give the same speed.
void Report()
{
    void* p = Player();
    if (!p)
    {
        modlab::Out("ws_player_motion: no player");
        return;
    }
    const mo::Motion h = Now(500), s1 = Now(1000);
    void* ctl = ((void*(__thiscall*)(void*))0x009306d0)(p);
    void* proc = *(void**)((char*)p + 0x68);
    const int sit = proc ? ((int(__thiscall*)(void*))(*(void***)proc)[0x12F])(proc) : -1;
    const float* pos = RefPos(p);
    float from[3] = {pos[0], pos[1], pos[2] + 50.f}, to[3] = {pos[0], pos[1], pos[2] - 400.f}, hit[3] = {};
    int layer = -1;
    void* col = nullptr;
    const bool got = Raycast(p, from, to, hit, &layer, &col);
    void* under = got ? clutter::RefFromCollidable(col) : nullptr;
    void* ub = under ? BaseForm(under) : nullptr;
    void* world = nullptr;
    const int kind = settle::CellOf(p, &world);
    void* cell = ParentCell(p);
    modlab::Out("ws_player_motion: %.1f units a second towards %.0f over %u ms (%d frames%s, dz %.1f); 1 s: %.1f towards "
                "%.0f over %u ms; %s; controller %p; sitsleep %d; under: %s ref %08X base %08X layer %d, %.1f under the "
                "feet; cell %08X %s world %08X; at %.1f %.1f %.1f",
                h.speed, h.heading, h.spanMs, h.n, h.jumped ? ", after a jump" : "", h.dz, s1.speed, s1.heading,
                s1.spanMs, mo::Sliding(h) ? "sliding" : "not sliding", ctl, sit, got ? "hit" : "nothing",
                under ? FormID(under) : 0u, ub ? FormID(ub) : 0u, layer, got ? pos[2] - hit[2] : 0.f,
                cell ? FormID(cell) : 0u, kind == nvws::benches::kCellInterior ? "interior" : "exterior",
                world ? FormID(world) : 0u, pos[0], pos[1], pos[2]);
    modlab::Value("ws_motion_speed", h.speed);
    modlab::Value("ws_motion_heading", h.heading);
    modlab::Value("ws_motion_speed1s", s1.speed);
    modlab::Value("ws_motion_sliding", mo::Sliding(h) ? 1.f : 0.f);
    modlab::Value("ws_motion_ctl", ctl ? 1.f : 0.f);
    modlab::Value("ws_motion_sitsleep", (float)sit);
    modlab::Value("ws_motion_underdz", got ? pos[2] - hit[2] : -1.f);
    modlab::Value("ws_motion_underpiece", under && ub && (FormID(under) >> 24) == 0xFF ? 1.f : 0.f);
    // 51c: the last frame stall over 1 s (-1: none since the plugin loaded)
    const DWORD now = GetTickCount();
    if (!g_stallAt)
        modlab::Out("ws_player_motion: last stall none");
    else
        modlab::Out("ws_player_motion: last stall %lu ms, %lu ms ago (%d over 1 s)", (unsigned long)g_stallMs,
                    (unsigned long)(now - g_stallAt), g_stalls);
    modlab::Value("ws_motion_stall", g_stallAt ? (float)g_stallMs : -1.f);
    modlab::Value("ws_motion_stallago", g_stallAt ? (float)(now - g_stallAt) : -1.f);
}
}  // namespace motion

#ifdef NVWS_TESTBUS
// listcheck (12 Dec, test builds only): finds the step that leaves a freed ref in the game's own lists. The guard
// the plugin had until 25 Dec kept it off freed FF refs, but the game's code still read one: TESObjectCELL::
// AddReference (0x00548230) faulted on a ref from the worldspace's persistent lists when a cell loaded
// (TESWorldSpace::AddCellReferences 0x00588150 walks them). Every 250 ms this walks, for each worldspace the player has
// been in: the persistent cell's references (world+0x34, cell+0xAC: BSSimpleList), the grid map of persistent refs
// (world+0x50: NiTPointerMap<key, BSSimpleList*>) and the persistent actor list (world+0x60). An entry is dead when its
// memory isn't readable or its first word isn't a reference class's vtable: a destructor leaves TESForm's (0x0101C794)
// or BaseFormComponent's (0x01011D68), and the heap may write over it. The first time an entry is dead it is logged
// ("listcheck:") with the steps before it (loads, saves, deletes, placements, the bus's console lines and verbs).
// Reads only. ws_listcheck reports; ws_listcheck 0|1 turns the walk off or on. Off until a test asks (25 Dec: a walk is
// 80 ms, 470 at worst, four times a second: 6 to 20 frames a second in every lab and in the creator's play copy, 55 to 69
// without it).
namespace lchk
{
struct StepRec
{
    DWORD at;
    char text[120];
};
std::mutex g_lock;
StepRec g_ring[48];
int g_next = 0, g_count = 0;
bool g_on = false;
bool g_heap = true;  // the heap watch (ws_listcheck heap 0|1)
DWORD g_lastWalk = 0;
std::vector<void*> g_worlds;  // worldspaces are game data: never freed
std::vector<void*> g_dead;    // logged once each
int g_walks = 0, g_entries = 0, g_deadSeen = 0;
std::string g_deadIds;

void Step(const char* fmt, ...)
{
    std::lock_guard<std::mutex> lk(g_lock);
    StepRec& r = g_ring[g_next];
    r.at = GetTickCount();
    va_list va;
    va_start(va, fmt);
    vsnprintf(r.text, sizeof r.text, fmt, va);
    va_end(va);
    g_next = (g_next + 1) % 48;
    if (g_count < 48)
        ++g_count;
}

void DumpSteps(const char* why)
{
    std::lock_guard<std::mutex> lk(g_lock);
    const DWORD now = GetTickCount();
    Log("listcheck: %s: the last %d steps, oldest first:", why, g_count);
    for (int i = 0; i < g_count; ++i)
    {
        const StepRec& r = g_ring[(g_next - g_count + i + 48) % 48];
        Log("listcheck:   %6lu ms ago  %s", (unsigned long)(now - r.at), r.text);
    }
}

// a live reference: readable, a vtable in the exe that isn't a base class's left by a destructor, a reference type
bool LiveRef(void* r, UInt8* typeOut, uintptr_t* vtOut)
{
    const uintptr_t p = (uintptr_t)r;
    *typeOut = 0, *vtOut = 0;
    if ((p & 3) || p < 0x10000 || !ffguard::Readable(p, 0x48))
        return false;
    const uintptr_t vt = *(const uintptr_t*)r;
    *vtOut = vt;
    *typeOut = FormType(r);
    if (!ffguard::InExe(vt) || vt == 0x0101C794 || vt == 0x01011D68)
        return false;
    return *typeOut >= kFormType_Reference && *typeOut <= kFormType_Reference + 0x0B;  // REFR, ACHR, ACRE, projectiles
}

struct Known
{
    UInt32 id, base, flags, cell;
    UInt8 type;
};
std::unordered_map<void*, Known> g_known;  // every live entry as last seen: names a pointer once its memory is gone
std::string Name(void* r)
{
    auto it = g_known.find(r);
    if (it == g_known.end())
        return "never seen live";
    char buf[160];
    snprintf(buf, sizeof buf, "last seen live as %08X (base %08X, type %02X, flags %08X, cell %08X)", it->second.id,
             it->second.base, it->second.type, it->second.flags, it->second.cell);
    return buf;
}
std::vector<void*> g_mislisted;  // logged once each
int g_mislistedSeen = 0;
std::string g_mislistedIds;
void* g_cell = nullptr;  // the exterior cell whose list WalkCells is walking (else null)
void* g_pcell = nullptr;  // the persistent cell whose list WalkWorld is walking (else null)
std::unordered_set<void*> g_pseen;  // this walk's persistent-cell entries
std::unordered_set<void*> g_pnext, g_plisted;  // every world's persistent-cell entries: being built, last complete
std::mutex g_plistedLock;  // FreeHook reads g_plisted on any thread
std::unordered_set<DWORD> g_pnextPages, g_plistedPages;  // the 4 KB pages those entries sit on
std::vector<void*> g_oddP;
std::string g_oddIds;
std::vector<void*> g_noExtra;  // in the persistent cell's list without ExtraPersistentCell naming it: logged once each
int g_noExtraSeen = 0;
std::string g_noExtraIds;
// ExtraPersistentCell's cell (0x0041D460 on the ref's extra list, ref+0x44): what the ref's destructor and
// SetPersistent(false) unlink through (GetContainingCell 0x00575DC0) for a persistent ref with no exterior cell
inline void* PersistentCellOf(void* r) { return ((void*(__thiscall*)(void*))0x0041D460)((char*)r + 0x44); }

void Check(void* r, const char* where, void* world, UInt32 key)
{
    ++g_entries;
    UInt8 t;
    uintptr_t vt;
    if (LiveRef(r, &t, &vt))
    {
        {
            void* b = BaseForm(r);
            void* pc = ParentCell(r);
            g_known[r] = {FormID(r), b && ffguard::Readable((uintptr_t)b, 0x10) ? FormID(b) : 0,
                          *(UInt32*)((char*)r + 8), pc && ffguard::Readable((uintptr_t)pc, 0x10) ? FormID(pc) : 0, t};
        }
        // listed in an exterior cell whose cell it isn't: the ref's destructor unlinks only [ref+0x40] (0x0055a430),
        // so this entry would be left behind when the ref is freed (a load deletes every changed created ref, 0x00848e70)
        if (g_pcell)
        {
            // listed twice: TESObjectCELL::RemoveReference (0x0054CA90) takes out one entry; an FF ref the form map
            // doesn't name: freed without its memory reused yet (a non-temporary form leaves the map when freed, 0x00483C70)
            const bool twice = !g_pseen.insert(r).second;
            g_pnext.insert(r);
            g_pnextPages.insert((DWORD)r >> 12);
            const UInt32 id = FormID(r);
            const bool unmapped = (id >> 24) == 0xFF && EngineLookupForm(id) != r;
            if ((twice || unmapped) && std::find(g_oddP.begin(), g_oddP.end(), r) == g_oddP.end() && g_oddP.size() < 64)
            {
                g_oddP.push_back(r);
                void* b = BaseForm(r);
                char buf[24];
                snprintf(buf, sizeof buf, " %08X%s", id, twice ? "x2" : "?");
                g_oddIds += buf;
                Log("listcheck: ref %08X (base %08X, flags %08X) in the persistent cell's list: %s", id,
                    b && ffguard::Readable((uintptr_t)b, 0x10) ? FormID(b) : 0, *(UInt32*)((char*)r + 8),
                    twice ? "listed twice" : "the form map doesn't name it (freed, memory not reused yet?)");
                DumpSteps("odd persistent entry");
            }
        }
        if (g_pcell && PersistentCellOf(r) != g_pcell)
        {
            ++g_noExtraSeen;
            if (std::find(g_noExtra.begin(), g_noExtra.end(), r) == g_noExtra.end() && g_noExtra.size() < 64)
            {
                g_noExtra.push_back(r);
                void* b = BaseForm(r);
                void* pc = ParentCell(r);
                char buf[16];
                snprintf(buf, sizeof buf, " %08X", FormID(r));
                g_noExtraIds += buf;
                Log("listcheck: ref %08X (base %08X, type %02X, flags %08X, cell %08X) is in the persistent cell's list "
                    "but its ExtraPersistentCell names %p: its destructor won't unlink it", FormID(r),
                    b ? FormID(b) : 0, t, *(UInt32*)((char*)r + 8),
                    pc && ffguard::Readable((uintptr_t)pc, 0x10) ? FormID(pc) : 0, PersistentCellOf(r));
                DumpSteps("no ExtraPersistentCell");
            }
        }
        if (g_cell && ParentCell(r) != g_cell)
        {
            ++g_mislistedSeen;
            if (std::find(g_mislisted.begin(), g_mislisted.end(), r) == g_mislisted.end() && g_mislisted.size() < 64)
            {
                g_mislisted.push_back(r);
                void* pc = ParentCell(r);
                void* b = BaseForm(r);
                char buf[16];
                snprintf(buf, sizeof buf, " %08X", FormID(r));
                g_mislistedIds += buf;
                Log("listcheck: ref %08X (base %08X, type %02X, flags %08X) is listed in exterior cell %08X but its cell is "
                    "%08X", FormID(r), b ? FormID(b) : 0, t, *(UInt32*)((char*)r + 8), FormID(g_cell),
                    pc && ffguard::Readable((uintptr_t)pc, 0x10) ? FormID(pc) : 0);
                DumpSteps("mislisted ref");
            }
        }
        return;
    }
    ++g_deadSeen;
    if (std::find(g_dead.begin(), g_dead.end(), r) != g_dead.end() || g_dead.size() >= 64)
        return;
    g_dead.push_back(r);
    UInt32 id = 0;
    if (ffguard::Readable((uintptr_t)r, 0x10))
        id = FormID(r);
    char buf[16];
    snprintf(buf, sizeof buf, " %08X", id);
    g_deadIds += buf;
    MEMORY_BASIC_INFORMATION mbi = {};
    VirtualQuery(r, &mbi, sizeof mbi);
    Log("listcheck: dead ref %p in %s of worldspace %08X (key %08X): vtable %08X, type %02X, id %08X; %s; page: state "
        "%lX, protect %lX, allocation base %p, region %p + %lX",
        r, where, world ? FormID(world) : 0, key, (unsigned)vt, t, id, Name(r).c_str(), (unsigned long)mbi.State,
        (unsigned long)mbi.Protect, mbi.AllocationBase, mbi.BaseAddress, (unsigned long)mbi.RegionSize);
    DumpSteps("dead ref");
}

// a BSSimpleList<T*> {item, next}: every item, at most `cap` nodes, stopping at unreadable nodes
void WalkList(void* node, const char* where, void* world, UInt32 key, int cap = 200000)
{
    for (int n = 0; node && n < cap; ++n)
    {
        if (!ffguard::Readable((uintptr_t)node, 8))
        {
            Log("listcheck: unreadable list node %p in %s of worldspace %08X", node, where, world ? FormID(world) : 0);
            return;
        }
        void* item = ((void**)node)[0];
        if (item)
            Check(item, where, world, key);
        node = ((void**)node)[1];
    }
}

void WalkWorld(void* w)
{
    if (!ffguard::Readable((uintptr_t)w, 0x68))
        return;
    char* wb = (char*)w;
    if (void* pc = *(void**)(wb + 0x34))
        if (ffguard::Readable((uintptr_t)pc, 0xB4))
        {
            g_pcell = pc;
            g_pseen.clear();
            WalkList((char*)pc + 0xAC, "the persistent cell's references", w, 0);
            g_pcell = nullptr;
        }
    // NiTPointerMap: vtable, hash size, bucket array, count; items {next, key, value}
    const UInt32 size = *(UInt32*)(wb + 0x54);
    void** buckets = *(void***)(wb + 0x58);
    if (buckets && size && size < 0x100000 && ffguard::Readable((uintptr_t)buckets, size * 4))
        for (UInt32 i = 0; i < size; ++i)
            for (void* it = buckets[i]; it && ffguard::Readable((uintptr_t)it, 12); it = ((void**)it)[0])
                WalkList(((void**)it)[2], "the grid map of persistent refs", w, ((UInt32*)it)[1]);
    WalkList(wb + 0x60, "the persistent actor list", w, 0);
}

void WalkCells(void* w, DWORD now);
extern DWORD g_lastCells;
void Tick(DWORD now)
{
    if (!g_on || now - g_lastWalk < 250)
        return;
    g_lastWalk = now;
    if (void* p = Player())
        if (void* w = placer::World(p))
            if (std::find(g_worlds.begin(), g_worlds.end(), w) == g_worlds.end() && g_worlds.size() < 16)
                g_worlds.push_back(w);
    g_pnext.clear();
    g_pnextPages.clear();
    for (void* w : g_worlds)
        WalkWorld(w);
    {
        std::lock_guard<std::mutex> lk(g_plistedLock);
        g_plisted.swap(g_pnext);
        g_plistedPages.swap(g_pnextPages);
    }
    if (now - g_lastCells >= 1000)
    {
        g_lastCells = now;
        for (void* w : g_worlds)
            WalkCells(w, now);
    }
    ++g_walks;
}

void Reset()  // a load or new game: the old game's dead entries are gone with it, the steps stay
{
    g_dead.clear();
    g_mislisted.clear();
    g_noExtra.clear();
    g_noExtraIds.clear();
    g_noExtraSeen = 0;
}

// every exterior cell's own references (world+0x30: NiTPointerMap<key, TESObjectCELL*>*, cell+0xAC), once a second
DWORD g_lastCells = 0;
void WalkCells(void* w, DWORD now)
{
    void* map = *(void**)((char*)w + 0x30);
    if (!map || !ffguard::Readable((uintptr_t)map, 0x10))
        return;
    const UInt32 size = ((UInt32*)map)[1];
    void** buckets = ((void***)map)[2];
    if (!buckets || !size || size >= 0x100000 || !ffguard::Readable((uintptr_t)buckets, size * 4))
        return;
    for (UInt32 i = 0; i < size; ++i)
        for (void* it = buckets[i]; it && ffguard::Readable((uintptr_t)it, 12); it = ((void**)it)[0])
        {
            void* cell = ((void**)it)[2];
            if (cell && ffguard::Readable((uintptr_t)cell, 0xB4))
            {
                g_cell = cell;
                WalkList((char*)cell + 0xAC, "an exterior cell's references", w, FormID(cell));
                g_cell = nullptr;
            }
        }
}

// A fault in GetBaseObject (0x007AF430) or TESObjectCELL::AddReference (0x00548230): the ref and the call chain (EBP
// frames; the game's functions keep frame pointers), logged before NVAC handles it, with the steps. First handler in,
// always passes the fault on. At most 8 logged.
int g_faults = 0;
DWORD g_mainThread = 0;  // InstallFaultLogger's (the plugin loads on it)
volatile LONG g_inFault = 0;
std::string Chain(DWORD ebp);
int BlockFreed(void* p);  // below: 1 freed and not given out again
LONG CALLBACK FaultLogger(EXCEPTION_POINTERS* ep)
{
    const CONTEXT* c = ep->ContextRecord;
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    // another thread's, of any kind but the everyday ones (a debug print, a thread's name, a C++ throw): what comes before
    // NVAC's own fault (21 Dec, power_audit_test)
    static volatile LONG others = 0;
    if (code != EXCEPTION_ACCESS_VIOLATION && GetCurrentThreadId() != g_mainThread && code != 0x40010006 &&
        code != 0x4001000A && code != 0x406D1388 && code != 0xE06D7363 && code != 0x20474343 &&
        InterlockedIncrement(&others) <= 8)
        Log("listcheck: exception %08lX at %08lX on thread %lu", (unsigned long)code, (unsigned long)c->Eip,
            GetCurrentThreadId());
    if (code != EXCEPTION_ACCESS_VIOLATION || g_faults >= 8)
        return EXCEPTION_CONTINUE_SEARCH;
    const DWORD eip = c->Eip;
    const bool outside = eip < 0x00401000 || eip >= 0x01000000;  // a call through a freed vtable lands outside .text
    if (!((eip >= 0x007AF430 && eip < 0x007AF440) || (eip >= 0x00548230 && eip < 0x00548880) ||
          (eip >= 0x005571A0 && eip < 0x00557400) || GetCurrentThreadId() != g_mainThread ||  // (any on another thread)
          (outside && !ffguard::InExe(eip))))
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedExchange(&g_inFault, 1))
        return EXCEPTION_CONTINUE_SEARCH;
    ++g_faults;
    char chain[400] = "";
    size_t n = 0;
    DWORD ebp = c->Ebp;
    for (int i = 0; i < 16 && ebp && ffguard::Readable(ebp, 8); ++i)
    {
        const DWORD ret = ((DWORD*)ebp)[1];
        n += snprintf(chain + n, sizeof chain - n, " %08lX", (unsigned long)ret);
        if (n >= sizeof chain - 12)
            break;
        const DWORD next = ((DWORD*)ebp)[0];
        if (next <= ebp)
            break;
        ebp = next;
    }
    Log("listcheck: fault at %08lX reading %08lX (eax %08lX ecx %08lX edx %08lX esi %08lX edi %08lX); return addresses:%s",
        (unsigned long)eip, (unsigned long)ep->ExceptionRecord->ExceptionInformation[1], (unsigned long)c->Eax,
        (unsigned long)c->Ecx, (unsigned long)c->Edx, (unsigned long)c->Esi, (unsigned long)c->Edi, chain);
    // the object of the call: ecx for a thiscall (a virtual call through a freed vtable keeps it), eax in GetBaseObject
    for (DWORD r : {(DWORD)c->Ecx, (DWORD)c->Eax})
        if (r > 0x10000 && !(r & 3))
            Log("listcheck: fault object %08lX: %s", (unsigned long)r, Name((void*)r).c_str());
    for (DWORD r : {(DWORD)c->Ecx, (DWORD)c->Eax})
        if (r > 0x10000 && !(r & 3) && ffguard::Readable(r, 0x48))
        {
            const UInt32 base = *(UInt32*)(r + 0x20), cell = *(UInt32*)(r + 0x40);
            const UInt32 bid = base && ffguard::Readable(base, 0x10) ? FormID((void*)base) : 0;
            const UInt32 cid = cell && ffguard::Readable(cell, 0x10) ? FormID((void*)cell) : 0;
            Log("listcheck: fault object %08lX: vtable %08X, type %02X, flags %08X, id %08X, base %p (%08X), cell %p (%08X)",
                (unsigned long)r, *(UInt32*)r, *(UInt8*)(r + 4), *(UInt32*)(r + 8), *(UInt32*)(r + 0xC), (void*)base,
                bid, (void*)cell, cid);
        }
    // Proc9::UpdatePackageState (0x00929FC0) on a package whose place is gone: whose, and what its data holds
    if (eip >= 0x00929FC0 && eip < 0x0092A940 && ffguard::Readable(c->Ebp - 0x20, 0x30))
    {
        void* a = *(void**)(c->Ebp + 8);
        const DWORD d = *(DWORD*)(c->Ebp - 0x1C), pk = *(DWORD*)(c->Ebp - 0x10);
        if (a && ffguard::Readable((uintptr_t)a, 0x6C) && ffguard::Readable(d, 0x64) && ffguard::Readable(pk, 0x10))
            Log("listcheck: the package's actor %08X flags %08X process %08X, package %08X, data %08lX vtable %08X state %u place %08X "
                "check day %08X target %08X furniture %08X; linked now to %08X; thread %s",
                FormID(a), *(UInt32*)((char*)a + 8), *(UInt32*)(*(DWORD*)((char*)a + 0x68)), FormID((void*)pk),
                (unsigned long)d, *(UInt32*)d, *(UInt32*)(d + 4), *(UInt32*)(d + 0x10), *(UInt32*)(d + 0x1C), *(UInt32*)(d + 0x3C),
                *(UInt32*)(d + 0x44), settlers::LinkedRef(a) ? FormID(settlers::LinkedRef(a)) : 0,
                GetCurrentThreadId() == g_mainThread ? "main" : "another");
    }
    // an AI thread's fault in an actor's update (0x00886360, called at 0x0096BE9F): whose, and what its process is
    if (GetCurrentThreadId() != g_mainThread)
    {
        DWORD f = c->Ebp;
        for (int i = 0; i < 24 && f && ffguard::Readable(f - 0x28, 0x30); ++i, f = *(DWORD*)f)
            if (((DWORD*)f)[1] == 0x0096BEA1)
            {
                const DWORD x = *(DWORD*)(f - 0x28);
                if (!ffguard::Readable(x, 0x1B4))
                    break;
                const DWORD pr = *(DWORD*)(x + 0x68), base = *(DWORD*)(x + 0x20);
                Log("listcheck: the actor updated %08lX: vtable %08X type %02X flags %08X id %08X base %08X, freed %d; process %08lX "
                    "vtable %08X level %d, freed %d; at +E0..+100: %08X %08X %08X %08X",
                    (unsigned long)x, *(UInt32*)x, *(UInt8*)(x + 4), *(UInt32*)(x + 8), *(UInt32*)(x + 0xC),
                    base && ffguard::Readable(base, 0x10) ? FormID((void*)base) : 0, BlockFreed((void*)x), (unsigned long)pr,
                    ffguard::Readable(pr, 0x30) ? *(UInt32*)pr : 0, ffguard::Readable(pr, 0x30) ? *(int*)(pr + 0x28) : -1,
                    BlockFreed((void*)pr), *(UInt32*)(x + 0xE0), *(UInt32*)(x + 0xE4), *(UInt32*)(x + 0xE8), *(UInt32*)(x + 0xEC));
                break;
            }
    }
    DumpActorFrees();
    DumpSteps("fault");
    InterlockedExchange(&g_inFault, 0);
    return EXCEPTION_CONTINUE_SEARCH;
}
std::string Chain(DWORD ebp)
{
    char chain[400] = "";
    size_t n = 0;
    for (int i = 0; i < 16 && ebp && ffguard::Readable(ebp, 8); ++i)
    {
        n += snprintf(chain + n, sizeof chain - n, " %08lX", (unsigned long)((DWORD*)ebp)[1]);
        if (n >= sizeof chain - 12)
            break;
        const DWORD next = ((DWORD*)ebp)[0];
        if (next <= ebp)
            break;
        ebp = next;
    }
    return chain;
}
// the persistent cell's list (+0x34 -> +0xAC) of a worldspace seen so far that holds r, else null (pointers only: no
// entry is read through)
void* PersistentListHolding(void* r)
{
    for (void* w : g_worlds)
    {
        void* pc = *(void**)((char*)w + 0x34);
        if (!pc || !ffguard::Readable((uintptr_t)pc, 0xB4))
            continue;
        int guard = 0;
        for (UInt32* node = (UInt32*)((char*)pc + 0xAC); node && ++guard < 200000;)
        {
            if (!ffguard::Readable((uintptr_t)node, 8))
                break;
            if ((void*)node[0] == r)
                return w;
            node = (UInt32*)node[1];
        }
    }
    return nullptr;
}
// The last actors freed (Character's and Creature's deleting destructors, slot 4): who, in what frame and by what call
// chain. Written out with a fault. (25 Dec, edge_test: a settler freed in order by 0x0096EB40 before the AI threads were
// started, and called 12 ms later through a stranger's talk: EndTalksWith.)
struct ActorFree
{
    DWORD at, frame, thread, ref, id, base, flags, process;
    DWORD ret[12];
};
ActorFree g_actorFrees[8] = {};
LONG g_actorFree = 0;
template <int K> struct ActorDel
{
    static void*(__thiscall* orig)(void*, int);
    static void* __fastcall Hook(void* r, void*, int how)
    {
        ActorFree& f = g_actorFrees[(InterlockedIncrement(&g_actorFree) - 1) & 7];
        void* b = BaseForm(r);
        f = {GetTickCount(), g_frame, GetCurrentThreadId(), (DWORD)r, FormID(r),
             b && ffguard::Readable((uintptr_t)b, 0x10) ? FormID(b) : 0, *(UInt32*)((char*)r + 8), *(DWORD*)((char*)r + 0x68)};
        DWORD ebp = (DWORD)__builtin_frame_address(0);
        for (int i = 0; i < 12 && ebp && ffguard::Readable(ebp, 8); ++i)
        {
            f.ret[i] = ((DWORD*)ebp)[1];
            const DWORD next = ((DWORD*)ebp)[0];
            if (next <= ebp)
                break;
            ebp = next;
        }
        return orig(r, how);
    }
};
template <int K> void*(__thiscall* ActorDel<K>::orig)(void*, int) = nullptr;
void DumpActorFrees()
{
    for (int i = 0; i < 8; ++i)
        if (const ActorFree& f = g_actorFrees[(g_actorFree + i) & 7]; f.ref)
            Log("listcheck: actor freed %lu ms ago, frame %lu (now %lu), thread %s: %08lX id %08lX base "
                "%08lX flags %08lX process %08lX; by %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX",
                GetTickCount() - f.at, f.frame, (DWORD)g_frame, f.thread == g_mainThread ? "main" : "another", f.ref, f.id,
                f.base, f.flags, f.process, f.ret[0], f.ret[1], f.ret[2], f.ret[3], f.ret[4], f.ret[5], f.ret[6], f.ret[7],
                f.ret[8], f.ret[9]);
}
// TESObjectREFR's deleting destructor (vtable 0x0102F55C slot 4, 0x0055A3D0 -> ~TESObjectREFR 0x0055A430): every free
// of a plain created ref is logged with who freed it and whether its persistent-cell entry outlives it
typedef void*(__thiscall* DelFn)(void*, int);
DelFn g_origDel = nullptr;
LONG g_freesSeen = 0, g_leftBehind = 0, g_leftInCell = 0;
int g_freesLogged = 0;
std::string g_leftIds;
void (*g_noteFree)(char, void*, void*, DWORD) = nullptr;  // ws_faultwho.inc
void* __fastcall DelHook(void* r, void*, int how)
{
    const UInt32 id = r ? FormID(r) : 0;
    if ((id >> 24) != 0xFF)
        return g_origDel(r, how);
    InterlockedIncrement(&g_freesSeen);
    const UInt32 flags = *(UInt32*)((char*)r + 8);
    void* b = BaseForm(r);
    const UInt32 bid = b && ffguard::Readable((uintptr_t)b, 0x10) ? FormID(b) : 0;
    void* pc = ParentCell(r);
    const UInt32 cid = pc && ffguard::Readable((uintptr_t)pc, 0x10) ? FormID(pc) : 0;
    void* xc = PersistentCellOf(r);
    if (g_noteFree)
        g_noteFree('x', r, pc, (DWORD)__builtin_frame_address(0));
    void* before = PersistentListHolding(r);
    const std::string chain = Chain((DWORD)__builtin_frame_address(0));
    Step("free %08X base %08X flags %08X cell %08X%s", id, bid, flags, cid, before ? " (in the persistent list)" : "");
    void* ret = g_origDel(r, how);
    void* after = PersistentListHolding(r);
    if (pc)  // its own cell's list too (24 Dec: a trader's box freed by a load, still there)
        for (void** n = (void**)((char*)pc + 0xAC); n && ffguard::Readable((uintptr_t)n, 8); n = (void**)n[1])
            if (n[0] == r)
            {
                if (InterlockedIncrement(&g_leftInCell) <= 40)
                    Log("listcheck: freed %08X %p (base %08X, flags %08X) but left in cell %08X's list; how %d; return "
                        "addresses:%s", id, r, bid, flags, cid, how, chain.c_str());
                break;
            }
    if (after)
    {
        InterlockedIncrement(&g_leftBehind);
        char buf[16];
        snprintf(buf, sizeof buf, " %08X", id);
        if (g_leftIds.size() < 400)
            g_leftIds += buf;
    }
    if ((before || after || (flags & 0x400)) && g_freesLogged < 64)
    {
        ++g_freesLogged;
        Log("listcheck: freed %08X %p (base %08X, flags %08X, cell %p %08X, ExtraPersistentCell %p, how %d): in the "
            "persistent list before %s, after %s; return addresses:%s",
            id, r, bid, flags, pc, cid, xc, how, before ? "yes" : "no", after ? "YES (left behind)" : "no", chain.c_str());
        if (after)
            DumpSteps("freed but left in the persistent list");
    }
    return ret;
}
// the memory manager's free (0x00AA4060) and allocate (0x00AA3E40), both thiscall with one stack argument: every heap
// block the game frees, whoever frees it (FormHeap_Free 0x00401030 is one of 793 callers). Logged: a block freed
// twice with no allocation of it in between, and a block that a persistent cell's list named at the last walk and
// still names as it goes back to the heap (the dangling entry being made)
typedef void(__thiscall* MMFreeFn)(void*, void*);
typedef void*(__thiscall* MMAllocFn)(void*, size_t);
MMFreeFn g_mmFree = nullptr;
MMAllocFn g_mmAlloc = nullptr;
std::unordered_set<void*> g_freedBlocks;  // freed and not handed out again by 0x00AA3E40
int BlockFreed(void* p) { return g_freedBlocks.count(p) ? 1 : 0; }  // (no lock: asked in a fault)
std::mutex g_heapLock;
thread_local bool t_inHook = false;
LONG g_freedListed = 0, g_doubleFrees = 0, g_poolOdd = 0;
void (*g_noteHeap)(char, void*, UInt32, DWORD) = nullptr;  // ws_faultwho.inc
void __fastcall MMFreeHook(void* mm, void*, void* p)
{
    if (!p || t_inHook || !g_heap)
        return g_mmFree(mm, p);
    t_inHook = true;
    bool listed, twice;
    {
        std::lock_guard<std::mutex> lk(g_plistedLock);
        listed = g_plisted.count(p) != 0;
    }
    {
        std::lock_guard<std::mutex> lk(g_heapLock);
        twice = !g_freedBlocks.insert(p).second;
    }
    if (g_noteHeap)
        g_noteHeap('f', p, ((UInt32*)p)[0], (DWORD)__builtin_frame_address(0));
    if (twice && InterlockedIncrement(&g_doubleFrees) <= 16)
    {
        Log("listcheck: block %p freed again with no allocation in between (%s; now %08X %08X %08X %08X); return "
            "addresses:%s",
            p, Name(p).c_str(), ((UInt32*)p)[0], ((UInt32*)p)[1], ((UInt32*)p)[2], ((UInt32*)p)[3],
            Chain((DWORD)__builtin_frame_address(0)).c_str());
        DumpSteps("double free");
    }
    // MemoryPool (bscore/memorypool.cpp): the pool for an address is 0x011F63B8[address >> 24]; base +0x04, block size
    // +0x40, per-page live block counts (u16) +0x48, size +0x50. Free (0x00AA6C70) takes one off the page's count;
    // FreeUnusedPagesForAllPools (0x00AA6F90) gives back every page whose count is 0, live blocks or not
    if (char* pool = *(char**)(0x011F63B8 + ((DWORD)p >> 24) * 4))
    {
        const DWORD base = *(DWORD*)(pool + 4), size = *(DWORD*)(pool + 0x50), bs = *(DWORD*)(pool + 0x40);
        if ((DWORD)p >= base && (DWORD)p < base + size && bs)
        {
            const DWORD page = ((DWORD)p - base) >> 12, off = ((DWORD)p - base) & 0xFFF;
            const UInt16 count = (*(UInt16**)(pool + 0x48))[page];
            bool pageListed;
            {
                std::lock_guard<std::mutex> lk(g_plistedLock);
                pageListed = g_plistedPages.count((DWORD)p >> 12) != 0;
            }
            const char* what = off % bs ? "not on a block boundary"
                               : count == 0 ? "on a page the pool already counts empty"
                               : count == 1 && pageListed ? "the last block the pool counts on a page a listed ref sits on"
                                                          : nullptr;
            if (what && InterlockedIncrement(&g_poolOdd) <= 24)
            {
                Log("listcheck: pool free of %p (%s: block size %lX, page %08lX count %u, offset %lX): %s; %08X %08X "
                    "%08X %08X; return addresses:%s",
                    p, *(const char**)pool && ffguard::Readable(*(DWORD*)pool, 4) ? *(const char**)pool : "?",
                    (unsigned long)bs, (unsigned long)(base + (page << 12)), count, (unsigned long)off, what,
                    ((UInt32*)p)[0], ((UInt32*)p)[1], ((UInt32*)p)[2], ((UInt32*)p)[3],
                    Chain((DWORD)__builtin_frame_address(0)).c_str());
                DumpSteps("odd pool free");
            }
        }
    }
    if (listed && PersistentListHolding(p) && InterlockedIncrement(&g_freedListed) <= 16)
    {
        Log("listcheck: heap free of %p while a persistent cell's list still holds it (%s; now vtable %08X, type %02X, "
            "flags %08X, id %08X); return addresses:%s",
            p, Name(p).c_str(), *(UInt32*)p, *(UInt8*)((char*)p + 4), *(UInt32*)((char*)p + 8),
            *(UInt32*)((char*)p + 0xC), Chain((DWORD)__builtin_frame_address(0)).c_str());
        DumpSteps("heap free of a listed ref");
    }
    t_inHook = false;
    g_mmFree(mm, p);
}
void* __fastcall MMAllocHook(void* mm, void*, size_t n)
{
    void* r = g_mmAlloc(mm, n);
    if (r && !t_inHook && g_heap)
    {
        t_inHook = true;
        {
            std::lock_guard<std::mutex> lk(g_heapLock);
            g_freedBlocks.erase(r);
        }
        if (g_noteHeap)
            g_noteHeap('a', r, (UInt32)n, (DWORD)__builtin_frame_address(0));
        t_inHook = false;
    }
    return r;
}
// a prologue of n bytes watched: the way to run the function as it was, or null
void* Detour(DWORD at, const UInt8* expect, size_t n, void* to)
{
    void* orig = nullptr;
    return patches::Detour(at, expect, n, to, &orig, nullptr) ? orig : nullptr;
}
void InstallFaultLogger()
{
    g_mainThread = GetCurrentThreadId();
    AddVectoredExceptionHandler(1, FaultLogger);
    {
        static const UInt8 kFree[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x14}, kAlloc[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x3C};
        // allocate first: a block freed after the free hook and handed out before the allocate hook would read as freed
        g_mmAlloc = (MMAllocFn)Detour(0x00AA3E40, kAlloc, 6, (void*)MMAllocHook);
        if (g_mmAlloc)
            g_mmFree = (MMFreeFn)Detour(0x00AA4060, kFree, 6, (void*)MMFreeHook);
        Log("listcheck: heap watch %s (allocate %p, free %p)", g_mmAlloc && g_mmFree ? "on" : "OFF: prologues differ",
            (void*)g_mmAlloc, (void*)g_mmFree);
    }
    patches::Slot(0x01086A6C + 0x10, 0x008D1F10, (void*)&ActorDel<0>::Hook, (void**)&ActorDel<0>::orig, nullptr);  // Character
    patches::Slot(0x010870AC + 0x10, 0x008D44D0, (void*)&ActorDel<1>::Hook, (void**)&ActorDel<1>::orig, nullptr);  // Creature
    if (patches::Slot(0x0102F55C + 0x10, 0x0055A3D0, (void*)DelHook, (void**)&g_origDel, nullptr))
        Log("listcheck: watching frees of created refs (TESObjectREFR deleting destructor %p)", (void*)g_origDel);
}
}  // namespace lchk
#include "ws_faultwho.inc"  // who called what NVAC skipped

bool (*g_rawRunLine)(const char*, void*, bool) = nullptr;
bool RecordedRunLine(const char* line, void* ref, bool quiet)  // the bus's console lines, into listcheck's steps
{
    lchk::Step("con %s", line ? line : "");
    return g_rawRunLine(line, ref, quiet);
}
#endif

int MyVerb(const std::vector<std::string>& t, const std::string& line, void* a, DWORD now)
{
    const std::string& c = t[0];
    // ws_markernodes: the created XMarkers' nodes: how many have one, and how many of those are too small for the ref's
    // address Set3D stores at +0xCC (FixMarkerNode)
    if (c == "ws_markernodes")
    {
        int nodes = 0, small = 0;
        std::string w;
        build::ForEachDynRef([&](void* f) {
            void* b = BaseForm(f);
            void* n = b && (FormID(b) == 0x3B || FormID(b) == 0x34) ? Get3D(f) : nullptr;
            if (!n)
                return;
            // MemoryManager::Size (0x00aa44c0) of the node's block
            const UInt32 size = ((UInt32(__thiscall*)(void*, void*))0x00AA44C0)((void*)0x011F6238, n);
            const bool in = *(void**)((char*)n + 0xCC) == f;
            ++nodes, small += size < 0xD0;
            char t[80];
            snprintf(t, sizeof t, " %08X(node %08lX vt %08X, %u bytes%s)", FormID(f), (unsigned long)n, *(UInt32*)n, size,
                     in ? ", ref at +CC" : "");
            w += t;
        });
        modlab::Out("ws_markernodes: %d nodes, %d too small:%s", nodes, small, w.c_str());
        modlab::Value("ws_markernodes", (float)nodes);
        modlab::Value("ws_markernodes_small", (float)small);
        return 1;
    }
    if (c != "ws_listcheck" && c != "ws_ffguard")
        lchk::Step("verb %s", line.c_str());
    // ws_listcheck [0|1]: listcheck's counts (walks, entries checked, dead entries and their ids); 0|1 off or on;
    // ws_listcheck heap 0|1: the heap watch
    if (c == "ws_listcheck")
    {
        if (t.size() >= 3 && t[1] == "heap")
            lchk::g_heap = atoi(t[2].c_str()) != 0;
        else if (t.size() >= 2)
            lchk::g_on = atoi(t[1].c_str()) != 0;
        modlab::Out("ws_listcheck: %s, %d walks, %d entries, %d dead seen, %d logged:%s; mislisted %d seen, %d refs:%s; no ExtraPersistentCell %d seen, %d refs:%s; odd persistent entries:%s; frees %ld, left in the persistent list %ld:%s; heap frees of listed refs %ld, double frees %ld, odd pool frees %ld",
                    lchk::g_on ? "on" : "off", lchk::g_walks, lchk::g_entries, lchk::g_deadSeen,
                    (int)lchk::g_dead.size(), lchk::g_deadIds.c_str(), lchk::g_mislistedSeen,
                    (int)lchk::g_mislisted.size(), lchk::g_mislistedIds.c_str(), lchk::g_noExtraSeen,
                    (int)lchk::g_noExtra.size(), lchk::g_noExtraIds.c_str(), lchk::g_oddIds.c_str(), lchk::g_freesSeen,
                    lchk::g_leftBehind, lchk::g_leftIds.c_str(), lchk::g_freedListed, lchk::g_doubleFrees, lchk::g_poolOdd);
        modlab::Value("ws_listcheck_noextra", (float)lchk::g_noExtra.size());
        modlab::Value("ws_listcheck_dead", (float)lchk::g_deadSeen);
        return 1;
    }
    // 44g: ws_links_owed: the packages owed by deletes while the player's cell settled, and how many were done
    if (c == "ws_links_owed")
    {
        std::string ids;
        for (const links::OwedPkg& o : links::g_owed)
        {
            char b[48];
            snprintf(b, sizeof b, "%s%s %08X", ids.empty() ? "" : ", ", o.who, o.ref);
            ids += b;
        }
        modlab::Out("ws_links_owed: %u owed%s%s, %d done", (unsigned)links::g_owed.size(), ids.empty() ? "" : ": ",
                    ids.c_str(), links::g_paid);
        modlab::Value("ws_links_owed", (float)links::g_owed.size());
        modlab::Value("ws_links_paid", (float)links::g_paid);
        return 1;
    }
    if (c == "ws_refcell" && t.size() >= 2)  // ws_refcell REF: its cell, interior or exterior, its worldspace, its place
    {
        void* r = ResolveRefToken(t[1]);
        void* world = nullptr;
        const int kind = r ? settle::CellOf(r, &world) : nvws::benches::kCellNone;
        void* cell = r ? ParentCell(r) : nullptr;
        const float* q = r ? RefPos(r) : nullptr;
        modlab::Out("ws_refcell %s: cell %08X %s world %08X at %.1f %.1f %.1f", t[1].c_str(), cell ? FormID(cell) : 0u,
                    kind == nvws::benches::kCellInterior ? "interior" : kind == nvws::benches::kCellNone ? "none" : "exterior",
                    world ? FormID(world) : 0u, q ? q[0] : 0.f, q ? q[1] : 0.f, q ? q[2] : 0.f);
        return 1;
    }
    if (c == "ws_player_motion")
    {
        motion::Report();
        return 1;
    }
    // 51b: ws_placeat BASE X Y [HEADING degrees]: the harness's placeat (one on the ground at X Y, turned to HEADING)
    // through the placer, level. Its line is the harness's.
    if (c == "ws_placeat" && t.size() >= 4)
    {
        void* p = Player();
        if (!p)
            return 1;
        const float x = (float)atof(t[2].c_str()), y = (float)atof(t[3].c_str());
        const float h = (t.size() > 4 ? (float)atof(t[4].c_str()) : 0.f) / 57.29578f;
        float z = RefPos(p)[2];
        const bool hit = GroundAt(p, x, y, RefPos(p)[2], &z);
        const float at[3] = {x, y, z};
        placer::PlaceAtMe(modlab::Hex(t[1]), at, h);
        modlab::Out("placed %s at %.0f %.0f %.0f facing %.0f%s", t[1].c_str(), x, y, z, h * 57.29578f,
                    hit ? "" : " (no ground found there: at the player's height)");
        return 1;
    }
    // 51m: ws_placer_mark: the created XMarkerHeadings, the old placer's (a save's) and others
    if (c == "ws_placer_mark")
    {
        const placer::Markers k = placer::Find();
        modlab::Out("ws_placer_mark: %d of ours, %d other(s), %d not a good ref", (int)k.ours.size(), (int)k.others.size(),
                    k.bad);
        modlab::Value("ws_placer_ours", (float)k.ours.size());
        modlab::Value("ws_placer_others", (float)k.others.size());
        return 1;
    }
    if (int r = perf::Verb(t))
        return r;
    if (int r = refs::Verb(t))
        return r;
    if (int r = savefile::Verb(t))
        return r;
    if (int r = patches::Verb(t))
        return r;
    if (int r = settle::Verb(t, line, a, now))
        return r;
    if (int r = menu::Verb(t, line, a, now))
        return r;
    if (int r = build::Verb(t, line, a, now))
        return r;
    if (int r = border::Verb(t, line, a, now))
        return r;
    if (int r = clutter::Verb(t, line, a, now))
        return r;
    if (int r = power::Verb(t, line, a, now))
        return r;
    if (int r = navmesh::Verb(t))
        return r;
    if (int r = navbuild::Verb(t))
        return r;
    if (int r = settlers::Verb(t, line, a, now))
        return r;
    if (int r = brahmin::Verb(t, line, a, now))
        return r;
    if (int r = wsdaily::Verb(t, line, a, now))
        return r;
    if (int r = stores::Verb(t, line, a, now))
        return r;
    if (int r = wsattack::Verb(t, line, a, now))
        return r;
    if (int r = command::Verb(t, line, a, now))
        return r;
    if (int r = people::Verb(t, line, a, now))
        return r;
    if (int r = items::Verb(t))
        return r;
    if (int r = stock::Verb(t))
        return r;
    if (int r = companion::Verb(t, line, a, now))
        return r;
    if (int r = ask::Verb(t, line, a, now))
        return r;
    if (int r = tips::Verb(t))
        return r;
    if (int r = merchant::Verb(t))
        return r;
    if (int r = search::Verb(t))
        return r;
    if (int r = use::Verb(t, line, a, now))
        return r;
    if (int r = racks::Verb(t))
        return r;
    if (int r = loose::Verb(t))
        return r;
    if (int r = health::Verb(t, line, a, now))
        return r;
    if (int r = devices::Verb(t, line, a, now))
        return r;
    if (int r = wirehand::Verb(t))
        return r;
    if (int r = lever::Verb(t))
        return r;
    if (int r = bodies::Verb(t, line, a, now))
        return r;
    if (int r = ghost::Verb(t))
        return r;
    if (int r = brk::Verb(t, line, a, now))
        return r;
    if (int r = caravan::Verb(t, line, a, now))
        return r;
    if (int r = trade::Verb(t, line, a, now))
        return r;
    if (int r = supply::Verb(t, line, a, now))
        return r;
    if (int r = page::Verb(t, line, a, now))
        return r;

    if (c == "ws_ffguard")  // tests: how many FF lookups the freed-form guard turned away, and their ids
    {
        std::lock_guard<std::mutex> lk(ffguard::g_seenLock);
        std::string ids;
        for (UInt32 id : ffguard::g_seen)
        {
            char b[12];
            snprintf(b, sizeof b, " %08X", id);
            ids += b;
        }
        modlab::Out("ws_ffguard: %d lookups turned away, %d ids:%s", ffguard::g_skipped,
                    (int)ffguard::g_seen.size(), ids.c_str());
        modlab::Value("ws_ffguard_skipped", (float)ffguard::g_skipped);
        return 1;
    }
    if (c == "ws_findbase" && t.size() >= 2)
    {
        UInt32 baseID = modlab::Hex(t[1]);
        UInt32 newest = 0;
        int found = 0;
        refs::Walk(refs::kDyn, [&](void* f) {
            if (FormID(BaseForm(f)) != baseID)
                return;
            found++;
            newest = FormID(f);
            if (found <= 8 || (t.size() >= 3 && t[2] == "all"))  // all: every one (a test telling a new ref from old ones)
            {
                float* rp = RefPos(f);
                ColStats st = InspectOrSetLayers(f);
                modlab::Out("ws_findbase: %08X at (%.1f, %.1f, %.1f) 3d=%p col=%d layer=%d", newest, rp[0], rp[1],
                            rp[2], Get3D(f), st.count, st.firstLayer);
            }
        });
        if (newest)
        {
            std::lock_guard<std::mutex> lk(g_refLock);
            g_lastPlacedRefID = newest;
            g_lastPlacedBaseID = baseID;
        }
        modlab::Out("ws_findbase %08X: found=%d newest=%08X", baseID, found, newest);
        modlab::Value("ws_found", (float)found);
        return 1;
    }

    if (c == "ws_lastref")
    {
        UInt32 id, bid;
        {
            std::lock_guard<std::mutex> lk(g_refLock);
            id = g_lastPlacedRefID;
            bid = g_lastPlacedBaseID;
        }
        void* r = id ? LookupForm(id) : nullptr;
        ColStats st = r ? InspectOrSetLayers(r) : ColStats{};
        modlab::Out("ws_lastref: %08X (base %08X, ptr %p, 3d %p, col %d, layer %d)", id, bid, r,
                    r ? Get3D(r) : nullptr, st.count, st.firstLayer);
        modlab::Value("ws_lastref", (float)id);
        modlab::Value("ws_lastlayer", (float)st.firstLayer);
        return 1;
    }

    if (c == "ws_obsinfo")
    {
        void* mgr = GetNavMeshObstacleManager();
        UInt8 iniFlag = 0;
        if (void* settingPtr = (void*)0x011d73e4)
        {
            // SettingT<INISettingCollection> has data union at +0x04
            iniFlag = *((UInt8*)settingPtr + 4);
        }
        // NiTMapBase count is at +0x0C (m_uiCount), BSSimpleList head item at +0x00
        UInt32 c1c = mgr ? *(UInt32*)((char*)mgr + 0x1c + 0x0c) : 0;
        void* h2c = mgr ? *(void**)((char*)mgr + 0x2c) : nullptr;
        void* h3c = mgr ? *(void**)((char*)mgr + 0x3c) : nullptr;
        void* hf0 = mgr ? *(void**)((char*)mgr + 0xf0) : nullptr;
        UInt32 c100 = mgr ? *(UInt32*)((char*)mgr + 0x100 + 0x0c) : 0;
        UInt32 c110 = mgr ? *(UInt32*)((char*)mgr + 0x110 + 0x0c) : 0;
        modlab::Out("ws_obsinfo: mgr=%p ini_11d73e4=%u map1c=%u list2c=%p list3c=%p listf0=%p map100=%u map110=%u",
                    mgr, (unsigned)iniFlag, c1c, h2c, h3c, hf0, c100, c110);
        if (t.size() >= 2)
        {
            void* r = ResolveRefToken(t[1]);
            ColStats st = r ? InspectOrSetLayers(r) : ColStats{};
            modlab::Out("ws_obsinfo ref %s: ptr=%p id=%08X 3d=%p col=%d layer=%d", t[1].c_str(), r,
                        r ? FormID(r) : 0, r ? Get3D(r) : nullptr, st.count, st.firstLayer);
            modlab::Value("ws_layer", (float)st.firstLayer);
        }
        modlab::Value("ws_map110", (float)c110);
        modlab::Value("ws_map1c", (float)c1c);
        return 1;
    }

    if (c == "ws_setlayer" && t.size() >= 3)
    {
        void* r = ResolveRefToken(t[1]);
        int newLayer = atoi(t[2].c_str());
        if (!r)
        {
            modlab::Out("ws_setlayer: ref %s not found", t[1].c_str());
            return 1;
        }
        ColStats before = InspectOrSetLayers(r);
        ColStats after = InspectOrSetLayers(r, newLayer);
        ColStats verify = InspectOrSetLayers(r);
        modlab::Out("ws_setlayer %08X: %d bodies, layer %d -> %d (verified %d)", FormID(r), after.count,
                    before.firstLayer, newLayer, verify.firstLayer);
        modlab::Value("ws_layer", (float)verify.firstLayer);
        return 1;
    }

    if (c == "ws_addobs")
    {
        std::string tok = t.size() >= 2 ? t[1] : "last";
        void* r = ResolveRefToken(tok);
        void* mgr = GetNavMeshObstacleManager();
        if (!r || !mgr)
        {
            modlab::Out("ws_addobs: missing ref=%p or mgr=%p", r, mgr);
            return 1;
        }
        ColStats st = InspectOrSetLayers(r);
        void** f0 = (void**)((char*)mgr + 0xf0);
        void* b0 = f0[0]; void* b1 = f0[1];
        AddObstacleReference(mgr, r);
        void* a0 = f0[0]; void* a1 = f0[1];
        // NiTMapBase::GetAt (0x006c62d0, thiscall(map, key, NiPointer<ObstacleData>& out)) on +0x100 and +0x110
        void* o100 = nullptr; void* o110 = nullptr;
        bool in100 = ((bool(__thiscall*)(void*, void*, void**))0x006c62d0)((char*)mgr + 0x100, r, &o100);
        bool in110 = ((bool(__thiscall*)(void*, void*, void**))0x006c62d0)((char*)mgr + 0x110, r, &o110);
        modlab::Out("ws_addobs: called 0x006c0f10 on %08X (base %08X, col %d, layer %d) f0 before %p/%p after %p/%p "
                    "in100=%d in110=%d o110=%p", FormID(r), BaseForm(r) ? FormID(BaseForm(r)) : 0, st.count,
                    st.firstLayer, b0, b1, a0, a1, (int)in100, (int)in110, o110);
        return 1;
    }

    if (c == "ws_hex" && t.size() >= 2)  // ws_hex ADDR [N]: bytes of the running image (hooks show up as E9/E8 jumps)
    {
        unsigned char* a = (unsigned char*)strtoul(t[1].c_str(), nullptr, 16);
        int n = t.size() >= 3 ? atoi(t[2].c_str()) : 32;
        if (n > 64) n = 64;
        char buf[200] = {0};
        for (int i = 0; i < n; i++) sprintf(buf + 3 * i, "%02x ", a[i]);
        modlab::Out("ws_hex %p: %s", a, buf);
        return 1;
    }

    if (c == "ws_obsdbg" && t.size() >= 2)  // step through 0x006c0f10's tail by hand
    {
        void* r = ResolveRefToken(t[1]);
        void* mgr = GetNavMeshObstacleManager();
        if (!r || !mgr) { modlab::Out("ws_obsdbg: missing"); return 1; }
        void** f0 = (void**)((char*)mgr + 0xf0);
        void* key = ((void*(__thiscall*)(void*))0x0084e3a0)(r);
        void* o = nullptr;
        bool in110 = ((bool(__thiscall*)(void*, void*, void**))0x006c62d0)((char*)mgr + 0x110, key, &o);
        bool inl = ((bool(__thiscall*)(void*, void**))0x005f65d0)(f0, &r);
        void* b0 = f0[0];
        if (t.size() >= 3 && t[2] == "add") ((void(__thiscall*)(void*, void**))0x005ae3d0)(f0, &r);
        modlab::Out("ws_obsdbg %08X: r=%p key=%p in110=%d inlist=%d f0 %p -> %p/%p", FormID(r), r, key, (int)in110,
                    (int)inl, b0, f0[0], f0[1]);
        return 1;
    }

    if (c == "ws_addobs2")
    {
        std::string tok = t.size() >= 2 ? t[1] : "last";
        void* r = ResolveRefToken(tok);
        void* mgr = GetNavMeshObstacleManager();
        if (!r || !mgr)
        {
            modlab::Out("ws_addobs2: missing ref=%p or mgr=%p", r, mgr);
            return 1;
        }
        ColStats st = InspectOrSetLayers(r);
        AddGeneralObstacleReference(mgr, r);
        modlab::Out("ws_addobs2: called 0x006c0c30 on %08X (base %08X, col %d, layer %d)", FormID(r),
                    BaseForm(r) ? FormID(BaseForm(r)) : 0, st.count, st.firstLayer);
        return 1;
    }

    if (c == "ws_rmobs")
    {
        std::string tok = t.size() >= 2 ? t[1] : "last";
        void* r = ResolveRefToken(tok);
        void* mgr = GetNavMeshObstacleManager();
        if (!r || !mgr)
        {
            modlab::Out("ws_rmobs: missing ref=%p or mgr=%p", r, mgr);
            return 1;
        }
        RemoveObstacleReference(mgr, r);
        modlab::Out("ws_rmobs: called 0x006c0dc0 on %08X", FormID(r));
        return 1;
    }

    // ws_placegrid <baseHex> <count> <cols> <spacing> [startOffsetX startOffsetY]
    if (c == "ws_placegrid" && t.size() >= 5)
    {
        void* p = Player();
        if (!p)
            return 1;
        UInt32 baseID = modlab::Hex(t[1]);
        int count = atoi(t[2].c_str());
        int cols = std::max(1, atoi(t[3].c_str()));
        float spacing = (float)atof(t[4].c_str());
        float offX = t.size() >= 6 ? (float)atof(t[5].c_str()) : 200.f;
        float offY = t.size() >= 7 ? (float)atof(t[6].c_str()) : 0.f;
        const float* pos = RefPos(p);
        const float keepPos[3] = {pos[0], pos[1], pos[2]};  // the grid's origin (51b: the player isn't moved)
        int placed = 0;
        DWORD t0 = GetTickCount();
        for (int i = 0; i < count; ++i)
        {
            int r = i / cols, col = i % cols;
            float x = keepPos[0] + offX + col * spacing;
            float y = keepPos[1] + offY + r * spacing;
            float z = keepPos[2];
            GroundAt(p, x, y, keepPos[2], &z);
            const float at[3] = {x, y, z};
            if (placer::PlaceAtMe(baseID, at, 0.f))
                placed++;
        }
        DWORD elapsed = GetTickCount() - t0;
        modlab::Out("ws_placegrid: placed %d/%d of %08X (%d cols, spacing %.0f) in %u ms", placed, count, baseID,
                    cols, spacing, elapsed);
        modlab::Value("ws_placed", (float)placed);
        modlab::Value("ws_place_ms", (float)elapsed);
        return 1;
    }

    // ws_countbase <baseHex> [maxScan=65536]
    if (c == "ws_delete_mismatch")  // 52d: deletes by a stored id refused because the id named another form
    {
        std::string ids;
        for (UInt32 id : g_deleteMismatchLogged)
        {
            char b[12];
            snprintf(b, sizeof b, " %08X", id);
            ids += b;
        }
        modlab::Out("ws_delete_mismatch: %d (ids:%s)", g_deleteMismatch, ids.empty() ? " none" : ids.c_str());
        modlab::Value("ws_delete_mismatch", (float)g_deleteMismatch);
        return 1;
    }

    // ws_hold <baseHex> [dist] [yawDeg]
    if (c == "ws_del" && t.size() >= 2)
    {
        void* r = ResolveRefToken(t[1]);
        if (!r)
        {
            modlab::Out("ws_del: ref not found");
            return 1;
        }
        UInt32 id = FormID(r);
        build::DeleteRef(r);  // a persistent ref (a swept piece, ws_settle_sleepat's bed) leaves the persistent cell first
        modlab::Out("ws_del: %08X disabled and marked for delete", id);
        return 1;
    }

    if (c == "ws_snapgap" && t.size() >= 3)
    {
        void* r1 = ResolveRefToken(t[1]);
        void* r2 = ResolveRefToken(t[2]);
        if (!r1 || !r2)
        {
            modlab::Out("ws_snapgap: ref not found");
            return 1;
        }
        std::string which;
        float g = SnapGap(r1, r2, &which);
        modlab::Out("ws_snapgap: %08X %08X gap %.3f at %s", FormID(r1), FormID(r2), g, which.c_str());
        modlab::Value("ws_snapgap", g);
        return 1;
    }

    if (c == "ws_snapradius" && t.size() >= 2)
    {
        g_snapRadius = (float)atof(t[1].c_str());
        modlab::Out("ws_snapradius: %.1f", g_snapRadius);
        return 1;
    }

    if (c == "ws_hold" && t.size() >= 2)
    {
        void* p = Player();
        if (!p)
            return 1;
        UInt32 baseID = modlab::Hex(t[1]);
        g_hold = HoldState{};
        g_hold.active = true;
        g_hold.pendingCapture = true;
        g_hold.pendingBaseID = baseID;
        HoldBefore(baseID);
        g_hold.dist = t.size() >= 3 ? (float)atof(t[2].c_str()) : 280.f;
        g_hold.yawDeg = t.size() >= 4 ? (float)atof(t[3].c_str()) : 0.f;
        g_hold.lastTick = GetTickCount();
        // Place one at player's forward ground point
        float* pos = RefPos(p);
        float yaw = RefRot(p)[2];
        float x = pos[0] + sinf(yaw) * g_hold.dist;
        float y = pos[1] + cosf(yaw) * g_hold.dist;
        float z = pos[2];
        GroundAt(p, x, y, pos[2], &z);
        const float at[3] = {x, y, z};
        placer::PlaceAtMe(baseID, at, yaw);
        modlab::Out("ws_hold: started holding %08X (dist %.0f, yaw %.1f)", baseID, g_hold.dist, g_hold.yawDeg);
        return 1;
    }

    // ws_turn <deltaDeg>
    if (c == "ws_turn" && t.size() >= 2)
    {
        float delta = (float)atof(t[1].c_str());
        g_hold.yawDeg += delta;
        while (g_hold.yawDeg >= 360.f)
            g_hold.yawDeg -= 360.f;
        while (g_hold.yawDeg < 0.f)
            g_hold.yawDeg += 360.f;
        modlab::Out("ws_turn: yaw now %.1f deg", g_hold.yawDeg);
        modlab::Value("ws_heldang", g_hold.yawDeg);
        return 1;
    }

    // ws_drop [addobs]
    if (c == "ws_drop")
    {
        if (!g_hold.active)
        {
            modlab::Out("ws_drop: not holding anything");
            return 1;
        }
        void* ref = g_hold.refID ? LookupForm(g_hold.refID) : nullptr;
        if (ref)
        {
            if (g_hold.hadCollision)
                InspectOrSetLayers(ref, g_hold.savedLayer);
            MoveStaticRef(ref, g_hold.lastX, g_hold.lastY, g_hold.lastZ, g_hold.lastYaw);
            modlab::Out("ws_drop: placed %08X at %.1f %.1f %.1f yaw %.1f (layer restored %d, snapped to %08X)", g_hold.refID,
                        g_hold.lastX, g_hold.lastY, g_hold.lastZ, g_hold.lastYaw, g_hold.savedLayer, g_hold.snapTarget);
            if (t.size() >= 2 && t[1] == "addobs")
            {
                // Spike 1 (9 Dec): layer 2 (ANIMSTATIC) + the general obstacle path (0x006c0c30) makes NPCs path
                // around a placed static. 0x006c0f10 is door-only in this install (a plugin patches its non-door
                // branch to return), and layer 1 (STATIC) collision is never taken as an obstacle.
                InspectOrSetLayers(ref, 2);
                if (void* mgr = GetNavMeshObstacleManager())
                    AddGeneralObstacleReference(mgr, ref);
                modlab::Out("ws_drop: registered navmesh obstacle on %08X", g_hold.refID);
            }
        }
        modlab::Value("ws_heldx", g_hold.lastX);
        modlab::Value("ws_heldy", g_hold.lastY);
        modlab::Value("ws_heldz", g_hold.lastZ);
        modlab::Value("ws_heldang", g_hold.yawDeg);
        g_hold.active = false;
        return 1;
    }

    // ws_move <ref|last> X Y Z [yawDeg]
    if (c == "ws_move" && t.size() >= 5)
    {
        void* r = ResolveRefToken(t[1]);
        if (!r)
        {
            modlab::Out("ws_move: ref %s not found", t[1].c_str());
            return 1;
        }
        float x = (float)atof(t[2].c_str());
        float y = (float)atof(t[3].c_str());
        float z = (float)atof(t[4].c_str());
        float yaw = t.size() >= 6 ? (float)atof(t[5].c_str()) : RefRot(r)[2] * 57.29578f;
        MoveStaticRef(r, x, y, z, yaw);
        modlab::Out("ws_move: %08X -> %.1f %.1f %.1f yaw %.1f", FormID(r), x, y, z, yaw);
        return 1;
    }

    return 0;
}

bool MyValue(void* a, const std::string& prop, float& v)
{
    if (settle::Value(a, prop, v) || menu::Value(a, prop, v) || build::Value(a, prop, v) || border::Value(a, prop, v) || clutter::Value(a, prop, v) ||
        settlers::Value(a, prop, v) || wsdaily::Value(a, prop, v) ||
        stores::Value(a, prop, v) || wsattack::Value(a, prop, v) || command::Value(a, prop, v) || trade::Value(a, prop, v) ||
        supply::Value(a, prop, v) || power::Value(a, prop, v))
        return true;
    if (prop == "ws_talks_ended")  // EndTalk
    {
        v = (float)g_talksEnded;
        return true;
    }
    if (prop == "ws_talks_partners")  // EndTalksWith
    {
        v = (float)g_partners;
        return true;
    }
    if (prop == "ws_delete_mismatch")  // 52d
    {
        v = (float)g_deleteMismatch;
        return true;
    }
    if (prop == "ws_heldx")
    {
        v = g_hold.lastX;
        return true;
    }
    if (prop == "ws_heldy")
    {
        v = g_hold.lastY;
        return true;
    }
    if (prop == "ws_heldz")
    {
        v = g_hold.lastZ;
        return true;
    }
    if (prop == "ws_heldang")
    {
        v = g_hold.yawDeg;
        return true;
    }
    if (prop == "ws_holding")
    {
        v = g_hold.active ? 1.f : 0.f;
        return true;
    }
    if (prop == "ws_lastref")
    {
        std::lock_guard<std::mutex> lk(g_refLock);
        v = (float)g_lastPlacedRefID;
        return true;
    }
    if (a && prop == "ws_layer")
    {
        v = (float)InspectOrSetLayers(a).firstLayer;
        return true;
    }
    return false;
}
#endif

// New Vegas fires a creature's built-in gun only when it is in FalloutNV.esm's EmbeddedWeapons list (FLST 0003A3F1). Ours
// (turrets_esp.py GUNS: WEAP 0xD012, 0xD013) go to its end in memory on the first frame in the world
// (at xNVSE's DeferredInit our esp's forms weren't found yet). The esp overrode the record
// until 21 Dec, and an override replaces the whole list: whichever of two mods loaded last took the other's guns out.
// BGSListForm: a BSSimpleList {form, next} at +0x18; +0x20 counts the forms scripts put at its front (kept in saves),
// so it isn't touched. FormHeap's allocate 0x00401000.
void EmbedGuns()
{
    struct Node { void* form; Node* next; };
    void* list = LookupForm(0x0003A3F1u);
    if (!list || FormType(list) != 0x55)  // FLST
        return;
    int added = 0;
    for (UInt32 low = 0xD012; low <= 0xD013; ++low)
    {
        void* gun = LookupForm(0xFE000000u | low);
        if (!gun || FormType(gun) != 0x28)  // WEAP
            continue;
        Node* n = (Node*)((char*)list + 0x18);
        bool there = n->form == gun;
        for (; n->next && !there; n = n->next)
            there = n->next->form == gun;
        if (there)
            continue;
        if (!n->form)
            n->form = gun;
        else
        {
            Node* add = ((Node*(__cdecl*)(UInt32))0x00401000)(sizeof(Node));
            add->form = gun, add->next = nullptr, n->next = add;
        }
        ++added;
    }
    int all = 0;
    for (Node* n = (Node*)((char*)list + 0x18); n; n = n->next)
        all += n->form != nullptr;
    void* g0 = LookupForm(0xFE00D012u);
    Log("embedded weapons: %d of our guns added, %d in the list (esp slot %02X, first gun %p type %02X)", added, all,
        EspSlot() & 0xFF, g0, g0 ? FormType(g0) : 0);
}

#ifdef NVWS_TESTBUS
// LLBus\\bare: the test bus alone, none of the mod (is a fault ours, or there without us?). As a second plugin beside the
// release NVWorkshop.dll it lets a test drive the DLL players get (devices_release_test.py)
bool Bare()
{
    static const bool bare = GetFileAttributesA((g_dir + "LLBus\\bare").c_str()) != INVALID_FILE_ATTRIBUTES;
    return bare;
}

// The tests' clock. LLBus\\step holds n (ws.py, NVWS_STEP): every frame is then 1000/n ms of game time however long it took, so the game
// runs as fast as it can and takes the same steps each run. New Vegas has this (iFPSClamp: 0x0086D4C0 sets +4 of the global timer
// 0x011F6394, whose update 0x00AA4EE0 then adds it instead of the time that passed). The harness's waits and ours ask GetTickCount: in
// that mode this DLL's import of it answers with the game's time. LLBus\\clock, a mapped file, shows the tests (stepclock.py) the frames,
// the game's own ms (with or without a step: a frame of 5 s on a busy machine is 166 ms to the game, 0x00AA4FB7) and the step.
namespace stepclock
{
struct Shown
{
    volatile UInt32 frames, ms;
    volatile float step;
};
double g_at = 0., g_game = 0.;
DWORD WINAPI Tick() { return (DWORD)(unsigned long long)g_at; }
void Import()  // GetTickCount of this DLL's import table
{
    HMODULE me = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&Tick, &me);
    char* b = (char*)me;
    const IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    const DWORD at = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    const FARPROC real = GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetTickCount");
    int n = 0;
    for (auto* d = (IMAGE_IMPORT_DESCRIPTOR*)(b + at); at && d->Name; ++d)
        for (FARPROC* f = (FARPROC*)(b + d->FirstThunk); *f; ++f)
        {
            DWORD old;
            if (*f == real && VirtualProtect(f, 4, PAGE_READWRITE, &old))
                *f = (FARPROC)&Tick, VirtualProtect(f, 4, old, &old), ++n;
        }
    Log("step clock: GetTickCount is the game's time (%d)", n);
}
void Frame()
{
    static Shown* shown = nullptr;
    static float step = -1.f;
    if (step < 0.f)
    {
        step = 0.f;
        if (FILE* f = fopen((g_dir + "LLBus\\step").c_str(), "r"))
        {
            int n = 0;
            if (fscanf(f, "%d", &n) == 1 && n > 0 && n < 200)
                step = 1000.f / n;
            fclose(f);
        }
        HANDLE h = CreateFileA((g_dir + "LLBus\\clock").c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_ALWAYS, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE)
            if (HANDLE m = CreateFileMappingA(h, nullptr, PAGE_READWRITE, 0, sizeof(Shown), nullptr))
                shown = (Shown*)MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, sizeof(Shown));
        if (shown)
            shown->frames = 0;  // (the last game's: the tests see a new one by it)
        g_at = GetTickCount();
        if (step > 0.f)
            Import();
        Log("step clock: %.2f ms a frame%s", step, step > 0.f ? "" : " (real time)");
    }
    if (step > 0.f)
        *(float*)(0x011F6394 + 4) = step, g_at += step;
    g_game += *(const float*)(0x011F6394 + 0x10) * 1000.;  // (this frame's, before the time multiplier)
    if (shown)
        shown->step = step, shown->ms = (UInt32)(unsigned long long)g_game, shown->frames = shown->frames + 1;
}
}  // namespace stepclock
#endif

void OnMessage(NVSEMessage* msg)
{
    if (!msg)
        return;
#ifdef NVWS_TESTBUS
    if (Bare())
    {
        if (msg->type == kMessage_PostLoad)
            Log("bare: the test bus alone"), modlab::Start("none.txt", true);
        else if (msg->type == kMessage_PostLoadGame)
            Log("kMessage_PostLoadGame");
        else if (msg->type == kMessage_MainGameLoop)
            modlab::Frame(Player() && ParentCell(Player()));
        return;
    }
#endif
    // A save without its .nvse (copied or renamed alone): xNVSE sends NewGame in the middle of its load (HandleLoadGame), and
    // everything read a moment before would start over.
    static bool loading = false;
    // "No" to the game's question whether to load a save whose plugins aren't all there (0x008508D0): nothing was read and the
    // game goes on, but xNVSE sends PostLoadGame all the same, with no data. The parts below would start over from nothing.
    if (msg->type == kMessage_PostLoadGame && !msg->data && !loading)
        return Log("the save wasn't loaded: all stays as it is");
    if (msg->type == kMessage_NewGame && loading)
        return Log("a load without its .nvse file: xNVSE's NewGame message isn't one");
#ifdef NVWS_TESTBUS
    if (msg->type == kMessage_PreLoadGame)
        refs::AllAlive("as a load begins");
#endif
    if (msg->type == kMessage_PreLoadGame)
        loading = true;
    else if (msg->type == kMessage_PostLoadGame || msg->type == kMessage_MainGameLoop || msg->type == kMessage_ExitToMainMenu)
        loading = false;
    if ((msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu) && Player())
        EndAllTalks();  // (first: the parts below may delete people themselves)
    if (msg->type == kMessage_PostLoadGame)
        refs::Search();  // (first: the parts below ask the list)
    savefile::Before(msg);
    menu::OnMsg(msg);
    build::OnMsg(msg);
    border::OnMsg(msg);
    clutter::OnMsg(msg);
    settle::OnMsg(msg);
    navbuild::OnMsg(msg);
    settlers::OnMsg(msg);
    brahmin::OnMsg(msg);
    wsdaily::OnMsg(msg);
    wsattack::OnMsg(msg);
    trade::OnMsg(msg);
    supply::OnMsg(msg);
    page::OnMsg(msg);
    power::OnMsg(msg);
    use::OnMsg(msg);
    items::OnMsg(msg);
    devices::OnMsg(msg);
    lever::OnMsg(msg);
    wirehand::OnMsg(msg);
    brk::OnMsg(msg);
    ghost::OnMsg(msg);
    caravan::OnMsg(msg);
    racks::OnMsg(msg);
    loose::OnMsg(msg);
    command::OnMsg(msg);
    ask::OnMsg(msg);
    companion::OnMsg(msg);  // after settle: the settlements' table
    merchant::OnMsg(msg);
    search::OnMsg(msg);
    tips::OnMsg(msg);
    savefile::After(msg);
    switch (msg->type)
    {
    case kMessage_PostLoad:
        Log("kMessage_PostLoad");
        refs::InstallLate();
        wsattack::InstallKillHook(), people::HookCellForUse(), devices::HookArrival(), health::Install();
        g_messaging->RegisterListener(g_handle, "NVDestruction", brk::FromDestruction);  // (false without that mod)
#ifdef NVWS_TESTBUS
        modlab::Start("none.txt", true);
#endif
        break;
    case kMessage_PreLoadGame:
    case kMessage_ExitToMainMenu:
    case kMessage_NewGame:
#ifdef NVWS_TESTBUS
        lchk::Step("message %s", msg->type == kMessage_PreLoadGame ? "PreLoadGame"
                                 : msg->type == kMessage_NewGame   ? "NewGame"
                                                                   : "ExitToMainMenu");
        lchk::Reset();
#endif
        g_hold.active = false;
#ifdef NVWS_TESTBUS
        placer::g_sweepDue = false;  // 51m
#endif
        links::g_owed.clear();  // 44g: the old game's actors
        build::g_doorsDue.clear();  // the old game's refs (freed with it)
        for (const auto& m : g_movedAt)
            g_staleMoves[m.first] = g_frame + kMoveFrames;
        g_movedAt.clear();
        break;
    case kMessage_PostLoadGame:
        Log("kMessage_PostLoadGame");
        for (auto& m : g_staleMoves)
            m.second = g_frame + kMoveFrames;
#ifdef NVWS_TESTBUS
        faultwho::Scan("after the load");
#endif
#ifdef NVWS_TESTBUS
        lchk::Step("message PostLoadGame");
#endif
#ifdef NVWS_TESTBUS
        placer::g_sweepDue = true;  // 51m: the old placer's markers, once the load has settled
#endif
        break;
    case kMessage_SaveGame:
        // (deleted refs not yet freed: build::WriteHeld lists them. Until 24 Dec they were freed here, but this message
        // comes after the save's forms are written (xNVSE's hook at 0x00847C45 in SaveGame 0x00847850), so they were in
        // it all the same, and a door lost its 3 s and a moved ref its frames)
#ifdef NVWS_TESTBUS
        lchk::Step("message SaveGame");
        placer::CountAtSave();
#endif
        break;
    case kMessage_OnRefSet3D:
        if (msg->data && msg->dataLen >= 4)
        {
            void* ref = ((void**)msg->data)[0];
            if (ref)
            {
                UInt8 ft = FormType(ref);
                UInt32 id = FormID(ref);
                if (ft == kFormType_Character || ft == kFormType_Creature)
                {
#ifdef NVWS_TESTBUS
                    modlab::SeeActor(id);
#endif
                }
                // 47 (review34 N3): an object, or a creature only when it is a piece (a turret). The merge widened
                // this from objects to every FF creature, so the `last` token (ws_nav_pick after a placeat, and the
                // verbs given no ref) took a pack or settlement brahmin, or an attacker, whose 3D
                // loaded in the wait. PieceBaseFile, not IsPieceBase: no shared cache is written from this message.
                // 47b: the rule is nvws::refs::CountsAsPlaced (ws_refs_map.h, refs_test.cpp).
                void* base = IsPieceRefType(ft) ? BaseForm(ref) : nullptr;
                if (nvws::refs::CountsAsPlaced(ft, id, ft == kFormType_Creature && build::PieceBaseFile(base)) &&
                    LookupForm(id) == ref)
                {
                    UInt32 bid = base ? FormID(base) : 0;
                    std::lock_guard<std::mutex> lk(g_refLock);
                    g_lastPlacedRefID = id;
                    g_lastPlacedBaseID = bid;
                    if (bid && bid == g_holdSeenBase)
                        nvws::refs::AddOnce(g_holdSeen, id);  // a pending capture's (27, N1)
                }
            }
        }
        break;
    case kMessage_MainGameLoop:
    {
        void* p = Player();
        const perf::Span span(perf::kTick);
        perf::Part(nullptr);
        bool inWorld = p && ParentCell(p);
#ifdef NVWS_TESTBUS
        stepclock::Frame();
        refs::Tick();
        modlab::Frame(inWorld);
        if (inWorld)
            motion::Frame(GetTickCount());  // read-only (the drift)
        else
            motion::Reset();
#endif
        X87Guard("the frame's start (the bus)");
        InputFrame();
        refs::Frame();
        if (!inWorld)
            stamp::Tick(), patches::Tick();
        else
        {
            static bool embedded = false;
            if (!embedded)
                embedded = true, EmbedGuns();
            EyeTick(p);
            stamp::WorldTick();
            settle::Tick();  // first: every feature's tick reads settle::Current()
            X87Guard("settle::Tick");
            savefile::Tick();
#ifdef NVWS_TESTBUS
            placer::Tick();  // 51m: the markers a save kept
            X87Guard("placer::Tick");
            lchk::Tick(GetTickCount());  // reads only: the worldspaces' persistent lists
            X87Guard("lchk::Tick");
#endif
            UpdatePlacementHold();
            X87Guard("the placement hold");
            menu::Tick();
            X87Guard("menu::Tick");
            build::Tick();
            X87Guard("build::Tick");
            border::Tick();
            X87Guard("border::Tick");
            loose::Tick();
            X87Guard("loose::Tick");
            clutter::Tick();
            X87Guard("clutter::Tick");
            undo::Tick();
#ifdef NVWS_TESTBUS
            faultwho::Tick();
#endif
            navbuild::Tick();
            X87Guard("navbuild::Tick");
            settlers::Tick();
            X87Guard("settlers::Tick");
            wsdaily::Tick();
            X87Guard("wsdaily::Tick");
            wsattack::Tick();
            X87Guard("wsattack::Tick");
            trade::Tick();
            X87Guard("trade::Tick");
            supply::Tick();
            X87Guard("supply::Tick");
            page::Tick();
            X87Guard("page::Tick");
            power::Tick();
            X87Guard("power::Tick");
            use::Tick();
            X87Guard("use::Tick");
            people::Tick();  // the lines' "not the last one", a gone stall's spot
            X87Guard("people::Tick");
            stock::Tick();
            X87Guard("stock::Tick");
            items::Tick();
            X87Guard("items::Tick");
            health::Tick();
            X87Guard("health::Tick");
            devices::Tick();
            X87Guard("devices::Tick");
            lever::Tick();
            wirehand::Frame();
            brk::Tick();
            X87Guard("brk::Tick");
            bodies::Tick();
            X87Guard("bodies::Tick");
            ghost::Tick();
            caravan::Tick();
            X87Guard("caravan::Tick");
            racks::Tick();
            X87Guard("racks::Tick");
            ask::Tick();
            X87Guard("ask::Tick");
            companion::Tick();
            X87Guard("companion::Tick");
            search::Tick();
            X87Guard("search::Tick");
            merchant::Tick();
            X87Guard("merchant::Tick");
            tips::Tick();
            X87Guard("tips::Tick");
            links::PayOwed();  // 44g: the packages a delete owed while the player's cell settled
            X87Guard("links::PayOwed");
        }
        break;
    }
    }
}
}  // namespace

extern "C" {

__declspec(dllexport) bool NVSEPlugin_Query(const NVSEInterface* nvse, PluginInfo* info)
{
    info->infoVersion = 1;
    info->name = "NVWorkshop";
    info->version = kVersion;
    if (nvse->isEditor)
        return false;
    if (nvse->runtimeVersion != 0x040020D0)
        return false;
    return true;
}

__declspec(dllexport) bool NVSEPlugin_Load(const NVSEInterface* nvse)
{
    g_nvse = nvse;
    g_handle = nvse->GetPluginHandle();
    g_dir = nvse->GetRuntimeDirectory ? nvse->GetRuntimeDirectory() : "";
    std::string logName = "NVWorkshop";
#ifdef NVWS_TESTBUS
    if (Bare())
        logName = "NVWSBus";
#endif
    MoveFileExA((g_dir + logName + ".log").c_str(), (g_dir + logName + ".prev.log").c_str(), MOVEFILE_REPLACE_EXISTING);
    g_log = fopen((g_dir + logName + ".log").c_str(), "w");
    g_console = (NVSEConsoleInterface*)nvse->QueryInterface(kInterface_Console);
    g_messaging = (NVSEMessagingInterface*)nvse->QueryInterface(kInterface_Messaging);
    Log("NVWorkshop v%s loaded (xNVSE %08X); console=%p messaging=%p", kVersionText, nvse->nvseVersion, g_console,
        g_messaging);
    if (!g_console || !g_messaging)
        return false;
    // QUESTIONS.md 5a (20 Dec): refuse to load, with a message, when what the mod needs is missing. xNVSE: 6.4 or newer
    // (tested on 6.4.9; nvseVersion 0x06040090). JIP LN NVSE: loaded by xNVSE before any plugin's Load (it maps every
    // plugin at the query pass), so its module is there now or not at all. SetLinkedRef and others are JIP's.
    {
        char why[200] = "";
        if (nvse->nvseVersion < 0x06040000)
            snprintf(why, sizeof(why), "xNVSE 6.4 or newer (this is %u.%u.%u)", nvse->nvseVersion >> 24,
                     (nvse->nvseVersion >> 16) & 0xFF, (nvse->nvseVersion >> 4) & 0xFFF);
        else if (!GetModuleHandleA("jip_nvse.dll"))
            snprintf(why, sizeof(why), "JIP LN NVSE (Data\\NVSE\\Plugins\\jip_nvse.dll)");
#ifdef NVWS_TESTBUS
        if (Bare())
            why[0] = 0;  // the test bus alone needs neither
#endif
        if (why[0])
        {
            char msg[300];
            snprintf(msg, sizeof(msg), "NV Workshop needs %s. The mod is not loaded; install it and start the game again.",
                     why);
            Log("%s", msg);
            MessageBoxA(nullptr, msg, "NV Workshop", MB_OK | MB_ICONWARNING);
            return false;
        }
    }
#ifdef NVWS_TESTBUS
    patches::Spoil();
    if (!Bare())
#endif
        refs::Install(), FixMarkerNode(), FixLeftTalkers(), FixFreedContainers(), FixBaselessDeleted(), FixQueuedMoves(), undo::Install(), FixPushedTurrets();
#ifdef NVWS_TESTBUS
        faultwho::Install();
#endif
    g_messaging->RegisterListener(g_handle, "NVSE", OnMessage);
#ifdef NVWS_TESTBUS
    modlab::Hooks h;
    h.testLog = "NVWorkshopTest.log";
    h.log = [](const char* line) { Log("%s", line); };
    h.verb = MyVerb;
    h.value = MyValue;
    h.reset = [] { g_hold.active = false; };
    g_rawRunLine = (bool (*)(const char*, void*, bool))g_console->RunScriptLine2;
    if (!Bare())
        lchk::InstallFaultLogger();
    modlab::Init(g_dir, (modlab::RunLineFn)RecordedRunLine, h);
    Log("NVWorkshop test bus initialized");
#endif
    return true;
}
}
