// Mutated encrypted scripts, machine keys, sealed output and lists of known keys: refused or read, never half of either.
#include "FuzzSupport.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/fleet/Command.h"
#include "updraft/sealed_script/PageReader.h"
#include "updraft/sealed_script/ScriptSealer.h"
#include "updraft/sealed_script/SealedOutput.h"

#include "Test.h"
#include "TestUtil.h"

using namespace updraft;
using namespace updraft::sealed_script;
using base::Crypto;
using base::Json;
using sealed::SealedBox;

class TstFuzzSealed {
public:
    TstFuzzSealed()
    {
        std::string why;
        REQUIRE_MESSAGE(m_machine.load(m_dir.path() + "/desk.key", &why), why);
        m_list = Json::Array{};
        m_list.push(Json().set("id", "aaaa000011112222").set("label", "one").set("key", MachineCard::of(m_machine, "aaaa000011112222").toJson()));
    }

    void commands()
    {
        ::updraft::test::Random rng(0x5EA1);
        fleet::Command c;
        c.id = "c1"; c.account = "alex"; c.serial = 5; c.action = fleet::CommandAction::RunScript;
        c.issued = base::Time::now();
        c.expires = c.issued + std::chrono::hours(1);
        c.script.interpreter = "sh";
        c.script.body = "echo";
        fleet::CommandTarget all;
        all.all = true;
        const auto built = ScriptSealer::seal(c, Recipients::of(m_list, all, KnownMachines(m_dir.path() + "/none")), m_me.secretKey);
        REQUIRE_MESSAGE(built.command, built.error);
        const std::string seed = fleet::CommandCodec::encode(*built.command);
        for (int i = 0; i < kTextIters; ++i) {
            const auto d = fleet::CommandCodec::decode(mutate(rng, seed));
            if (!d || d->sealedScript.empty()) continue;
            UPDRAFT_COMPARE(d->sealedScript.keys.size(), d->machines.size());
            REQUIRE((!d->allMachines && d->hostGroups.empty() && !d->cosign));
            const auto s = ScriptSealer::open(*d, "aaaa000011112222", *SealedBox::keysFor(m_machine.secretKey()), nullptr);
            REQUIRE((!s || s->body == "echo"));   // the script as it was, or none
        }
    }

    void cardsAndKnownKeys()
    {
        ::updraft::test::Random rng(0xCA4D);
        const std::string card = MachineCard::of(m_machine, "aaaa000011112222").toJson().dump(), file = m_dir.path() + "/known.json";
        const std::string known = R"({"machines":{"aaaa000011112222":")" + Crypto::toBase64(m_machine.publicKey()) + "\"}}";
        for (int i = 0; i < kTextIters; ++i) {
            const auto o = Json::parse(mutate(rng, card));
            const auto c = o ? MachineCard::read(*o, "aaaa000011112222") : std::nullopt;
            REQUIRE((!c || c->box == MachineCard::of(m_machine, "aaaa000011112222").box));
            if (i % 10) continue;
            REQUIRE(test::writeFile(file, mutate(rng, known)));
            KnownMachines k(file);
            std::string why;
            if (!k.load(&why)) { REQUIRE(k.all().empty()); REQUIRE(!why.empty()); }
            for (const auto &[m, key] : k.all()) UPDRAFT_COMPARE(key.size(), std::size_t(32));
        }
    }

    void output()
    {
        ::updraft::test::Random rng(0x0077);
        const std::string to = SealedBox::keysFor(m_me.secretKey)->publicKey;
        Json chunks = Json::Array{};
        chunks.push(Json().set("seq", 1).set("stream", "sealed").set("data", SealedOutput::seal({"c1", "aaaa000011112222", 1}, "out", "true words", to, m_machine)));
        chunks.push(Json().set("seq", 2).set("stream", "sealed").set("data", SealedOutput::seal({"c1", "aaaa000011112222", 2}, "end", R"({"outcome":"applied"})", to, m_machine)));
        const std::string seed = Json().set("chunks", chunks).set("final", true).set("more", false).set("outcome", "applied").dump();
        const std::string path = "/admin/commands/c1/output?machine=aaaa000011112222&after=0";
        for (int i = 0; i < kTextIters; ++i) {
            PageReader r([this](const std::string &) { return m_machine.publicKey(); });
            REQUIRE(r.addKey(m_me.secretKey));
            r.expect("c1");
            const auto page = Json::parse(mutate(rng, seed));
            if (!page) continue;
            const Json got = r.read(path, *page);
            for (const Json &c : got["chunks"].array()) UPDRAFT_COMPARE(c["data"].asString(), std::string("true words"));   // nothing invented is shown
            r.read(mutate(rng, path), *page);
        }
    }

private:
    test::TempDir m_dir;
    fleet::MachineKey m_machine;
    Crypto::KeyPair m_me = Crypto::generateKeyPair();
    Json m_list;
};

UPDRAFT_CASE(TstFuzzSealed, commands)
UPDRAFT_CASE(TstFuzzSealed, cardsAndKnownKeys)
UPDRAFT_CASE(TstFuzzSealed, output)
