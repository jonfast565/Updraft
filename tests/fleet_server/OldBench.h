// +--------------------------------------------------------------------------------------------------+
// | File:        OldBench.h                                                                          |
// | Description: A fleet server that hands software and updates to clients for old systems, with a   |
// |              catalogue of its own.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ApprovalBench.h"
#include "support/TestCatalogue.h"
#include "updraft/certs/EnrolledMachine.h"
#include "updraft/model/EnrollCode.h"

#include <string>

// The real fleet server with its port for old systems, and the real client code on a machine that only pretends to run
// things.

namespace updraft::test
{

using base::Crypto;
using base::Fs;
using base::Json;
using base::Time;

struct OldBench : ApprovalBench
{
    std::string sam = fleet.person("sam", { "enroll", "protected-settings" });
    std::string gwen = fleet.person("gwen", { "grant", "software" });

    OldBench()
    {
        oldClientsPort = 0;
        open();
        admit();
        publishFleet();
        REQUIRE(change(promote("1.0.0")).status == 200);
        offer("app", TestCatalogue::vendor());
    }

    // The catalogue, as a person who may do so signs it; each change is published at once.
    TestCatalogue software;

    void offer(const std::string& id, Grant g, const std::function<void(Catalog::Package&)>& with = {})
    {
        software.offer(id, std::move(g), gwen, justNow(), with);
        publishCatalogue();
    }

    void withdraw(const std::string& id)
    {
        software.drop(id);
        publishCatalogue();
    }

    void publishCatalogue()
    {
        const auto [text, sig] = software.next(gwen, justNow());

        REQUIRE((Fs::writeFileAtomic(updates + "/catalog.json", text) &&
                 Fs::writeFileAtomic(updates + "/catalog.json.sig", sig)));
    }

    static base::TimePoint justNow()
    {
        return std::chrono::floor<std::chrono::seconds>(Time::now()) - std::chrono::minutes(1);
    }

    std::string url() { return "http://127.0.0.1:" + std::to_string(s->server().oldClientsPort()); }

    // `vouches`: for the server as it is now, as the console does where the trust file says nothing of it.
    std::string code(bool vouches = false)
    {
        const auto currentCode = *EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), sam);
        Json body = Json()
                        .set("hash", currentCode.hash())
                        .set("uses", 1)
                        .set("until", Time::toIso(Time::now() + std::chrono::hours(24)))
                        .set("root", EnrollCode::rootCheck(currentCode.secret(), fleet.root.front().der()))
                        .set("old", true);

        if (vouches)
        {
            const VouchedServer server = present();

            body.set("server", Json()
                                   .set("account", server.account)
                                   .set("check", EnrollCode::serverCheck(currentCode.secret(), server)));
        }

        const auto answer = post("/admin/enrollment/codes", body);

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
        return currentCode.text();
    }

    VouchedServer present()
    {
        const Json server = s->call("GET", "/admin/enrollment", admin).body["server"];
        return
        {
            server["account"].asString(),
            Crypto::fromBase64(server["key"].asString(), Crypto::kPublicKeyBytes).value_or("")
        };
    }

    // The same server with an account and a key that the trust file has never heard of.
    void becomeUnknown()
    {
        s->stop();
        approveAs = "server-new";
        keys = dir.path() + "/new-key";
        open();
    }

    Json machines() { return s->call("GET", "/admin/enrollment", admin).body["machines"]; }

    certs::EnrolledMachine machine()
    {
        const auto readMachine = certs::EnrolledMachine::read(machines()[0], now(), fleet.root, { sam });

        REQUIRE(readMachine);
        return *readMachine;
    }

    Json settings(const std::string& id)
    {
        return s->call("GET", "/admin/machine-settings/machines/" + id, admin).body;
    }

    void set(const Json& what)
    {
        const auto answer = s->call("PUT", "/admin/machine-settings", admin,
                                    Json().set("scope", "fleet").set("name", "").set("set", what));

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
    }

    std::int64_t assign(const char* body)
    {
        const auto answer = post("/admin/assignments", Json::parse(body)->set("reach", 1));

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
        return answer.body["id"].asInt();
    }

    void sign() // what waits for a person
    {
        Json files = Json::Array{};

        const Json waiting = s->call("GET", "/admin/machine-settings/waiting", admin).body["files"];
        for (const Json& one : waiting.array())
        {
            files.push(Json()
                           .set("file", one["file"])
                           .set("signature", Signatures::file(DocumentKind::Settings, one["file"].asString(), sam)));
        }

        REQUIRE(files.size() > 0);

        const auto answer = post("/admin/machine-settings/signed", Json().set("files", files));

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
    }
};

} // namespace updraft::test
