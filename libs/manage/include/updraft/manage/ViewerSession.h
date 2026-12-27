// +--------------------------------------------------------------------------------------------------+
// | File:        ViewerSession.h                                                                     |
// | Description: The console's side.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Messages.h"
#include "updraft/manage/Wire.h"
#include "updraft/session/ViewerLine.h"

#include <map>
#include <mutex>

namespace updraft::manage
{

// The console's side. Long answers are put together here. Events come on the session's threads.
class UPDRAFT_MANAGE_EXPORT ViewerSession
{
public:
    struct Options
    {
        std::string session;
        std::string machineId;
        sealed::Handshake::KeyPair keys; // the one the grant names
        std::string expectedKey;         // as ViewerLine's
        std::chrono::milliseconds quietEnd = std::chrono::seconds(12);
    };

    struct Processes
    {
        std::uint64_t ms = 0;
        std::uint32_t cores = 1;
        std::vector<Process> items;
    };

    struct Events
    {
        std::function<void(const std::string& machineKey, const std::string& code, bool known)> answered;
        std::function<void(const Messages::Welcome&)> welcome;
        std::function<void(std::vector<Service>, const std::string& reason)>
            services; // all of them; reason: why not, or ""
        std::function<void(Processes, const std::string& reason)> processes;
        std::function<void(std::vector<std::string>, const std::string& reason)> sources;
        std::function<void(Messages::Lines, std::size_t bytes)> lines; // call consumed(bytes) once they were dealt with
        std::function<void(std::uint32_t id, const std::string& reason)>
            done; // of what else was asked; of a log: all from before is there
        std::function<void(const Messages::Progress&)> searched; // how far a search of the log is
        std::function<void(const std::string& reason)> ended;    // as ViewerLine's
    };

    ViewerSession(std::unique_ptr<sealed::Link> link, Options options, Events events);
    ~ViewerSession();
    ViewerSession(const ViewerSession&) = delete;
    ViewerSession& operator=(const ViewerSession&) = delete;

    void start() { m_line.start(); }

    void end()
    {
        m_line.end("ended-by-viewer");
    } // any thread, as are all below; before the welcome nothing is sent, and the number is 0

    void confirm() { m_line.confirm(); }

    std::uint32_t list(Messages::What what);
    std::uint32_t act(ServiceOp op, const std::string& name);
    std::uint32_t endProcess(std::uint64_t pid, std::uint64_t started, bool force);
    std::uint32_t readLog(const LogFilter& filter);
    void stopLog();
    void finishLog(std::uint32_t id); // it ends with what it found
    void consumed(std::size_t bytes);

    double roundTripMs() const { return m_line.roundTripMs(); }

private:
    struct Answer
    {
        Messages::What what = Messages::What::Services;
        std::vector<Service> services;
        Processes processes;
        std::vector<std::string> sources;
    };

    session::ViewerLine::Events events();
    void received(const std::string& plain);
    void on(const Messages::Welcome& m);
    void on(const Messages::Services& m);
    void on(const Messages::Processes& m);
    void on(const Messages::Sources& m);
    void on(const Messages::Lines& m);
    void on(const Messages::Done& m);

    void on(const Messages::Progress& m)
    {
        if (m_events.searched)
        {
            m_events.searched(m);
        }
    }

    void on(const Messages::Pong& m) { m_line.pong(m.stamp); }

    void on(const Messages::Bye& m) { m_line.end(m.reason.empty() ? "ended" : m.reason); }

    template <class T>
    void on(const T&)
    {
        m_line.end("protocol");
    } // only a console sends these
    template <class Q>
    std::uint32_t ask(Q q);
    template <class T>
    void add(std::uint32_t id, Messages::What what, std::vector<T> Answer::* to, const std::vector<T>& items,
             std::size_t most);
    void tell(const Wire::Any& m); // while it is live

    void post(const Wire::Any& m) { m_line.send(Wire::encode(m)); }

    Events m_events;
    std::mutex m_ackLock; // taken before the other
    std::mutex m_lock;
    std::uint32_t m_last = 0;
    std::map<std::uint32_t, Answer> m_open; // lists that are asked for
    bool m_live = false;
    std::size_t m_size = 0; // of the message being dealt with; the link's thread only
    std::uint64_t m_received = 0;
    std::uint64_t m_consumed = 0;
    session::ViewerLine m_line;
};

} // namespace updraft::manage
