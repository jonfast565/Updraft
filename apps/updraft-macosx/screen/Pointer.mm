#include "Pointer.h"

#include "Arrow.h"

#import <Cocoa/Cocoa.h>

#include <algorithm>

namespace updraft::macosx
{

void Pointer::look(std::uint64_t now)
{
    if (const CGEventRef event = CGEventCreate(nullptr))
    {
        const CGPoint at = CGEventGetLocation(event);

        m_x = int(at.x);
        m_y = int(at.y);
        CFRelease(event);
    }

    if (!m_shape.argb.empty() && now - m_looked < kEvery)
    {
        return;
    }

    m_looked = now;

    if (!take())
    {
        m_shape = desk::Arrow::shape();
        m_hotX = m_hotY = 0;
    }
}

bool Pointer::take()
{
    const SEL asks = @selector(currentSystemCursor);

    if (![NSCursor respondsToSelector:asks])
    {
        return false;
    }

    NSAutoreleasePool* pool = [[NSAutoreleasePool alloc] init];
    NSCursor* cursor = [NSCursor performSelector:asks];
    NSImage* image = [cursor image];
    const int width = int([image size].width);
    const int height = int([image size].height);
    const bool fits = image && width > 0 && height > 0 && width <= 256 && height <= 256;

    desk::PointerShape shape;
    if (fits)
    {
        shape.width = width;
        shape.height = height;
        shape.argb.assign(std::size_t(width) * std::size_t(height), 0);

        const CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();

        const CGContextRef to =
            CGBitmapContextCreate(shape.argb.data(), std::size_t(width), std::size_t(height), 8, std::size_t(width) * 4,
                                  space, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Host);
        if (to)
        {
            [NSGraphicsContext saveGraphicsState];
            [NSGraphicsContext setCurrentContext:[NSGraphicsContext graphicsContextWithGraphicsPort:to flipped:NO]];
            [image drawInRect:NSMakeRect(0, 0, width, height) fromRect:NSZeroRect operation:NSCompositeCopy fraction:1];
            [NSGraphicsContext restoreGraphicsState];
            CGContextRelease(to);
        }

        CGColorSpaceRelease(space);
        m_hotX = int([cursor hotSpot].x);
        m_hotY = int([cursor hotSpot].y);
        m_shape = std::move(shape);
    }

    [pool release];
    return fits;
}

void Pointer::draw(std::uint8_t* rows, int width, int from, int count) const
{
    const int left = m_x - m_hotX;
    const int top = m_y - m_hotY;
    for (int y = std::max(top, from); y < std::min(top + m_shape.height, from + count); ++y)
    {
        for (int x = std::max(left, 0); x < std::min(left + m_shape.width, width); ++x)
        {
            const std::uint32_t over =
                m_shape.argb[std::size_t(y - top) * std::size_t(m_shape.width) + std::size_t(x - left)];
            const std::uint32_t rest = 255 - (over >> 24);
            std::uint8_t* to = rows + (std::size_t(y - from) * std::size_t(width) + std::size_t(x)) * 4;
            for (int i = 1; i < 4; ++i)
            {
                to[i] = std::uint8_t(std::min<std::uint32_t>(255, (over >> (24 - 8 * i) & 255) + to[i] * rest / 255));
            }
        }
    }
}

} // namespace updraft::macosx
