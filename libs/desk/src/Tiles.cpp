#include "updraft/desk/Tiles.h"

#include "TilePack.h"

#include <numeric>

namespace updraft::desk
{

static_assert(TilesEncoder::kTile == TileGrid::kTile);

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

struct TilesDecoder::State
{
    std::shared_ptr<Picture> picture;
    TilePack pack;
};

TilesDecoder::TilesDecoder()
    : d(std::make_unique<State>())
{}

TilesDecoder::~TilesDecoder() = default;

ImagePtr TilesDecoder::decode(const Packet& p, std::string* err)
{
    const auto refuse = [&](const char* why)
    {
        *err = why;
        return nullptr;
    };

    if (!Codecs::validSize(p.width, p.height))
    {
        return refuse("a picture of an impossible size");
    }

    const bool same = d->picture && d->picture->width() == p.width && d->picture->height() == p.height;

    if (!same && !p.key)
    {
        return refuse("a key picture is needed first");
    }

    if (p.data.empty())
    {
        return p.key ? refuse("an empty key picture") : ImagePtr(d->picture);
    }

    // the last picture may still be on screen: draw on a copy unless nobody else has it
    const bool drawn = d->pack.draw(p.data, { p.width, p.height }, p.key,
                                    [&]
                                    {
                                        if (!same)
                                        {
                                            d->picture = std::make_shared<Picture>(p.width, p.height);
                                        }
                                        else if (d->picture.use_count() > 1)
                                        {
                                            d->picture = std::make_shared<Picture>(*d->picture);
                                        }

                                        return d->picture.get();
                                    });
    return drawn ? ImagePtr(d->picture) : refuse("a damaged picture");
}

} // namespace updraft::desk
