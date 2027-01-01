// +--------------------------------------------------------------------------------------------------+
// | File:        Kind.h                                                                              |
// | Description: The number that says on the wire which screen sharing message follows.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cmath>
#include <cstdint>

namespace updraft::desk
{

enum Kind : std::uint8_t
{
    kReady = 1,
    kInput,
    kAck,
    kNeedKey,
    kSelect,
    kPing,
    kPlayMacro,
    kStopMacro,
    kWelcome,
    kVideo,
    kPong,
    kNotice,
    kMacroState,
    kBye,
    kMoves,
    kPace,
    kPointerLook,
    kPointerAt,
    kHold,
    kHeld,
    kControl,
    kControlled,
    kSoundWish,
    kSoundOffer,
    kSoundState,
    kSound
};

} // namespace updraft::desk
