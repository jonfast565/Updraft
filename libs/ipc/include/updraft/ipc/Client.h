// +--------------------------------------------------------------------------------------------------+
// | File:        Client.h                                                                            |
// | Description: A blocking IPC client for command-line tools: one connection, calls answered in     |
// |              order, events delivered to onEvent while a call or wait() is in progress.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ipc/Export.h"
#include "updraft/ipc/LineSplitter.h"
#include "updraft/ipc/Peer.h"
#include "updraft/ipc/Reply.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>

namespace updraft::ipc
{

// A blocking IPC client for command-line tools: one connection, calls answered in order, events delivered to
// onEvent while a call or wait() is in progress. Names resolve as Qt's QLocalSocket does: on POSIX an absolute
// path is the socket, a bare name lives in $TMPDIR (else /tmp); on Windows it is the pipe \\.\pipe\<name>.
class UPDRAFT_IPC_EXPORT Client
{
public:
    using EventFn = std::function<void(const std::string& name, const base::Json& params)>;
    enum class Wait
    {
        Done,
        Closed,
        TimedOut
    };

    Client();
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    // False too when the server is not who it should be (ServerCheck).
    bool connect(const std::string& name, int timeoutMs, std::string* err);
    bool connected() const;

    void setServerLookup(std::function<Peer(std::intptr_t)> f) { m_serverOf = std::move(f); } // tests

    void onEvent(EventFn f) { m_onEvent = std::move(f); }

    // The reply, or Reply::fail("connection closed" / "timed out").
    Reply call(const std::string& method, const base::Json& params = base::Json::Object(), int timeoutMs = 10000);
    // Reads events until `done()` holds, the server closes the connection, or `timeoutMs` (< 0: no limit) passes.
    Wait wait(const std::function<bool()>& done, int timeoutMs = -1);

    // Windows: exactly what a client needs of a pipe. GENERIC_WRITE would also ask for the right to add an instance of
    // the pipe (0x4), which the agent gives to nobody but the system.
    static constexpr unsigned long kPipeAccess =
        0x0012018B; // FILE_GENERIC_READ, FILE_WRITE_DATA, FILE_WRITE_ATTRIBUTES

    // The socket of the agent's desktop sharing, beside its main one (`name` as given to connect()).
    static std::string deskName(const std::string& name) { return name + "-desk"; }

    static std::string restartName(const std::string& name) { return name + "-restart"; } // where a restart is put off

    static std::string portalName(const std::string& name) { return name + "-portal"; } // where software is chosen

    static std::string messagesName(const std::string& name)
    {
        return name + "-messages";
    } // where messages for the person here are

    static std::string settingsName(const std::string& name)
    {
        return name + "-settings";
    } // where the window reads its settings

    static std::string bootHelperName()
    {
        return "/var/run/updraft-boot-helper.sock";
    } // of the boot helper, which only root serves

    static std::string socketPath(const std::string& name); // POSIX: where `name` lives

    class Channel; // the platform connection (src/Client.cpp)

private:
    enum class Read
    {
        Data,
        Closed,
        TimedOut
    };

    static int remaining(std::chrono::steady_clock::time_point end);

    Read readSome(int timeoutMs);
    void dispatch(const std::string& line);

    std::unique_ptr<Channel> m_channel;
    std::function<Peer(std::intptr_t)> m_serverOf = &Peer::server;
    LineSplitter m_lines;
    EventFn m_onEvent;
    std::int64_t m_nextId = 1;
    std::int64_t m_waitingFor = -1;
    std::optional<Reply> m_answer;
};

} // namespace updraft::ipc
