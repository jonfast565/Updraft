// +--------------------------------------------------------------------------------------------------+
// | File:        FileJobRig.h                                                                        |
// | Description: An agent whose owner allows file operations, a fleet server with a shelf, and the   |
// |              person who sends and gets files.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CommandRig.h"
#include "support/Answered.h"
#include "support/CtlSession.h"
#include "support/Fetch.h"
#include "support/Process.h"
#include "support/TempDir.h"
#include "support/TestMachines.h"
#include "support/Wait.h"
#include "TestEngine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Environment.h"
#include "updraft/files/Parcel.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/MachineLetter.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include <map>
#include <memory>

// An agent whose owner allows file operations, a fleet server with a shelf, and the person who sends and gets files.
struct FileJobRig : CommandRig
{
    using Json = ::updraft::base::Json;
    using Crypto = ::updraft::base::Crypto;
    using Parcel = files::Parcel;
    using Kind = files::Operation::Kind;

    explicit FileJobRig(const ::updraft::test::TempDir& place)
        : CommandRig(withShelf(place.filePath("shelf"))),
          folder(place.filePath("machine")),
          shelf(place.filePath("shelf"))
    {
        f.fleet.account(f.publisher.id()).may.push_back(Right::kEnroll);
        REQUIRE(init());
        REQUIRE(::updraft::base::Fs::makeDirs(folder));

        std::error_code ec;

        folder = ::updraft::base::Fs::utf8(std::filesystem::canonical(::updraft::base::Fs::path(folder), ec));
        cfg.files.enabled = true;
        cfg.files.change = true;
    }

    static FleetServer::Options withShelf(const std::string& folder)
    {
        auto options = serverOptions();

        options.files.folder = folder;
        options.files.keepFree = 0;
        options.http.maxRequest = 4 << 20;
        options.keepBodies = false;

        return options;
    }

    // Leaves these files on the shelf, as a console does; the operation that fetches them.
    fleet::FileJob sending(const std::map<std::string, std::string>& files, const std::string& to) const
    {
        fleet::FileJob job;
        std::vector<files::Item> items;

        for (const auto& [name, text] : files)
        {
            items.push_back({ name, false, text.size(), 1'700'000'000'000 });
            job.op.paths.push_back(name);
        }

        const Parcel parcel = Parcel::pack(items);
        std::string plain = parcel.list();

        for (const auto& [name, text] : files)
        {
            plain += text + Parcel::mark("");
        }

        job.op.kind = Kind::Send;
        job.op.to = to;
        job.key = Crypto::randomBytes(Parcel::kKey);
        job.parcel = Crypto::toHex(Crypto::randomBytes(16));
        job.size = parcel.locked();

        const Json about = Json().set("name", job.parcel).set("size", std::int64_t(job.size));

        REQUIRE(ask("POST", "/admin/files", about.dump()).status == 200);

        for (std::uint64_t chunk = 0; chunk * Parcel::kPlain < plain.size(); ++chunk)
        {
            const std::string box = Parcel::lock(std::string_view(plain).substr(chunk * Parcel::kPlain, Parcel::kPlain),
                                                 chunk, job.size, job.key);

            REQUIRE(ask("PUT", "/admin/files/" + job.parcel + "/" + std::to_string(chunk), box).status == 200);
        }

        return job;
    }

    fleet::FileJob doing(Kind kind, const std::vector<std::string>& paths, const std::string& to = {}) const
    {
        fleet::FileJob job;

        job.op.kind = kind;
        job.op.paths = paths;
        job.op.to = to;
        job.back = kind == Kind::Get;

        return job;
    }

    const std::string& key() const { return botKey.empty() ? f.keys.secretKey : botKey; }

    void byAutomation() // from here on
    {
        botKey = f.fleet.automation("bot", { "command:file-job" }, { me },
                                    ::updraft::base::Time::now() - std::chrono::minutes(5));
        ++f.fleet.file.serial;
        f.publishTrust();
        cfg.automationEnabled = true;
    }

    std::string order(const fleet::FileJob& job) // its id
    {
        fleet::CommandTarget target;

        target.machines = { me };

        auto built = fleet::CommandBuilder::buildFileJob(job, target, ::updraft::base::Time::now(), serial, 60);

        REQUIRE_MESSAGE(built.command, built.error);
        built.command->account = botKey.empty() ? f.publisher.id() : "bot";
        built.command->serial = ++serial; // as the other commands of the rig
        built = sealed_script::ScriptSealer::seal(
            *built.command, { { me, ::updraft::test::TestMachines::keyOf(server, me) } }, {}, key());
        REQUIRE_MESSAGE(built.command, built.error);

        const auto answer = ask("POST", "/admin/commands", fleet::CommandSigner::sign(*built.command, key()));

        REQUIRE_MESSAGE(answer.status == 200, answer.body);
        return built.command->id;
    }

    bool over(AgentEngine& e, const std::string& id)
    {
        const auto isFinal = [&]
        {
            return result(id)["final"].asBool();
        };

        return until(e, isFinal);
    }

    std::string outcome(const std::string& id) const
    {
        const Json r = result(id);

        return r["outcome"].asString() + "/" + r["code"].asString();
    }

    // What a machine's letter says to the person; "" with the reason logged.
    std::string opened(const std::string& about, const std::string& base64)
    {
        const auto letter = Crypto::fromBase64Up(base64, 1 << 20).value_or("");

        const auto with = [this](std::string_view a, std::string_view l)
        {
            return SealedLetter::open(f.keys.secretKey, a, l);
        };

        std::string why;
        const auto text =
            fleet::MachineLetter::open(about, letter, with, ::updraft::test::TestMachines::keyOf(server, me), &why);

        INFO(why);
        CHECK(text);
        return text.value_or("");
    }

    Json queue() // as the person reads it without a session
    {
        const Json told = Json::parse(ask("GET", "/admin/file-queue/" + me).body).value_or(Json());

        return told["sealed"].asString().empty()
                   ? Json()
                   : Json::parse(opened(fleet::MachineLetter::aboutQueue(me), told["sealed"].asString()))
                         .value_or(Json());
    }

    ::updraft::test::Fetch::Answer ask(const std::string& method, const std::string& path,
                                       const std::string& body = {}) const
    {
        return ::updraft::test::Fetch::run(method, "http://127.0.0.1:" + std::to_string(server.port()) + path,
                                           ::updraft::test::TestAdmin::kToken, body);
    }

    // updraftctl fleet with these arguments, as the person: its exit code and everything it says.
    std::pair<int, std::string> ctl(std::vector<std::string> args) const
    {
        const std::string key = f.root + "/person.key";

        REQUIRE(writeFile(key, Crypto::toBase64(f.keys.secretKey)));
        ::updraft::test::CtlSession::use(::updraft::test::TestAdmin::kToken);

        ::updraft::base::Environment env = ::updraft::base::Environment::system();
        ::updraft::test::Process process;

        env.remove("UPDRAFT_APPROVAL_KEY");
        f.fleet.tell(f.root, &env);
        process.setProcessEnvironment(env);
        args.insert(args.begin(), "fleet");

        for (const std::string& x :
        {
            std::string("--server"), "http://127.0.0.1:" + std::to_string(server.port()),
            std::string("--key"), key
        })
        {
            args.push_back(x);
        }

        const auto call = ::updraft::test::Answered::yes(UPDRAFTCTL_EXE, args);

        process.start(call.program, call.args);

        const auto done = [&]
        {
            return process.state() == ::updraft::test::Process::NotRunning;
        };

        ::updraft::test::Wait::waitFor(done, 60000);
        return { process.exitCode(), std::string(process.readAllStandardOutput() + process.readAllStandardError()) };
    }

    std::string text(const std::string& name) const
    {
        return ::updraft::base::Fs::readFile(folder + "/" + name, 1 << 26).value_or("(none)");
    }

    std::string botKey; // "": the person approves
    std::string folder; // on the machine
    std::string shelf;
};
