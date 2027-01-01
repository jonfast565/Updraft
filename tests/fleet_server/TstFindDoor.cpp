// The fleet server answers who looks for it: only its own fleet, with an address that works, and with its papers for
// a machine that has nothing but a code.
#include "FindBench.h"
#include "updraft/discover/Answer.h"
#include "updraft/discover/FleetPapers.h"
#include "updraft/discover_net/Seeker.h"
#include "updraft/model/KeyFingerprint.h"

using namespace updraft;
using namespace updraft::discover;
using test::FindBench;
using base::Crypto;
using base::Json;
using base::Time;

namespace
{

std::string fresh()
{
    return Crypto::randomBytes(Question::kRandom);
}

}

class TstFindDoor
{
public:
    void itsOwnFleetFindsIt()
    {
        FindBench bench;
        const Trust trust = bench.fleet.trust();
        const auto found = bench.ask(Question::fleet(fresh(), trust.home()));

        REQUIRE(found.size() == 1);
        UPDRAFT_COMPARE(found[0].problem(trust, "0123456789abcdef", Time::now()), std::string());
        UPDRAFT_COMPARE(found[0].place().url, bench.local(bench.s->server().port()));
        UPDRAFT_COMPARE(found[0].place().old, bench.local(bench.s->server().oldClientsPort()));
        UPDRAFT_COMPARE(found[0].about().name, bench.fleet.root.front().name());
        REQUIRE(bench.ask(Question::fleet(fresh(), Crypto::randomBytes(32)), 300).empty());

        const auto any = bench.ask(Question::any(fresh()));

        REQUIRE(any.size() == 1);
        UPDRAFT_COMPARE(any[0].about().fleet, KeyFingerprint::of(trust.home()));
    }

    void aProxyIsNamed()
    {
        FindBench bench;

        bench.s->stop();
        bench.open("127.0.0.1", "https://fleet.example.com/");

        const auto found = bench.ask(Question::any(fresh()));

        REQUIRE(found.size() == 1);
        UPDRAFT_COMPARE(found[0].place().url, std::string("https://fleet.example.com"));
        REQUIRE(found[0].place().tls.empty());
        REQUIRE(!FindDoor::problem({ true, 0, "http://fleet.example.com" }).empty());
        REQUIRE(!FindDoor::problem({ true, 0, "https://fleet.example.com/x" }).empty());
    }

    void aCodeIsEnoughToFindAndKnowTheFleet()
    {
        FindBench bench;
        const auto code = bench.codeFor(bench.fleet.root.front().der());
        const auto found = bench.ask(Question::code(fresh(), code.hash()));

        REQUIRE(found.size() == 1);
        REQUIRE(found[0].knows(code.hash()));

        for (const std::string& door : { found[0].place().url, found[0].place().old })
        {
            const auto papers = bench.papers(door, code.hash());

            REQUIRE(papers);

            const std::string root = papers->rootFor(code);

            REQUIRE(root == bench.fleet.root.front().der());

            Trust trust = certs::Certificate::trustIn(*certs::Certificate::parse(root, nullptr));
            std::string why;

            REQUIRE_MESSAGE(trust.take(papers->trust, papers->signature, &why, papers->chain) == Trust::Taken::Changed,
                            why);
            UPDRAFT_COMPARE(found[0].problem(trust, "0123456789abcdef", Time::now()), std::string());
            REQUIRE(!bench.papers(door, std::string(64, '0')));
        }

        const auto other = EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), bench.sam);

        REQUIRE(bench.ask(Question::code(fresh(), other->hash()), 300).empty());
    }

    void aCodeWithoutTheRootSaysSo()
    {
        FindBench bench;
        const auto code = *EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), bench.sam);
        const auto made = bench.post("/admin/enrollment/codes", // as consoles made them before 0.41
                                     base::Json()
                                         .set("hash", code.hash())
                                         .set("uses", 1)
                                         .set("until", Time::toIso(Time::now() + std::chrono::hours(24))));

        REQUIRE_MESSAGE(made.status == 200, made.text);

        const auto papers = bench.papers(bench.local(bench.s->server().port()), code.hash());

        REQUIRE(papers);
        REQUIRE(papers->check.empty());
        REQUIRE(papers->rootFor(code).empty());
    }

    void withoutAnAccountItSaysWhy()
    {
        test::AccountsServer server;
        server.options().find.on = true;
        server.options().find.port = 0;

        server.start();
        REQUIRE(server.server().findPort() == 0);
        REQUIRE(server.server().findProblem().find("approve-as") != std::string::npos);
    }
};

UPDRAFT_CASE(TstFindDoor, itsOwnFleetFindsIt)
UPDRAFT_CASE(TstFindDoor, aProxyIsNamed)
UPDRAFT_CASE(TstFindDoor, aCodeIsEnoughToFindAndKnowTheFleet)
UPDRAFT_CASE(TstFindDoor, aCodeWithoutTheRootSaysSo)
UPDRAFT_CASE(TstFindDoor, withoutAnAccountItSaysWhy)
