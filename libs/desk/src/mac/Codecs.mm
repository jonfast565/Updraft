#include "updraft/desk/Codecs.h"

#include "VtDecoder.h"
#include "VtEncoder.h"
#include "updraft/desk/Decoder.h"
#include "updraft/desk/Encoder.h"

#include <Foundation/Foundation.h>
#include <VideoToolbox/VideoToolbox.h>

namespace updraft::desk
{

std::unique_ptr<Encoder> Codecs::platformEncoder()
{
    return std::make_unique<VtEncoder>();
}

std::unique_ptr<Decoder> Codecs::platformDecoder()
{
    return std::make_unique<VtDecoder>();
}

} // namespace updraft::desk
