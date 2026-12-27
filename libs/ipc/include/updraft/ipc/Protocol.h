#pragma once
#include "updraft/base/Json.h"
#include "updraft/ipc/Export.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// JSON-lines RPC over a local socket (named pipe on Windows, Unix socket elsewhere).
//   request   {"id":7,"method":"status","params":{...}}
//   response  {"id":7,"result":{...}}  |  {"id":7,"error":"message"}
//   event     {"event":"jobProgress","params":{...}}      (server -> every client)
// One JSON document per line, at most kMaxLine bytes: a peer cannot make the other side buffer without bound.
namespace updraft::ipc
{

constexpr std::size_t kMaxLine = 1 << 20;

// Handler outcome: either a result object or an error message.
struct UPDRAFT_IPC_EXPORT Reply
{
    base::Json result = base::Json::Object();
    std::string error;

    bool failed() const { return !error.empty(); }

    static Reply ok(base::Json r = base::Json::Object());
    static Reply fail(std::string e);
};

// Complete lines out of a byte stream.
class UPDRAFT_IPC_EXPORT LineSplitter
{
public:
    // Appends the complete lines (without '\n') to `lines`; false when the peer went past kMaxLine without a newline
    // (the connection should be dropped: nothing more is read from it).
    bool feed(std::string_view bytes, std::vector<std::string>* lines);

    std::size_t buffered() const { return m_buf.size(); }

private:
    std::string m_buf;
};

// A request as the server reads it. `id` is echoed back verbatim (absent stays absent).
struct UPDRAFT_IPC_EXPORT Request
{
    std::optional<base::Json> id;
    std::string method;
    base::Json params = base::Json::Object();
};

// A line as the client reads it: an event, a response to `id`, or nothing it can use.
struct UPDRAFT_IPC_EXPORT Incoming
{
    enum class Kind
    {
        Event,
        Response,
        Ignored
    } kind = Kind::Ignored;
    std::string event;
    base::Json params = base::Json::Object();
    std::int64_t id = -1;
    Reply reply;
};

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
