// +--------------------------------------------------------------------------------------------------+
// | File:        MacTap.h                                                                            |
// | Description: What a Mac plays, without what this program plays: ScreenCaptureKit, which needs    |
// |              the permission the screen needs.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sound/SoundDevices.h"

#include <memory>
#include <string>

namespace updraft::sound
{

// What a Mac plays, without what this program plays: ScreenCaptureKit, which needs the permission the screen needs.
class MacTap
{
public:
    static std::unique_ptr<SoundStream> open(int channels, SoundDevices::Take to, std::string* why);
};

} // namespace updraft::sound
