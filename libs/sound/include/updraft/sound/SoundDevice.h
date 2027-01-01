// +--------------------------------------------------------------------------------------------------+
// | File:        SoundDevice.h                                                                       |
// | Description: A loudspeaker or a microphone of this computer.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::sound
{

// A loudspeaker or a microphone of this computer.
struct SoundDevice
{
    std::string id; // only this computer understands it
    std::string name;
    bool primary = false;
    bool operator==(const SoundDevice&) const = default;
};

} // namespace updraft::sound
