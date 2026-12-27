// +--------------------------------------------------------------------------------------------------+
// | File:        Hello.h                                                                             |
// | Description: Client to server: {"topics": {...}, "transports": [...], ...}.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/live/Export.h"
#include "updraft/live/Transport.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::live
{

using Topics = std::map<std::string, std::string>; // topic -> version; "" = never told

// Client to server: {"topics": {...}, "transports": [...], ...}. What else the server wants to know (an agent's machine
// and the commands it has seen) stands beside them.
struct UPDRAFT_LIVE_EXPORT Hello
{
    static constexpr std::size_t kMaxBytes = 32 * 1024;
    static constexpr std::size_t kMaxTopics = 64;
    Topics topics;
    std::vector<Transport> transports; // what the client can use
    base::Json fields;                 // the whole object
    static std::optional<Hello> parse(std::string_view text, std::string* err = nullptr);
    std::string dump() const; // `fields` with the topics and transports set
};

} // namespace updraft::live
