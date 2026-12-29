// +--------------------------------------------------------------------------------------------------+
// | File:        Rig.h                                                                               |
// | Description: A fleet server in process with reporting machines, for running updraftctl against   |
// |              their results.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "Output.h"
#include "support/Fetch.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/TempDir.h"
#include "support/TestAdmin.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"

#include <memory>
#include <set>

using namespace updraft;

class Rig
{
public:
    test::TempDir dir;
    test::Operator pat = test::Operator::everything("Pat");
    test::TestFleet fleet = test::Operators::fleet({ &pat });
    base::Environment env = base::Environment::system();
    std::unique_ptr<FleetServer> server;
    std::uint16_t port = 0;
    std::int64_t serial = 0;
    int known = 0;                         // machines that have reported
    mutable std::set<std::string> scripts; // whose output is encrypted

    Rig()
    {
        REQUIRE(base::Fs::writeFileAtomic(key(), base::Crypto::toBase64(pat.pair.secretKey)));
        fleet.account(pat.id()).may.emplace_back(Right::kEnrol);
        fleet.tell(dir.path(), &env);
        start();
    }

    std::string key() const { return dir.path() + "/key"; }

    void start();

    std::string url() const { return "http://127.0.0.1:" + std::to_string(port); }

    static std::string id(int n) { return "00112233aabbcc0" + std::to_string(n); }

    void report(const base::Json& entry) const;

    void machines(int n);

    std::string send(fleet::CommandAction action, const std::string& product = {}, const std::string& version = {});

    void finish(const std::string& command, int n, int exitCode, const std::string& text) const;

    void answer(const std::string& command, int n, const std::string& outcome, const std::string& code,
                bool final) const;

    std::vector<std::string> args(std::vector<std::string> a) const;

    Output ctl(std::vector<std::string> a) const;

    std::string onlyCommand() const // the newest one the server has
    {
        const auto result = test::Fetch::run("GET", url() + "/admin/commands", ::updraft::test::TestAdmin::kToken);

        return (*base::Json::parse(result.body))["commands"][0]["id"].asString();
    }
};
