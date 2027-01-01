// Mutated letters, encrypted scripts and sealed output: refused or read, never half of either.
#include "FuzzSupport.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/SealedFiles.h"
#include "updraft/model/SealedOutput.h"
#include "updraft/model/Signature.h"
#include "updraft/sealed_script/PageReader.h"
#include "updraft/sealed_script/ScriptSealer.h"

using namespace updraft;
using namespace updraft::sealed_script;
using base::Crypto;
using base::Json;

namespace
{

const std::string kMachine = "aaaa000011112222";

}

class TstFuzzSealed
{
public:
    void letters()
    {
        ::updraft::test::Random rng(0x1E77);
        const std::string seed =
            SealedLetter::seal({ m_machine.publicKey, m_me.publicKey }, "place", "true words", Crypto::randomBytes(32));

        REQUIRE(SealedLetter::open(m_me.secretKey, "place", seed).text == "true words");

        for (int i = 0; i < kBinaryIters; ++i)
        {
            const std::string bytes = mutate(rng, seed);
            const auto opened = SealedLetter::open(m_me.secretKey, "place", bytes);

            REQUIRE((!opened.text || (opened.mine && *opened.text == "true words")));
            REQUIRE(SealedLetter::readers(bytes) <= SealedLetter::kMaxReaders);
        }
    }

    void fileJobs()
    {
        ::updraft::test::Random rng(0xF11E);
        fleet::Command command;

        command.id = "c1";
        command.account = "alex";
        command.serial = 5;
        command.action = fleet::CommandAction::FileJob;
        command.issued = base::Time::now();
        command.expires = command.issued + std::chrono::hours(1);
        command.fileJob.op.kind = files::Operation::Kind::Delete;
        command.fileJob.op.paths = { "/srv/a" };

        const auto built = ScriptSealer::seal(command, { { kMachine, m_machine.publicKey } }, {}, m_me.secretKey);

        REQUIRE_MESSAGE(built.command, built.error);

        const std::string seed = fleet::CommandCodec::encode(*built.command);
        const std::string letter = built.command->fileJob.letter();
        for (int i = 0; i < kTextIters; ++i)
        {
            fleet::FileJob job = built.command->fileJob;
            if (job.readLetter(mutate(rng, letter), nullptr))
            {
                REQUIRE(job.op.problemAnywhere().empty());
            }

            const auto decoded = fleet::CommandCodec::decode(mutate(rng, seed));

            if (!decoded || decoded->action != fleet::CommandAction::FileJob)
            {
                continue;
            }

            const auto opened = ScriptSealer::openFileJob(*decoded, m_machine.secretKey, nullptr);

            REQUIRE((!opened || opened->op.paths == std::vector<std::string>{ "/srv/a" }));
        }
    }

    void commands()
    {
        ::updraft::test::Random rng(0x5EA1);
        fleet::Command command;
        command.id = "c1";
        command.account = "alex";
        command.serial = 5;
        command.action = fleet::CommandAction::RunScript;
        command.issued = base::Time::now();
        command.expires = command.issued + std::chrono::hours(1);
        command.script.interpreter = "sh";
        command.script.body = "echo";
        const auto built = ScriptSealer::seal(command, { { kMachine, m_machine.publicKey } }, {}, m_me.secretKey);

        REQUIRE_MESSAGE(built.command, built.error);

        const std::string seed = fleet::CommandCodec::encode(*built.command);
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto decoded = fleet::CommandCodec::decode(mutate(rng, seed));

            if (!decoded || decoded->sealedScript.empty())
            {
                continue;
            }

            REQUIRE((!decoded->allMachines && decoded->hostGroups.empty() &&
                     decoded->machines.size() < SealedLetter::readers(decoded->sealedScript)));

            const auto opened = ScriptSealer::open(*decoded, m_machine.secretKey, nullptr);

            REQUIRE((!opened || opened->body == "echo")); // the script as it was, or none
        }
    }

    void output()
    {
        ::updraft::test::Random rng(0x0077);

        const auto sign = [this](std::string_view t)
        {
            return Signature::make(DocumentKind::Output, t, m_machine.secretKey)->signature;
        };

        Json chunks = Json::Array{};

        chunks.push(Json()
                        .set("seq", 1)
                        .set("stream", "sealed")
                        .set("data", SealedOutput::seal({ "c1", kMachine, 1 }, "out", "true words", { m_me.publicKey },
                                                        sign, SealedLetter::random())));
        chunks.push(Json()
                        .set("seq", 2)
                        .set("stream", "sealed")
                        .set("data", SealedOutput::seal({ "c1", kMachine, 2 }, "end", R"({"outcome":"applied"})",
                                                        { m_me.publicKey }, sign, SealedLetter::random())));

        const std::string seed = Json()
                                     .set("action", "run-script")
                                     .set("chunks", chunks)
                                     .set("final", true)
                                     .set("more", false)
                                     .set("outcome", "applied")
                                     .dump();
        const std::string path = "/admin/commands/c1/output?machine=" + kMachine + "&after=0";
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto machineKeys = [this](const std::string&)
            {
                return std::vector<std::string>{ m_machine.publicKey };
            };

            PageReader reader(machineKeys);

            REQUIRE(reader.addKey(m_me.secretKey));
            reader.expect("c1");

            const auto page = Json::parse(mutate(rng, seed));

            if (!page)
            {
                continue;
            }

            const Json got = reader.read(path, *page);
            for (const Json& c : got["chunks"].array())
            {
                UPDRAFT_COMPARE(c["data"].asString(), std::string("true words")); // nothing invented is shown
            }

            reader.read(mutate(rng, path), *page);
        }
    }

    void files()
    {
        ::updraft::test::Random rng(0xF11E);

        const auto sign = [this](std::string_view t)
        {
            return Signature::make(DocumentKind::Output, t, m_machine.secretKey)->signature;
        };

        const std::string seed =
            SealedFiles::seal("c1", kMachine, "an archive", { m_me.publicKey }, sign, SealedLetter::random());
        for (int i = 0; i < kBinaryIters; ++i)
        {
            const auto currentFiles = SealedFiles::open("c1", kMachine, mutate(rng, seed), m_me.secretKey);

            REQUIRE((!currentFiles ||
                     (currentFiles->archive == "an archive" && currentFiles->from({ m_machine.publicKey }))));
        }
    }

private:
    Crypto::KeyPair m_machine = Crypto::generateKeyPair();
    Crypto::KeyPair m_me = Crypto::generateKeyPair();
};

UPDRAFT_CASE(TstFuzzSealed, letters)
UPDRAFT_CASE(TstFuzzSealed, fileJobs)
UPDRAFT_CASE(TstFuzzSealed, commands)
UPDRAFT_CASE(TstFuzzSealed, output)
UPDRAFT_CASE(TstFuzzSealed, files)
