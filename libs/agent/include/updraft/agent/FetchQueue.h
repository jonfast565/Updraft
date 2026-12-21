#pragma once
// Signed fetches that arrived while another was downloading: they run one after another, in the order they came.

#include "updraft/agent/Export.h"
#include "updraft/fleet/Command.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent {

struct UPDRAFT_AGENT_EXPORT QueuedFetch {
    std::string command;
    fleet::Fetch fetch;
    std::int64_t seq = 0;   // the last output number sent for this command ("queued behind ..." is 1)
    bool held = false;      // paused by a signed command: stays in line but does not start (not saved)
};

class UPDRAFT_AGENT_EXPORT FetchQueue {
public:
    static constexpr std::size_t kMaxWaiting = 32;   // besides the one downloading; more is refused as busy

    bool full() const { return m_waiting.size() >= kMaxWaiting; }
    bool empty() const { return m_waiting.empty(); }
    std::size_t size() const { return m_waiting.size(); }
    bool holds(std::string_view command) const;
    // Adds a fetch at the back; false when full or the command is already waiting.
    bool push(QueuedFetch f);
    std::optional<QueuedFetch> next();   // the first one not held
    bool remove(std::string_view command);
    bool hold(std::string_view command, bool held);   // false when it is not waiting here
    bool held(std::string_view command) const;
    QueuedFetch *find(std::string_view command);
    std::vector<QueuedFetch> takeAll();

    std::string toJson() const;
    // The saved queue; entries that are not a valid fetch are dropped (named in `dropped`), never guessed at.
    static FetchQueue fromJson(std::string_view json, std::vector<std::string> *dropped = nullptr);

private:
    std::deque<QueuedFetch> m_waiting;
};

} // namespace updraft::agent
