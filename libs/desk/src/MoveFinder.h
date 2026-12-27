// +--------------------------------------------------------------------------------------------------+
// | File:        MoveFinder.h                                                                        |
// | Description: Finds out by how much a part of the screen moved: a few short runs of pixels from   |
// |              the changed tiles are looked for in the picture before.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TileGrid.h"

#include <map>
#include <utility>
#include <vector>

namespace updraft::desk
{

class Probes;

// Finds out by how much a part of the screen moved: a few short runs of pixels from the changed tiles are looked for in
// the picture before.
class MoveFinder
{
public:
    using Move = std::pair<int, int>; // where it was, from where it is
    static constexpr std::size_t kMoves = 3;
    // The likeliest, best first. They are guesses: whoever copies compares every pixel.
    static std::vector<Move> find(const Image& now, const Picture& before, const TileGrid& g,
                                  const std::vector<std::uint32_t>& changed);

private:
    using Votes = std::map<Move, int>;
    // Looks at some of the changed tiles; gives the area that has all of them.
    static Rect probe(const Image& now, const TileGrid& grid, const std::vector<std::uint32_t>& changed,
                      Probes* probes);
    // `line` is one pixel high. Gives how many votes were cast.
    static int vote(const Picture& before, const Rect& line, const Probes& probes, Votes* votes);
    static std::vector<Move> best(const Votes& votes);
};

} // namespace updraft::desk
