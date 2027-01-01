// +--------------------------------------------------------------------------------------------------+
// | File:        NoSound.h                                                                           |
// | Description: Haiku: miniaudio doesn't know its media kit.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sound/SoundDevices.h"

namespace updraft::sound
{

// Haiku: miniaudio doesn't know its media kit.
class NoSound final : public SoundDevices
{
public:
    std::string problem(SoundKind) override { return "sound-unsupported"; }

    std::vector<SoundDevice> list(SoundKind) override { return {}; }

    std::unique_ptr<SoundStream> take(SoundKind, const std::string&, int, Take, std::string* why) override
    {
        *why = "sound-unsupported";

        return nullptr;
    }

    std::unique_ptr<SoundStream> play(const std::string&, int, Fill, std::string* why) override
    {
        *why = "sound-unsupported";

        return nullptr;
    }
};

} // namespace updraft::sound
