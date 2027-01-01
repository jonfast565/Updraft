// +--------------------------------------------------------------------------------------------------+
// | File:        SoundStep.h                                                                         |
// | Description: How far a line of sound is.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>

namespace updraft::desk
{

// How far a line of sound is.
enum class SoundStep : std::uint8_t
{
    Off,
    Asking, // the person there is asked, or a device is opened
    On
};

} // namespace updraft::desk
