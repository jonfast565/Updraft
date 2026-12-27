// +--------------------------------------------------------------------------------------------------+
// | File:        PixelBufferImage.h                                                                  |
// | Description: A CVPixelBuffer (BGRA) as an Image; mapped for reading the first time its pixels    |
// |              are asked for.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Image.h"

#include <mutex>
#include <CoreVideo/CoreVideo.h>

namespace updraft::desk
{

// A CVPixelBuffer (BGRA) as an Image; mapped for reading the first time its pixels are asked for.
class PixelBufferImage final : public Image
{
public:
    explicit PixelBufferImage(CVPixelBufferRef b)
        : m_buffer(CVPixelBufferRetain(b))
    {}

    ~PixelBufferImage() override
    {
        if (m_mapped)
        {
            CVPixelBufferUnlockBaseAddress(m_buffer, kCVPixelBufferLock_ReadOnly);
        }

        CVPixelBufferRelease(m_buffer);
    }

    int width() const override { return int(CVPixelBufferGetWidth(m_buffer)); }

    int height() const override { return int(CVPixelBufferGetHeight(m_buffer)); }

    int stride() const override { return int(CVPixelBufferGetBytesPerRow(m_buffer)); }

    const std::uint8_t* pixels() const override
    {
        const auto initCurl = [this]
        {
            m_mapped = CVPixelBufferLockBaseAddress(m_buffer, kCVPixelBufferLock_ReadOnly) == kCVReturnSuccess;
        };

        std::call_once(m_once, initCurl);
        return m_mapped ? static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddress(m_buffer)) : nullptr;
    }

    void* native() const override { return m_buffer; }

private:
    CVPixelBufferRef m_buffer;
    mutable std::once_flag m_once;
    mutable bool m_mapped = false;
};

} // namespace updraft::desk
