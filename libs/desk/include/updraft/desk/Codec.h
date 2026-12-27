// +--------------------------------------------------------------------------------------------------+
// | File:        Codec.h                                                                             |
// | Description: RunTiles: what the clients for old systems send (libs/legacy); agents never offer   |
// |              it.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>

namespace updraft::desk
{

// RunTiles: what the clients for old systems send (libs/legacy); agents never offer it.
// KeptTiles: Tiles for lighter sessions, which both sides have to agree on.
enum class Codec : std::uint8_t
{
    Tiles = 1,
    H264 = 2,
    RunTiles = 3,
    KeptTiles = 4
};

} // namespace updraft::desk
