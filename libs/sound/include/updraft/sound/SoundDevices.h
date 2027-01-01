// +--------------------------------------------------------------------------------------------------+
// | File:        SoundDevices.h                                                                      |
// | Description: The sound devices of a computer: one class for each way a system has, and a made-up |
// |              one for tests.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sound/Export.h"
#include "updraft/sound/SoundDevice.h"
#include "updraft/sound/SoundKind.h"
#include "updraft/sound/SoundStream.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::sound
{

// The sound devices of a computer: one class for each way a system has, and a made-up one for tests. The functions it
// is given are called on the device's own thread, which must not wait for anything.
class UPDRAFT_SOUND_EXPORT SoundDevices
{
public:
    // `frames` samples of each channel, one channel after the other for each sample.
    using Take = std::function<void(const std::int16_t* samples, std::size_t frames)>;
    using Fill = std::function<void(std::int16_t* samples, std::size_t frames)>;

    SoundDevices() = default;
    virtual ~SoundDevices() = default;
    SoundDevices(const SoundDevices&) = delete;
    SoundDevices& operator=(const SoundDevices&) = delete;

    // Why there is none of it: "sound-unsupported", "no-device", "mic-permission"; "" = it can be tried.
    // take() also says "mic-asked": the system is asking a person just now, and it can be tried again after that.
    virtual std::string problem(SoundKind kind) = 0;
    virtual std::vector<SoundDevice> list(SoundKind kind) = 0; // of a Tap: what plays

    // `device`: "" = the system's own choice. Null = it can't be opened, and `why` is a word as of problem().
    virtual std::unique_ptr<SoundStream> take(SoundKind kind, const std::string& device, int channels, Take to,
                                              std::string* why) = 0;
    virtual std::unique_ptr<SoundStream> play(const std::string& device, int channels, Fill from, std::string* why) = 0;

    // What a Tap hears has this program's own sound in it, which then has to be taken out (EchoFilter).
    virtual bool tapHearsUs() const { return false; }

    static std::unique_ptr<SoundDevices> here();
};

} // namespace updraft::sound
