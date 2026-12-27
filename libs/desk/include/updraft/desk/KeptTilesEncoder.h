// +--------------------------------------------------------------------------------------------------+
// | File:        KeptTilesEncoder.h                                                                  |
// | Description: Tiles for lighter sessions, lossless as well.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Codec.h"
#include "updraft/desk/Encoder.h"
#include "updraft/desk/EncodeSettings.h"
#include "updraft/desk/Packet.h"

#include <cstddef>
#include <memory>

namespace updraft::desk
{

// Tiles for lighter sessions, lossless as well. Both sides keep tiles that stayed on the screen for a while and then
// left it, so one that comes back is only named; and what merely moved, as when scrolling, is copied from the picture
// before.
//   Data: the size of the list, the list (zstd), and what is new as TilePack has it, unless nothing is.
class UPDRAFT_DESK_EXPORT KeptTilesEncoder final : public Encoder
{
public:
    KeptTilesEncoder();
    ~KeptTilesEncoder() override;

    Codec codec() const override { return Codec::KeptTiles; }

    void configure(const EncodeSettings&) override {}

    std::optional<Packet> encode(const Frame& frame, bool key, std::string* err) override;

    struct Counts
    {
        std::size_t fresh = 0;
        std::size_t copied = 0;
        std::size_t kept = 0;
    };

    Counts last() const; // how the tiles of the last packet went

private:
    struct State;
    std::unique_ptr<State> d;
};

} // namespace updraft::desk
