#include "FramebufferSource.h"

#include "SystemCall.h"

#include <cstring>

namespace updraft::macosx
{

FramebufferSource::FramebufferSource()
    : m_base(SystemCall::find<Base>("CGDisplayBaseAddress")),
      m_stride(SystemCall::find<Number>("CGDisplayBytesPerRow")),
      m_depth(SystemCall::find<Number>("CGDisplayBitsPerPixel"))
{}

bool FramebufferSource::size(int* width, int* height)
{
    const CGDirectDisplayID main = CGMainDisplayID();

    if (!m_base || !m_stride || !m_depth || !m_base(main) || (m_depth(main) != 16 && m_depth(main) != 32))
    {
        return false;
    }

    *width = int(CGDisplayPixelsWide(main));
    *height = int(CGDisplayPixelsHigh(main));

    return *width > 0 && *height > 0;
}

// Its words are in the processor's own order.
bool FramebufferSource::rows(int from, int count, std::uint8_t* to)
{
    int width = 0;

    int height = 0;
    if (!size(&width, &height) || from < 0 || from + count > height)
    {
        return false;
    }

    const CGDirectDisplayID main = CGMainDisplayID();
    const auto* at = static_cast<const std::uint8_t*>(m_base(main)) + std::size_t(from) * m_stride(main);
    const bool deep = m_depth(main) == 32;
    for (int y = 0; y < count; ++y, at += m_stride(main))
    {
        for (int x = 0; x < width; ++x, to += 4)
        {
            std::uint32_t pixel = 0;

            if (deep)
            {
                std::memcpy(&pixel, at + x * 4, 4);
            }
            else
            {
                std::uint16_t small = 0;

                std::memcpy(&small, at + x * 2, 2);

                const auto wide = [small](int shift)
                {
                    const std::uint32_t five = small >> shift & 31;

                    return five << 3 | five >> 2;
                };

                pixel = wide(10) << 16 | wide(5) << 8 | wide(0);
            }

            to[0] = 0;
            to[1] = std::uint8_t(pixel >> 16);
            to[2] = std::uint8_t(pixel >> 8);
            to[3] = std::uint8_t(pixel);
        }
    }

    return true;
}

} // namespace updraft::macosx
