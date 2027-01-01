// +--------------------------------------------------------------------------------------------------+
// | File:        HostSession.h                                                                       |
// | Description: The machine's side of a session with its files.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/file_session/Export.h"
#include "updraft/file_session/MutexLatch.h"
#include "updraft/files/Exchange.h"
#include "updraft/files/HostTalk.h"
#include "updraft/session/HostLine.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace updraft::file_session
{

// The machine's side of a session with its files. What is asked for goes into the machine's queue, which outlives the
// session; the files that travel go through this one while it lives.
class UPDRAFT_FILE_SESSION_EXPORT HostSession
{
public:
    struct Options
    {
        std::string session;
        std::string viewerKey;
        std::string machineId;
        files::HostTalk::Options talk;
        session::HostLine::Limits limits;
        // all of them outlive the session
        const files::Disk* disk = nullptr;
        std::shared_ptr<const files::Reach> reach;
        files::OperationDesk* desk = nullptr;
    };

    using Identity = session::HostLine::Identity;

    struct Summary
    {
        std::string reason;
        bool started = false;
        int seconds = 0;
        int acts = 0;
    };

    // on the session's threads
    struct Events
    {
        std::function<void(const std::shared_ptr<files::Courier>&)> live;
        std::function<void()> wake;                // something a transfer waits for may be there
        std::function<void(const Summary&)> ended; // once, unless the session is destroyed first
    };

    HostSession(Options options, Events events);
    ~HostSession();
    HostSession(const HostSession&) = delete;
    HostSession& operator=(const HostSession&) = delete;

    const std::string& publicKey() const { return m_line.publicKey(); }

    void start(Identity identity, std::unique_ptr<sealed::Link> link)
    {
        m_line.start(std::move(identity), std::move(link));
    }

    void end(const std::string& reason) { m_line.end(reason); }

    // Carries the files of whoever's session it is. Kept by those who use it, even past the session's end.
    const std::shared_ptr<files::Courier>& courier() const { return m_courier; }

private:
    struct Carrier;

    session::HostLine::Events events();
    void received(const std::string& plain);
    void begin();
    void talk();
    std::string finish(const std::string& reason);

    Options m_opt;
    Events m_events;
    std::shared_ptr<Carrier> m_carrier;
    std::shared_ptr<files::Courier> m_courier;
    std::unique_ptr<files::HostTalk> m_talk;
    std::atomic<bool> m_ready{ false };
    std::atomic<bool> m_live{ false };
    Summary m_summary;
    base::ThreadHandle m_answers;
    session::HostLine m_line;
};

} // namespace updraft::file_session
