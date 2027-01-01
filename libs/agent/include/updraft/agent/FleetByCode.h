// +--------------------------------------------------------------------------------------------------+
// | File:        FleetByCode.h                                                                       |
// | Description: Joining with nothing but a code: finds the server that made it, and gets the        |
// |              fleet's root certificate there.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/ThreadHandle.h"
#include "updraft/discover/FleetPapers.h"
#include "updraft/discover/FoundPlace.h"
#include "updraft/discover_net/Seeker.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/ScopedScheduler.h"
#include "updraft/model/EnrollCode.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

// Joining with nothing but a code: finds the server that made it, and gets the fleet's root certificate there. The
// server is believed nothing: the code's secret half, which it doesn't know, says which root is meant, and that root
// says whether this is one of the fleet's servers.
class UPDRAFT_AGENT_EXPORT FleetByCode
{
public:
    struct Found
    {
        std::string root;   // the certificate (PEM)
        std::string server; // for report.url: "https://192.0.2.10:8444"
        discover::FoundPlace
            place; // for the state folder (ServerFinder::kFile): the server's own key, and the trust file
    };

    // `why`: "" when something was found.
    using Done = std::function<void(const std::optional<Found>& found, const std::string& why)>;

    FleetByCode(io::Scheduler& scheduler, std::unique_ptr<io::HttpClient> http, discover::Seeker::Ask seek);
    ~FleetByCode();
    FleetByCode(const FleetByCode&) = delete;
    FleetByCode& operator=(const FleetByCode&) = delete;

    // `machineId`: what this machine's id is made from (AgentConfig::machineId). One at a time.
    void find(const std::string& code, const std::string& machineId, Done done);

private:
    void found(std::vector<discover::Answer> answers);
    void askNext(); // the next that answered for its papers
    void took(const discover::Answer& answer, const std::string& body);
    // "" when that is a server of the fleet the code is for; then *out.
    std::string check(const discover::Answer& answer, const std::string& body, std::optional<Found>* out) const;
    void end(const std::optional<Found>& found, const std::string& why);

    std::unique_ptr<io::HttpClient> m_http;
    discover::Seeker::Ask m_seek;
    std::optional<EnrollCode> m_code;
    std::string m_machineId;
    std::string m_why; // of the last that did not fit
    std::vector<discover::Answer> m_answers;
    Done m_done;
    io::ScopedScheduler m_scheduler;
    base::ThreadHandle m_thread;
};

} // namespace updraft::agent
