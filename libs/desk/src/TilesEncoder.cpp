#include "updraft/desk/TilesEncoder.h"

#include "TileGrid.h"
#include "TilePack.h"
#include "updraft/desk/Codecs.h"

#include <numeric>

namespace updraft::desk
{

struct TilesEncoder::State
{
    std::shared_ptr<Picture> last; // what the other side shows
    TilePack pack;
};

TilesEncoder::TilesEncoder()
    : d(std::make_unique<State>())
{}

TilesEncoder::~TilesEncoder() = default;

std::optional<Packet> TilesEncoder::encode(const Frame& f, bool key, std::string* err)
{
    const Image& now = *f.image;

    Packet packet
    {
        Codec::Tiles,
        key,
        now.width(),
        now.height(),
        {}
    };

    if (!Codecs::validSize(packet.width, packet.height) || !now.pixels())
    {
        *err = "the picture cannot be read";

        return std::nullopt;
    }

    const TileGrid grid
    {
        packet.width,
        packet.height
    };

    if (!d->last || d->last->width() != packet.width || d->last->height() != packet.height)
    {
        d->last = std::make_shared<Picture>(packet.width, packet.height);
        packet.key = true;
    }

    std::vector<std::uint32_t> tiles(packet.key ? grid.count() : 0);

    if (packet.key)
    {
        std::iota(tiles.begin(), tiles.end(), 0u);
    }
    else
    {
        tiles = grid.changed(f, *d->last);
    }

    if (tiles.empty() || d->pack.pack(now, d->last.get(), tiles, &packet.data))
    {
        return packet;
    }

    *err = "cannot compress the picture";

    d->last.reset();
    return std::nullopt;
}

} // namespace updraft::desk
