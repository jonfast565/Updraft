// +--------------------------------------------------------------------------------------------------+
// | File:        SoundKind.h                                                                         |
// | Description: What a stream does: it plays, it listens to a microphone, or it takes what this     |
// |              computer plays.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::sound
{

// What a stream does: it plays, it listens to a microphone, or it takes what this computer plays.
enum class SoundKind
{
    Play,
    Listen,
    Tap
};

} // namespace updraft::sound
