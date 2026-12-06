/*
neogfx C++ App/Game Engine - Examples - Games - Common - Scenes
Copyright(C) 2026 Leigh Johnston

This program is free software: you can redistribute it and / or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <game_scene/navigation.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace neogames::scene
{
    navigation::navigation(level const& aLevel, scalar aFloor, scalar aRadius, scalar aHeight, scalar aStepHeight, scalar aCell) :
        iFloor{ aFloor }, iCell{ aCell }
    {
        auto const& bounds = aLevel.bounds();
        iOriginX = bounds.min.x;
        iOriginZ = bounds.min.z;
        iWidth = std::max(1, static_cast<int>(std::ceil((bounds.max.x - bounds.min.x) / iCell)));
        iDepth = std::max(1, static_cast<int>(std::ceil((bounds.max.z - bounds.min.z) / iCell)));
        iOpen.assign(static_cast<std::size_t>(iWidth) * iDepth, 0u);
        // (only the colliders that reach the body above the floor can block it)
        std::vector<box> blockers;
        for (auto const& s : aLevel.solids())
            if (s.max.y > iFloor + aStepHeight + 1e-6 && s.min.y < iFloor + aHeight)
                blockers.push_back(s);
        for (int z = 0; z < iDepth; ++z)
            for (int x = 0; x < iWidth; ++x)
            {
                auto const centre = centre_of(cell{ x, z }, iFloor);
                box const body{ vec3{ centre.x - aRadius, iFloor + aStepHeight, centre.z - aRadius },
                    vec3{ centre.x + aRadius, iFloor + aHeight, centre.z + aRadius }, {} };
                bool const clear = std::none_of(blockers.begin(), blockers.end(), [&](box const& b) { return b.intersects(body); });
                iOpen[static_cast<std::size_t>(z) * iWidth + x] = clear ? 1u : 0u;
            }
    }

    std::optional<navigation::cell> navigation::cell_of(vec3 const& aPoint) const
    {
        auto const x = static_cast<int>(std::floor((aPoint.x - iOriginX) / iCell));
        auto const z = static_cast<int>(std::floor((aPoint.z - iOriginZ) / iCell));
        if (x < 0 || z < 0 || x >= iWidth || z >= iDepth)
            return {};
        return cell{ x, z };
    }

    vec3 navigation::centre_of(cell const& aCell, scalar aY) const
    {
        return vec3{ iOriginX + (aCell.x + 0.5) * iCell, aY, iOriginZ + (aCell.z + 0.5) * iCell };
    }

    bool navigation::open(int aX, int aZ) const
    {
        return aX >= 0 && aZ >= 0 && aX < iWidth && aZ < iDepth && iOpen[static_cast<std::size_t>(aZ) * iWidth + aX] != 0u;
    }

    bool navigation::walkable(vec3 const& aPoint) const
    {
        auto const c = cell_of(aPoint);
        return c && open(c->x, c->z);
    }

    std::optional<navigation::cell> navigation::nearest_open(cell const& aCell, int aSearch) const
    {
        if (open(aCell.x, aCell.z))
            return aCell;
        for (int r = 1; r <= aSearch; ++r)
        {
            std::optional<cell> best;
            int bestDistance = std::numeric_limits<int>::max();
            for (int dz = -r; dz <= r; ++dz)
                for (int dx = -r; dx <= r; ++dx)
                    if ((std::abs(dx) == r || std::abs(dz) == r) && open(aCell.x + dx, aCell.z + dz) && dx * dx + dz * dz < bestDistance)
                    {
                        best = cell{ aCell.x + dx, aCell.z + dz };
                        bestDistance = dx * dx + dz * dz;
                    }
            if (best)
                return best;
        }
        return {};
    }

    bool navigation::line(cell const& aFrom, cell const& aTo) const
    {
        // (every cell the line from centre to centre passes through is open: sampled at a quarter of a cell)
        auto const dx = static_cast<scalar>(aTo.x - aFrom.x);
        auto const dz = static_cast<scalar>(aTo.z - aFrom.z);
        auto const steps = std::max(1, static_cast<int>(std::ceil(std::hypot(dx, dz) * 4.0)));
        for (int i = 0; i <= steps; ++i)
        {
            auto const t = static_cast<scalar>(i) / steps;
            auto const x = static_cast<int>(std::floor(aFrom.x + 0.5 + dx * t));
            auto const z = static_cast<int>(std::floor(aFrom.z + 0.5 + dz * t));
            if (!open(x, z))
                return false;
        }
        return true;
    }

    bool navigation::direct(vec3 const& aFrom, vec3 const& aTo) const
    {
        auto const from = cell_of(aFrom);
        auto const to = cell_of(aTo);
        return from && to && line(*from, *to);
    }

    std::optional<std::vector<vec3>> navigation::path(vec3 const& aFrom, vec3 const& aTo) const
    {
        auto const startCell = cell_of(aFrom);
        auto const goalCell = cell_of(aTo);
        if (!startCell || !goalCell)
            return {};
        auto const start = nearest_open(*startCell, 4);
        auto const goal = nearest_open(*goalCell, 16);
        if (!start || !goal)
            return {};
        bool const exactGoal = goal->x == goalCell->x && goal->z == goalCell->z;
        if (line(*start, *goal))
            return std::vector<vec3>{ exactGoal ? vec3{ aTo.x, aFrom.y, aTo.z } : centre_of(*goal, aFrom.y) };
        // A* (8 neighbours, octile distance)
        auto const index = [&](int aX, int aZ) { return static_cast<std::size_t>(aZ) * iWidth + aX; };
        auto const heuristic = [&](int aX, int aZ)
        {
            auto const dx = std::abs(aX - goal->x);
            auto const dz = std::abs(aZ - goal->z);
            return static_cast<scalar>(std::max(dx, dz)) + (std::sqrt(2.0) - 1.0) * std::min(dx, dz);
        };
        std::vector<scalar> cost(iOpen.size(), std::numeric_limits<scalar>::max());
        std::vector<std::int32_t> from(iOpen.size(), -1);
        using entry = std::pair<scalar, std::size_t>;
        std::priority_queue<entry, std::vector<entry>, std::greater<entry>> frontier;
        cost[index(start->x, start->z)] = 0.0;
        frontier.emplace(heuristic(start->x, start->z), index(start->x, start->z));
        bool found = false;
        while (!frontier.empty())
        {
            auto const [priority, current] = frontier.top();
            frontier.pop();
            int const cx = static_cast<int>(current % iWidth);
            int const cz = static_cast<int>(current / iWidth);
            if (cx == goal->x && cz == goal->z)
            {
                found = true;
                break;
            }
            if (priority > cost[current] + heuristic(cx, cz) + 1e-9)
                continue; // (stale)
            for (int dz = -1; dz <= 1; ++dz)
                for (int dx = -1; dx <= 1; ++dx)
                {
                    if ((dx == 0 && dz == 0) || !open(cx + dx, cz + dz))
                        continue;
                    if (dx != 0 && dz != 0 && (!open(cx + dx, cz) || !open(cx, cz + dz)))
                        continue; // (no cutting corners)
                    auto const next = index(cx + dx, cz + dz);
                    auto const newCost = cost[current] + ((dx != 0 && dz != 0) ? std::sqrt(2.0) : 1.0);
                    if (newCost < cost[next])
                    {
                        cost[next] = newCost;
                        from[next] = static_cast<std::int32_t>(current);
                        frontier.emplace(newCost + heuristic(cx + dx, cz + dz), next);
                    }
                }
        }
        if (!found)
            return {};
        std::vector<cell> cells;
        for (auto c = static_cast<std::int32_t>(index(goal->x, goal->z)); c != -1; c = from[static_cast<std::size_t>(c)])
            cells.push_back(cell{ c % iWidth, c / iWidth });
        std::reverse(cells.begin(), cells.end());
        // straightened: from each point to the furthest one in a straight line
        std::vector<vec3> result;
        std::size_t at = 0u;
        while (at + 1u < cells.size())
        {
            auto next = cells.size() - 1u;
            while (next > at + 1u && !line(cells[at], cells[next]))
                --next;
            result.push_back(centre_of(cells[next], aFrom.y));
            at = next;
        }
        if (exactGoal && !result.empty())
            result.back() = vec3{ aTo.x, aFrom.y, aTo.z };
        return result;
    }
}
