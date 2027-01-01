// What the console and updraftctl find: the servers on this network, which of them is the fleet's, and where one is
// that has got another address.
#include "FindBench.h"
#include "FindCommand.h"
#include "Looking.h"
#include "updraft/base/Text.h"
#include "updraft/fleet_find/FleetFinder.h"
#include "updraft/io/Detours.h"

#include <sstream>

using namespace updraft;
using base::Fs;
using base::Json;
using base::Text;
using discover::Question;
using fleet_find::FleetFinder;

class TstFoundServers
{
public:
    void onlyItsOwnFleetIsProven()
    {
        Looking bench;
        FleetFinder finder(bench.file, bench.known, bench.seek());

        auto all = finder.look();

        REQUIRE((all.size() == 1 && !all[0].proven && !all[0].name.empty() && all[0].url == bench.home()));
        REQUIRE(!finder.seek("https://fleet.example.com")); // without a root nobody is believed

        bench.knowRoot(); // and nothing but the root: the trust file comes from the server, and is checked
        all = finder.look();
        REQUIRE((all.size() == 1 && all[0].proven));
        REQUIRE(bench.known.trust().file());

        // A root of somebody else
        keys::KnownFleet other{ std::string() };
        std::string why;
        const auto root =
            certs::Issuer::makeRoot("Others", base::Crypto::generateKeyPair().secretKey,
                                    { base::Time::now(), base::Time::now() + std::chrono::hours(24) }, &why);

        REQUIRE_MESSAGE(root, why);
        REQUIRE(other.setRoot(*root, &why));

        FleetFinder stranger({}, other, bench.seek());

        all = stranger.look();
        REQUIRE((all.size() == 1 && !all[0].proven));
        REQUIRE(!stranger.seek(bench.home()));
    }

    void aMovedServerIsReachedAtItsOldAddress()
    {
        Looking bench;

        bench.knowRoot();

        const std::string before = bench.move();

        {
            FleetFinder finder(bench.file, bench.known, bench.seek());

            REQUIRE(finder.seek(before));
            UPDRAFT_COMPARE(finder.placeOf(before), bench.home());
            REQUIRE(!Fs::existsAny(bench.file)); // not before it worked
            finder.worked(before);
            REQUIRE(Fs::existsAny(bench.file));
        }

        io::Detours::clear(before);

        FleetFinder next(bench.file, bench.known, bench.seek());

        next.restore();
        UPDRAFT_COMPARE(next.placeOf(before), bench.home());
        REQUIRE(io::Detours::forUrl(before + "/admin/sign-in"));
        io::Detours::clear(before);

        // Somebody who doesn't know that fleet goes nowhere with it.
        keys::KnownFleet none{ std::string() };
        FleetFinder other(bench.file, none, bench.seek());

        other.restore();
        REQUIRE(!io::Detours::forUrl(before + "/admin/sign-in"));
    }

    void updraftctlSaysIt()
    {
        Looking bench;
        FleetFinder finder(bench.file, bench.known, bench.seek());
        std::ostringstream out;
        std::ostringstream err;

        UPDRAFT_COMPARE(FindCommand::run({}, finder, out, err), 0);
        REQUIRE_MESSAGE((Text::contains(out.str(), bench.home()) && Text::contains(out.str(), "not proven")),
                        out.str());
        bench.knowRoot();
        out.str({});
        UPDRAFT_COMPARE(FindCommand::run({ "--json" }, finder, out, err), 0);

        const auto json = Json::parse(out.str());

        REQUIRE((json && json->size() == 1 && json->array()[0]["proven"].asBool() &&
                 json->array()[0]["url"] == Json(bench.home())));
        UPDRAFT_COMPARE(FindCommand::run({ "more" }, finder, out, err), 2);
        io::Detours::clear(bench.home());
    }

    // Whoever doesn't know the root gets nothing of the fleet but its name.
    void thePapersAreForWhoKnowsTheRoot()
    {
        Looking bench;

        const auto ask = [&bench](const Question& question)
        {
            io::HttpRequest request;
            request.method = "POST";
            request.url = bench.home() + discover::FleetPapers::kPath;
            request.body = Json().set("question", question.text()).dump();

            request.setHeader("Content-Type", "application/json");

            return test::Fetch::run(std::move(request)).status;
        };

        const std::string random(Question::kRandom, 'r');

        UPDRAFT_COMPARE(ask(Question::fleet(random, bench.fleet.root.front().key())), 200);
        UPDRAFT_COMPARE(ask(Question::fleet(random, std::string(32, 'x'))), 403);
        UPDRAFT_COMPARE(ask(Question::any(random)), 403);
    }
};

UPDRAFT_CASE(TstFoundServers, onlyItsOwnFleetIsProven)
UPDRAFT_CASE(TstFoundServers, aMovedServerIsReachedAtItsOldAddress)
UPDRAFT_CASE(TstFoundServers, updraftctlSaysIt)
UPDRAFT_CASE(TstFoundServers, thePapersAreForWhoKnowsTheRoot)
