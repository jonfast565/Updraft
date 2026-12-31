#include "MacPointer.h"

#include <cmath>

#import <AppKit/AppKit.h>
#include <algorithm>
#include <cstring>

namespace updraft::desk
{

MacPointer::MacPointer(CGDirectDisplayID display, int width, int height, Desktop::PointerSink sink)
    : m_display(display),
      m_width(width),
      m_height(height),
      m_teller(std::move(sink))
{
    const auto work = [this]
    {
        run();
    };

    m_thread.start(work);
}

MacPointer::~MacPointer()
{
    m_thread.stop();
}

void MacPointer::run()
{
    while (!m_thread.stopping())
    {
        @autoreleasepool
        {
            look();
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
}

void MacPointer::look()
{
    CGEventRef now = CGEventCreate(nullptr);

    if (!now)
    {
        return;
    }

    const CGPoint at = CGEventGetLocation(now);

    CFRelease(now);

    const CGRect rect = CGDisplayBounds(m_display);

    if (rect.size.width < 1 || rect.size.height < 1)
    {
        return;
    }

    const int x = int((at.x - rect.origin.x) * m_width / rect.size.width);
    const int y = int((at.y - rect.origin.y) * m_height / rect.size.height);

    m_teller.tell(CGRectContainsPoint(rect, at), x, y, m_width, m_height, m_ticks++ % 4 == 0 ? shape() : nullptr);
}

std::shared_ptr<const Pointer::Look> MacPointer::shape()
{
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    NSCursor* cursor = [NSCursor currentSystemCursor]; // of whichever app is in front; there is no other way to ask
#pragma clang diagnostic pop
    NSImage* image = cursor.image;
    const double scale = m_width / std::max(1.0, CGDisplayBounds(m_display).size.width);
    const int w = int(std::lround(image.size.width * scale));
    const int h = int(std::lround(image.size.height * scale));

    if (!image || w < 1 || h < 1 || w > 1024 || h > 1024)
    {
        return nullptr;
    }

    auto drawn = std::make_shared<Picture>(w, h);

    std::memset(drawn->data(), 0, std::size_t(h) * std::size_t(drawn->stride()));

    CGColorSpaceRef colors = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef onto = CGBitmapContextCreate(
        drawn->data(), std::size_t(w), std::size_t(h), 8, std::size_t(drawn->stride()), colors,
        std::uint32_t(kCGImageAlphaPremultipliedFirst) | std::uint32_t(kCGBitmapByteOrder32Little));

    CGColorSpaceRelease(colors);

    if (!onto)
    {
        return nullptr;
    }

    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:onto flipped:NO];
    [image drawInRect:NSMakeRect(0, 0, w, h)];
    [NSGraphicsContext restoreGraphicsState];
    CGContextRelease(onto);

    const bool same = m_image && m_image->width() == w && m_image->height() == h &&
                      std::memcmp(m_image->data(), drawn->data(), std::size_t(h) * std::size_t(drawn->stride())) == 0;
    if (same)
    {
        return nullptr;
    }

    m_image = drawn;
    return std::make_shared<Pointer::Look>(
        Pointer::Look
        {
            drawn,
            int(cursor.hotSpot.x * scale),
            int(cursor.hotSpot.y * scale)
        });
}

} // namespace updraft::desk
