#pragma once
#include "updraft/base/Json.h"
#include "updraft/live/Export.h"

#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::live {

// The live channel carries hints, never data: which topics changed since the client last heard of them. The client then
// asks the ordinary endpoints, whose answers are checked as ever, so a false or missing hint costs time and nothing else.
// Each topic has a version, any text; the client says which one it was told last, so nothing has to be kept or repeated
// for a client that was away: whatever differs is news. The same two messages go over all three transports.

enum class Transport { WebSocket, Events, Poll };   // best first

class UPDRAFT_LIVE_EXPORT Transports {
public:
    static const std::vector<Transport> &all();
    static const char *name(Transport t);           // "websocket", "sse", "poll"
    static std::optional<Transport> fromName(std::string_view name);
};

using Topics = std::map<std::string, std::string>;  // topic -> version; "" = never told

// Client to server: {"topics": {...}, "transports": [...], ...}. What else the server wants to know (an agent's machine and
// the commands it has seen) stands beside them.
struct UPDRAFT_LIVE_EXPORT Hello {
    static constexpr std::size_t kMaxBytes = 32 * 1024;
    static constexpr std::size_t kMaxTopics = 64;
    Topics topics;
    std::vector<Transport> transports;              // what the client can use
    base::Json fields;                              // the whole object
    static std::optional<Hello> parse(std::string_view text, std::string *err = nullptr);
    std::string dump() const;                       // `fields` with the topics and transports set
};

// Server to client: {"topics": {...}, "offers": [...], "after_ms"?, "over"?}.
struct UPDRAFT_LIVE_EXPORT News {
    static constexpr std::size_t kMaxBytes = 16 * 1024;
    Topics topics;                                  // what changed, with the version it has now
    std::vector<Transport> offers;                  // what the server can do
    std::chrono::milliseconds after{0};             // wait this long before asking: many were told at once
    std::string over;                               // the line ends for this reason ("replaced")
    static std::optional<News> parse(std::string_view text, std::string *err = nullptr);
    std::string dump() const;
};

// Server-sent events from the bytes of a stream: the data of each event. Comments and other fields are skipped.
class UPDRAFT_LIVE_EXPORT EventReader {
public:
    explicit EventReader(std::size_t most = 2 * News::kMaxBytes) : m_most(most) {}   // the longest event
    static std::string event(std::string_view data) { return "data: " + std::string(data) + "\n\n"; }   // data: one line
    static std::string beat() { return ":\n\n"; }
    // False when a line or an event is too long; nothing can be read after that.
    bool feed(std::string_view bytes, std::vector<std::string> *events);

private:
    void line(std::string_view l, std::vector<std::string> *events);
    std::size_t m_most;
    std::string m_line, m_data;
    bool m_any = false;
};

} // namespace updraft::live
