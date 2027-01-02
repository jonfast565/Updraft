// +--------------------------------------------------------------------------------------------------+
// | File:        DeskLink.h                                                                          |
// | Description: A session's sealed messages on their way to the relay and back.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/DeskWire.h"
#include "updraft/legacy/Export.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::legacy
{

class Carrier;
class LinkMessages;

// A session's sealed messages on their way to the relay and back. It has several ways to carry them (Carrier), and at
// each turn takes the best one that works: a session begins with single requests, rises to a connection that stays
// open once there is one, and falls back in the middle when that breaks.
class UPDRAFT_LEGACY_EXPORT DeskLink
{
public:
    // One request to the relay: "" and its answer's status and body, or why there was none.
    using Post = std::function<std::string(const base::Json& body, int* status, base::Json* answer)>;

    // A connection that stays open: null = not now.
    struct Standing
    {
        std::function<std::unique_ptr<DeskWire>()> open;
        std::function<std::int64_t()> seconds; // a clock
    };

    // `link`: 32 hex digits, which attempts are this side's. Without `standing.open` there are only requests.
    DeskLink(Post post, std::string link, std::string ticket, Standing standing = {});
    ~DeskLink();
    DeskLink(const DeskLink&) = delete;
    DeskLink& operator=(const DeskLink&) = delete;

    void send(std::string message);
    std::size_t waiting() const; // of what the relay did not take yet

    enum class Turn
    {
        Fine,
        Failed,
        Over
    }; // Failed: no answer; it may come next time. Over: the relay has no place for it

    // `hold`: how long the relay may wait for something to say, where the carrier is a request.
    Turn turn(int holdMilliseconds, std::vector<std::string>* in);
    bool stays() const;                    // the connection stays open, so turn() waits for nothing
    void took(std::uint64_t milliseconds); // how long the last turn needed
    std::size_t most() const;              // of bytes in one go, unless one message is larger
    void goodbye();                        // the last messages, and that it leaves

private:
    Carrier& best() const;

    std::unique_ptr<LinkMessages> m_messages;
    std::vector<std::unique_ptr<Carrier>> m_carriers; // the best first; the last always works
};

} // namespace updraft::legacy
