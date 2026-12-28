#include "updraft/desk/PointerPack.h"

#include <zstd.h>

#include <algorithm>
#include <cstring>
#include "updraft/desk/Picture.h"

namespace updraft::desk
{

std::optional<Messages::PointerLook> PointerPack::pack(const Pointer::Look& look)
{
    constexpr int kSide = Messages::kPointerSide;

    if (!look.image || !look.image->pixels() || look.image->width() < 1 || look.image->height() < 1)
    {
        return std::nullopt;
    }

    ImagePtr image = look.image;
    int hotX = look.hotX;
    int hotY = look.hotY;

    if (const int side = std::max(image->width(), image->height()); side > kSide)
    {
        // somebody likes it very large
        const int w = std::max(1, image->width() * kSide / side);
        const int h = std::max(1, image->height() * kSide / side);

        hotX = hotX * w / image->width();
        hotY = hotY * h / image->height();
        image = Picture::scaled(*image, w, h);

        if (!image)
        {
            return std::nullopt;
        }
    }

    const int w = image->width();
    const int h = image->height();
    std::string raw(std::size_t(w) * std::size_t(h) * 4, '\0');

    for (int y = 0; y < h; ++y)
    {
        std::memcpy(raw.data() + std::size_t(y) * std::size_t(w) * 4,
                    image->pixels() + std::ptrdiff_t(y) * image->stride(), std::size_t(w) * 4);
    }

    Messages::PointerLook pointerLook
    {
        w,
        h,
        std::clamp(hotX, 0, w - 1),
        std::clamp(hotY, 0, h - 1),
        std::string(ZSTD_compressBound(raw.size()), '\0')
    };

    const std::size_t size = ZSTD_compress(pointerLook.data.data(), pointerLook.data.size(), raw.data(), raw.size(), 6);

    if (ZSTD_isError(size))
    {
        return std::nullopt;
    }

    pointerLook.data.resize(size);
    return pointerLook;
}

std::shared_ptr<const Pointer::Look> PointerPack::open(const Messages::PointerLook& m)
{
    auto image = std::make_shared<Picture>(m.width, m.height);
    const std::size_t want = std::size_t(m.width) * std::size_t(m.height) * 4;

    if (ZSTD_getFrameContentSize(m.data.data(), m.data.size()) != want)
    {
        return nullptr;
    }

    if (ZSTD_decompress(image->data(), want, m.data.data(), m.data.size()) != want)
    {
        return nullptr;
    }

    for (std::size_t i = 0; i < want; i += 4) // no colour is stronger than its alpha: drawing takes that for granted
    {
        for (std::size_t c = 0; c < 3; ++c)
        {
            image->data()[i + c] = std::min(image->data()[i + c], image->data()[i + 3]);
        }
    }

    return std::make_shared<Pointer::Look>(Pointer::Look
    {
        std::move(image),
        m.hotX,
        m.hotY
    });
}

std::shared_ptr<const Pointer::Look> PointerPack::look(const PointerShape& s, int hotX, int hotY)
{
    if (s.width < 1 || s.height < 1 || s.argb.size() < std::size_t(s.width) * std::size_t(s.height))
    {
        return nullptr;
    }

    auto image = std::make_shared<Picture>(s.width, s.height);

    for (int y = 0; y < s.height; ++y)
    {
        for (int x = 0; x < s.width; ++x)
        {
            const std::uint32_t colour = colourAt(s, x, y);

            std::memcpy(image->data() + std::ptrdiff_t(y) * image->stride() + x * 4, &colour, 4);
        }
    }

    return std::make_shared<Pointer::Look>(
        Pointer::Look
        {
            std::move(image),
            std::clamp(hotX, 0, s.width - 1),
            std::clamp(hotY, 0, s.height - 1)
        });
}

bool PointerPack::inverts(const PointerShape& s, int x, int y)
{
    return x >= 0 && y >= 0 && x < s.width && y < s.height && !s.invert.empty() &&
           s.invert[std::size_t(y) * std::size_t(s.width) + std::size_t(x)];
}

std::uint32_t PointerPack::colourAt(const PointerShape& s, int x, int y)
{
    if (inverts(s, x, y))
    {
        return 0xFF000000u;
    }

    const std::uint32_t colour = s.argb[std::size_t(y) * std::size_t(s.width) + std::size_t(x)];
    if (colour >> 24 != 0)
    {
        return colour;
    }

    const bool beside = inverts(s, x - 1, y) || inverts(s, x + 1, y) || inverts(s, x, y - 1) || inverts(s, x, y + 1);

    return beside ? 0xFFFFFFFFu : 0;
}

} // namespace updraft::desk
