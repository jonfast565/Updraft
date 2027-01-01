// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsSound.h                                                                      |
// | Description: Windows: WASAPI's loopback.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MiniDevices.h"

#include <windows.h>

namespace updraft::sound
{

// Windows: WASAPI's loopback. Newer ones leave out a program of our choice, and that is this one; where that fails, or
// a loudspeaker was chosen, what we play ourselves is in it.
class WindowsSound final : public MiniDevices
{
public:
    bool tapHearsUs() const override { return true; } // the filter does nothing when it isn't there

protected:
    std::unique_ptr<SoundStream> tap(const std::string& device, int channels, Take to, std::string* why) override;
};

} // namespace updraft::sound
