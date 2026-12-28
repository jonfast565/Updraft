#include "Mf.h"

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

ComPtr<IMFMediaType> Mf::type(const GUID& subtype, int w, int h, int fps)
{
    ComPtr<IMFMediaType> com;

    if (FAILED(MFCreateMediaType(&com)))
    {
        return nullptr;
    }

    com->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    com->SetGUID(MF_MT_SUBTYPE, subtype);
    com->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    com->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
    com->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
    com->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
    com->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
    MFSetAttributeSize(com.Get(), MF_MT_FRAME_SIZE, UINT32(w), UINT32(h));
    MFSetAttributeRatio(com.Get(), MF_MT_FRAME_RATE, UINT32(fps), 1);
    MFSetAttributeRatio(com.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    return com;
}

void Mf::set(IMFTransform* t, const GUID& property, ULONG value, bool flag)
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

} // namespace updraft::desk
