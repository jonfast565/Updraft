#pragma once
#include "updraft/ipc/Export.h"
#include "updraft/ipc/Protocol.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft::ipc {

// A blocking IPC client for command-line tools: one connection, calls answered in order, events delivered to
// onEvent while a call or wait() is in progress. Names resolve as Qt's QLocalSocket does: on POSIX an absolute
// path is the socket, a bare name lives in $TMPDIR (else /tmp); on Windows it is the pipe \\.\pipe\<name>.
class UPDRAFT_IPC_EXPORT Client {
public:
    using EventFn = std::function<void(const std::string &name, const base::Json &params)>;
    enum class Wait { Done, Closed, TimedOut };

    Client();
    ~Client();
    Client(const Client &) = delete;
    Client &operator=(const Client &) = delete;

    bool connect(const std::string &name, int timeoutMs, std::string *err);
    bool connected() const;
    void onEvent(EventFn f) { m_onEvent = std::move(f); }
    // The reply, or Reply::fail("connection closed" / "timed out").
    Reply call(const std::string &method, const base::Json &params = base::Json::Object(), int timeoutMs = 10000);
    // Reads events until `done()` holds, the server closes the connection, or `timeoutMs` (< 0: no limit) passes.
    Wait wait(const std::function<bool()> &done, int timeoutMs = -1);

    static std::string socketPath(const std::string &name);   // POSIX: where `name` lives

    class Channel;   // the platform connection (src/Client.cpp)

private:
    enum class Read { Data, Closed, TimedOut };
    Read readSome(int timeoutMs);
    void dispatch(const std::string &line);

    std::unique_ptr<Channel> m_channel;
    LineSplitter m_lines;
    EventFn m_onEvent;
    std::int64_t m_nextId = 1;
    std::int64_t m_waitingFor = -1;
    std::optional<Reply> m_answer;
};

} // namespace updraft::ipc
