// ws_hud_map.h: the workbench totals line's shortage markers and happiness arrow, as Fallout 4 sets them. No engine
// types: host test lanes/port/hud_check_test.cpp (hud_check.sh) runs settlers::Header over plugin-shaped settlements.
//
// F4 keeps one rating per workshop value in the Pip-Boy's workshop data (PipboyWorkshopData::Populate 0x140c47e50
// registers a value function and a rating function for each); a rating below 0 is the red marker.
// - food, water: red while the engine's MissingFood / MissingWater is above 0 (0x1401eeb10, 0x1401eeb70).
//   Workshop::RecalculateResources (0x1401f5d40) sets it to the settlers (less those who need no bed: robots) less
//   the rating less the food or water stored in the workshop's containers, so stored food and water count.
// - defense: red while settlers less defense is above 0 (0x1401eebd0; the same function sets MissingSafety).
// - beds: red unless beds >= settlers less those who need no bed (0x1401eec30 -> 0x1402101a0).
// - power: red while the workshop's PowerRating is below 0 (0x1401eeab0). Workshop::CalculatePowerRating
//   (0x1401f6170) adds capacity less load grid by grid, stops as soon as the sum is not above 0, and keeps the int.
//   APPROX(grid-order): the plugin has no F4 grid order, so any grid with a generator at least 1 short is marked
//   (F4 shows green when a bigger surplus comes before the short grid in its list).
// - happiness: the arrow is the sign of int(target) - int(happiness) (0x1401eea40): no arrow while both truncate to
//   the same number, whatever the fraction.
// The plugin has no robots: every settler eats, drinks and needs a bed.
#pragma once
#include <vector>

namespace nvws
{
namespace hud
{
struct Grid
{
    float made, needed;  // a grid with at least one generator: what it makes now, what its users need
    int site;            // the settlement it is in (every settlement's pieces stay in memory, so all their grids are here)
};

inline bool ShortFood(int settlers, float food, int stored) { return (float)settlers - ((float)stored + food) > 0.f; }
inline bool ShortWater(int settlers, float water, int stored)
{
    return (float)settlers - ((float)stored + water) > 0.f;
}
inline bool ShortDefense(int settlers, float safety) { return (float)settlers - safety > 0.f; }
inline bool ShortBeds(int settlers, float beds) { return settlers > 0 && !(beds >= (float)settlers); }
inline bool ShortPower(const std::vector<Grid>& grids, int site)
{
    for (const Grid& g : grids)
        if (g.site == site && (int)(g.made - g.needed) < 0)
            return true;
    return false;
}
// > 0 rising, < 0 falling, 0 no arrow
inline int Trend(float happiness, float target) { return (int)target - (int)happiness; }
}  // namespace hud
}  // namespace nvws
