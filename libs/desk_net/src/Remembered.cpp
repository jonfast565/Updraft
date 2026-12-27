#include "Remembered.h"

#include "updraft/live/Transport.h"

#include <chrono>
#include <mutex>
#include <optional>
#include <string>

namespace updraft::desk_net
{

std::optional<live::Transport> Remembered::of(const std::string& relay)
{
    const std::lock_guard guard(s_lock);
    const auto it = s_known.find(relay);

    if (it == s_known.end() || std::chrono::steady_clock::now() - it->second.second > std::chrono::minutes(30))
    {
        return std::nullopt;
    }

    return it->second.first;
}

void Remembered::set(const std::string& relay, live::Transport t)
{
    const std::lock_guard guard(s_lock);

    if (t == live::Transport::WebSocket)
    {
        s_known.erase(relay);
    }
    else
    {
        s_known.try_emplace(relay, t,
                            std::chrono::steady_clock::now()); // not renewed: a better one gets its chance again
    }
}

} // namespace updraft::desk_net
