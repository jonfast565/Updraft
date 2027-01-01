// +--------------------------------------------------------------------------------------------------+
// | File:        SoundLine.h                                                                         |
// | Description: The three ways sound can go in a session.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>

namespace updraft::desk
{

// The three ways sound can go in a session. Each is turned on by itself, by the viewer.
enum class SoundLine : std::uint8_t
{
    Machine, // what the machine plays, to the viewer
    Room,    // what its microphone hears, to the viewer
    Voice    // the viewer's microphone, to the machine's loudspeaker
};

constexpr int kSoundLines = 3;

} // namespace updraft::desk
