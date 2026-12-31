// Turning Updraft's own updates on: everything is checked before anything is written.
#include "Fixture.h"
#include "updraft/agent/OwnSetup.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <tuple>

using namespace updraft;
using namespace updraft::agent;
using namespace agenttest;
using base::Fs;
using base::Json;

class TstOwnSetup
{
    static constexpr const char* kToken = "tok";

    struct Computer
    {
        Fixture f;
        OwnSetup::Place place = OwnSetup::usual(Scope::User); // init() puts it into the test's folder
        io::EventLoop loop;
        io::CurlHttpClient http{ loop };

        bool init()
        {
            if (!f.init())
            {
                return false;
            }

            f.setPolicy(1, "1.0.0");
            f.publishCatalog();
            f.gh.requiredToken = kToken;
            f.gh.setPrivate("acme/policy", true);
            place.home = HomeFleet({ "acme/policy", "main", f.fleet.root.front().text() });
            place.config = f.root + "/own/agent.json";
            place.stateDir = f.root + "/own/state";
            place.scope = Scope::User;
            place.github.apiBase = f.gh.baseUrl().toString();
            place.github.filesBase = f.gh.baseUrl().toString() + "/raw";
            return true;
        }

        std::string check(OwnSetup& setup, const std::string& token)
        {
            std::string said = "no answer";

            const auto begin = [&]
            {
                const auto checked = [&](const std::string& why)
                {
                    said = why;
                    loop.stop();
                };

                setup.check(token, base::Time::now(), checked);
            };

            loop.post(begin);
            loop.run();
            return said;
        }

        bool look(OwnSetup& setup)
        {
            bool is = false;

            const auto begin = [&]
            {
                const auto looked = [&](bool open)
                {
                    is = open;
                    loop.stop();
                };

                setup.look(looked);
            };

            loop.post(begin);
            loop.run();
            return is;
        }

        Json config() const { return Json::parse(Fs::readFile(place.config, 1 << 20).value_or("")).value_or(Json()); }
    };

public:
    void withAToken()
    {
        Computer here;

        REQUIRE(here.init());

        OwnSetup setup(here.place, here.http);

        UPDRAFT_COMPARE(setup.whyNot(), std::string());
        REQUIRE(!here.look(setup));
        UPDRAFT_COMPARE(here.check(setup, kToken), std::string());
        REQUIRE(!Fs::existsAny(here.place.config));
        UPDRAFT_COMPARE(setup.begin(), std::string());

        const Json made = here.config();
        std::string why;

        UPDRAFT_COMPARE(made["github_token"].asString(), std::string(kToken));
        REQUIRE_MESSAGE(AgentConfig::fromJson(made.dump(), &why), why);
        REQUIRE((made["products"].array().empty() && !made.contains("report")));
        UPDRAFT_COMPARE(setup.whyNot(), std::string(OwnSetup::kSetUp));
        setup.undo();
        REQUIRE(!Fs::existsAny(here.place.config));
    }

    void withoutOneOnceItIsPublic()
    {
        Computer here;

        REQUIRE(here.init());
        here.f.gh.setPrivate("acme/policy", false);

        OwnSetup setup(here.place, here.http);

        REQUIRE(here.look(setup));
        UPDRAFT_COMPARE(here.check(setup, {}), std::string());
        UPDRAFT_COMPARE(setup.begin(), std::string());
        REQUIRE(!here.config().contains("github_token"));
    }

    void whatIsRefusedLeavesNothing()
    {
        using Change = std::function<void(Computer&)>;

        const auto none = [](Computer&) {};

        const auto otherRoot = [](Computer& c)
        {
            c.f.fleet = Fixture::makeFleet(c.f.publisher);
            c.f.publishTrust();
        };

        const auto changedPolicy = [](Computer& c)
        {
            c.f.gh.setFile("acme", "policy", "channels.json", "{}");
        };

        const auto changedCatalogue = [](Computer& c)
        {
            c.f.gh.setFile("acme", "policy", Catalog::kName, "{}");
        };

        const std::vector<std::tuple<std::string, std::string, Change>> cases
        {
            {
                "",
                "token",
                none
            },
            {
                "wrong",
                "token",
                none
            },
            {
                kToken,
                "trust file",
                otherRoot
            },
            {
                kToken,
                "policy",
                changedPolicy
            },
            {
                kToken,
                "catalogue",
                changedCatalogue
            }
        };

        for (const auto& [token, says, change] : cases)
        {
            Computer here;

            REQUIRE(here.init());
            change(here);

            OwnSetup setup(here.place, here.http);
            const std::string why = here.check(setup, token);

            REQUIRE_MESSAGE(base::Text::contains(why, says), why);
            REQUIRE(
                (!setup.begin().empty() && !Fs::existsAny(here.place.config) && !Fs::existsAny(here.place.stateDir)));
        }
    }

    void whatIsThereStays()
    {
        Computer here;

        REQUIRE(here.init());
        REQUIRE(Fs::makeDirs(here.f.root + "/own"));

        const std::string fleet = Json()
                                      .set("scope", "user")
                                      .set("policy_repo", "else/where")
                                      .set("root_certificate", here.f.fleet.root.front().text())
                                      .set("products", Json::Array{})
                                      .dump();
        const std::vector<std::pair<std::string, std::string>> files
        {
            {
                fleet,
                OwnSetup::kSetUp
            },
            {
                "{ damaged",
                OwnSetup::kBroken
            },
            {
                R"({"policy_repo": "YOUR-ORG/updraft-policy"})",
                ""
            }
        };

        for (const auto& [text, why] : files)
        {
            REQUIRE(Fs::writeFileAtomic(here.place.config, text, Fs::Access::Private));

            OwnSetup setup(here.place, here.http);

            UPDRAFT_COMPARE(setup.whyNot(), why);
            UPDRAFT_COMPARE(here.check(setup, kToken), why);
            UPDRAFT_COMPARE(setup.begin().empty(), why.empty());
            setup.undo();
            UPDRAFT_COMPARE(Fs::readFile(here.place.config, 1 << 20).value_or(""), text);
        }
    }

    void aBuildWithoutASource()
    {
        Computer here;

        REQUIRE(here.init());
        here.place.home = HomeFleet({ "acme/policy", "main", "" });
        UPDRAFT_COMPARE(OwnSetup(here.place, here.http).whyNot(), std::string(OwnSetup::kNoSource));
    }
};

UPDRAFT_CASE(TstOwnSetup, withAToken)
UPDRAFT_CASE(TstOwnSetup, withoutOneOnceItIsPublic)
UPDRAFT_CASE(TstOwnSetup, whatIsRefusedLeavesNothing)
UPDRAFT_CASE(TstOwnSetup, whatIsThereStays)
UPDRAFT_CASE(TstOwnSetup, aBuildWithoutASource)
