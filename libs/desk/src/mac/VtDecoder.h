// +--------------------------------------------------------------------------------------------------+
// | File:        VtDecoder.h                                                                         |
// | Description: On a Mac, decodes H.264 with VideoToolbox.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CfRef.h"
#include "updraft/desk/Decoder.h"
#include "updraft/desk/Packet.h"

#include <Foundation/Foundation.h>
#include <VideoToolbox/VideoToolbox.h>
#include <string_view>

namespace updraft::desk
{

class VtDecoder final : public Decoder
{
public:
    ~VtDecoder() override { stop(); }

    ImagePtr decode(const Packet& p, std::string* err) override;

private:
    static void lengthPrefixed(std::string_view unit, std::string* out)
    {
        for (int i = 3; i >= 0; --i)
        {
            *out += char(unit.size() >> (8 * i));
        }

        out->append(unit);
    }

    // Gives everything but the parameter sets, each behind its length.
    static std::string takeApart(std::string_view stream, std::string_view* sps, std::string_view* pps);

    // The sample only borrows `units`.
    bool makeSample(std::string* units, CfRef<CMSampleBufferRef>* sample) const;

    bool begin(std::string_view sps, std::string_view pps);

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
    std::string m_sps;
    std::string m_pps;
};

} // namespace updraft::desk
