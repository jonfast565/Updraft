// +--------------------------------------------------------------------------------------------------+
// | File:        Transports.h                                                                        |
// | Description: The names of the live channel's transports, and all of them with the best first.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/live/Export.h"
#include "updraft/live/Transport.h"

#include <optional>
#include <string_view>
#include <vector>

namespace updraft::live
{

class UPDRAFT_LIVE_EXPORT Transports
{
public:
    static const std::vector<Transport>& all();
    static const char* name(Transport t); // "websocket", "sse", "poll"
    static std::optional<Transport> fromName(std::string_view name);
};

} // namespace updraft::live
