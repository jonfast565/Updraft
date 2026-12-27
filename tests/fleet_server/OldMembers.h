#pragma once
// The real fleet server with its port for old systems, and the real client code on a machine that only pretends to run things.
#include "Operators.h"
#include "SealedScripts.h"
#include "ApprovalBench.h"
#include "TestCatalogue.h"

#include "../legacy/LegacyFixture.h"
#include "../legacy/SocketStream.h"
#include "updraft/certs/MachineVouch.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/legacy/Cli.h"
#include "updraft/model/EnrolCode.h"
#include "updraft/sealed_script/PageReader.h"

#include <string>
#include <vector>

namespace updraft::test
{

using base::Crypto;
using base::Fs;
using base::Json;
using base::Time;
using legacy::Cli;

struct OldBench : ApprovalBench
{
    std::string sam = fleet.person("sam", { "enrol", "protected-settings" });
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

    std::string code()
    {
        const auto c = *EnrolCode::from(Crypto::randomBytes(EnrolCode::kHalf), sam);
        const auto a =
            post("/admin/enrolment/codes", Json()
                                               .set("hash", c.hash())
                                               .set("uses", 1)
                                               .set("until", Time::toIso(Time::now() + std::chrono::hours(24)))
                                               .set("old", true));
        REQUIRE_MESSAGE(a.status == 200, a.text);
        return c.text();
    }

    Json machines() { return s->call("GET", "/admin/enrolment", admin).body["machines"]; }

    certs::EnrolledMachine machine()
    {
        const auto m = certs::EnrolledMachine::read(machines()[0], now(), fleet.root, { sam });
        REQUIRE(m);
        return *m;
    }

    Json settings(const std::string& id)
    {
        return s->call("GET", "/admin/machine-settings/machines/" + id, admin).body;
    }

    void set(const Json& what)
    {
        const auto a = s->call("PUT", "/admin/machine-settings", admin,
                               Json().set("scope", "fleet").set("name", "").set("set", what));
        REQUIRE_MESSAGE(a.status == 200, a.text);
    }

    std::int64_t assign(const char* body)
    {
        const auto a = post("/admin/assignments", Json::parse(body)->set("reach", 1));
        REQUIRE_MESSAGE(a.status == 200, a.text);
        return a.body["id"].asInt();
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
        const auto a = post("/admin/machine-settings/signed", Json().set("files", files));
        REQUIRE_MESSAGE(a.status == 200, a.text);
    }
};

struct OldPc
{
    FakeMachine m;
    std::string folder, line; // `line`: all that went over the network
    int code = -1;
    std::string output, error;
    legacy::View view;
    std::vector<std::string> sent; // each connection's bytes, both ways

    OldPc(OldBench& b, const std::string& name, const std::string& enrolCode, Json more = Json::Object{})
        : folder(b.dir.path() + "/" + name)
    {
        m.name = name;
        m.time = Time::now();
        m.onConnect = [this](const std::string& server, int port, std::string* why)
        {
            return SocketStream::to(server, port, why, &line,
                                    [this]
                                    {
                                        return m.goesOn();
                                    });
        };

        REQUIRE(Fs::makeDirs(folder));
        more.set("root_certificate", Crypto::toBase64(b.fleet.root.front().der()))
            .set("source", Json().set("url", b.url() + "/updates"));
        more.set("report", Json().set("url", b.url()).set("telemetry", true).set("commands", true));

        if (!enrolCode.empty())
        {
            more.set("enrol_code", enrolCode);
        }

        REQUIRE(Fs::writeFileAtomic(folder + "/config.jsn", more.dump()));
    }

    int run(const std::vector<std::string>& args = { "check" })
    {
        Cli cli(m, folder);
        code = cli.run(args);
        output = cli.output();
        error = cli.error();
        view = cli.view();
        m.time += std::chrono::seconds(2);
        m.uptime += 2;
        return code;
    }

    std::string fact(const std::string& name) const
    {
        for (const auto& [n, v] : view.facts)
        {
            if (n == name)
            {
                return v;
            }
        }

        return {};
    }

    Json state() const
    {
        return Json::parse(Fs::readFile(folder + "/state.jsn", 1 << 22).value_or("")).value_or(Json());
    }

    std::string config() const { return Fs::readFile(folder + "/config.jsn", 1 << 20).value_or(""); }
};

// Kim, who may do everything a person may, gives orders to `machine` and reads what comes back, as the console does.
struct OrdersBench : OldBench
{
    std::string kim, machine;
    std::int64_t serial = std::chrono::duration_cast<std::chrono::seconds>(Time::now().time_since_epoch()).count();

    OrdersBench()
        : kim(fleet.person("kim", Operator::everything().rights(), "Kim"))
    {
        publishFleet();
    }

    fleet::Command command(fleet::CommandAction action)
    {
        fleet::Command c;
        c.id = "c-" + std::to_string(++serial);
        c.account = "kim";
        c.serial = serial;
        c.issued = std::chrono::floor<std::chrono::seconds>(Time::now()) - std::chrono::minutes(1);
        c.expires = c.issued + std::chrono::hours(12);
        c.action = action;
        c.machines = { machine };
        return c;
    }

    fleet::Command script(const std::string& body, const std::string& interpreter = "cmd")
    {
        fleet::Command c = command(fleet::CommandAction::RunScript);
        c.script.interpreter = interpreter;
        c.script.body = body;
        return SealedScripts::of(c, { { machine, OldBench::machine().key } }, kim);
    }

    std::string send(const fleet::Command& c)
    {
        const auto a = post("/admin/commands", *Json::parse(fleet::CommandSigner::sign(c, kim)));
        REQUIRE_MESSAGE(a.status == 200, a.text);
        return c.id;
    }

    // "applied", "refused old-system"
    std::string result(const std::string& id)
    {
        const Json known = s->call("GET", "/admin/commands/" + id + "/machines", admin).body;
        for (const Json& m : known["machines"].array())
        {
            if (m["machine"].asString() == machine)
            {
                return m["outcome"].asString() + (m["code"].asString().empty() ? "" : " " + m["code"].asString());
            }
        }

        return "nothing";
    }

    std::string outputOf(const std::string& id, std::int64_t after = 0) const
    {
        return "/admin/commands/" + id + "/output?machine=" + machine + "&after=" + std::to_string(after);
    }

    Json output(const std::string& id, std::int64_t after = 0)
    {
        return s->call("GET", outputOf(id, after), admin).body;
    }

    Json read(const std::string& id, const std::string& secret)
    {
        sealed_script::PageReader reader(
            [this](const std::string&)
            {
                return std::vector<std::string>{ OldBench::machine().key };
            });
        reader.addKey(secret);
        return reader.read(outputOf(id), output(id));
    }

    static std::string text(const Json& page)
    {
        std::string out;

        for (const Json& c : page["chunks"].array())
        {
            out += c["data"].asString();
        }

        return out;
    }

    // The sealed archive of a collect command, as BundleReader takes it.
    std::string files(const std::string& id)
    {
        std::string base64;

        std::int64_t after = 0;
        for (Json page = Json().set("more", true); page["more"].asBool(); after = page["next"].asInt())
        {
            page = output(id, after);

            for (const Json& c : page["chunks"].array())
            {
                if (c["stream"].asString() == "file")
                {
                    base64 += c["data"].asString();
                }
            }
        }

        return base64;
    }
};

} // namespace updraft::test
