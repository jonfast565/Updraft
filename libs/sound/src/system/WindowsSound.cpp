#include "WindowsSound.h"

#include "MiniDevices.h"
#include "MiniStream.h"

#include <windows.h>

namespace updraft::sound
{

std::unique_ptr<SoundStream> WindowsSound::tap(const std::string& device, int channels, Take to, std::string* why)
{
    const auto speaker = find(SoundKind::Play, device);
    for (const bool withoutUs : { true, false })
    {
        if (withoutUs && speaker)
        {
            continue;
        }

        const auto more = [withoutUs](ma_device_config& config)
        {
            config.wasapi.loopbackProcessID = withoutUs ? GetCurrentProcessId() : 0;
            config.wasapi.loopbackProcessExclude = withoutUs ? MA_TRUE : MA_FALSE;
        };

        auto stream = std::make_unique<MiniStream>(
            MiniStream::Wants
            {
                ma_device_type_loopback,
                speaker ? &*speaker : nullptr,
                channels,
                to,
                {},
                more
            });
        *why = stream->start(context());
        if (why->empty())
        {
            return stream;
        }
    }

    return nullptr;
}

std::unique_ptr<SoundDevices> SoundDevices::here()
{
    return std::make_unique<WindowsSound>();
}

} // namespace updraft::sound
