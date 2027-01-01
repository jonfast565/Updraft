#include "updraft/sound/SoundGain.h"

#include <algorithm>

namespace updraft::sound
{

void SoundGain::setVolume(double volume)
{
    m_volume = volume >= 0 ? std::min(volume, kMost) : 0; // also what is no number
}

void SoundGain::apply(std::int16_t* samples, std::size_t count) const
{
    if (m_muted)
    {
        std::fill_n(samples, count, std::int16_t(0));
        return;
    }

    const double by = m_volume;

    if (by == 1)
    {
        return;
    }

    const auto louder = [by](std::int16_t s)
    {
        return std::int16_t(std::clamp(s * by, -32768.0, 32767.0));
    };

    std::transform(samples, samples + count, samples, louder);
}

} // namespace updraft::sound
