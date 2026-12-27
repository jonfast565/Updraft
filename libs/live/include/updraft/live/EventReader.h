// +--------------------------------------------------------------------------------------------------+
// | File:        EventReader.h                                                                       |
// | Description: Server-sent events from the bytes of a stream: the data of each event.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/live/Export.h"
#include "updraft/live/News.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::live
{

// The live channel carries hints, never data: which topics changed since the client last heard of them. The client then
// asks the ordinary endpoints, whose answers are checked as ever, so a false or missing hint costs time and nothing
// else. Each topic has a version, any text; the client says which one it was told last, so nothing has to be kept or
// repeated for a client that was away: whatever differs is news. The same two messages go over all three transports.

// Server-sent events from the bytes of a stream: the data of each event. Comments and other fields are skipped.
class UPDRAFT_LIVE_EXPORT EventReader
{
public:
    explicit EventReader(std::size_t most = 2 * News::kMaxBytes)
        : m_most(most)
    {} // the longest event

    static std::string event(std::string_view data) { return "data: " + std::string(data) + "\n\n"; } // data: one line

    static std::string beat() { return ":\n\n"; }

    // False when a line or an event is too long; nothing can be read after that.
    bool feed(std::string_view bytes, std::vector<std::string>* events);

private:
    void line(std::string_view l, std::vector<std::string>* events);
    std::size_t m_most;
    std::string m_line;
    std::string m_data;
    bool m_any = false;
};

} // namespace updraft::live
