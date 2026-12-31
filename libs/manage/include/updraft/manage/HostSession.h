// +--------------------------------------------------------------------------------------------------+
// | File:        HostSession.h                                                                       |
// | Description: The machine's side: it answers what the console asks, one question after the other, |
// |              and shows the log beside that.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/manage/Limits.h"
#include "updraft/manage/Machine.h"
#include "updraft/manage/Messages.h"
#include "updraft/manage/Wire.h"
#include "updraft/session/HostLine.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>

namespace updraft::manage
{

// The machine's side: it answers what the console asks, one question after the other, and shows the log beside that.
// What changes something is done only in a session that may, and each is told to the owner of this object, whatever
// came of it.
class UPDRAFT_MANAGE_EXPORT HostSession
{
public:
    struct Options
    {
        std::string session;
        std::string viewerKey;
        std::string machineId;
        std::string system;
        bool control = false;
        Machine::Make machine;
        session::HostLine::Limits limits;
    };

    using Identity = session::HostLine::Identity;

    struct Acted
    {
        std::string what;
        std::string code;
    }; // such as "Restart ssh.service"; "" = done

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
        std::function<void()> live;
        std::function<void(const Acted&)> acted;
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

private:
    static constexpr std::size_t kMaxWaiting = 32; // questions
    using Question = std::variant<Messages::List, Messages::Act, Messages::End>;
    struct Reading; // of one log: gathers its lines into messages
    struct Searched;

    session::HostLine::Events events();
    void begin();
    void readLog(const Messages::ReadLog& log, int turn);
    void answerAll(); // threads of their own: a system may take its time
    void readLogs();
    std::string finish(const std::string& reason);
    bool over() const;
    bool stale(int turn) const; // this log is not wanted any more

    void answer(const Messages::List& q);
    // Each sends what there is and says why there is no more of it.
    std::string sendList(const Messages::List& q);
    std::string sendServices(std::uint32_t id);
    std::string sendProcesses(std::uint32_t id);
    std::string sendSources(std::uint32_t id);
    void answer(const Messages::Act& q);
    void answer(const Messages::End& q);
    std::string endProcess(const Messages::End& q, std::string* name);
    void act(std::uint32_t id, const std::string& what, const std::string& code);
    template <class Part, class Item>
    void sendRows(Part part, const std::vector<Item>& items);

    void received(const std::string& plain);
    void on(const Messages::Ready&);

    void on(const Messages::Ping& m)
    {
        send(Messages::Pong
        {
            m.stamp
        });
    }

    void on(const Messages::List& m) { ask(m); }

    void on(const Messages::Act& m) { ask(m); }

    void on(const Messages::End& m) { ask(m); }

    void on(const Messages::ReadLog& m) { setLog(m); }

    void on(const Messages::StopLog&) { setLog(std::nullopt); }

    void on(const Messages::FinishLog& m);
    void on(const Messages::Ack& m);

    void on(const Messages::Bye&) { end("ended-by-viewer"); }

    template <class T>
    void on(const T&)
    {
        end("protocol");
    } // only a machine sends these

    void ask(Question q);
    void setLog(std::optional<Messages::ReadLog> log);

    void send(const Wire::Any& m) { m_line.send(Wire::encode(m)); }

    Options m_opt;
    Events m_events;
    std::unique_ptr<Machine> m_machine;

    mutable std::mutex m_lock; // up to the summary
    std::condition_variable m_wake;
    bool m_over = false;
    bool m_ready = false;
    std::deque<Question> m_questions;
    std::optional<Messages::ReadLog> m_log; // to be read, or being read
    // which one it is, and which is to end with what it has
    int m_logTurn = 0;
    int m_finished = 0;
    // bytes of the log
    std::uint64_t m_sent = 0;
    std::uint64_t m_acked = 0;
    Summary m_summary;

    base::ThreadHandle m_answers;
    base::ThreadHandle m_logs;
    session::HostLine m_line;
};

} // namespace updraft::manage
