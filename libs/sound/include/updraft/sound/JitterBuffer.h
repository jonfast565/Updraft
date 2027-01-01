// +--------------------------------------------------------------------------------------------------+
// | File:        JitterBuffer.h                                                                      |
// | Description: Packets of sound come in bursts and are played evenly.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/sound/Export.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace updraft::sound
{

// Packets of sound come in bursts and are played evenly. A few always wait here: more after one came too late, fewer
// again once all goes well. What is too late is left out, so the delay never grows.
class UPDRAFT_SOUND_EXPORT JitterBuffer
{
public:
    enum class What
    {
        Packet,
        Lost,   // one is missing: the decoder makes up for it
        Nothing // silence, until enough wait again
    };

    struct Next
    {
        What what = What::Nothing;
        std::string data;
    };

    static constexpr std::size_t kFewest = 3; // packets that wait before the first is played
    static constexpr std::size_t kMost = 25;
    static constexpr std::size_t kSpare = 5; // as many more may wait for a moment

    void push(std::uint32_t number, std::string data);
    Next pull(); // the next 20 ms
    void clear();

    std::size_t waiting() const { return m_waiting.size(); }

    std::size_t target() const { return m_target; }

private:
    void begin(); // with the oldest that waits
    void catchUp();

    std::map<std::uint32_t, std::string> m_waiting;
    std::uint32_t m_next = 0;
    std::size_t m_target = kFewest;
    bool m_filling = true;
    bool m_began = false;
    int m_tooMany = 0; // pulls in a row
    int m_fine = 0;
};

} // namespace updraft::sound
