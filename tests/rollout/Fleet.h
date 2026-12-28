// +--------------------------------------------------------------------------------------------------+
// | File:        Fleet.h                                                                             |
// | Description: The fleet's side: a server in this process and machines that only do what a valid   |
// |              signature tells them.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "Publisher.h"
#include "support/Fetch.h"
#include "support/Test.h"
#include "updraft/fleet/SerialsJson.h"

using namespace updraft;

// The fleet's side: a server in this process and machines that only do what a valid signature tells them.
class Fleet
{
public:
    explicit Fleet(const Publisher& pub);

    std::string url() const { return "http://127.0.0.1:" + std::to_string(m_server->port()); }

    void add(int count, const std::vector<std::string>& groups = {});

    // Every machine checks the policy, as agents do, and reports what came of it. Returns how many installed.
    int pollPolicy(const std::string& file, const std::string& outcome = "succeeded");

    // Every machine asks for its commands and runs the scripts it was sent; returns who ran one.
    std::vector<std::string> pollCommands(const std::string& outcome = "applied");

    void report(base::Json entry) const
    {
        base::Json list = base::Json::Array{};

        list.push(std::move(entry));
        UPDRAFT_COMPARE(post(base::Json().set("reports", std::move(list)))["accepted"].asInt(), std::int64_t(1));
    }

    // updraftctl, while the server goes on in this process
    std::pair<int, std::string> ctl(std::vector<std::string> args, const std::string& dir, bool yes = false) const;

private:
    struct Machine
    {
        std::string raw;
        std::string hash;
        std::string version;
        std::vector<std::string> groups;
        fleet::Serials serials;
    };

    base::Json post(const base::Json& body) const
    {
        const auto result = test::Fetch::run("POST", url() + "/v1/report", "", body.dump());

        UPDRAFT_COMPARE(result.status, 200);
        return *base::Json::parse(result.body);
    }

    void state(const Machine& m) const;

    const Publisher& m_pub;
    std::unique_ptr<FleetServer> m_server;
    std::vector<Machine> m_machines;
};
