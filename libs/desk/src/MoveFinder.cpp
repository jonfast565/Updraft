#include "MoveFinder.h"

#include "MoveFinderRow.h"
#include "Probes.h"
#include "Roll.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace updraft::desk
{

namespace
{

constexpr std::size_t kMostTiles = 128; // looked at
constexpr int kMostVotes = 8192;

}

std::vector<MoveFinder::Move> MoveFinder::find(const Image& now, const Picture& before, const TileGrid& g,
                                               const std::vector<std::uint32_t>& changed)
{
    Probes probes;
    int left = g.width;
    int top = g.height;
    int right = 0;
    int bottom = 0;

    const std::size_t step = std::max<std::size_t>(1, changed.size() / kMostTiles);
    for (std::size_t i = 0; i < changed.size(); ++i)
    {
        const Rect rect = g.tile(changed[i]);
        left = std::min(left, rect.x);
        top = std::min(top, rect.y);
        right = std::max(right, rect.x + rect.width);
        bottom = std::max(bottom, rect.y + rect.height);

        if (i % step == 0 && TileGrid::whole(rect))
        {
            probes.add(now, rect);
        }
    }

    if (probes.empty() || right - left < Roll::kRun)
    {
        return {};
    }

    std::map<Move, int> votes;

    int cast = 0;
    for (int y = top; y < bottom && cast < kMostVotes; ++y)
    {
        const MoveFinderRow row = MoveFinderRow::of(before, y);
        Roll roll;
        roll.h = Roll::of(row, left);

        for (int x = left;; ++x)
        {
            if (const auto* at = probes.at(roll.h))
            {
                const Move move
                {
                    x - at->first,
                    y - at->second
                };

                if (move != Move{ 0, 0 })
                {
                    ++votes[move], ++cast;
                }
            }

            if (x + Roll::kRun >= right)
            {
                break;
            }

            roll.shift(row[x + Roll::kRun], row[x]);
        }
    }

    std::vector<std::pair<int, Move>> best;

    for (const auto& [m, n] : votes)
    {
        if (n >= 3)
        {
            best.emplace_back(n, m);
        }
    }

    std::sort(best.rbegin(), best.rend());
    std::vector<Move> out;

    for (std::size_t i = 0; i < std::min(best.size(), kMoves); ++i)
    {
        out.push_back(best[i].second);
    }

    return out;
}

} // namespace updraft::desk
