// ws_surface.inc: where a piece may stand by water and soil, Fallout 4's Workshop::IsLocationValid (0x140208cc0) with
// GetPlacementRestrictions (0x140217150): crops need soil, the big water purifiers need water, a few pieces may stand in
// water and the rest may not. Included into nvworkshop.cpp's anonymous namespace before ws_build.inc, whose Evaluate asks
// Refusal once a frame. The piece's kind is snapprops.txt's surface column (gen_snapprops.py, from the piece's PRPS):
//   3 soil (WorkshopPlacementRestrictToDirt): the ground's Havok material must be one of the list MaterialTypeTerrain's
//     (Material_Dirt, MaterialStoneBroken), else status 4
//   1 water only (RestrictToWater): the piece's origin at or under the water's height, else status 5 (not asked here)
//   2 water allowed (AllowWater): nothing asked
//   0 neither: the origin over the water's height, else status 5, but for a piece sunk into the ground (SinkDepth)
// The engine's side (New Vegas): the water's height TES::GetWaterHeight 0x0045cbc0 (the cell's, and each placed water's
// inside its bounds); the ground's material as a bullet's hit reads it (ProjectileHit::ProcessHit 0x009bf5a0 at
// 0x009bf955): land from the texture under the point (0x00457880), anything else from its bhkShape and the hit's shape
// key (0x00c84f10).
//
// APPROX(soil): New Vegas's grounds are Dirt, BrokenConcrete (cracked asphalt), Sand and Grass (the esm's land textures at
//   the 12 settlements); Fallout 4's list has the first two. Grass and Sand are open ground here too, so they count as
//   soil: with the list alone the Mojave's sand would take no crop.
// OURS(dry-purifier): Fallout 4's settlements have shallow water, New Vegas's don't: two of the twelve have any in their
//   build area (the esm's land and cell water heights, 25 Dec), a few hundred units of pond at California Sunset Drive-in
//   and a lake 724 deep with steep banks at the spring. So the two big purifiers may stand on dry ground too.
namespace surface
{
enum Kind { kDry = 0, kWaterOnly = 1, kWaterToo = 2, kSoil = 3 };
// New Vegas's Havok materials (hkMaterial, the low 5 bits)
const int kMatDirt = 2, kMatGrass = 4, kMatWater = 8, kMatSand = 18, kMatBrokenConcrete = 19;

bool IsSoil(int material)
{
    return material == kMatDirt || material == kMatBrokenConcrete || material == kMatGrass || material == kMatSand;
}

// The water's height at a point; false where there is none (the game answers with its lowest number)
bool WaterHeight(const float pos[3], float* out)
{
    void* tes = *(void**)0x011DEA10;
    if (!tes)
        return false;
    const float h = ((float(__thiscall*)(void*, const float*, void*))0x0045cbc0)(tes, pos, nullptr);
    if (!std::isfinite(h) || h < -1.0e6f)
        return false;
    *out = h;
    return true;
}

// The material under a point (GetPlacementMaterial, 0x140208cc0's own): water where the point is under it, else what a ray
// from 128 over to 256 under meets (the held piece itself passed by), else the land's texture. -1 nothing there, -2 not
// asked (too far from the player for the land's data: LandNearPlayer).
int MaterialUnder(const float pos[3], void* held)
{
    void* tes = *(void**)0x011DEA10;
    void* p = Player();
    if (!tes || !p)
        return -2;
    const float* pp = RefPos(p);
    if ((pos[0] - pp[0]) * (pos[0] - pp[0]) + (pos[1] - pp[1]) * (pos[1] - pp[1]) > 1500.f * 1500.f)
        return -2;
    float water = 0.f;
    if (WaterHeight(pos, &water) && pos[2] < water)
        return kMatWater;
    const float from[3] = {pos[0], pos[1], pos[2] + 128.f}, to[3] = {pos[0], pos[1], pos[2] - 256.f};
    float hit[3] = {};
    int layer = -1;
    if (RaycastSkip(p, from, to, hit, &layer, held) && layer != nvws::daily::kLayerLand)
    {
        const char* shape = g_lastPick.collidable ? *(const char* const*)g_lastPick.collidable : nullptr;
        void* bhk = shape ? *(void* const*)(shape + 0x08) : nullptr;  // hkpShape::m_userData: the bhkShape (0x004a3a40)
        if (bhk && ffguard::Readable((uintptr_t)bhk, 0x14))
            return ((int(__thiscall*)(void*, int))0x00c84f10)(bhk, (int)g_lastPick.shapeKey) & 0x1F;
        return -1;
    }
    float land = 0.f;
    if (!LandNearPlayer(pos[0], pos[1], &land))
        return -1;
    const float at[3] = {pos[0], pos[1], land};
    return ((int(__thiscall*)(void*, const float*))0x00457880)(tes, at) & 0x1F;
}

int KindOf(void* ref)
{
    const SnapProps* sp = SnapPropsOf(ref);
    return sp ? sp->surface : kDry;
}

// Why the piece can't stand there, "" when it can
std::string Refusal(void* ref, const float pos[3])
{
    const int kind = KindOf(ref);
    if (kind == kSoil)
    {
        const int m = MaterialUnder(pos, ref);
        return m == -2 || IsSoil(m) ? "" : "it has to be planted in soil";
    }
    // a piece that can sink is let off when it stands in the ground itself (SinkDepth and SinkValid, 0x1402058d0): a
    // foundation snapped out over deeper water isn't
    const bool held = g_hold.active && g_hold.refID == FormID(ref);
    const bool sinks = SinkDepthOf(ref) > 0.f && (!held || g_hold.inEarth);
    float water = 0.f;
    if (kind == kDry && !sinks && WaterHeight(pos, &water) && pos[2] <= water)
        return "it has to stay out of the water";
    return "";
}
}  // namespace surface
