// +--------------------------------------------------------------------------------------------------+
// | File:        SoundSender.h                                                                       |
// | Description: What a device hears becomes packets on a thread of its own, as the device's must    |
// |              not wait.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/sound/Export.h"
#include "updraft/sound/SoundGain.h"
#include "updraft/sound/SoundLevel.h"
#include "updraft/sound/SoundPacker.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::sound
{

class EchoFilter;

// What a device hears becomes packets on a thread of its own, as the device's must not wait. What can't be packed or
// sent in time is left out.
class UPDRAFT_SOUND_EXPORT SoundSender
{
public:
    using Send = std::function<void(std::uint32_t number, std::string packet)>;

    // `echo` may be null, and outlives this.
    SoundSender(const SoundPacker::Options& options, Send send, EchoFilter* echo = nullptr);
    ~SoundSender();
    SoundSender(const SoundSender&) = delete;
    SoundSender& operator=(const SoundSender&) = delete;

    void take(const std::int16_t* samples, std::size_t frames); // on the device's thread

    SoundGain& gain() { return m_gain; }

    double level() const { return m_level.now(); }

private:
    void run();
    void change(std::int16_t* frame); // 20 ms on their way

    std::size_t m_channels;
    Send m_send;
    EchoFilter* m_echo;
    SoundGain m_gain;
    SoundLevel m_level;
    SoundPacker m_packer; // the thread's, as the next
    std::uint32_t m_number = 0;
    std::mutex m_lock;
    std::vector<std::int16_t> m_waiting; // with m_lock
    base::ThreadHandle m_thread;
};

} // namespace updraft::sound
