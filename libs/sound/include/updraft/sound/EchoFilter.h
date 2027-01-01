// +--------------------------------------------------------------------------------------------------+
// | File:        EchoFilter.h                                                                        |
// | Description: Takes what this program plays out of what it hears, so that nobody hears their own  |
// |              voice again. played() is called on the one device's thread, clean() on the other's. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sound/Export.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <vector>

namespace updraft::sound
{

// Takes what this program plays out of what it hears, so that nobody hears their own voice again. played() is called
// on the one device's thread, clean() on the other's.
class UPDRAFT_SOUND_EXPORT EchoFilter
{
public:
    struct Options
    {
        int channels = 1;     // of what is heard
        bool speech = true;   // what is left of the echo is made quieter, too; music would suffer
        std::size_t late = 1; // packets that what is heard waits here: an echo must not come before its sound
    };

    explicit EchoFilter(const Options& options);
    ~EchoFilter();
    EchoFilter(const EchoFilter&) = delete;
    EchoFilter& operator=(const EchoFilter&) = delete;

    void played(const std::int16_t* samples, std::size_t frames, int channels);
    void clean(std::int16_t* frame); // SoundFormat::kFrame of them

private:
    struct Speex;
    using Packet = std::vector<std::int16_t>;

    bool nextPlayed(Packet* out); // false: nothing was played lately

    Options m_opt;
    std::mutex m_lock;
    std::unique_ptr<Speex> m_speex;
    Packet m_rest; // played, and not a whole packet yet
    std::deque<Packet> m_far;
    std::deque<Packet> m_near;
    std::size_t m_owed = 0; // packets that were needed before they came: left out then, so that the two stay in step
    int m_idle = 0;         // times clean() was called since played() was
    int m_quiet = 1000;     // packets since there was something to hear
    bool m_runs = false;
};

} // namespace updraft::sound
