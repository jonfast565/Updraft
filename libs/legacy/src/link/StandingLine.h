// +--------------------------------------------------------------------------------------------------+
// | File:        StandingLine.h                                                                      |
// | Description: A connection that stays open, both ways at once (DeskWire).                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Carrier.h"
#include "LinkMessages.h"
#include "updraft/legacy/DeskLink.h"
#include "updraft/legacy/DeskWire.h"

#include <memory>

namespace updraft::legacy
{

// A connection that stays open, both ways at once (DeskWire). It is usable once the relay has proven itself over it.
// Where it can't be, or broke, it is tried again later and later.
class StandingLine final : public Carrier
{
public:
    StandingLine(LinkMessages& messages, DeskLink::Standing way)
        : m_messages(messages),
          m_way(std::move(way))
    {}

    void look() override;

    bool usable() const override { return m_wire && m_wire->up(); }

    bool asks() const override { return m_wire && !m_wire->answered() && m_way.seconds() - m_askedAt < kAnswer; }

    bool stays() const override { return true; }

    Turn turn(int hold, std::vector<std::string>* in) override;

    std::size_t most() const override { return kMost; }

    bool goodbye() override;

private:
    bool hear(std::vector<std::string>* in, bool* over);
    bool say();
    void drop();

    static constexpr std::int64_t kAgain = 15; // seconds, then twice as long each time
    static constexpr std::int64_t kLongest = 240;
    static constexpr std::int64_t kAnswer = 5; // as long as the first answer may take before requests go on
    static constexpr std::size_t kMost = 128 * 1024;
    static constexpr std::size_t kFlying = 256 * 1024; // sent, and not confirmed
    static constexpr std::uint64_t kNothing = std::uint64_t(-1);

    LinkMessages& m_messages;
    DeskLink::Standing m_way;
    std::unique_ptr<DeskWire> m_wire;
    std::int64_t m_tryAt = 0;
    std::int64_t m_askedAt = 0;
    std::int64_t m_pause = kAgain;
    std::uint64_t m_next = 0;        // the number of the first message that was not sent over m_wire
    std::uint64_t m_told = kNothing; // how many of the other side's messages the relay knows to be here
};

} // namespace updraft::legacy
