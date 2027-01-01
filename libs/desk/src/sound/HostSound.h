// +--------------------------------------------------------------------------------------------------+
// | File:        HostSound.h                                                                         |
// | Description: The machine's side of a session's sound.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "DeviceJobs.h"
#include "OnTime.h"
#include "SoundHost.h"
#include "updraft/desk/SoundStep.h"
#include "updraft/sound/EchoFilter.h"
#include "updraft/sound/SoundDevices.h"
#include "updraft/sound/SoundPlayer.h"
#include "updraft/sound/SoundSender.h"
#include "updraft/sound/SoundStream.h"

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace updraft::desk
{

// The machine's side of a session's sound. Nothing is on until the viewer asks for it, each line has to be allowed by
// the machine's owner, and its microphone by the person there as well, every time.
class HostSound
{
public:
    struct Options
    {
        std::string whyNot = "sound-off";                              // its sound and the viewer's voice; "" = allowed
        std::string whyNotMicrophone = "mic-off";                      // "" = the person there is asked
        std::function<std::shared_ptr<sound::SoundDevices>()> devices; // empty: this computer's
    };

    HostSound(SoundHost& host, Options options);
    ~HostSound();
    HostSound(const HostSound&) = delete;
    HostSound& operator=(const HostSound&) = delete;

    void begin(); // the viewer is there: tells it what there is

    void wish(const Messages::SoundWish& m);
    void play(const Messages::Sound& m);
    void answerMicrophone(bool yes); // the person there
    void endMicrophone();            // likewise, while it is on
    void stop();                     // for good

    bool any() const { return m_on > 0; } // a line is on

    int seconds(SoundLine line) const;

private:
    static constexpr int kMostDenials = 3; // then it isn't asked again in this session

    struct Line
    {
        SoundStep step = SoundStep::Off;
        std::string device;
        bool granted = false; // by the person there, where they are asked
        bool coming = false;  // match() is on its way
        unsigned turn = 0;    // counts wishes: a device that took long to open may not be wanted any more
        OnTime time;
    };

    // A device that hears, and what makes packets of it.
    struct Source
    {
        std::unique_ptr<sound::EchoFilter> echo;
        std::unique_ptr<sound::SoundSender> sender;
        std::unique_ptr<sound::SoundStream> stream; // goes first
    };

    Line& at(SoundLine line) { return m_lines[std::size_t(line)]; }

    const std::string& whyNot(SoundLine line) const;
    // `turn`: only if nothing else was wanted since. false: something was.
    bool set(SoundLine line, SoundStep step, const std::string& why = {}, std::optional<unsigned> turn = {});
    void turnOff(SoundLine line, const std::string& why);
    void grant(SoundLine line);     // its device may be opened
    void matchSoon(SoundLine line); // however often it is wanted and not, there is one job for each line

    // The jobs' thread.
    sound::SoundDevices& devices();
    void tellOffer();
    void match(SoundLine line);
    void close(SoundLine line);
    std::string openSource(SoundLine line, const std::string& device);
    std::string openVoice(const std::string& device);
    void heardVoice(const std::int16_t* samples, std::size_t frames); // the loudspeaker's thread

    SoundHost& m_host;
    Options m_opt;
    std::shared_ptr<sound::SoundDevices> m_devices; // the jobs' thread, as the next two
    std::unique_ptr<sound::SoundStream> m_speaker;
    std::array<Source, 2> m_sources; // Machine, Room

    std::mutex m_echoLock; // the filters while the loudspeaker's thread feeds them

    std::mutex m_tell;         // changes are told in the order they come
    mutable std::mutex m_lock; // the rest
    std::array<Line, kSoundLines> m_lines;
    std::shared_ptr<sound::SoundPlayer> m_voice;
    int m_denials = 0;
    bool m_over = false;
    std::atomic<int> m_on{ 0 };
    DeviceJobs m_jobs;
};

} // namespace updraft::desk
