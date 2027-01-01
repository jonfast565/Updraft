#include "MiniDevices.h"

#include "MiniStream.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"

#include <string_view>

namespace updraft::sound
{

MiniDevices::~MiniDevices()
{
    if (m_there)
    {
        ma_context_uninit(&m_context);
    }
}

// Not before somebody wants sound: a program that never does leaves the sound server alone.
ma_context* MiniDevices::context()
{
    const std::lock_guard lock(m_lock);

    if (!std::exchange(m_tried, true))
    {
        ma_context_config config = ma_context_config_init();
        config.pulse.pApplicationName = "Updraft";

        m_there = ma_context_init(nullptr, 0, &config, &m_context) == MA_SUCCESS;
    }

    return m_there ? &m_context : nullptr;
}

// The system's name for a device can have the names of people and streets in it, so others get a number made of it.
std::vector<std::pair<ma_device_id, SoundDevice>> MiniDevices::all(SoundKind kind)
{
    ma_device_info* plays = nullptr;
    ma_device_info* hears = nullptr;
    ma_uint32 playing = 0;
    ma_uint32 hearing = 0;
    std::vector<std::pair<ma_device_id, SoundDevice>> found;
    ma_context* there = context();
    const std::lock_guard lock(m_lock);

    if (!there || ma_context_get_devices(there, &plays, &playing, &hears, &hearing) != MA_SUCCESS)
    {
        return found;
    }

    const bool listens = kind == SoundKind::Listen;
    const ma_device_info* infos = listens ? hears : plays;
    for (ma_uint32 i = 0; i < (listens ? hearing : playing); ++i)
    {
        base::Sha256 number;

        number.add(std::string_view(reinterpret_cast<const char*>(&infos[i].id), sizeof infos[i].id));
        found.emplace_back(infos[i].id, SoundDevice
        {
            base::Crypto::toHex(number.finish()).substr(0, 16),
            infos[i].name,
            infos[i].isDefault != 0
        });
    }

    return found;
}

std::vector<SoundDevice> MiniDevices::list(SoundKind kind)
{
    std::vector<SoundDevice> out;

    for (auto& [id, device] : all(kind))
    {
        out.push_back(std::move(device));
    }

    return out;
}

std::string MiniDevices::problem(SoundKind kind)
{
    if (!context())
    {
        return "sound-unsupported";
    }

    return all(kind).empty() ? "no-device" : "";
}

std::optional<ma_device_id> MiniDevices::find(SoundKind kind, const std::string& device)
{
    if (device.empty())
    {
        return std::nullopt;
    }

    for (const auto& [id, one] : all(kind))
    {
        if (one.id == device)
        {
            return id;
        }
    }

    return std::nullopt;
}

std::unique_ptr<SoundStream> MiniDevices::take(SoundKind kind, const std::string& device, int channels, Take to,
                                               std::string* why)
{
    *why = problem(kind);

    if (!why->empty())
    {
        return nullptr;
    }

    if (kind == SoundKind::Tap)
    {
        return tap(device, channels, std::move(to), why);
    }

    const auto id = find(kind, device);
    auto stream = std::make_unique<MiniStream>(
        MiniStream::Wants
        {
            ma_device_type_capture,
            id ? &*id : nullptr,
            channels,
            std::move(to),
            {},
            {}
        });

    *why = stream->start(context());

    return why->empty() ? std::move(stream) : nullptr;
}

std::unique_ptr<SoundStream> MiniDevices::play(const std::string& device, int channels, Fill from, std::string* why)
{
    *why = problem(SoundKind::Play);

    if (!why->empty())
    {
        return nullptr;
    }

    const auto id = find(SoundKind::Play, device);
    auto stream = std::make_unique<MiniStream>(
        MiniStream::Wants
        {
            ma_device_type_playback,
            id ? &*id : nullptr,
            channels,
            {},
            std::move(from),
            {}
        });

    *why = stream->start(context());

    return why->empty() ? std::move(stream) : nullptr;
}

} // namespace updraft::sound
