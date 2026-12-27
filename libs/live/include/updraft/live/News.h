// +--------------------------------------------------------------------------------------------------+
// | File:        News.h                                                                              |
// | Description: Server to client: {"topics": {...}, "offers": [...], "after_ms"?, "over"?}.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/live/Export.h"
#include "updraft/live/Hello.h"
#include "updraft/live/Transport.h"

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::live
{

// Server to client: {"topics": {...}, "offers": [...], "after_ms"?, "over"?}.
struct UPDRAFT_LIVE_EXPORT News
{
    static constexpr std::size_t kMaxBytes = 16 * 1024;
    Topics topics;                        // what changed, with the version it has now
    std::vector<Transport> offers;        // what the server can do
    std::chrono::milliseconds after{ 0 }; // wait this long before asking: many were told at once
    std::string over;                     // the line ends for this reason ("replaced")
    static std::optional<News> parse(std::string_view text, std::string* err = nullptr);
    std::string dump() const;
};

} // namespace updraft::live
