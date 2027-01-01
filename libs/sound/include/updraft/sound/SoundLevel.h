// +--------------------------------------------------------------------------------------------------+
// | File:        SoundLevel.h                                                                        |
// | Description: How loud it is at the moment, for a bar on the screen: up at once, down slowly.     |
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

// How loud it is at the moment, for a bar on the screen: up at once, down slowly.
class UPDRAFT_SOUND_EXPORT SoundLevel
{
public:
    void heard(const std::int16_t* samples, std::size_t count);

    void quiet() { m_level = 0; }

    double now() const { return m_level; } // 0 to 1

private:
    std::atomic<double> m_level{ 0 };
};

} // namespace updraft::sound
