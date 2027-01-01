// +--------------------------------------------------------------------------------------------------+
// | File:        Enrollment.h                                                                        |
// | Description: `updraftd enroll`: a machine joins its fleet by a code.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/FleetByCode.h"
#include "updraft/agent_config/Scope.h"
#include "updraft/io/HttpClient.h"
#include "updraft/model/HomeFleet.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace updraft::agent
{

struct AgentConfig;

// `updraftd enroll`: a machine joins its fleet by a code. Writes agent.json when there is none, which then holds only
// the server and the root certificate: everything else comes from the fleet. The key is made here and stays here.
class UPDRAFT_AGENT_EXPORT Enrollment
{
public:
    struct Request
    {
        // server and rootFile may be left out when the config has them
        std::string config;
        std::string server;
        std::string rootFile;
        std::string code;
        Scope scope = Scope::System;
        std::string root; // the certificate itself, instead of rootFile
        HomeFleet home = HomeFleet::builtIn();
    };

    // What the window asks for: {"server", "root", "code"}, or only the code, in a file only its user can read, and the
    // file's hash.
    static bool read(const std::string& file, const std::string& sha256, Request* r, std::string* why);
    // It says neither where the server is nor which fleet it is, and the config doesn't either: ask FleetByCode, and
    // give what it found to take().
    static bool onlyCode(const Request& request);
    static void take(const FleetByCode::Found& found, Request* request);
    static std::string machineIdOf(const Request& request); // as the config says, or this machine's own
    // So that the agent finds the server with its own key from the start. "" or why not.
    static std::string keep(const FleetByCode::Found& found, const AgentConfig& config);

    // The config to join with; written only when the request says something new. nullopt and why when it can't be.
    static std::optional<AgentConfig> prepare(const Request& request, std::string* why);
    // `done`: "" when the machine is in, or why not.
    static void join(const AgentConfig& config, const std::string& code, std::unique_ptr<io::HttpClient> http,
                     std::function<void(const std::string& why)> done);

    // The fingerprint of this machine's key, for whoever vouches for it by hand. "" and why when it has not joined.
    static std::string fingerprint(const AgentConfig& config, std::string* why);

    // The code goes out of agent.json once it was used: others could join with one for several machines. "" or why not.
    static std::string dropCode(const std::string& configFile);

    static std::string machineOf(const AgentConfig& c);

private:
    static std::string reportUrl(std::string server);

    static std::optional<base::Json> ownFile(const Request& request, std::string* why); // or what a new one begins with
    static bool setRoot(const Request& request, base::Json* object, std::string* why);
    static void setServer(const std::string& server, base::Json* object);
};

} // namespace updraft::agent
