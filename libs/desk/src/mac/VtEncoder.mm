// H.264 through VideoToolbox, tuned for latency: no reordered frames, and each call waits for its own frame.
#include "VtEncoder.h"

#include "CfRef.h"
#include "updraft/desk/AnnexB.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/EncodeSettings.h"
#include "updraft/desk/Packet.h"

#include <Foundation/Foundation.h>
#include <VideoToolbox/VideoToolbox.h>
#include <cstddef>

namespace updraft::desk
{

void VtEncoder::configure(const EncodeSettings& s)
{
    const bool same = s.bitrate == m_settings.bitrate && s.fps == m_settings.fps;

    m_settings = s;

    if (m_session.get() && !same)
    {
        apply();
    }
}

CVPixelBufferRef VtEncoder::sourceOf(const ImagePtr& image, CfRef<CVPixelBufferRef>& holder)
{
    const auto native = static_cast<CVPixelBufferRef>(image->native());

    return native ? native : wrap(image, holder);
}

std::optional<Packet> VtEncoder::encode(const Frame& f, bool key, std::string* err)
{
    // 4:2:0 needs even sides
    const int w = f.image->width() & ~1;
    const int h = f.image->height() & ~1;

    if (!Codecs::validSize(w, h))
    {
        *err = "the picture cannot be encoded";

        return std::nullopt;
    }

    if (!m_session.get() || w != m_width || h != m_height)
    {
        if (!begin(w, h, err))
        {
            return std::nullopt;
        }

        key = true;
    }

    CfRef<CVPixelBufferRef> wrapped;
    CVPixelBufferRef source = sourceOf(f.image, wrapped);

    if (!source)
    {
        *err = "the picture cannot be read";

        return std::nullopt;
    }

    Packet packet
    {
        Codec::H264,
        key,
        w,
        h,
        {}
    };

    Packet* out = &packet;
    __block OSStatus result = noErr;
    NSDictionary* options = key ? @{(__bridge NSString*)kVTEncodeFrameOptionKey_ForceKeyFrame : @YES} : nil;
    const CMTime at = CMTimeMake(++m_count * kClock / 60, kClock);
    OSStatus outputHandler = VTCompressionSessionEncodeFrameWithOutputHandler(
        m_session.get(), source, at, kCMTimeInvalid, (__bridge CFDictionaryRef)options, nullptr,
        ^(OSStatus status, VTEncodeInfoFlags, CMSampleBufferRef sample) {
          result = status;

          if (status == noErr && sample)
          {
              take(sample, out);
          }
        });

    if (outputHandler == noErr)
    {
        outputHandler = VTCompressionSessionCompleteFrames(m_session.get(), at);
    }

    if (outputHandler != noErr || result != noErr)
    {
        *err =
            "VideoToolbox could not encode (" + std::to_string(outputHandler != noErr ? outputHandler : result) + ")";

        stop();
        return std::nullopt;
    }

    return packet; // empty when the encoder chose to drop the frame
}

bool VtEncoder::begin(int w, int h, std::string* err)
{
    stop();

    NSMutableDictionary* spec = [NSMutableDictionary dictionary];

    if (@available(macOS 11.3, *))
    {
        spec[(__bridge NSString*)kVTVideoEncoderSpecification_EnableLowLatencyRateControl] = @YES;
    }

    OSStatus status = VTCompressionSessionCreate(nullptr, w, h, kCMVideoCodecType_H264, (__bridge CFDictionaryRef)spec,
                                                 nullptr, nullptr, nullptr, nullptr, m_session.out());

    if (status != noErr) // no hardware for the low-latency mode: any H.264 encoder
    {
        status = VTCompressionSessionCreate(nullptr, w, h, kCMVideoCodecType_H264, nullptr, nullptr, nullptr, nullptr,
                                            nullptr, m_session.out());
    }

    if (status != noErr)
    {
        *err = "VideoToolbox has no H.264 encoder (" + std::to_string(status) + ")";

        return false;
    }

    m_width = w;
    m_height = h;
    set(kVTCompressionPropertyKey_RealTime, kCFBooleanTrue);
    set(kVTCompressionPropertyKey_AllowFrameReordering, kCFBooleanFalse);
    set(kVTCompressionPropertyKey_ProfileLevel, kVTProfileLevel_H264_High_AutoLevel);
    set(kVTCompressionPropertyKey_ColorPrimaries, kCVImageBufferColorPrimaries_ITU_R_709_2);
    set(kVTCompressionPropertyKey_TransferFunction, kCVImageBufferTransferFunction_ITU_R_709_2);
    set(kVTCompressionPropertyKey_YCbCrMatrix, kCVImageBufferYCbCrMatrix_ITU_R_709_2);
    set(kVTCompressionPropertyKey_MaxKeyFrameInterval, (__bridge CFNumberRef) @3600); // a lost viewer asks for one
    apply();
    VTCompressionSessionPrepareToEncodeFrames(m_session.get());
    return true;
}

CVPixelBufferRef VtEncoder::wrap(const ImagePtr& image, CfRef<CVPixelBufferRef>& holder)
{
    const std::uint8_t* px = image->pixels();

    if (!px)
    {
        return nullptr;
    }

    auto* keep = new ImagePtr(image);

    const auto release = [](void* k, const void*)
    {
        delete static_cast<ImagePtr*>(k);
    };

    const CVReturn withBytes = CVPixelBufferCreateWithBytes(
        nullptr, std::size_t(image->width()), std::size_t(image->height()), kCVPixelFormatType_32BGRA,
        const_cast<std::uint8_t*>(px), std::size_t(image->stride()), release, keep, nullptr, holder.out());
    if (withBytes != kCVReturnSuccess)
    {
        delete keep;
    }

    return holder.get();
}

void VtEncoder::take(CMSampleBufferRef sample, Packet* p)
{
    CFArrayRef list = CMSampleBufferGetSampleAttachmentsArray(sample, false);
    const auto info =
        list && CFArrayGetCount(list) > 0 ? static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(list, 0)) : nullptr;

    p->key = !info || CFDictionaryGetValue(info, kCMSampleAttachmentKey_NotSync) != kCFBooleanTrue;

    if (p->key)
    {
        parameterSets(CMSampleBufferGetFormatDescription(sample), &p->data);
    }

    CMBlockBufferRef block = CMSampleBufferGetDataBuffer(sample);

    if (!block)
    {
        return;
    }

    std::string bytes(CMBlockBufferGetDataLength(block), '\0');

    if (CMBlockBufferCopyDataBytes(block, 0, bytes.size(), bytes.data()) != kCMBlockBufferNoErr)
    {
        return;
    }

    for (std::size_t at = 0; at + 4 <= bytes.size();)
    {
        std::size_t n = 0;

        for (int i = 0; i < 4; ++i)
        {
            n = (n << 8) | static_cast<unsigned char>(bytes[at + std::size_t(i)]);
        }

        at += 4;

        if (n > bytes.size() - at)
        {
            return;
        }

        AnnexB::append(&p->data, std::string_view(bytes).substr(at, n));
        at += n;
    }
}

void VtEncoder::parameterSets(CMFormatDescriptionRef format, std::string* out)
{
    std::size_t count = 0;

    if (CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, 0, nullptr, nullptr, &count, nullptr) != noErr)
    {
        return;
    }

    for (std::size_t i = 0; i < count; ++i)
    {
        const std::uint8_t* data = nullptr;
        std::size_t size = 0;
        if (CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, i, &data, &size, nullptr, nullptr) == noErr)
        {
            AnnexB::append(out, { reinterpret_cast<const char*>(data), size });
        }
    }
}

} // namespace updraft::desk
