// +--------------------------------------------------------------------------------------------------+
// | File:        DeviceNames.h                                                                       |
// | Description: Devices as they are told to the other side: not too many, and no name too long.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sound/SoundDevice.h"

#include <algorithm>
#include <string>
#include <vector>

namespace updraft::desk
{

// Devices as they are told to the other side: not too many, and no name too long.
class DeviceNames
{
public:
    static constexpr std::size_t kMost = 16;
    static constexpr std::size_t kLongest = 120; // bytes of a name
    static constexpr std::size_t kId = 40;

    static std::vector<sound::SoundDevice> cut(std::vector<sound::SoundDevice> devices)
    {
        if (devices.size() > kMost)
        {
            devices.resize(kMost);
        }

        for (auto& d : devices)
        {
            std::size_t end = std::min(d.name.size(), kLongest);

            while (end < d.name.size() && end > 0 && (d.name[end] & 0xC0) == 0x80)
            {
                --end; // never in the middle of a letter
            }

            d.name.resize(end);
        }

        return devices;
    }
};

} // namespace updraft::desk
