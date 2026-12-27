// +--------------------------------------------------------------------------------------------------+
// | File:        MessageKeeper.h                                                                     |
// | Description: Messages of signed commands, kept until the tray app has shown them or their        |
// |              command runs out.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/UserMessage.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::agent
{

// Messages of signed commands, kept until the tray app has shown them or their command runs out. "Shown" is only ever
// said after the tray app said so, and never to whom.
class UPDRAFT_AGENT_EXPORT MessageKeeper
{
public:
    struct Host
    {
        std::function<base::TimePoint()> now;
        std::function<void(const std::string& id, const std::string& outcome, const std::string& code)> result; // final
        std::function<void(const std::string& state)> save;
        std::function<void()> changed;
    };

    static constexpr std::size_t kMost = 20; // more than these nobody reads: the next is refused

    MessageKeeper(io::Scheduler& scheduler, Host host);

    std::string add(const std::string& id, const std::string& by, const fleet::UserMessage& message,
                    base::TimePoint expires); // "" or too-many
    bool shown(const std::string& id);        // false: there is none (any more)
    void resume(const std::string& state);
    static void abandon(const std::string& state, const std::function<void(const std::string& id)>& each);
    // [{id, by, title, text, urgent, sent}], oldest first
    base::Json view() const;
    void look(); // also run by its own timer while something waits

private:
    struct Waiting
    {
        std::string id;
        std::string by;
        fleet::UserMessage message;
        base::TimePoint sent{};
        base::TimePoint expires{};
    };

    static std::vector<Waiting> parse(const std::string& state);
    void changed();

    Host m_host;
    io::Timer m_timer;
    std::vector<Waiting> m_waiting;
};

} // namespace updraft::agent
