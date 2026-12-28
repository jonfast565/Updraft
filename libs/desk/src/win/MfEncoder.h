// +--------------------------------------------------------------------------------------------------+
// | File:        MfEncoder.h                                                                         |
// | Description: Windows: encodes a screen as H.264 with Media Foundation.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Mf.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/EncodeSettings.h"
#include "updraft/desk/Encoder.h"
#include "updraft/desk/Packet.h"

#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <strmif.h>
#include <wmcodecdsp.h>
#include <cstdio>
#include <cstring>

namespace updraft::desk
{

class MfEncoder final : public Encoder
{
public:
    static bool offered()
    {
        ComPtr<IMFTransform> com;

        return Mf::ready() &&
               SUCCEEDED(CoCreateInstance(CLSID_CMSH264EncoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&com)));
    }

    Codec codec() const override { return Codec::H264; }

    void configure(const EncodeSettings& s) override;

    std::optional<Packet> encode(const Frame& f, bool key, std::string* err) override;

private:
    bool begin(int w, int h);

    // The parameter sets, for key frames that come without them.
    void readHeader();

    ComPtr<IMFTransform> m_transform;
    EncodeSettings m_settings;
    int m_width = 0;
    int m_height = 0;
    LONGLONG m_time = 0;
    std::string m_header;
};

} // namespace updraft::desk
