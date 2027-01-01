#include "LinuxSound.h"

#include "MiniDevices.h"
#include "MiniStream.h"

#include <cstring>

namespace updraft::sound
{

std::unique_ptr<SoundStream> LinuxSound::tap(const std::string& device, int channels, Take to, std::string* why)
{
    if (context()->backend != ma_backend_pulseaudio)
    {
        *why = "sound-unsupported"; // ALSA alone has nothing for it

        return nullptr;
    }

    const auto speaker = find(SoundKind::Play, device);
    const std::string name = speaker ? std::string(speaker->pulse) + ".monitor" : "@DEFAULT_MONITOR@";
    ma_device_id monitor{};

    std::strncpy(monitor.pulse, name.c_str(), sizeof monitor.pulse - 1);

    auto stream = std::make_unique<MiniStream>(
        MiniStream::Wants
        {
            ma_device_type_capture,
            &monitor,
            channels,
            std::move(to),
            {},
            {}
        });

    *why = stream->start(context());

    return why->empty() ? std::move(stream) : nullptr;
}

std::unique_ptr<SoundDevices> SoundDevices::here()
{
    return std::make_unique<LinuxSound>();
}

} // namespace updraft::sound
