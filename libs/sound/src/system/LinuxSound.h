// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxSound.h                                                                        |
// | Description: Linux: PulseAudio, and PipeWire which answers in its place, have a monitor for each |
// |              loudspeaker.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MiniDevices.h"

#include <cstring>

namespace updraft::sound
{

// Linux: PulseAudio, and PipeWire which answers in its place, have a monitor for each loudspeaker.
class LinuxSound final : public MiniDevices
{
public:
    bool tapHearsUs() const override { return true; }

protected:
    std::unique_ptr<SoundStream> tap(const std::string& device, int channels, Take to, std::string* why) override;
};

} // namespace updraft::sound
