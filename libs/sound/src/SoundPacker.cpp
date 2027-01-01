#include "updraft/sound/SoundPacker.h"

#include "updraft/sound/SoundFormat.h"

#include <array>
#include <opus.h>

namespace updraft::sound
{

void SoundPacker::Gone::operator()(OpusEncoder* e) const
{
    opus_encoder_destroy(e);
}

SoundPacker::SoundPacker(const Options& options)
    : m_opt(options)
{
    int error = OPUS_OK;

    m_opus.reset(opus_encoder_create(SoundFormat::kRate, options.channels,
                                     options.speech ? OPUS_APPLICATION_VOIP : OPUS_APPLICATION_AUDIO, &error));

    if (error != OPUS_OK)
    {
        m_opus.reset();
        return;
    }

    opus_encoder_ctl(m_opus.get(), OPUS_SET_BITRATE(options.bitrate));
    opus_encoder_ctl(m_opus.get(), OPUS_SET_DTX(1)); // next to nothing while it is silent
}

SoundPacker::~SoundPacker() = default;

void SoundPacker::add(const std::int16_t* samples, std::size_t frames,
                      const std::function<void(std::int16_t* frame)>& each,
                      const std::function<void(std::string packet)>& out)
{
    const std::size_t whole = SoundFormat::kFrame * std::size_t(m_opt.channels);
    std::array<unsigned char, kLargest> packed;
    std::size_t at = 0;

    m_rest.insert(m_rest.end(), samples, samples + frames * std::size_t(m_opt.channels));

    for (; m_opus && m_rest.size() - at >= whole; at += whole)
    {
        if (each)
        {
            each(m_rest.data() + at);
        }

        const int size = opus_encode(m_opus.get(), m_rest.data() + at, int(SoundFormat::kFrame), packed.data(),
                                     opus_int32(packed.size()));
        if (size > 0)
        {
            out(std::string(reinterpret_cast<const char*>(packed.data()), std::size_t(size)));
        }
    }

    m_rest.erase(m_rest.begin(), m_rest.begin() + std::ptrdiff_t(at));
}

} // namespace updraft::sound
