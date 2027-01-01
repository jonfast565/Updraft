#include "updraft/sound/SoundLevel.h"

#include <algorithm>
#include <cstdlib>

namespace updraft::sound
{

void SoundLevel::heard(const std::int16_t* samples, std::size_t count)
{
    constexpr double kFalls = 0.85; // for each packet
    int most = 0;

    for (std::size_t i = 0; i < count; ++i)
    {
        most = std::max(most, std::abs(int(samples[i])));
    }

    m_level = std::max(double(most) / 32768, m_level * kFalls);
}

} // namespace updraft::sound
