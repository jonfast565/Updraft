// +--------------------------------------------------------------------------------------------------+
// | File:        LinkMessages.h                                                                      |
// | Description: What a session has under way, whoever carries it: each message has a number and     |
// |              stays here until the relay has it.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/live/Parcel.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace updraft::legacy
{

// What a session has under way, whoever carries it: each message has a number and stays here until the relay has it. So
// one carrier can take over from another at any time, and nothing gets lost or comes twice.
class LinkMessages
{
public:
    void add(std::string message);

    std::size_t count() const { return m_out.size(); } // not confirmed yet

    std::size_t bytes() const { return m_bytes; }

    std::uint64_t got() const { return m_got; }

    std::uint64_t confirmed() const { return m_sent; }

    // The messages from that place on: at least one if there is one, and no more bytes than `most`.
    live::Parcel parcel(std::size_t from, std::size_t most) const;
    // Takes what the relay says; the new messages go to `in`. False: it is out of step with this side.
    bool use(live::Parcel p, std::vector<std::string>* in);

private:
    std::deque<std::string> m_out; // the first is number m_sent
    std::uint64_t m_sent = 0;
    std::uint64_t m_got = 0;
    std::size_t m_bytes = 0;
};

} // namespace updraft::legacy
