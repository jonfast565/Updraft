#include "NoSound.h"

#include "updraft/sound/SoundDevices.h"

namespace updraft::sound
{

std::unique_ptr<SoundDevices> SoundDevices::here()
{
    return std::make_unique<NoSound>();
}

} // namespace updraft::sound
