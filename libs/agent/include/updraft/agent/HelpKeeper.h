// +--------------------------------------------------------------------------------------------------+
// | File:        HelpKeeper.h                                                                        |
// | Description: The requests for help from whoever sits at the machine, and what became of them.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Requests for help from whoever sits at this machine (self_service.help), and what became of them. One's own are
// shown, never another account's; what is sent is exactly what was shown. Where the system doesn't say who asks,
// everybody at the machine sees them all.
//   methods: help -> {requests, left, shared}; helpProblems -> {token, problems}; askForHelp {subject, note, token?}
//   event  : helpChanged

#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/ipc/Peer.h"
#include "updraft/ipc/Server.h"
#include "updraft/model/HelpRequest.h"

#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT HelpKeeper
{
public:
    static constexpr std::size_t kKept = 40; // requests of all accounts here
    static constexpr int kKeptDays = 90;     // as the server does

    struct Host
    {
        std::function<std::string()> saved; // kept through a restart
        std::function<void(const std::string& state)> save;
        std::function<void()> changed;
        std::function<void(const HelpRequest& r)> send;              // into the outbox
        std::function<std::vector<HelpRequest::Problem>()> problems; // the last ones of the history, the newest first
        std::function<void(const std::string& text)> record;
        std::function<base::TimePoint()> now = []
        {
            return base::Time::now();
        };
    };

    explicit HelpKeeper(Host host);

    std::optional<ipc::Reply> handle(const std::string& method, const base::Json& params,
                                     const ipc::Peer& peer); // nullopt: not one of its methods
    // For a time as administrator of this computer; `name` is the account, by the system's word. "" = it was sent.
    std::string askForRights(const std::string& name, std::int64_t minutes, const std::string& reason,
                             const ipc::Peer& peer);
    void answered(const base::Json& answer); // of the fleet server to a report

    std::string seen() const { return m_seen; } // what it said last, for the live line

    void forget(); // there is no fleet server any more

private:
    struct Asked
    {
        HelpRequest request;
        std::string who;
        std::string state;
        std::string changed;
    }; // state: "" = it has not said that it has it

    static std::string account(const ipc::Peer& peer) { return peer.known ? peer.user : std::string(); }

    bool mine(const Asked& a, const ipc::Peer& peer) const { return a.who.empty() || a.who == account(peer); }

    int left() const; // so many more today, whoever asks
    base::Json list(const ipc::Peer& peer) const;
    base::Json showProblems();
    std::string ask(const base::Json& params, const ipc::Peer& peer);
    std::string send(HelpRequest r, const ipc::Peer& peer);
    void read(const std::string& saved);
    void keep();

    Host m_host;
    std::vector<Asked> m_all; // the oldest first
    std::string m_seen;
    std::deque<std::pair<std::string, std::vector<HelpRequest::Problem>>> m_shown; // by token: what a window was shown
};

} // namespace updraft::agent
