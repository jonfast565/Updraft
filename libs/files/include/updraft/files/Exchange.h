// +--------------------------------------------------------------------------------------------------+
// | File:        Exchange.h                                                                          |
// | Description: The courier of a session: the files that both ends give and take, all over one      |
// |              connection.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Courier.h"
#include "updraft/files/Export.h"
#include "updraft/files/Flow.h"
#include "updraft/files/Latch.h"
#include "updraft/files/Wire.h"

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace updraft::files
{

// The courier of a session: the files that both ends give and take, all over one connection. Both ends have one; the
// numbers are the machine's (Operation::other, where an operation has a number of its own here).
class UPDRAFT_FILES_EXPORT Exchange : public Courier
{
public:
    struct Events
    {
        std::function<void(const std::string& plain)> send; // in the order it is called
        std::function<void()> wake;                         // whoever waits for something may look again
    };

    Exchange(Latch& latch, Events events);
    Exchange(const Exchange&) = delete;
    Exchange& operator=(const Exchange&) = delete;
    ~Exchange() override;

    std::shared_ptr<Incoming> incoming(const Operation& operation) override;
    std::shared_ptr<Outgoing> outgoing(const Operation& operation) override;

    // Whether it was one of its messages, and was in order; nothing: it is somebody else's.
    std::optional<bool> received(const Wire::Any& message, std::size_t size);
    void close(); // from here on nobody is there

    void say(const Wire::Any& message); // what is short, and anything else

    // For what else is long and shares the way.
    bool room();
    void sendCounted(const Wire::Any& message);
    void tookCounted(std::size_t size);

private:
    class In;
    class Out;
    struct Way; // one operation, seen from here

    static constexpr std::size_t kHeld = 4 * Flow::kMost; // that the other side may have sent ahead
    static constexpr std::size_t kAckEvery = 32 * 1024;
    static constexpr std::size_t kWays = 4096;

    static std::uint64_t now();

    static std::uint64_t number(const Operation& op) { return op.other ? op.other : op.number; }

    Way* find(std::uint64_t op); // with the latch held, as all below
    Way& open(std::uint64_t op);
    bool on(const Messages::Want& m);
    bool on(const Messages::Offer& m);
    bool on(const Messages::Go& m);
    bool on(const Messages::Bytes& m);
    bool on(const Messages::Took& m);
    bool on(const Messages::Stop& m);
    bool on(const Messages::Ack& m);
    void send(const Wire::Any& m);
    void count(const Wire::Any& m);
    void took(std::size_t bytes);
    void leave(std::uint64_t op, bool tell);

    Latch& m_latch;
    Events m_events;
    std::map<std::uint64_t, std::unique_ptr<Way>> m_ways;
    Flow m_flow;
    bool m_closed = false;
    std::uint64_t m_received = 0;
    std::uint64_t m_dealt = 0;
    std::uint64_t m_told = 0;
};

} // namespace updraft::files
