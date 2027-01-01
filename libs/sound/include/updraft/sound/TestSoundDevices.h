// +--------------------------------------------------------------------------------------------------+
// | File:        TestSoundDevices.h                                                                  |
// | Description: Made-up devices: time passes when pump() says so.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sound/Export.h"
#include "updraft/sound/SoundDevices.h"

#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::sound
{

// Made-up devices: time passes when pump() says so. Everything played comes back from a Tap, and, quieter and later,
// from the microphone, as in a room.
class UPDRAFT_SOUND_EXPORT TestSoundDevices final : public SoundDevices
{
public:
    std::string problem(SoundKind kind) override;
    std::vector<SoundDevice> list(SoundKind kind) override;
    std::unique_ptr<SoundStream> take(SoundKind kind, const std::string& device, int channels, Take to,
                                      std::string* why) override;
    std::unique_ptr<SoundStream> play(const std::string& device, int channels, Fill from, std::string* why) override;

    bool tapHearsUs() const override { return true; }

    void setProblem(SoundKind kind, const std::string& why);
    void setTone(SoundKind kind, double hertz, double volume = 0.5); // what there is to hear; 0 = silence

    void pump(); // 10 ms

    bool runs(SoundKind kind);
    std::string device(SoundKind kind); // the last one that was asked for

    std::vector<std::int16_t> heard(); // what was played since the last time, its first channel
    // How much of a tone is in it, 0 to 1.
    static double amount(const std::vector<std::int16_t>& samples, double hertz);

private:
    class Running;

    struct Tone
    {
        double hertz = 0;
        double volume = 0;
    };

    struct One
    {
        SoundKind kind;
        int channels;
        Take to;
        Fill from;
    };

    std::unique_ptr<SoundStream> add(One one, const std::string& device, std::string* why);
    void remove(int id);

    std::recursive_mutex m_lock;
    std::map<int, One> m_running;
    std::map<SoundKind, std::string> m_problems;
    std::map<SoundKind, std::string> m_devices;
    std::map<SoundKind, Tone> m_tones;
    std::vector<std::int16_t> m_played;
    std::vector<std::int16_t> m_room; // on its way from the loudspeaker to the microphone
    std::uint64_t m_time = 0;         // samples
    int m_last = 0;
};

} // namespace updraft::sound
