#include "ImageSource.h"

#include "SystemCall.h"

#include <cstring>

namespace updraft::macosx
{

namespace
{

using Create = CGImageRef(CGDirectDisplayID);

Create* create()
{
    static Create* const found = SystemCall::find<Create>("CGDisplayCreateImage");

    return found;
}

} // namespace

bool ImageSource::there()
{
    return create() != nullptr;
}

bool ImageSource::size(int* width, int* height)
{
    const CGRect points = CGDisplayBounds(CGMainDisplayID());

    *width = int(points.size.width);
    *height = int(points.size.height);

    return *width > 0 && *height > 0;
}

bool ImageSource::take()
{
    const CGImageRef image = size(&m_width, &m_height) ? create()(CGMainDisplayID()) : nullptr;

    if (!image)
    {
        return false;
    }

    m_picture.resize(std::size_t(m_width) * std::size_t(m_height) * 4);

    // its own colours, so that nothing is worked out for each pixel
    const CGColorSpaceRef own = CGImageGetColorSpace(image);
    const bool plain = own && CGColorSpaceGetModel(own) == kCGColorSpaceModelRGB;
    const CGColorSpaceRef space = plain ? CGColorSpaceRetain(own) : CGColorSpaceCreateDeviceRGB();
    const CGContextRef to =
        CGBitmapContextCreate(m_picture.data(), std::size_t(m_width), std::size_t(m_height), 8,
                              std::size_t(m_width) * 4, space, kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Big);

    if (to)
    {
        CGContextSetBlendMode(to, kCGBlendModeCopy);
        CGContextDrawImage(to, CGRectMake(0, 0, m_width, m_height), image);
        CGContextRelease(to);
    }

    CGColorSpaceRelease(space);
    CGImageRelease(image);
    return to != nullptr;
}

bool ImageSource::rows(int from, int count, std::uint8_t* to)
{
    if ((from < m_next || m_picture.empty()) && !take())
    {
        return false;
    }

    if (from < 0 || from + count > m_height)
    {
        return false;
    }

    const std::size_t stride = std::size_t(m_width) * 4;

    std::memcpy(to, m_picture.data() + std::size_t(from) * stride, std::size_t(count) * stride);
    m_next = from + count;
    return true;
}

} // namespace updraft::macosx
