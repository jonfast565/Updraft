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

    Packet p
    {
        Codec::Tiles,
        key,
        now.width(),
        now.height(),
        {}
    };

    if (!Codecs::validSize(p.width, p.height) || !now.pixels())
    {
        *err = "the picture cannot be read";
        return std::nullopt;
    }

    const TileGrid g
    {
        p.width,
        p.height
    };

    if (!d->last || d->last->width() != p.width || d->last->height() != p.height)
    {
        d->last = std::make_shared<Picture>(p.width, p.height);
        p.key = true;
    }

    std::vector<std::uint32_t> tiles(p.key ? g.count() : 0);

    if (p.key)
    {
        std::iota(tiles.begin(), tiles.end(), 0u);
    }
    else
    {
        tiles = g.changed(f, *d->last);
    }

    if (tiles.empty() || d->pack.pack(now, d->last.get(), tiles, &p.data))
    {
        return p;
    }

    *err = "cannot compress the picture";
    d->last.reset();
    return std::nullopt;
}

} // namespace updraft::desk
