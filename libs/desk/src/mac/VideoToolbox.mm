// H.264 through VideoToolbox, tuned for latency: no reordered frames, and each call waits for its own frame.
#include "updraft/desk/Codec.h"

#include "PixelBuffer.h"

#import <Foundation/Foundation.h>
#import <VideoToolbox/VideoToolbox.h>

namespace updraft::desk
{

namespace
{

template <class T>
class CfRef
{
public:
    CfRef() = default;

    explicit CfRef(T r)
        : m_ref(r)
    {}

    ~CfRef() { reset(); }

    CfRef(const CfRef&) = delete;
    CfRef& operator=(const CfRef&) = delete;

    void reset()
    {
        if (m_ref)
        {
            CFRelease(m_ref);
        }

        m_ref = nullptr;
    }

    T get() const { return m_ref; }

    T* out()
    {
        reset();
        return &m_ref;
    }

private:
    T m_ref = nullptr;
};

constexpr std::int32_t kClock = 1'000'000;

class VtEncoder final : public Encoder
{
public:
    ~VtEncoder() override { stop(); }

    Codec codec() const override { return Codec::H264; }

    void configure(const EncodeSettings& s) override
    {
        const bool same = s.bitrate == m_settings.bitrate && s.fps == m_settings.fps;
        m_settings = s;

        if (m_session.get() && !same)
        {
            apply();
        }
    }

    std::optional<Packet> encode(const Frame& f, bool key, std::string* err) override
    {
        const int w = f.image->width() & ~1, h = f.image->height() & ~1; // 4:2:0 needs even sides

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
        auto source = static_cast<CVPixelBufferRef>(f.image->native());

        if (!source)
        {
            source = wrap(f.image, wrapped);
        }

        if (!source)
        {
            *err = "the picture cannot be read";
            return std::nullopt;
        }

        Packet p
        {
            Codec::H264,
            key,
            w,
            h,
            {}
        };

        Packet* out = &p;
        __block OSStatus result = noErr;
        NSDictionary* options = key ? @{(__bridge NSString*)kVTEncodeFrameOptionKey_ForceKeyFrame : @YES} : nil;
        const CMTime at = CMTimeMake(++m_count * kClock / 60, kClock);
        OSStatus s = VTCompressionSessionEncodeFrameWithOutputHandler(
            m_session.get(), source, at, kCMTimeInvalid, (__bridge CFDictionaryRef)options, nullptr,
            ^(OSStatus status, VTEncodeInfoFlags, CMSampleBufferRef sample) {
              result = status;

              if (status == noErr && sample)
              {
                  take(sample, out);
              }
            });

        if (s == noErr)
        {
            s = VTCompressionSessionCompleteFrames(m_session.get(), at);
        }

        if (s != noErr || result != noErr)
        {
            *err = "VideoToolbox could not encode (" + std::to_string(s != noErr ? s : result) + ")";
            stop();
            return std::nullopt;
        }

        return p; // empty when the encoder chose to drop the frame
    }

private:
    bool begin(int w, int h, std::string* err)
    {
        stop();
        NSMutableDictionary* spec = [NSMutableDictionary dictionary];

        if (@available(macOS 11.3, *))
        {
            spec[(__bridge NSString*)kVTVideoEncoderSpecification_EnableLowLatencyRateControl] = @YES;
        }

        OSStatus s = VTCompressionSessionCreate(nullptr, w, h, kCMVideoCodecType_H264, (__bridge CFDictionaryRef)spec,
                                                nullptr, nullptr, nullptr, nullptr, m_session.out());

        if (s != noErr) // no hardware for the low-latency mode: any H.264 encoder
        {
            s = VTCompressionSessionCreate(nullptr, w, h, kCMVideoCodecType_H264, nullptr, nullptr, nullptr, nullptr,
                                           nullptr, m_session.out());
        }

        if (s != noErr)
        {
            *err = "VideoToolbox has no H.264 encoder (" + std::to_string(s) + ")";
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

    void set(CFStringRef key, CFTypeRef value) { VTSessionSetProperty(m_session.get(), key, value); }

    void apply()
    {
        set(kVTCompressionPropertyKey_AverageBitRate, (__bridge CFNumberRef) @(m_settings.bitrate));
        set(kVTCompressionPropertyKey_ExpectedFrameRate, (__bridge CFNumberRef) @(m_settings.fps));
    }

    void stop()
    {
        if (m_session.get())
        {
            VTCompressionSessionInvalidate(m_session.get());
        }

        m_session.reset();
    }

    static CVPixelBufferRef wrap(const ImagePtr& image, CfRef<CVPixelBufferRef>& holder)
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

        const CVReturn r = CVPixelBufferCreateWithBytes(
            nullptr, std::size_t(image->width()), std::size_t(image->height()), kCVPixelFormatType_32BGRA,
            const_cast<std::uint8_t*>(px), std::size_t(image->stride()), release, keep, nullptr, holder.out());
        if (r != kCVReturnSuccess)
        {
            delete keep;
        }

        return holder.get();
    }

    // VideoToolbox writes each unit behind its length; the wire format is Annex B, with the parameter sets before a key frame.
    static void take(CMSampleBufferRef sample, Packet* p)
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

    static void parameterSets(CMFormatDescriptionRef format, std::string* out)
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

    CfRef<VTCompressionSessionRef> m_session;
    EncodeSettings m_settings;
    int m_width = 0, m_height = 0;
    std::int64_t m_count = 0;
};

class VtDecoder final : public Decoder
{
public:
    ~VtDecoder() override { stop(); }

    ImagePtr decode(const Packet& p, std::string* err) override
    {
        const auto refuse = [&](const std::string& why)
        {
            *err = why;
            return nullptr;
        };

        std::string_view sps, pps;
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
        OSStatus s = CMBlockBufferCreateWithMemoryBlock(nullptr, units.data(), size, kCFAllocatorNull, nullptr, 0, size,
                                                        0, block.out());

        if (s == noErr)
        {
            s = CMSampleBufferCreateReady(nullptr, block.get(), m_format.get(), 1, 0, nullptr, 1, &size, sample.out());
        }

        if (s != noErr)
        {
            return refuse("a damaged picture");
        }

        __block CVPixelBufferRef picture = nullptr;
        s = VTDecompressionSessionDecodeFrameWithOutputHandler(
            m_session.get(), sample.get(), 0, nullptr,
            ^(OSStatus status, VTDecodeInfoFlags, CVImageBufferRef image, CMTime, CMTime) {
              if (status == noErr && image)
              {
                  picture = CVPixelBufferRetain(image);
              }
            });
        VTDecompressionSessionWaitForAsynchronousFrames(m_session.get()); // the units are only borrowed

        if (s != noErr || !picture)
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

private:
    static void lengthPrefixed(std::string_view unit, std::string* out)
    {
        for (int i = 3; i >= 0; --i)
        {
            *out += char(unit.size() >> (8 * i));
        }

        out->append(unit);
    }

    bool begin(std::string_view sps, std::string_view pps)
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

        const CMVideoDimensions d = CMVideoFormatDescriptionGetDimensions(m_format.get());
        if (!Codecs::validSize(d.width, d.height))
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

    void stop()
    {
        if (m_session.get())
        {
            VTDecompressionSessionInvalidate(m_session.get());
        }

        m_session.reset();
    }

    CfRef<VTDecompressionSessionRef> m_session;
    CfRef<CMVideoFormatDescriptionRef> m_format;
    std::string m_sps, m_pps;
};

} // namespace

std::unique_ptr<Encoder> Codecs::platformEncoder()
{
    return std::make_unique<VtEncoder>();
}

std::unique_ptr<Decoder> Codecs::platformDecoder()
{
    return std::make_unique<VtDecoder>();
}

} // namespace updraft::desk
