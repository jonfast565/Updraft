// Updraft's own fleet: what a machine without another one starts with, and what it leaves behind.
#include "support/Test.h"
#include "updraft/model/HomeFleet.h"

using namespace updraft;
using base::Json;

class TstHomeFleet
{
    static HomeFleet home() { return HomeFleet({ "acme/updraft", "updates", "cm9vdA==" }); }

public:
    void whatAMachineStartsWith()
    {
        const Json open = home().config(true, {});

        UPDRAFT_COMPARE(open["scope"].asString(), std::string("user"));
        UPDRAFT_COMPARE(open["policy_ref"].asString(), std::string("updates"));
        REQUIRE((open["products"].isArray() && open["products"].size() == 0));
        REQUIRE((!open.contains("github_token") && !open.contains("report") && home().isIn(open)));

        const Json locked = home().config(false, "secret");

        UPDRAFT_COMPARE(locked["scope"].asString(), std::string("system"));
        UPDRAFT_COMPARE(locked["github_token"].asString(), std::string("secret"));
    }

    // A build that names no root offers nothing, and no machine is taken for one of it.
    void aBuildWithoutARoot()
    {
        const HomeFleet none({ "acme/updraft", "updates", "" });

        REQUIRE((!none.there() && !none.is("acme/updraft", "")));
        REQUIRE((!none.isIn(home().config(true, {})) && !none.isIn(Json())));
    }

    void anotherSourceIsNotIt()
    {
        const Json own = home().config(true, {});

        REQUIRE(!home().isIn(Json(own).set("policy_repo", "else/where")));
        REQUIRE(!home().isIn(Json(own).set("root_certificate", "b3RoZXI=")));
        REQUIRE(!home().isIn(Json(own).set("source", Json().set("kind", "https").set("url", "https://f.example"))));
    }

    void whatIsLeftBehind()
    {
        const Json rest = HomeFleet::without(home().config(true, "secret").set("keep_packages", 4));

        REQUIRE((rest.contains("scope") && rest.contains("products") && rest["keep_packages"].asInt() == 4));

        for (const char* key : { "policy_repo", "policy_ref", "root_certificate", "github_token" })
        {
            REQUIRE_MESSAGE(!rest.contains(key), key);
        }
    }
};

UPDRAFT_CASE(TstHomeFleet, whatAMachineStartsWith)
UPDRAFT_CASE(TstHomeFleet, aBuildWithoutARoot)
UPDRAFT_CASE(TstHomeFleet, anotherSourceIsNotIt)
UPDRAFT_CASE(TstHomeFleet, whatIsLeftBehind)
