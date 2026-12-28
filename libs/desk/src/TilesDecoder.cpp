#include "updraft/desk/TilesDecoder.h"

#include "TileGrid.h"
#include "TilePack.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/TilesEncoder.h"

namespace updraft::desk
{

static_assert(TilesEncoder::kTile == TileGrid::kTile);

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
    const auto paper = [&]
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
    };

    const bool drawn = d->pack.draw(p.data, { p.width, p.height }, p.key, paper);

    return drawn ? ImagePtr(d->picture) : refuse("a damaged picture");
}

} // namespace updraft::desk
