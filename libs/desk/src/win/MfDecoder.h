// +--------------------------------------------------------------------------------------------------+
// | File:        MfDecoder.h                                                                         |
// | Description: Windows: decodes H.264 with Media Foundation.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Mf.h"
#include "updraft/desk/Decoder.h"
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
#include <string_view>

namespace updraft::desk
{

class MfDecoder final : public Decoder
{
public:
    static bool offered()
    {
        ComPtr<IMFTransform> com;

        return Mf::ready() &&
               SUCCEEDED(CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&com)));
    }

    ImagePtr decode(const Packet& p, std::string* err) override;

private:
    // Gives the decoder some of the stream and takes the pictures that come out.
    HRESULT feed(std::string_view stream, ImagePtr* picture);

    bool begin(int w, int h);

    // NV12, and how its rows lie: the decoder's height is a multiple of 16, the picture's need not be.
    bool chooseOutput();

    ImagePtr read(const BYTE* b, DWORD n) const;

    static constexpr int kLateMs = 200;
    ComPtr<IMFTransform> m_transform;
    int m_width = 0;
    int m_height = 0;
    int m_stride = 0;
    int m_rows = 0;
    LONGLONG m_time = 0;
};

} // namespace updraft::desk
