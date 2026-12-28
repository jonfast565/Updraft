// H.264 through Media Foundation. Microsoft's own encoder and decoder, which every desktop
// Windows has, used synchronously in low-latency mode: each frame goes in and comes out in one call. (Windows N
// editions lack them until the Media Feature Pack is added; there it is tiles.)
#include "MfDecoder.h"

#include "Mf.h"
#include "updraft/desk/Codecs.h"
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

ImagePtr MfDecoder::decode(const Packet& p, std::string* err)
{
    const auto refuse = [&](const char* why)
    {
        *err = why;

        return nullptr;
    };

    if (!Codecs::validSize(p.width, p.height) || p.data.empty())
    {
        return refuse("a damaged picture");
    }

    if (!m_transform || p.width != m_width || p.height != m_height)
    {
        if (!p.key)
        {
            return refuse("a key picture is needed first");
        }

        if (!begin(p.width, p.height))
        {
            m_transform.Reset();
            return refuse("Media Foundation cannot decode this stream");
        }
    }

    ImagePtr picture;

    const HRESULT status = feed(p.data, &picture);
    if (FAILED(status))
    {
        m_transform.Reset();

        char code[16];

        std::snprintf(code, sizeof code, "0x%08lX", static_cast<unsigned long>(status));

        *err = "a picture that cannot be decoded (Media Foundation error " + std::string(code) + ")";

        return nullptr;
    }

    m_time += 166'667;
    return picture ? picture : refuse("a damaged picture");
}

HRESULT MfDecoder::feed(std::string_view stream, ImagePtr* picture)
{
    const auto fill = [&](BYTE* b)
    {
        std::memcpy(b, stream.data(), stream.size());
    };

    const auto in = Mf::sample(DWORD(stream.size()), m_time, fill);

    if (!in)
    {
        return E_OUTOFMEMORY;
    }

    if (const HRESULT status = m_transform->ProcessInput(0, in.Get(), 0); FAILED(status))
    {
        return status;
    }

    for (int late = 0;;)
    {
        const auto use = [&](const BYTE* b, DWORD n)
        {
            if (auto content = read(b, n))
            {
                *picture = std::move(content);
            }
        };

        const HRESULT status = Mf::output(m_transform.Get(), use);

        const bool wantsMore = status == MF_E_TRANSFORM_NEED_MORE_INPUT;

        if (wantsMore && (*picture || late++ == kLateMs))
        {
            return S_OK;
        }

        if (wantsMore)
        {
            Sleep(1); // its threads may not be done, and then it asks for more all the same
            continue;
        }

        if (FAILED(status) && (status != MF_E_TRANSFORM_STREAM_CHANGE || !chooseOutput()))
        {
            return status;
        }
    }
}

bool MfDecoder::begin(int w, int h)
{
    m_transform.Reset();

    if (!Mf::ready() ||
        FAILED(CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_transform))))
    {
        return false;
    }

    m_width = w;
    m_height = h;
    m_time = 0;

    ComPtr<IMFAttributes> settings; // each picture comes out as it goes in; without it, only at the end
    if (SUCCEEDED(m_transform->GetAttributes(&settings)))
    {
        settings->SetUINT32(CODECAPI_AVLowLatencyMode, 1);
    }

    const auto in = Mf::type(MFVideoFormat_H264, w, h, 60);

    return in && SUCCEEDED(m_transform->SetInputType(0, in.Get(), 0)) && chooseOutput() &&
           SUCCEEDED(m_transform->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0)) &&
           SUCCEEDED(m_transform->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0));
}

bool MfDecoder::chooseOutput()
{
    ComPtr<IMFMediaType> com;
    for (DWORD i = 0; SUCCEEDED(m_transform->GetOutputAvailableType(0, i, com.ReleaseAndGetAddressOf())); ++i)
    {
        GUID subtype{};
        if (FAILED(com->GetGUID(MF_MT_SUBTYPE, &subtype)) || subtype != MFVideoFormat_NV12)
        {
            continue;
        }

        UINT32 w = 0;
        UINT32 h = 0;

        if (FAILED(MFGetAttributeSize(com.Get(), MF_MT_FRAME_SIZE, &w, &h)) ||
            FAILED(m_transform->SetOutputType(0, com.Get(), 0)))
        {
            return false;
        }

        m_stride = int(MFGetAttributeUINT32(com.Get(), MF_MT_DEFAULT_STRIDE, w));
        m_rows = int(h);
        return m_stride >= m_width && m_rows >= m_height;
    }

    return false;
}

ImagePtr MfDecoder::read(const BYTE* b, DWORD n) const
{
    const std::size_t luma = std::size_t(m_stride) * std::size_t(m_rows);

    if (n < luma * 3 / 2)
    {
        return nullptr;
    }

    return Pixels::fromNv12(b, b + luma, m_stride, m_width, m_height);
}

} // namespace updraft::desk
