// ws_undo.inc: New Vegas's walking map can take any number of our pieces' cuts back (24 Dec 2026).
//
// NavMesh::UndoToPosition (0x00699000; navmesh_util.cpp) takes one obstacle's cut out of a navmesh: it undoes every later
// cut, newest first, then makes them again. It keeps the obstacles to cut again in a local array of 100 NiPointers
// (_SpawnedArrayCtor(..., 4, 0x64) at 0x0069913F) and never checks the count (store at 0x00699234). The game's own
// cells hold a handful of obstacles; a settlement puts hundreds on one navmesh. With more than 100 cuts after the one that
// goes, the array runs over the function's other locals towards its return address: the creator's game stopped on it on
// 24 Dec 02:36:55 (a wall broken at Spring Mt., 0040B46D taken for an obstacle and released, return address 00699240, on the
// pathing worker). This is the same function, step for step, with an array as long as the list of cuts.
// Runs on the obstacle task's worker thread: no Log there, Tick reports from the main one.
namespace undo
{
struct Entry  // what a navmesh keeps of one cut
{
    void* vtbl;
    UInt32 refs;
    UInt32 type;     // 1: a cut to make again; 3: goes with the one before it
    void* obstacle;  // NiPointer<ObstacleData>, +0x0C
};
struct Builder  // NavChangeBuilder: its constructor and destructor are the game's
{
    alignas(8) unsigned char mem[0x48];
    Builder() { ((void*(__thiscall*)(void*))0x006bbb80)(mem); }
    ~Builder() { ((void(__thiscall*)(void*))0x006bbc50)(mem); }
    Builder(const Builder&) = delete;
    void Restore(void* mesh, Entry* e, void* out) { ((bool(__thiscall*)(void*, void*, void*, void*))0x006bc3e0)(mem, mesh, e, out); }
    void Remove(void* mesh, Entry* e) { ((bool(__thiscall*)(void*, void*, void*))0x006bc8e0)(mem, mesh, e); }
    void Cut(void* mesh, void** obstacle, void* out) { ((bool(__thiscall*)(void*, void*, void**, void*))0x006bbd30)(mem, mesh, obstacle, out); }
};
inline void* List(void* mesh) { return (char*)mesh + 0xD0; }
inline UInt32 Count(void* mesh) { return ((UInt32(__thiscall*)(void*))0x0044ddc0)(List(mesh)); }
inline Entry* At(void* mesh, UInt32 i)
{
    void* slot = ((void*(__thiscall*)(void*, UInt32))0x00877a30)(List(mesh), i);
    return ((Entry*(__thiscall*)(void*))0x00559450)(slot);
}
inline void Erase(void* mesh, UInt32 i) { ((void(__thiscall*)(void*, UInt32))0x00699590)(mesh, i); }

volatile LONG g_most = 0;   // the most cuts made again for one removal
volatile LONG g_over = 0;   // removals that made more than the game's 100 again: each would have run over its stack

bool __fastcall UndoToPosition(void* mesh, void* /*edx*/, UInt32 position, void* out)
{
    Entry* e = At(mesh, position);
    if (position == Count(mesh) - 1)
    {
        Builder b;
        if (e->type == 1)
            b.Restore(mesh, e, out);
        b.Remove(mesh, e);
        Erase(mesh, position);
        return true;
    }
    if (!((UInt32(__thiscall*)(void*, void*))0x00699690)(mesh, e))
    {
        Builder b;
        if (e->type == 1)
            b.Restore(mesh, e, out);
        return true;
    }
    std::vector<void*> again;  // NiPointers: assigned and released by the game's own functions
    again.reserve(Count(mesh) - position);
    {
        Builder b;
        UInt32 i;
        for (i = Count(mesh) - 1; i != position - 1; --i)
        {
            if (At(mesh, i)->type == 1)
            {
                b.Restore(mesh, At(mesh, i), out);
                if (i > position)
                {
                    again.push_back(nullptr);
                    ((void*(__thiscall*)(void**, void**))0x006e5cc0)(&again.back(), &At(mesh, i)->obstacle);
                }
            }
            b.Remove(mesh, At(mesh, i));
            Erase(mesh, i);
        }
        for (; i != 0xFFFFFFFF && At(mesh, i)->type == 3; --i)
        {
            b.Remove(mesh, At(mesh, i));
            Erase(mesh, i);
        }
        for (void*& o : again)
            b.Cut(mesh, &o, out);
    }
    for (void*& o : again)
        ((void(__thiscall*)(void**))0x0045cec0)(&o);
    const LONG n = (LONG)again.size();
    if (n > g_most)
        g_most = n;
    if (n > 100)
        InterlockedIncrement(&g_over);
    return true;
}

void Install()
{
    static const UInt8 want[] = {0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0x54, 0x1B, 0xF0, 0x00};
    if (patches::Detour(0x00699000, want, sizeof want, (void*)UndoToPosition, nullptr,
                        "scrapping in a very big settlement can crash the game"))
        Log("undo: a navmesh's cuts are taken back without the game's limit of 100");
}

void Tick()
{
    static LONG said = 100;
    if (g_most > said)
        said = g_most, Log("undo: %ld cuts made again for one piece (%ld removals over the game's 100 so far)", said, g_over);
}
}  // namespace undo
