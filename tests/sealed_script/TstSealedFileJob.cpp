// A file operation for many machines: who can read it, and what of it a fleet server sees and can change.
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/files/Parcel.h"
#include "updraft/fleet/BuildFolder.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet/SealedFileJob.h"
#include "updraft/model/SealedLetter.h"
#include "updraft/sealed_script/ScriptSealer.h"

using namespace updraft;
using namespace updraft::sealed_script;
using base::Crypto;
using base::Json;
using Kind = files::Operation::Kind;

class TstSealedFileJob
{
public:
    void theServerSeesNoName()
    {
        const fleet::Command sent = sealed(send("{shared}/plans"));
        const std::string wire = fleet::CommandCodec::encode(sent);

        for (const char* word : { "report", "plans", "shared", "send" })
        {
            REQUIRE_MESSAGE(!base::Text::contains(wire, word), word);
        }

        std::string why;
        const auto decoded = fleet::CommandCodec::decode(wire, &why);

        REQUIRE_MESSAGE(decoded, why);
        REQUIRE((!decoded->inClear() && decoded->fileJob.op.paths.empty() && decoded->fileJob.key.empty()));
        UPDRAFT_COMPARE(decoded->fileJob.parcel, std::string(32, 'a'));
        UPDRAFT_COMPARE(decoded->fileJob.describe(), std::string("Send files"));

        for (const std::string& key : { m_machine.secretKey, m_me.secretKey })
        {
            const auto opened = ScriptSealer::openFileJob(*decoded, key, &why);

            REQUIRE_MESSAGE(opened, why);
            UPDRAFT_COMPARE(opened->describe(), std::string("Send report.pdf to {shared}/plans"));
            UPDRAFT_COMPARE(opened->key, std::string(files::Parcel::kKey, 'k'));
        }

        REQUIRE(!ScriptSealer::openFileJob(*decoded, Crypto::generateKeyPair().secretKey, &why));
        UPDRAFT_COMPARE(why, std::string("it is sealed to other keys"));

        fleet::Command moved = *decoded;

        moved.id = "another";

        REQUIRE(!ScriptSealer::openFileJob(moved, m_machine.secretKey, &why));

        // another parcel, or none, in the place of the one that was approved
        moved = *decoded;
        moved.fileJob.parcel.clear();
        REQUIRE(!ScriptSealer::openFileJob(moved, m_machine.secretKey, &why));
        UPDRAFT_COMPARE(why, std::string("the files that are sent are missing"));
    }

    // Each machine fills in its own folder.
    void placesAreTheMachines()
    {
        const auto open = [this](std::string_view about, std::string_view letter)
        {
            return SealedLetter::open(m_machine.secretKey, about, letter);
        };

        const fleet::Command sent = sealed(send("{shared}/plans"));
        std::string why;
        std::vector<std::string> seen;

        for (const char* system : { "windows", "macos", "linux" })
        {
            fleet::Command c = sent;

            UPDRAFT_COMPARE(fleet::SealedFileJob::openIn(&c, system, open, &why), std::string());
            REQUIRE(c.fileJob.op.to.ends_with("/plans"));
            seen.push_back(c.fileJob.op.to);
        }

        REQUIRE((seen[0] != seen[1] && seen[1] != seen[2]));

        fleet::Command nowhere = sent;

        UPDRAFT_COMPARE(fleet::SealedFileJob::openIn(&nowhere, "no such system", open, &why), std::string("no-place"));

        fleet::Command broken = sent;

        broken.fileJob.sealed.back() ^= 1;

        UPDRAFT_COMPARE(fleet::SealedFileJob::openIn(&broken, "linux", open, &why), std::string("sealed-key"));
    }

    // What machines give is locked for whoever asked for it, and a person reads all of it first.
    void gettingNamesWhoGetsIt()
    {
        fleet::FileJob job;

        job.op.kind = Kind::Get;
        job.op.paths = { "/etc/hosts" };
        job.back = true;

        const fleet::Command sent = sealed(job);
        std::string why;
        const auto opened = ScriptSealer::openFileJob(sent, m_machine.secretKey, &why);

        REQUIRE_MESSAGE(opened, why);
        UPDRAFT_COMPARE(opened->readers, std::vector<std::string>{ m_me.publicKey });

        fleet::Command other = sent;

        other.fileJob.back = false;

        REQUIRE(!ScriptSealer::openFileJob(other, m_machine.secretKey, &why));
    }

    void whatCantBeIsRefused()
    {
        fleet::CommandTarget target;

        target.machines = { kMachine };

        const auto refusal = [&](const fleet::FileJob& job)
        {
            return fleet::CommandBuilder::buildFileJob(job, target, base::Time::now(), 0, 60).error;
        };

        fleet::FileJob job = send("/srv");

        UPDRAFT_COMPARE(refusal(job), std::string());
        job.op.to = "../srv";
        REQUIRE(!refusal(job).empty());
        job.op.to = "{nowhere}/a";
        REQUIRE(!refusal(job).empty());

        fleet::FileJob many;

        many.op.kind = Kind::Delete;

        for (int i = 0; i < 1000; ++i)
        {
            many.op.paths.push_back("/srv/" + std::string(100, 'x') + std::to_string(i));
        }

        REQUIRE(base::Text::contains(refusal(many), "too many names"));

        for (const char* part :
             {
                 R"({"sealed":""})", R"({"sealed":"AAAA","parcel":"x","size":100000})",
                 R"({"sealed":"AAAA","parcel":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"})",
                 R"({"sealed":"AAAA","back":true,"parcel":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","size":1000})",
                 R"({"sealed":"AAAA","path":"/etc"})", R"([])"
             })
        {
            fleet::FileJob out;
            std::string why;

            REQUIRE_MESSAGE(!fleet::FileJob::read(*Json::parse(part), &out, &why), part);
            REQUIRE(!why.empty());
        }
    }

    // People, and automation, which a machine holds to one folder (fleet::BuildFolder). Never a service.
    void whoMaySendIt()
    {
        test::TestFleet testFleet;

        testFleet.enter("alex", Account::Kind::Person, { "command:file-job" }, "", m_me);
        testFleet.enter("jo", Account::Kind::Person, { "command:run-script" }, "", m_machine);
        UPDRAFT_COMPARE(ScriptSealer::approvers(testFleet.trust(), base::Time::now(), fleet::CommandAction::FileJob),
                        std::vector<std::string>{ m_me.publicKey });

        Account bot;

        bot.id = "bot";
        bot.kind = Account::Kind::Automation;
        bot.may = { "command:file-job" };

        REQUIRE(fleet::Rights::may(bot, fleet::CommandAction::FileJob));
        bot.kind = Account::Kind::Service;
        REQUIRE(!fleet::Rights::may(bot, fleet::CommandAction::FileJob));
    }

    void automationHasOneFolder()
    {
        test::TestFleet fleet;

        fleet.person("alex", { "command:file-job" });
        fleet.automation("bot", { "command:file-job" }, { kMachine });

        fleet::Command c;

        c.action = fleet::CommandAction::FileJob;
        c.fileJob = send("/srv/builds");

        std::string within = "left over";

        c.account = "alex";

        UPDRAFT_COMPARE(fleet::BuildFolder::refusal(fleet.trust(), c, "", &within), std::string());
        UPDRAFT_COMPARE(within, std::string());

        for (const char* who : { "bot", "nobody" }) // whoever isn't known is no person
        {
            c.account = who;
            c.fileJob.op.kind = Kind::Send;
            UPDRAFT_COMPARE(fleet::BuildFolder::refusal(fleet.trust(), c, "", &within),
                            std::string("build-folder-off"));
            UPDRAFT_COMPARE(fleet::BuildFolder::refusal(fleet.trust(), c, "/srv/builds", &within), std::string());
            UPDRAFT_COMPARE(within, std::string("/srv/builds"));

            for (const Kind kind : { Kind::Copy, Kind::Move, Kind::Delete, Kind::Rename, Kind::MakeFolder })
            {
                c.fileJob.op.kind = kind;
                UPDRAFT_COMPARE(fleet::BuildFolder::refusal(fleet.trust(), c, "/srv/builds", &within),
                                std::string("build-folder"));
            }
        }
    }

    // One operation of a queue is a number of one machine.
    void anOperationIsTakenOut()
    {
        fleet::CommandTarget target;

        target.machines = { kMachine };

        fleet::JobControl job;

        job.op = fleet::JobControl::Op::Stop;
        job.operation = 7;

        auto one = fleet::CommandBuilder::buildJob(job, target, base::Time::now(), 0, 60);

        REQUIRE_MESSAGE(one.command, one.error);
        one.command->account = "alex";

        std::string why;
        const auto decoded = fleet::CommandCodec::decode(fleet::CommandCodec::encode(*one.command), &why);

        REQUIRE_MESSAGE(decoded, why);
        UPDRAFT_COMPARE(decoded->job.operation, 7U);
        target.machines.push_back("bbbb000011112222");

        auto two = fleet::CommandBuilder::buildJob(job, target, base::Time::now(), 0, 60);

        REQUIRE(!two.command);
    }

private:
    static inline const std::string kMachine = "aaaa000011112222";

    static fleet::FileJob send(const std::string& to)
    {
        fleet::FileJob job;

        job.op.kind = Kind::Send;
        job.op.paths = { "report.pdf" };
        job.op.to = to;
        job.parcel = std::string(32, 'a');
        job.key = std::string(files::Parcel::kKey, 'k');
        job.size = files::Parcel::pack({}).locked();

        return job;
    }

    fleet::Command sealed(const fleet::FileJob& job) const
    {
        fleet::CommandTarget target;

        target.machines = { kMachine };

        auto built = fleet::CommandBuilder::buildFileJob(job, target, base::Time::now(), 0, 60);

        REQUIRE_MESSAGE(built.command, built.error);
        built.command->account = "alex";
        built = ScriptSealer::seal(*built.command, { { kMachine, m_machine.publicKey } }, {}, m_me.secretKey);
        REQUIRE_MESSAGE(built.command, built.error);
        return *built.command;
    }

    Crypto::KeyPair m_machine = Crypto::generateKeyPair();
    Crypto::KeyPair m_me = Crypto::generateKeyPair();
};

UPDRAFT_CASE(TstSealedFileJob, theServerSeesNoName)
UPDRAFT_CASE(TstSealedFileJob, placesAreTheMachines)
UPDRAFT_CASE(TstSealedFileJob, gettingNamesWhoGetsIt)
UPDRAFT_CASE(TstSealedFileJob, whatCantBeIsRefused)
UPDRAFT_CASE(TstSealedFileJob, whoMaySendIt)
UPDRAFT_CASE(TstSealedFileJob, automationHasOneFolder)
UPDRAFT_CASE(TstSealedFileJob, anOperationIsTakenOut)
