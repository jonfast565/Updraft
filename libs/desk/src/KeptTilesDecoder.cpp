#include "updraft/desk/KeptTilesDecoder.h"

#include "Plan.h"
#include "Shelf.h"
#include "TileGrid.h"
#include "TilePack.h"
#include "updraft/desk/Codecs.h"

#include <cstring>

namespace updraft::desk
{

namespace
{

constexpr std::size_t kMaxPlan = 1024 * 1024;

}

void KeptTilesDecoder::copyMoved(const Picture& from, const Rect& t, int dx, int dy, Picture* to)
{
    for (int y = 0; y < t.height; ++y)
    {
        std::memcpy(to->data() + std::ptrdiff_t(t.y + y) * to->stride() + t.x * 4,
                    from.pixels() + std::ptrdiff_t(t.y + dy + y) * from.stride() + (t.x + dx) * 4,
                    std::size_t(t.width) * 4);
    }
}

struct KeptTilesDecoder::State
{
    std::shared_ptr<Picture> picture;
    TilePack pack;
    Shelf shelf;

    static bool read(std::string_view* data, const TileGrid& g, Plan* plan)
    {
        if (data->size() < 4)
        {
            return false;
        }

        std::size_t size = 0;

        for (int i = 0; i < 4; ++i)
        {
            size |= std::size_t(static_cast<unsigned char>((*data)[std::size_t(i)])) << (8 * i);
        }

        data->remove_prefix(4);

        if (size == 0 || size > data->size())
        {
            return false;
        }

        const auto want = ZSTD_getFrameContentSize(data->data(), size);

        if (want == ZSTD_CONTENTSIZE_UNKNOWN || want == ZSTD_CONTENTSIZE_ERROR || want > kMaxPlan)
        {
            return false;
        }

        std::string text(std::size_t(want), '\0');

        if (ZSTD_decompress(text.data(), text.size(), data->data(), size) != want)
        {
            return false;
        }

        data->remove_prefix(size);
        return Plan::read(text, g, plan);
    }

    // On a picture of its own: the one before is where things are copied from, and may still be on screen.
    void apply(const Plan& plan, const TileGrid& g, Picture* to)
    {
        for (const auto& [tile, slot] : plan.kept)
        {
            shelf.take(slot, to, g.tile(tile));
        }

        for (const Plan::Moved& m : plan.moved)
        {
            for (const std::uint16_t t : m.tiles)
            {
                copyMoved(*picture, g.tile(t), m.dx, m.dy, to);
            }
        }

        for (const auto& [tile, slot] : plan.leaving)
        {
            shelf.put(slot, *picture, g.tile(tile));
        }
    }
};

KeptTilesDecoder::KeptTilesDecoder()
    : d(std::make_unique<State>())
{}

KeptTilesDecoder::~KeptTilesDecoder() = default;

ImagePtr KeptTilesDecoder::decode(const Packet& p, std::string* err)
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

    const TileGrid grid
    {
        p.width,
        p.height
    };

    const bool same = d->picture && d->picture->width() == p.width && d->picture->height() == p.height;
    if (!same && !p.key)
    {
        return refuse("a key picture is needed first");
    }

    if (p.data.empty())
    {
        return p.key ? refuse("an empty key picture") : ImagePtr(d->picture);
    }

    std::string_view data = p.data;
    Plan plan;

    if (!State::read(&data, grid, &plan))
    {
        return refuse("a damaged picture");
    }

    if (p.key && !(plan.kept.empty() && plan.moved.empty() && plan.leaving.empty()))
    {
        return refuse("a damaged picture");
    }

    for (const auto& [tile, slot] : plan.kept)
    {
        if (!d->shelf.has(slot))
        {
            return refuse("a damaged picture");
        }
    }

    std::shared_ptr<Picture> next;

    const auto begin = [&]
    {
        next = p.key ? std::make_shared<Picture>(p.width, p.height) : std::make_shared<Picture>(*d->picture);

        if (p.key)
        {
            d->shelf.clear();
        }
        else
        {
            d->apply(plan, grid, next.get());
        }

        return next.get();
    };

    if (data.empty() && !p.key)
    {
        begin();
    }
    else if (!d->pack.draw(data, grid, p.key, begin))
    {
        return refuse("a damaged picture");
    }

    d->picture = std::move(next);
    return d->picture;
}

} // namespace updraft::desk
