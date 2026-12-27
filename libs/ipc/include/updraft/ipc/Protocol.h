// +--------------------------------------------------------------------------------------------------+
// | File:        Protocol.h                                                                          |
// | Description: The JSON-lines RPC over a local socket: builds and reads requests, responses and    |
// |              events.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/ipc/Export.h"
#include "updraft/ipc/Incoming.h"
#include "updraft/ipc/Reply.h"
#include "updraft/ipc/Request.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::ipc
{

// JSON-lines RPC over a local socket (named pipe on Windows, Unix socket elsewhere).
//   request   {"id":7,"method":"status","params":{...}}
//   response  {"id":7,"result":{...}}  |  {"id":7,"error":"message"}
//   event     {"event":"jobProgress","params":{...}}      (server -> every client)
// One JSON document per line, at most kMaxLine bytes: a peer cannot make the other side buffer without bound.

constexpr std::size_t kMaxLine = 1 << 20;

class UPDRAFT_IPC_EXPORT Protocol
{
public:
    static std::string request(std::int64_t id, std::string_view method, const base::Json& params);
    static std::string response(const std::optional<base::Json>& id, const Reply& reply);
    static std::string event(std::string_view name, const base::Json& params);
    static std::string malformed(); // the answer to a line that is not a request

    static std::optional<Request> parseRequest(std::string_view line); // nullopt: answer malformed()
    static Incoming parseIncoming(std::string_view line);
};

} // namespace updraft::ipc
