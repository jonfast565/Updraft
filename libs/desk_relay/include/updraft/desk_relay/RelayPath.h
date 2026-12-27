// +--------------------------------------------------------------------------------------------------+
// | File:        RelayPath.h                                                                         |
// | Description: Which side of which session a request asks for: <prefix>/v1/desk/<session>/agent or |
// |              .../viewer.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk_relay/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::desk_relay
{

// Which side of which session a request asks for: <prefix>/v1/desk/<session>/agent or .../viewer.
struct UPDRAFT_DESK_RELAY_EXPORT RelayPath
{
    std::string session;
    bool agent = false;
    static std::optional<RelayPath> parse(std::string_view target);
};

} // namespace updraft::desk_relay
