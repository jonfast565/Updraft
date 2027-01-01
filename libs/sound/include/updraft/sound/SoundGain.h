// +--------------------------------------------------------------------------------------------------+
// | File:        SoundGain.h                                                                         |
// | Description: Volume and mute of one line, set on one thread and used on another.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sound/Export.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace updraft::sound
{

// Volume and mute of one line, set on one thread and used on another.
class UPDRAFT_SOUND_EXPORT SoundGain
{
public:
    static constexpr double kMost = 2; // twice as loud as it came

    void setVolume(double volume);

    double volume() const { return m_volume; }

    void setMuted(bool on) { m_muted = on; }

    bool muted() const { return m_muted; }

    void apply(std::int16_t* samples, std::size_t count) const;

private:
    std::atomic<double> m_volume{ 1 };
    std::atomic<bool> m_muted{ false };
};

} // namespace updraft::sound
