// +--------------------------------------------------------------------------------------------------+
// | File:        Honest.h                                                                            |
// | Description: A fleet that wants two people, with a truthful server that holds their commands for |
// |              one machine.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../../apps/updraft-fleet-server/FleetServer.h"
#include "Answer.h"
#include "support/Fetch.h"
#include "support/Operator.h"
#include "support/TestAdmin.h"
#include "support/TestUtil.h"
#include "TwoPeopleMachine.h"

#include <memory>
#include <string>

struct Honest : TwoPeopleMachine
{
    std::unique_ptr<FleetServer> server;

    // The server checks what it takes in against the same trust file, unless the machines are ahead of it.
    bool init(bool knowsTrust = true);

    void tellServer() const
    {
        REQUIRE(writeFile(f.root + "/updates/trust.json", f.fleet.json()));
        REQUIRE(writeFile(f.root + "/updates/trust.json.sig", f.fleet.sig()));
    }

    std::string url() const { return "http://127.0.0.1:" + std::to_string(server->port()); }

    Answer call(const std::string& method, const std::string& path, const std::string& body = {}) const
    {
        const auto result = test::Fetch::run(method, url() + path, ::updraft::test::TestAdmin::kToken, body);

        return { result.status, base::Json::parse(result.body).value_or(base::Json()) };
    }

    static std::string first(fleet::Command c, const test::Operator& by)
    {
        c.account = by.id();
        return base::Json()
            .set("envelope", *base::Json::parse(fleet::CommandSigner::approveFirst(c, by.pair.secretKey)))
            .dump();
    }

    Answer pushFirst(const fleet::Command& c, const test::Operator& by) const
    {
        return call("POST", "/admin/pending", first(c, by));
    }

    // The second person, through the review they would see.
    Answer approve(const std::string& id, const test::Operator& by) const;

    base::Json result(const std::string& id) const
    {
        return call("GET", "/admin/commands/" + id + "/machines").body["machines"][0];
    }

    std::size_t waiting() const { return call("GET", "/admin/pending").body["pending"].size(); }
};
