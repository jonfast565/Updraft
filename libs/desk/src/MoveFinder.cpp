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
    const Rect area = probe(now, g, changed, &probes);

    if (probes.empty() || area.width < Roll::kRun)
    {
        return {};
    }

    Votes votes;

    int cast = 0;
    for (int y = area.y; y < area.y + area.height && cast < kMostVotes; ++y)
    {
        cast += vote(before, { area.x, y, area.width, 1 }, probes, &votes);
    }

    return best(votes);
}

Rect MoveFinder::probe(const Image& now, const TileGrid& grid, const std::vector<std::uint32_t>& changed,
                       Probes* probes)
{
    int left = grid.width;
    int top = grid.height;
    int right = 0;
    int bottom = 0;

    const std::size_t step = std::max<std::size_t>(1, changed.size() / kMostTiles);
    for (std::size_t i = 0; i < changed.size(); ++i)
    {
        const Rect rect = grid.tile(changed[i]);

        left = std::min(left, rect.x);
        top = std::min(top, rect.y);
        right = std::max(right, rect.x + rect.width);
        bottom = std::max(bottom, rect.y + rect.height);

        if (i % step == 0 && TileGrid::whole(rect))
        {
            probes->add(now, rect);
        }
    }

    return { left, top, right - left, bottom - top };
}

int MoveFinder::vote(const Picture& before, const Rect& line, const Probes& probes, Votes* votes)
{
    const MoveFinderRow row = MoveFinderRow::of(before, line.y);
    const int right = line.x + line.width;
    Roll roll;
    roll.h = Roll::of(row, line.x);

    int cast = 0;
    for (int x = line.x;; ++x)
    {
        const auto* at = probes.at(roll.h);
        const Move move = at ? Move{ x - at->first, line.y - at->second } : Move{ 0, 0 };
        if (move != Move{ 0, 0 })
        {
            ++(*votes)[move];
            ++cast;
        }

        if (x + Roll::kRun >= right)
        {
            return cast;
        }

        roll.shift(row[x + Roll::kRun], row[x]);
    }
}

std::vector<MoveFinder::Move> MoveFinder::best(const Votes& votes)
{
    std::vector<std::pair<int, Move>> likely;

    for (const auto& [move, count] : votes)
    {
        if (count >= 3)
        {
            likely.emplace_back(count, move);
        }
    }

    std::sort(likely.rbegin(), likely.rend());

    std::vector<Move> out;

    for (std::size_t i = 0; i < std::min(likely.size(), kMoves); ++i)
    {
        out.push_back(likely[i].second);
    }

    return out;
}

} // namespace updraft::desk
