// ws_stock_map.h: what pays for a piece, a repair or a craft, the part with no engine types (lanes/port/stock_test.cpp).
//
// Fallout 4 (1.10.163) copies every container's inventory into one shared one (RefillSharedWorkshopContainer
// 0x1401f5900): this workshop's workbench, then each linked settlement's, then the player (0x140206e10, 0x1401f9090).
// Out of it each component of the recipe is met on its own (ListHasItem 0x1402e8810, ComponentFinder 0x1402e9d10):
// first its own scrap item, then any other misc item with that component in it, in the inventory's order, as many as
// it takes, rounded up; quest items never. An item chosen for two components is used once (the larger count). The items
// come off the containers in the same order (RemoveItemFromWorkshopContainers 0x140206fa0), and what they hold beyond
// the recipe goes into this workshop's workbench as components (GiveSpareChangeToPlayer 0x140b25af0, called with the
// workshop by PlaceCurrentReference 0x14020cda0).
// Ours counts in New Vegas's items: a "component" is the New Vegas item that stands for it (costs.txt), and what an item
// holds is the junk table's line for it (clutter.txt's @baseyield), the same as scrapping it off the ground.
#pragma once
#include <algorithm>
#include <utility>
#include <vector>

namespace nvws {
namespace stock {

using Items = std::vector<std::pair<unsigned, int>>;  // item, count

inline int CountOf(const Items& v, unsigned id)
{
    int n = 0;
    for (const auto& x : v)
        if (x.first == id)
            n += x.second;
    return n;
}
inline void Add(Items& v, unsigned id, int n)
{
    for (auto& x : v)
        if (x.first == id)
        {
            x.second += n;
            return;
        }
    v.push_back({id, n});
}
// all the containers' stock in one list, first seen first (the shared container)
inline Items Pool(const std::vector<Items>& from)
{
    Items all;
    for (const Items& c : from)
        for (const auto& x : c)
            if (x.second > 0)
                Add(all, x.first, x.second);
    return all;
}

// how many of a component the pool holds, in junk too (GetComponentItemCount 0x140400370). holds(id): what one of an
// item breaks down into, or null
template <class Holds>
int Have(const Items& pool, unsigned component, Holds holds)
{
    int n = 0;
    for (const auto& x : pool)
        if (x.first == component)
            n += x.second;
        else if (const Items* h = holds(x.first))
            n += x.second * CountOf(*h, component);
    return n;
}

struct Plan
{
    bool ok = true;
    Items use;     // what is taken, the scrap items and the junk
    Items change;  // the components left over
};
template <class Holds>
Plan Make(const Items& recipe, const Items& pool, Holds holds)
{
    Plan p;
    Items cost;
    for (const auto& c : recipe)
        if (c.second > 0)
            Add(cost, c.first, c.second);
    auto use = [&](unsigned id, int n) {
        for (auto& u : p.use)
            if (u.first == id)
            {
                u.second = std::max(u.second, n);
                return;
            }
        p.use.push_back({id, n});
    };
    for (const auto& c : cost)
    {
        int left = c.second;
        for (int pass = 0; pass < 2 && left > 0; ++pass)
            for (const auto& x : pool)
            {
                if ((x.first == c.first) != (pass == 0))
                    continue;
                const Items* h = pass ? holds(x.first) : nullptr;
                const int each = pass ? (h ? CountOf(*h, c.first) : 0) : 1;
                if (each <= 0 || x.second <= 0)
                    continue;
                const int n = std::min(x.second, (left + each - 1) / each);
                use(x.first, n);
                left -= n * each;
                if (left <= 0)
                    break;
            }
        if (left > 0)
            p.ok = false;
    }
    if (!p.ok)
    {
        p.use.clear();
        return p;
    }
    for (const auto& u : p.use)
        if (CountOf(cost, u.first))  // (a scrap item is its own component)
            Add(p.change, u.first, u.second);
        else if (const Items* h = holds(u.first))
            for (const auto& y : *h)
                Add(p.change, y.first, y.second * u.second);
    for (const auto& c : cost)
        Add(p.change, c.first, -c.second);
    p.change.erase(std::remove_if(p.change.begin(), p.change.end(), [](const std::pair<unsigned, int>& x) { return x.second <= 0; }),
                   p.change.end());
    return p;
}

// which container each of `use` comes out of, in the containers' order: a list per container
inline std::vector<Items> Split(const Items& use, const std::vector<Items>& from)
{
    std::vector<Items> out(from.size());
    for (const auto& u : use)
    {
        int left = u.second;
        for (size_t i = 0; i < from.size() && left > 0; ++i)
        {
            const int n = std::min(left, std::max(0, CountOf(from[i], u.first)));
            if (n > 0)
                out[i].push_back({u.first, n}), left -= n;
        }
    }
    return out;
}

// Goods lent to the player from several workbenches (a crafting station), some of them used: how much of one item goes
// back to each. lent: per workbench, in the containers' order; left: how many the player still has of the lent. The
// first workbench's are used first.
inline std::vector<int> GiveBack(const std::vector<int>& lent, int left)
{
    std::vector<int> back(lent.size(), 0);
    for (size_t i = lent.size(); i-- > 0 && left > 0;)
        back[i] = std::min(lent[i], left), left -= back[i];
    return back;
}

}  // namespace stock
}  // namespace nvws
