// +--------------------------------------------------------------------------------------------------+
// | File:        Remembered.h                                                                        |
// | Description: Which transport last worked for a relay.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/live/Transport.h"

#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

namespace updraft::desk_net
{

// Which transport last worked for a relay. A network that lets no WebSocket through does not change in between two
// sessions, and finding out takes a while each time.
class Remembered
{
public:
    static std::optional<live::Transport> of(const std::string& relay);

    static void set(const std::string& relay, live::Transport t);

    static void forget(const std::string& relay)
    {
        const std::lock_guard guard(s_lock);

        s_known.erase(relay);
    }

private:
    static inline std::mutex s_lock;
    static inline std::map<std::string, std::pair<live::Transport, std::chrono::steady_clock::time_point>> s_known;
};

} // namespace updraft::desk_net
