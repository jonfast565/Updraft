#include "VtDecoder.h"

#include "CfRef.h"
#include "PixelBufferImage.h"
#include "updraft/desk/AnnexB.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/Packet.h"

#include <Foundation/Foundation.h>
#include <VideoToolbox/VideoToolbox.h>
#include <cstddef>

namespace updraft::desk
{

ImagePtr VtDecoder::decode(const Packet& p, std::string* err)
{
    const auto refuse = [&](const std::string& why)
    {
        *err = why;
        return nullptr;
    };

    std::string_view sps;
    std::string_view pps;
    std::string units; // everything but the parameter sets, each behind its length

    for (const std::string_view u : AnnexB::units(p.data))
    {
        const int type = AnnexB::type(u);
        if (type == 7)
        {
            sps = u;
        }
        else if (type == 8)
        {
            pps = u;
        }
        else
        {
            lengthPrefixed(u, &units);
        }
    }

    if (!sps.empty() && !pps.empty() && !begin(sps, pps))
    {
        return refuse("VideoToolbox cannot decode this stream");
    }

    if (!m_session.get())
    {
        return refuse("a key picture is needed first");
    }

    if (units.empty())
    {
        return refuse("a damaged picture");
    }

    CfRef<CMBlockBufferRef> block;
    CfRef<CMSampleBufferRef> sample;
    const std::size_t size = units.size();
    OSStatus memoryBlock = CMBlockBufferCreateWithMemoryBlock(nullptr, units.data(), size, kCFAllocatorNull, nullptr, 0,
                                                              size, 0, block.out());

    if (memoryBlock == noErr)
    {
        memoryBlock =
            CMSampleBufferCreateReady(nullptr, block.get(), m_format.get(), 1, 0, nullptr, 1, &size, sample.out());
    }

    if (memoryBlock != noErr)
    {
        return refuse("a damaged picture");
    }

    __block CVPixelBufferRef picture = nullptr;
    memoryBlock = VTDecompressionSessionDecodeFrameWithOutputHandler(
        m_session.get(), sample.get(), 0, nullptr,
        ^(OSStatus status, VTDecodeInfoFlags, CVImageBufferRef image, CMTime, CMTime) {
          if (status == noErr && image)
          {
              picture = CVPixelBufferRetain(image);
          }
        });
    VTDecompressionSessionWaitForAsynchronousFrames(m_session.get()); // the units are only borrowed

    if (memoryBlock != noErr || !picture)
    {
        if (picture)
        {
            CVPixelBufferRelease(picture);
        }

        stop();
        return refuse("a picture that cannot be decoded");
    }

    auto out = std::make_shared<PixelBufferImage>(picture);
    CVPixelBufferRelease(picture);
    return out;
}

bool VtDecoder::begin(std::string_view sps, std::string_view pps)
{
    if (m_session.get() && sps == m_sps && pps == m_pps)
    {
        return true;
    }

    stop();
    m_sps = sps;
    m_pps = pps;

    const std::uint8_t* sets[] =
    {
        reinterpret_cast<const std::uint8_t*>(m_sps.data()), reinterpret_cast<const std::uint8_t*>(m_pps.data())
    };

    const std::size_t sizes[] = { m_sps.size(), m_pps.size() };
    if (CMVideoFormatDescriptionCreateFromH264ParameterSets(nullptr, 2, sets, sizes, 4, m_format.out()) != noErr)
    {
        return false;
    }

    const CMVideoDimensions dimensions = CMVideoFormatDescriptionGetDimensions(m_format.get());
    if (!Codecs::validSize(dimensions.width, dimensions.height))
    {
        return false;
    }

    NSDictionary* want = @{(__bridge NSString*)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)};
    if (VTDecompressionSessionCreate(nullptr, m_format.get(), nullptr, (__bridge CFDictionaryRef)want, nullptr,
                                     m_session.out()) != noErr)
    {
        return false;
    }

    VTSessionSetProperty(m_session.get(), kVTDecompressionPropertyKey_RealTime, kCFBooleanTrue);
    return true;
}

} // namespace updraft::desk
