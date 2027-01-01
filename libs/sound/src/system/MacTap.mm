#include "MacTap.h"

#import "MacTapOutput.h"
#include "MacTapStream.h"
#include "updraft/sound/SoundFormat.h"

namespace updraft::sound
{

std::unique_ptr<SoundStream> MacTap::open(int channels, SoundDevices::Take to, std::string* why)
{
    if (@available(macOS 13.0, *))
    {
        auto stream = std::make_unique<MacTapStream>();

        *why = stream->start(channels, std::move(to));

        return why->empty() ? std::move(stream) : nullptr;
    }

    *why = "sound-unsupported";

    return nullptr;
}

} // namespace updraft::sound
