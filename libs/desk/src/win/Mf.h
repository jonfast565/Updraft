// +--------------------------------------------------------------------------------------------------+
// | File:        Mf.h                                                                                |
// | Description: Windows: what the H.264 encoder and decoder share of Media Foundation.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Com.h"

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

class Mf
{
public:
    static bool ready()
    {
        static const bool ok = Com::ready() && SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));

        return ok;
    }

    static ComPtr<IMFMediaType> type(const GUID& subtype, int w, int h, int fps);

    static void set(IMFTransform* t, const GUID& property, ULONG value, bool flag = false);

    // A sample with `size` bytes of its own; fill(bytes) writes them.
    template <class F>
    static ComPtr<IMFSample> sample(DWORD size, LONGLONG time, F fill)
    {
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFSample> com;
        BYTE* bytes = nullptr;

        if (FAILED(MFCreateMemoryBuffer(size, &buffer)) || FAILED(MFCreateSample(&com)) ||
            FAILED(buffer->Lock(&bytes, nullptr, nullptr)))
        {
            return nullptr;
        }

        fill(bytes);
        buffer->Unlock();
        buffer->SetCurrentLength(size);
        com->AddBuffer(buffer.Get());
        com->SetSampleTime(time);
        com->SetSampleDuration(166'667);
        return com;
    }

    // One output of the transform; `use` sees its bytes.
    template <class F>
    static HRESULT output(IMFTransform* t, F use)
    {
        MFT_OUTPUT_STREAM_INFO info{};
        HRESULT outputStreamInfo = t->GetOutputStreamInfo(0, &info);

        if (FAILED(outputStreamInfo))
        {
            return outputStreamInfo;
        }

        MFT_OUTPUT_DATA_BUFFER out{};
        ComPtr<IMFSample> mine;

        if (!(info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES))
        {
            const auto fill = [](BYTE*) {};

            mine = sample(info.cbSize, 0, fill);

            ComPtr<IMFMediaBuffer> empty; // the decoder fails on a buffer that is said to hold something
            if (!mine || FAILED(mine->GetBufferByIndex(0, &empty)) || FAILED(empty->SetCurrentLength(0)))
            {
                return E_OUTOFMEMORY;
            }
        }

        out.pSample = mine.Get();

        DWORD status = 0;

        outputStreamInfo = t->ProcessOutput(0, 1, &out, &status);

        if (out.pEvents)
        {
            out.pEvents->Release();
        }

        ComPtr<IMFSample> theirs;
        if (!mine)
        {
            theirs.Attach(out.pSample);
        }

        if (FAILED(outputStreamInfo))
        {
            return outputStreamInfo;
        }

        ComPtr<IMFMediaBuffer> buffer;
        BYTE* bytes = nullptr;
        DWORD size = 0;

        outputStreamInfo = out.pSample->ConvertToContiguousBuffer(&buffer);

        if (SUCCEEDED(outputStreamInfo))
        {
            outputStreamInfo = buffer->Lock(&bytes, nullptr, &size);
        }

        if (FAILED(outputStreamInfo))
        {
            return outputStreamInfo;
        }

        use(bytes, size);
        buffer->Unlock();
        return S_OK;
    }
};

} // namespace updraft::desk
