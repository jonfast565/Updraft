#include "MiniStream.h"

#include "updraft/sound/SoundFormat.h"

namespace updraft::sound
{

MiniStream::~MiniStream()
{
    if (m_open)
    {
        ma_device_uninit(&m_device); // waits for the callback
    }
}

std::string MiniStream::start(ma_context* context)
{
    ma_device_config config = ma_device_config_init(m_wants.type);
    config.sampleRate = ma_uint32(SoundFormat::kRate);
    config.periodSizeInMilliseconds = 10;
    config.playback.pDeviceID = m_wants.type == ma_device_type_playback ? m_wants.device : nullptr;
    config.playback.format = ma_format_s16;
    config.playback.channels = ma_uint32(m_wants.channels);
    config.capture.pDeviceID = m_wants.type == ma_device_type_playback ? nullptr : m_wants.device;
    config.capture.format = ma_format_s16;
    config.capture.channels = ma_uint32(m_wants.channels);
    config.dataCallback = &MiniStream::data;
    config.pUserData = this;
    config.pulse.pStreamNamePlayback = "Screen sharing";
    config.pulse.pStreamNameCapture = "Screen sharing";

    if (m_wants.more)
    {
        m_wants.more(config);
    }

    const ma_result opened = ma_device_init(context, &config, &m_device);
    if (opened != MA_SUCCESS)
    {
        return opened == MA_ACCESS_DENIED ? "mic-permission" : "no-device";
    }

    m_open = true;
    return ma_device_start(&m_device) == MA_SUCCESS ? "" : "no-device";
}

void MiniStream::data(ma_device* device, void* out, const void* in, ma_uint32 frames)
{
    const auto* self = static_cast<const MiniStream*>(device->pUserData);

    if (out && self->m_wants.fill)
    {
        self->m_wants.fill(static_cast<std::int16_t*>(out), frames);
    }

    if (in && self->m_wants.take)
    {
        self->m_wants.take(static_cast<const std::int16_t*>(in), frames);
    }
}

} // namespace updraft::sound
