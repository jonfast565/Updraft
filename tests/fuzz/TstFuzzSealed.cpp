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
            const auto o = SealedLetter::open(m_me.secretKey, "place", bytes);
            REQUIRE((!o.text || (o.mine && *o.text == "true words")));
            REQUIRE(SealedLetter::readers(bytes) <= SealedLetter::kMaxReaders);
        }
    }

    void commands()
    {
        ::updraft::test::Random rng(0x5EA1);
        fleet::Command c;
        c.id = "c1";
        c.account = "alex";
        c.serial = 5;
        c.action = fleet::CommandAction::RunScript;
        c.issued = base::Time::now();
        c.expires = c.issued + std::chrono::hours(1);
        c.script.interpreter = "sh";
        c.script.body = "echo";
        const auto built = ScriptSealer::seal(c, { { kMachine, m_machine.publicKey } }, {}, m_me.secretKey);
        REQUIRE_MESSAGE(built.command, built.error);

        const std::string seed = fleet::CommandCodec::encode(*built.command);
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto d = fleet::CommandCodec::decode(mutate(rng, seed));

            if (!d || d->sealedScript.empty())
            {
                continue;
            }

            REQUIRE((!d->allMachines && d->hostGroups.empty() &&
                     d->machines.size() < SealedLetter::readers(d->sealedScript)));
            const auto s = ScriptSealer::open(*d, m_machine.secretKey, nullptr);
            REQUIRE((!s || s->body == "echo")); // the script as it was, or none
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

            PageReader r(machineKeys);
            REQUIRE(r.addKey(m_me.secretKey));
            r.expect("c1");
            const auto page = Json::parse(mutate(rng, seed));

            if (!page)
            {
                continue;
            }

            const Json got = r.read(path, *page);
            for (const Json& c : got["chunks"].array())
            {
                UPDRAFT_COMPARE(c["data"].asString(), std::string("true words")); // nothing invented is shown
            }

            r.read(mutate(rng, path), *page);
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
            const auto o = SealedFiles::open("c1", kMachine, mutate(rng, seed), m_me.secretKey);
            REQUIRE((!o || (o->archive == "an archive" && o->from({ m_machine.publicKey }))));
        }
    }

private:
    Crypto::KeyPair m_machine = Crypto::generateKeyPair();
    Crypto::KeyPair m_me = Crypto::generateKeyPair();
};

UPDRAFT_CASE(TstFuzzSealed, letters)
UPDRAFT_CASE(TstFuzzSealed, commands)
UPDRAFT_CASE(TstFuzzSealed, output)
UPDRAFT_CASE(TstFuzzSealed, files)
