// NV Destruction for other mods (24 Dec 2026): name your models so they break board by board and sheet by sheet, hear what
// broke, and make a piece whole again. Plain C types; copy this file into your plugin.
//
// 1. Your models: a file of your own, Data\NVSE\Plugins\NVDestruction\<YourMod>.ini, read when the game starts. Each value is
//    a comma list of parts of model paths (as the base record has them, under Data\meshes\; case doesn't matter):
//        [Models]
//        sPieces=nvws\nvwsshackwall,nvws\nvwsshackmidfloor     walls, floors, roofs, furniture of separate boards and sheets
//        sChainLink=nvws\nvwsdeerfence                          wire fences: the wire opens in strands, posts stand
//        sLeave=nvws\nvwsshackdoor                              never broken (it wins over the other two)
//        sWood=nvws\nvwspicketfence                             of those in sPieces: wood whatever their textures say
//    A list too long for a line goes on in sPieces2, sPieces3 ... (up to 9; the others too). The models have to be STAT records.
//    What each part is made of comes from its texture's file name (wood, board, plank, siding, picket: wood; metal,
//    corrugated, chainlink, barrel, hardware, rust: sheet metal; anything else: by its shape).
//
// 2. What broke, or got its first or another mark (a dent, a hole), of the objects on your lists: an xNVSE message from "NVDestruction", to anyone listening (RegisterListener(handle, "NVDestruction", f) at
//    kMessage_PostLoad), on the game's main thread, at most once a frame an object.
//
// 3. Whole again: GetProcAddress(GetModuleHandleA("NVDestruction.dll"), "NVDestruction_Api"), at kMessage_PostLoad or later;
//    null in versions without it. Its functions are for the main thread.
#pragma once
#include <cstddef>
#include <cstdint>

namespace nvdapi
{

constexpr uint32_t kMsgPieces = 0x4E440010;  // data: PiecesMsg

struct PiecesMsg
{
    uint32_t size;      // sizeof(PiecesMsg): fields are only ever added at the end
    uint32_t refId;     // the object's form ID
    void* ref;          // the object (TESObjectREFR)
    float left;         // the share of its weight still standing, 1 to 0
    int32_t standing;   // its pieces still standing
    int32_t pieces;     // its pieces when whole (a wire fence: its squares)
    int32_t marked;     // of those standing, how many are dented, holed or worn (a wire fence: 1 or more when holed)
};
constexpr uint32_t kPiecesMsgFirst = 24;  // the struct up to and with `pieces`
static_assert(offsetof(PiecesMsg, left) == 8 + sizeof(void*), "the layout above");

struct Api
{
    uint32_t size, version;  // sizeof(Api), 1
    // Whether objects with this model (the base record's path) break by their own pieces here: 1 pieces, 2 chain link, 0 no.
    int (*Breaks)(const char* model);
    // How much of an object stands (as PiecesMsg); false: nothing of it was hit yet, so it is whole. Set out->size to
    // sizeof(PiecesMsg) first: no more than that is written.
    bool (*Left)(void* ref, PiecesMsg* out);
    // An object whole again where it stands: shapes, collision, health; what fell off it is taken away. False: it wasn't damaged.
    // Call it for a repair. A deleted piece's damage is forgotten by itself; when you delete one and place a new one of the same
    // model in the same spot within a frame, call it on the new one too (the game can give it the old one's ID).
    bool (*MakeWhole)(void* ref);
    // (Api.size > 20.) The object is about to be deleted by its mod: its damage is forgotten at once, and what fell off it stays
    // lying, belonging to nothing, until the area is left or a save is loaded (blasts push it; it no longer breaks). False: it
    // wasn't damaged. Safe from the message on: when that says nothing stands, all that fell is in the world.
    bool (*Forget)(void* ref);
};
using ApiFn = const Api* (*)();

}  // namespace nvdapi
