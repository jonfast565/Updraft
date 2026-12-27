#include "updraft/desk/Codecs.h"

#include "MfDecoder.h"
#include "MfEncoder.h"
#include "updraft/desk/Decoder.h"
#include "updraft/desk/Encoder.h"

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
