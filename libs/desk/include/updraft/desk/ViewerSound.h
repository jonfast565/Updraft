// +--------------------------------------------------------------------------------------------------+
// | File:        ViewerSound.h                                                                       |
// | Description: The console's side of a session's sound: what it asks the machine for, how loud it  |
// |              is here, and which of this computer's devices are used.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"
#include "updraft/desk/SoundLine.h"
#include "updraft/desk/SoundStep.h"
#include "updraft/desk/Wire.h"
#include "updraft/sound/SoundDevice.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::sound
{

class SoundDevices;

}

namespace updraft::desk
{

// The console's side of a session's sound: what it asks the machine for, how loud it is here, and which of this
// computer's devices are used. Nothing of this computer is heard by anybody before its line is turned on.
class UPDRAFT_DESK_EXPORT ViewerSound
{
public:
    struct Options
    {
        std::function<std::shared_ptr<sound::SoundDevices>()> devices; // empty: this computer's
        std::function<void(const Wire::Any&)> send;
        std::function<bool()> soundFits; // else it is left out: late sound is worse than none
        std::function<void()> changed;   // any of what is asked below; on any thread
    };

    struct State
    {
        SoundStep step = SoundStep::Off;
        std::string why; // it went off, or never came on; what is wrong here begins with "my-"
        bool operator==(const State&) const = default;
    };

    explicit ViewerSound(Options options);
    ~ViewerSound();
    ViewerSound(const ViewerSound&) = delete;
    ViewerSound& operator=(const ViewerSound&) = delete;

    // `device`: the machine's microphone or loudspeaker; "" = its own choice.
    void turn(SoundLine line, bool on, const std::string& device = {});
    void hearOn(const std::string& device);    // this computer's loudspeaker
    void speakInto(const std::string& device); // and its microphone
    void mute(SoundLine line, bool on);        // one's own microphone is let go meanwhile
    void setVolume(SoundLine line, double volume);
    void lookForDevices(); // speakers() and microphones() come with changed()
    void stop();           // for good

    State state(SoundLine line) const;
    double level(SoundLine line) const; // 0 to 1, now
    Messages::SoundOffer offer() const; // what the machine said it can
    std::vector<sound::SoundDevice> speakers() const;
    std::vector<sound::SoundDevice> microphones() const;

    // From the machine.
    void on(const Messages::SoundOffer& m);
    void on(const Messages::SoundState& m);
    void on(const Messages::Sound& m);

private:
    struct Parts;

    std::unique_ptr<Parts> d;
};

} // namespace updraft::desk
