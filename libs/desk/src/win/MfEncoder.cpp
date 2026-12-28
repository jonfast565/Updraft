#include "MfEncoder.h"

#include "Mf.h"
#include "updraft/desk/AnnexB.h"
#include "updraft/desk/Codec.h"
#include "updraft/desk/Codecs.h"
#include "updraft/desk/EncodeSettings.h"
#include "updraft/desk/Packet.h"
#include "updraft/desk/Pixels.h"

#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <strmif.h>
#include <wmcodecdsp.h>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace updraft::desk
{

void MfEncoder::configure(const EncodeSettings& s)
{
    const bool changed = s.bitrate != m_settings.bitrate;

    m_settings = s;

    if (m_transform && changed)
    {
        Mf::set(m_transform.Get(), CODECAPI_AVEncCommonMeanBitRate, ULONG(s.bitrate));
    }
}

std::optional<Packet> MfEncoder::encode(const Frame& f, bool key, std::string* err)
{
    const int w = f.image->width() & ~1;
    const int h = f.image->height() & ~1;

    if (!Codecs::validSize(w, h) || !f.image->pixels())
    {
        *err = "the picture cannot be encoded";

        return std::nullopt;
    }

    if (!m_transform || w != m_width || h != m_height)
    {
        if (!begin(w, h))
        {
            m_transform.Reset();

            *err = "Media Foundation has no H.264 encoder for this size";

            return std::nullopt;
        }

        key = true;
    }

    if (key)
    {
        Mf::set(m_transform.Get(), CODECAPI_AVEncVideoForceKeyFrame, 1);
    }

    const DWORD size = DWORD(w) * DWORD(h) * 3 / 2;

    const auto fill = [&](BYTE* b)
    {
        Pixels::toNv12(*f.image, b, b + std::size_t(w) * std::size_t(h), w);
    };

    const auto in = Mf::sample(size, m_time, fill);

    m_time += 166'667;

    Packet packet
    {
        Codec::H264,
        false,
        w,
        h,
        {}
    };

    HRESULT status = in ? m_transform->ProcessInput(0, in.Get(), 0) : E_OUTOFMEMORY;

    while (SUCCEEDED(status))
    {
        const auto use = [&](const BYTE* b, DWORD n)
        {
            packet.data.append(reinterpret_cast<const char*>(b), n);
        };

        status = Mf::output(m_transform.Get(), use);
    }

    if (status != MF_E_TRANSFORM_NEED_MORE_INPUT)
    {
        m_transform.Reset();

        *err = "Media Foundation could not encode";

        return std::nullopt;
    }

    bool sets = false;

    for (const std::string_view u : AnnexB::units(packet.data))
    {
        packet.key = packet.key || AnnexB::type(u) == 5;
        sets = sets || AnnexB::type(u) == 7;
    }

    if (packet.key && !sets)
    {
        packet.data.insert(0, m_header);
    }

    return packet;
}

bool MfEncoder::begin(int w, int h)
{
    m_transform.Reset();

    if (!Mf::ready() ||
        FAILED(CoCreateInstance(CLSID_CMSH264EncoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_transform))))
    {
        return false;
    }

    m_width = w;
    m_height = h;
    m_time = 0;
    Mf::set(m_transform.Get(), CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_CBR);
    Mf::set(m_transform.Get(), CODECAPI_AVEncCommonMeanBitRate, ULONG(m_settings.bitrate));
    Mf::set(m_transform.Get(), CODECAPI_AVLowLatencyMode, 1, true);
    Mf::set(m_transform.Get(), CODECAPI_AVEncMPVDefaultBPictureCount, 0);
    Mf::set(m_transform.Get(), CODECAPI_AVEncMPVGOPSize, 3600);
    Mf::set(m_transform.Get(), CODECAPI_AVEncCommonQualityVsSpeed, 30);

    const auto out = Mf::type(MFVideoFormat_H264, w, h, 60);
    const auto in = Mf::type(MFVideoFormat_NV12, w, h, 60);

    if (!out || !in)
    {
        return false;
    }

    out->SetUINT32(MF_MT_AVG_BITRATE, UINT32(m_settings.bitrate));
    out->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Main);

    if (FAILED(m_transform->SetOutputType(0, out.Get(), 0)) || FAILED(m_transform->SetInputType(0, in.Get(), 0)))
    {
        return false;
    }

    readHeader();
    return SUCCEEDED(m_transform->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0)) &&
           SUCCEEDED(m_transform->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0));
}

void MfEncoder::readHeader()
{
    m_header.clear();

    ComPtr<IMFMediaType> com;
    UINT32 size = 0;

    if (FAILED(m_transform->GetOutputCurrentType(0, &com)) ||
        FAILED(com->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER, &size)) || size == 0)
    {
        return;
    }

    m_header.resize(size);

    if (FAILED(com->GetBlob(MF_MT_MPEG_SEQUENCE_HEADER, reinterpret_cast<UINT8*>(m_header.data()), size, nullptr)))
    {
        m_header.clear();
    }
}

} // namespace updraft::desk
