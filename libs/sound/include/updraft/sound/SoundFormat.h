// +--------------------------------------------------------------------------------------------------+
// | File:        SoundFormat.h                                                                       |
// | Description: Every sound here is 16-bit numbers at 48 kHz; what a device wants otherwise is      |
// |              converted at the device.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstddef>

namespace updraft::sound
{

// Every sound here is 16-bit numbers at 48 kHz; what a device wants otherwise is converted at the device.
struct SoundFormat
{
    static constexpr int kRate = 48000;
    static constexpr std::size_t kFrame = 960; // samples of each channel in one packet: 20 ms
};

} // namespace updraft::sound
