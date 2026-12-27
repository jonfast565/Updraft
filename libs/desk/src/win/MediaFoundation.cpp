// H.264 through Media Foundation. Microsoft's own encoder and decoder, which every desktop
// Windows has, used synchronously in low-latency mode: each frame goes in and comes out in one call. (Windows N
// editions lack them until the Media Feature Pack is added; there it is tiles.)
#include "Com.h"

#include "updraft/desk/Codec.h"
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

namespace
{

class Mf
{
public:
    static bool ready()
    {
        static const bool ok = Com::ready() && SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
        return ok;
    }

    static ComPtr<IMFMediaType> type(const GUID& subtype, int w, int h, int fps)
    {
        ComPtr<IMFMediaType> t;

        if (FAILED(MFCreateMediaType(&t)))
        {
            return nullptr;
        }

        t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        t->SetGUID(MF_MT_SUBTYPE, subtype);
        t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        t->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
        t->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
        t->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
        t->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
        MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, UINT32(w), UINT32(h));
        MFSetAttributeRatio(t.Get(), MF_MT_FRAME_RATE, UINT32(fps), 1);
        MFSetAttributeRatio(t.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        return t;
    }

    static void set(IMFTransform* t, const GUID& property, ULONG value, bool flag = false)
    {
        ComPtr<ICodecAPI> api;

        if (FAILED(t->QueryInterface(IID_PPV_ARGS(&api))))
        {
            return;
        }

        VARIANT v;
        VariantInit(&v);
        v.vt = flag ? VT_BOOL : VT_UI4;

        if (flag)
        {
            v.boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
        }
        else
        {
            v.ulVal = value;
        }

        api->SetValue(&property, &v);
    }

    // A sample with `size` bytes of its own; fill(bytes) writes them.
    template <class F>
    static ComPtr<IMFSample> sample(DWORD size, LONGLONG time, F fill)
    {
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFSample> s;
        BYTE* bytes = nullptr;

        if (FAILED(MFCreateMemoryBuffer(size, &buffer)) || FAILED(MFCreateSample(&s)) ||
            FAILED(buffer->Lock(&bytes, nullptr, nullptr)))
        {
            return nullptr;
        }

        fill(bytes);
        buffer->Unlock();
        buffer->SetCurrentLength(size);
        s->AddBuffer(buffer.Get());
        s->SetSampleTime(time);
        s->SetSampleDuration(166'667);
        return s;
    }

    // One output of the transform; `use` sees its bytes.
    template <class F>
    static HRESULT output(IMFTransform* t, F use)
    {
        MFT_OUTPUT_STREAM_INFO info{};
        HRESULT r = t->GetOutputStreamInfo(0, &info);

        if (FAILED(r))
        {
            return r;
        }

        MFT_OUTPUT_DATA_BUFFER out{};
        ComPtr<IMFSample> mine;

        if (!(info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES))
        {
            mine = sample(info.cbSize, 0, [](BYTE*) {});

            ComPtr<IMFMediaBuffer> empty; // the decoder fails on a buffer that is said to hold something
            if (!mine || FAILED(mine->GetBufferByIndex(0, &empty)) || FAILED(empty->SetCurrentLength(0)))
            {
                return E_OUTOFMEMORY;
            }
        }

        out.pSample = mine.Get();
        DWORD status = 0;
        r = t->ProcessOutput(0, 1, &out, &status);

        if (out.pEvents)
        {
            out.pEvents->Release();
        }

        ComPtr<IMFSample> theirs;
        if (!mine)
        {
            theirs.Attach(out.pSample);
        }

        if (FAILED(r))
        {
            return r;
        }

        ComPtr<IMFMediaBuffer> buffer;
        BYTE* bytes = nullptr;
        DWORD size = 0;
        r = out.pSample->ConvertToContiguousBuffer(&buffer);

        if (SUCCEEDED(r))
        {
            r = buffer->Lock(&bytes, nullptr, &size);
        }

        if (FAILED(r))
        {
            return r;
        }

        use(bytes, size);
        buffer->Unlock();
        return S_OK;
    }
};

class MfEncoder final : public Encoder
{
public:
    static bool offered()
    {
        ComPtr<IMFTransform> t;
        return Mf::ready() &&
               SUCCEEDED(CoCreateInstance(CLSID_CMSH264EncoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&t)));
    }

    Codec codec() const override { return Codec::H264; }

    void configure(const EncodeSettings& s) override
    {
        const bool changed = s.bitrate != m_settings.bitrate;
        m_settings = s;

        if (m_transform && changed)
        {
            Mf::set(m_transform.Get(), CODECAPI_AVEncCommonMeanBitRate, ULONG(s.bitrate));
        }
    }

    std::optional<Packet> encode(const Frame& f, bool key, std::string* err) override
    {
        const int w = f.image->width() & ~1, h = f.image->height() & ~1;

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
        const auto in = Mf::sample(size, m_time,
                                   [&](BYTE* b)
                                   {
                                       Pixels::toNv12(*f.image, b, b + std::size_t(w) * std::size_t(h), w);
                                   });
        m_time += 166'667;

        Packet p
        {
            Codec::H264,
            false,
            w,
            h,
            {}
        };

        HRESULT r = in ? m_transform->ProcessInput(0, in.Get(), 0) : E_OUTOFMEMORY;

        while (SUCCEEDED(r))
        {
            r = Mf::output(m_transform.Get(),
                           [&](const BYTE* b, DWORD n)
                           {
                               p.data.append(reinterpret_cast<const char*>(b), n);
                           });
        }

        if (r != MF_E_TRANSFORM_NEED_MORE_INPUT)
        {
            m_transform.Reset();
            *err = "Media Foundation could not encode";
            return std::nullopt;
        }

        bool sets = false;

        for (const std::string_view u : AnnexB::units(p.data))
        {
            p.key = p.key || AnnexB::type(u) == 5;
            sets = sets || AnnexB::type(u) == 7;
        }

        if (p.key && !sets)
        {
            p.data.insert(0, m_header);
        }

        return p;
    }

private:
    bool begin(int w, int h)
    {
        m_transform.Reset();

        if (!Mf::ready() || FAILED(CoCreateInstance(CLSID_CMSH264EncoderMFT, nullptr, CLSCTX_INPROC_SERVER,
                                                    IID_PPV_ARGS(&m_transform))))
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
        const auto out = Mf::type(MFVideoFormat_H264, w, h, 60), in = Mf::type(MFVideoFormat_NV12, w, h, 60);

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

    // The parameter sets, for key frames that come without them.
    void readHeader()
    {
        m_header.clear();
        ComPtr<IMFMediaType> t;
        UINT32 size = 0;

        if (FAILED(m_transform->GetOutputCurrentType(0, &t)) ||
            FAILED(t->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER, &size)) || size == 0)
        {
            return;
        }

        m_header.resize(size);

        if (FAILED(t->GetBlob(MF_MT_MPEG_SEQUENCE_HEADER, reinterpret_cast<UINT8*>(m_header.data()), size, nullptr)))
        {
            m_header.clear();
        }
    }

    ComPtr<IMFTransform> m_transform;
    EncodeSettings m_settings;
    int m_width = 0, m_height = 0;
    LONGLONG m_time = 0;
    std::string m_header;
};

class MfDecoder final : public Decoder
{
public:
    static bool offered()
    {
        ComPtr<IMFTransform> t;
        return Mf::ready() &&
               SUCCEEDED(CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&t)));
    }

    ImagePtr decode(const Packet& p, std::string* err) override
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

        const HRESULT r = feed(p.data, &picture);
        if (FAILED(r))
        {
            m_transform.Reset();
            char code[16];
            std::snprintf(code, sizeof code, "0x%08lX", static_cast<unsigned long>(r));
            *err = "a picture that cannot be decoded (Media Foundation error " + std::string(code) + ")";
            return nullptr;
        }

        m_time += 166'667;
        return picture ? picture : refuse("a damaged picture");
    }

private:
    // Gives the decoder some of the stream and takes the pictures that come out.
    HRESULT feed(std::string_view stream, ImagePtr* picture)
    {
        const auto in = Mf::sample(DWORD(stream.size()), m_time,
                                   [&](BYTE* b)
                                   {
                                       std::memcpy(b, stream.data(), stream.size());
                                   });

        if (!in)
        {
            return E_OUTOFMEMORY;
        }

        if (const HRESULT r = m_transform->ProcessInput(0, in.Get(), 0); FAILED(r))
        {
            return r;
        }

        for (int late = 0;;)
        {
            const HRESULT r = Mf::output(m_transform.Get(),
                                         [&](const BYTE* b, DWORD n)
                                         {
                                             if (auto x = read(b, n))
                                             {
                                                 *picture = std::move(x);
                                             }
                                         });

            if (r == MF_E_TRANSFORM_NEED_MORE_INPUT)
            {
                if (*picture || late++ == kLateMs)
                {
                    return S_OK;
                }

                Sleep(1); // its threads may not be done, and then it asks for more all the same
                continue;
            }

            if (FAILED(r) && (r != MF_E_TRANSFORM_STREAM_CHANGE || !chooseOutput()))
            {
                return r;
            }
        }
    }

    bool begin(int w, int h)
    {
        m_transform.Reset();

        if (!Mf::ready() || FAILED(CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER,
                                                    IID_PPV_ARGS(&m_transform))))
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

    // NV12, and how its rows lie: the decoder's height is a multiple of 16, the picture's need not be.
    bool chooseOutput()
    {
        ComPtr<IMFMediaType> t;
        for (DWORD i = 0; SUCCEEDED(m_transform->GetOutputAvailableType(0, i, t.ReleaseAndGetAddressOf())); ++i)
        {
            GUID subtype{};
            if (FAILED(t->GetGUID(MF_MT_SUBTYPE, &subtype)) || subtype != MFVideoFormat_NV12)
            {
                continue;
            }

            UINT32 w = 0, h = 0;

            if (FAILED(MFGetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, &w, &h)) ||
                FAILED(m_transform->SetOutputType(0, t.Get(), 0)))
            {
                return false;
            }

            m_stride = int(MFGetAttributeUINT32(t.Get(), MF_MT_DEFAULT_STRIDE, w));
            m_rows = int(h);
            return m_stride >= m_width && m_rows >= m_height;
        }

        return false;
    }

    ImagePtr read(const BYTE* b, DWORD n) const
    {
        const std::size_t luma = std::size_t(m_stride) * std::size_t(m_rows);

        if (n < luma * 3 / 2)
        {
            return nullptr;
        }

        return Pixels::fromNv12(b, b + luma, m_stride, m_width, m_height);
    }

    static constexpr int kLateMs = 200;
    ComPtr<IMFTransform> m_transform;
    int m_width = 0, m_height = 0, m_stride = 0, m_rows = 0;
    LONGLONG m_time = 0;
};

} // namespace

std::unique_ptr<Encoder> Codecs::platformEncoder()
{
    if (!MfEncoder::offered())
    {
        return nullptr;
    }

    return std::make_unique<MfEncoder>();
}

std::unique_ptr<Decoder> Codecs::platformDecoder()
{
    if (!MfDecoder::offered())
    {
        return nullptr;
    }

    return std::make_unique<MfDecoder>();
}

} // namespace updraft::desk
