// +--------------------------------------------------------------------------------------------------+
// | File:        Parcel.h                                                                            |
// | Description: What goes over the desktop and terminal relay where there is no WebSocket: {"from": |
// |              7, "m": ["<base64>", ...], "ack": 3, "over"?}.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/live/Export.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::live
{

// What goes over the desktop and terminal relay where there is no WebSocket: {"from": 7, "m": ["<base64>", ...], "ack":
// 3,
// "over"?}. The messages of each direction are numbered from 0, `from` is the number of the first one here, and `ack`
// is how many of the other direction have arrived. So a lost request or answer is sent again and taken once, in order.
//
// A client POSTs one to its place at the relay, with X-Updraft-Link: 32 hex digits it chose for this session.
//   With "m"     it hands messages in; the answer is {"ack"}, at the latest after a while, and what that does not cover
//   is sent again. Without "m"  it asks for messages: one answer (long polling), or a stream of events when it accepts
//   text/event-stream.
struct UPDRAFT_LIVE_EXPORT Parcel
{
    static constexpr std::size_t kMaxMessage = 512 * 1024;
    static constexpr std::size_t kBatch = 256 * 1024;    // no more is added to a parcel that has this much
    static constexpr std::size_t kMaxMessages = 5000;    // a parcel with more is refused, however small they are
    static constexpr std::size_t kMaxText = 1024 * 1024; // what common proxies let through
    std::uint64_t from = 0;
    std::uint64_t ack = 0;
    std::vector<std::string> messages;
    bool carries = false; // it has "m", if only an empty one
    std::string over;     // the session, or this side's part in it, ended
    static std::optional<Parcel> parse(std::string_view text, std::string* err = nullptr);
    std::string dump() const;
    // The same as bytes, for a connection that takes them: no base64, which costs an old computer time. Numbers are
    // big-endian: from (8), ack (8), the length of `over` (1) and `over`, then each message after its length (4).
    static std::optional<Parcel> unpack(std::string_view bytes);
    std::string pack() const;
    // The header that says which attempts are one client's: a new one takes the place of the one before.
    static constexpr const char* kLink = "X-Updraft-Link";
    static bool validLink(std::string_view link);
};

} // namespace updraft::live
