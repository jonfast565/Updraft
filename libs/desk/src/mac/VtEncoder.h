// +--------------------------------------------------------------------------------------------------+
// | File:        VtEncoder.h                                                                         |
// | Description: On a Mac, encodes a screen as H.264 with VideoToolbox.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CfRef.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/EncodeSettings.h"
#include "updraft/desk/Encoder.h"
#include "updraft/desk/Packet.h"

#include <Foundation/Foundation.h>
#include <VideoToolbox/VideoToolbox.h>

namespace updraft::desk
{

class VtEncoder final : public Encoder
{
    static constexpr std::int32_t kClock = 1'000'000;

public:
    ~VtEncoder() override { stop(); }

    Codec codec() const override { return Codec::H264; }

    void configure(const EncodeSettings& s) override;

    std::optional<Packet> encode(const Frame& f, bool key, std::string* err) override;

private:
    bool begin(int w, int h, std::string* err);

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

    static CVPixelBufferRef wrap(const ImagePtr& image, CfRef<CVPixelBufferRef>& holder);
    static CVPixelBufferRef sourceOf(const ImagePtr& image, CfRef<CVPixelBufferRef>& holder); // its own, else wrapped

    // VideoToolbox writes each unit behind its length; the wire format is Annex B, with the parameter sets before a key
    // frame.
    static void take(CMSampleBufferRef sample, Packet* p);

    static void parameterSets(CMFormatDescriptionRef format, std::string* out);

    CfRef<VTCompressionSessionRef> m_session;
    EncodeSettings m_settings;
    int m_width = 0;
    int m_height = 0;
    std::int64_t m_count = 0;
};

} // namespace updraft::desk
