// GitHub's one-job runners: the App's tokens, a registration, whether a runner has a job, and above all that "gone" is
// said only when GitHub said so. GitHub itself is made up (GitHubOrg).
#include "GitHubOrg.h"
#include "support/Test.h"
#include "updraft/base/Text.h"

using namespace std::chrono_literals;
using Outcome = RunnerSource::Outcome;
using State = RunnerSource::State;
using base::Text;

class TstGitHubRunners
{
public:
    void aRunnersLife()
    {
        GitHubOrg org;
        org.others = 250; // it is on the third page, and so is its group
        GitHubRunners client = org.client();
        const auto made = client.join(kName, pool());

        REQUIRE_MESSAGE(made.outcome == Outcome::Done, made.why);
        REQUIRE((made.runner == 21 && made.secret == "c2VjcmV0"));
        REQUIRE((client.state(kName, 21, "my-org") == State::There));

        const int before = org.asked("GET /orgs/my-org/actions/runners?");

        (void)client.state(kName, 21, "my-org");
        UPDRAFT_COMPARE(org.asked("GET /orgs/my-org/actions/runners?"), before); // one look does for many VMs

        org.runners[21].busy = true;
        org.clock += 11s;
        REQUIRE((client.state(kName, 21, "my-org") == State::Busy));
        REQUIRE((client.remove(kName, 21, "my-org") == Outcome::Busy && org.runners.contains(21)));
        org.runners[21].busy = false;
        REQUIRE((client.remove(kName, 21, "my-org") == Outcome::Done && org.runners.empty()));
        REQUIRE((client.state(kName, 21, "my-org") == State::Gone));
        REQUIRE((client.remove(kName, 21, "my-org") == Outcome::Done)); // again: it is gone for certain
        UPDRAFT_COMPARE(org.asked("POST /app/"), 1);                    // one token for all of it
    }

    void goneOnlyWhenGitHubSaysSo()
    {
        GitHubOrg org;
        GitHubRunners client = org.client();

        REQUIRE((client.join(kName, pool()).outcome == Outcome::Done));
        org.runners[21].busy = true;

        for (int kind = 0; kind < 3; ++kind)
        {
            org.clock += 1min;
            org.noRight = kind == 0; // everything is "404 Not Found" then, too
            org.away = kind == 1 ? 503 : 0;
            org.noAnswer = kind == 2;
            REQUIRE((client.state(kName, 21, "my-org") == State::Unknown));
            REQUIRE((client.remove(kName, 21, "my-org") == Outcome::NotNow));
            REQUIRE((client.remove(kName, 0, "my-org") == Outcome::NotNow));
        }
    }

    void aLostAnswer()
    {
        GitHubOrg org;
        org.loses = true;
        GitHubRunners client = org.client();

        REQUIRE((client.join(kName, pool()).outcome == Outcome::NotNow && org.runners.size() == 1));
        org.runners[22] = { std::string(kName) + "0" }; // a name that only begins like it
        REQUIRE((client.remove(kName, 0, "my-org") == Outcome::Done));
        REQUIRE((!org.runners.contains(21) && org.runners.contains(22)));
    }

    void tokens()
    {
        GitHubOrg org;
        GitHubRunners client = org.client();

        REQUIRE((client.join(kName, pool()).outcome == Outcome::Done));
        org.clock += 56min; // nearly over
        REQUIRE((client.state(kName, 21, "my-org") == State::There));
        UPDRAFT_COMPARE(org.asked("POST /app/"), 2);
        org.tokens.clear(); // taken back early
        org.clock += 1min;
        REQUIRE((client.state(kName, 21, "my-org") == State::There));
        UPDRAFT_COMPARE(org.asked("POST /app/"), 3);

        org.key = GitHubOrg::newKey(2048); // the App got another one
        org.tokens.clear();
        org.clock += 1min;
        REQUIRE((client.state(kName, 21, "my-org") == State::Unknown));

        const auto made = client.join("build-linux-0123456789ac", pool());

        REQUIRE((made.outcome == Outcome::Refused && Text::contains(made.why, "401")));
    }

    void whyNoRegistration()
    {
        GitHubOrg org;
        GitHubRunners client = org.client();
        PoolSettings other = pool();
        other.runnerGroup = "attic";
        auto made = client.join(kName, other);

        REQUIRE((made.outcome == Outcome::Refused && Text::contains(made.why, "\"attic\"")));
        other.organization = "others";
        made = client.join(kName, other);
        REQUIRE((made.outcome == Outcome::Refused));
        org.away = 500;
        made = client.join(kName, pool());
        REQUIRE((made.outcome == Outcome::NotNow && !Text::contains(made.why, "ghs_")));
        org.away = 0;
        REQUIRE(org.runners.empty());

        std::string why;

        REQUIRE((client.group("my-org", "basement", &why) && !client.group("my-org", "basement", &why)->openToPublic));
        org.isPublic = true;
        REQUIRE(client.group("my-org", "basement", &why)->openToPublic);
    }

    void endOfVersion()
    {
        GitHubOrg org;
        GitHubRunners client = org.client();

        REQUIRE(!client.endOfVersion("my-org"));
        REQUIRE((client.join(kName, pool()).outcome == Outcome::Done));
        (void)client.state(kName, 21, "my-org");
        REQUIRE(client.endOfVersion("my-org") == base::Time::parseIso("2027-02-20T00:00:00Z"));
    }

    void keys()
    {
        const std::string good = GitHubOrg::newKey(2048);

        UPDRAFT_COMPARE(GitHubApp::keyProblem(good), std::string());
        REQUIRE(!GitHubApp::keyProblem(GitHubOrg::newKey(1024)).empty());

        for (const std::string& bad : { std::string(), std::string("x"), good.substr(0, 400), std::string(20000, 'A') })
        {
            REQUIRE(!GitHubApp::keyProblem(bad).empty());
            REQUIRE(GitHubApp("Iv23abc", bad).token(base::Time::now()).empty());
        }

        REQUIRE((GitHubApp::validId("Iv23liABC") && GitHubApp::validId("123456") && !GitHubApp::validId("a b") &&
                 !GitHubApp::validId("")));
    }

private:
    static constexpr const char* kName = "build-linux-0123456789ab";

    static PoolSettings pool()
    {
        PoolSettings p;
        p.templateName = "build-debian";
        p.network = "builds";
        p.organization = "my-org";
        p.runnerGroup = "basement";
        p.labels = { "basement-linux" };

        return p;
    }
};

UPDRAFT_CASE(TstGitHubRunners, aRunnersLife)
UPDRAFT_CASE(TstGitHubRunners, goneOnlyWhenGitHubSaysSo)
UPDRAFT_CASE(TstGitHubRunners, aLostAnswer)
UPDRAFT_CASE(TstGitHubRunners, tokens)
UPDRAFT_CASE(TstGitHubRunners, whyNoRegistration)
UPDRAFT_CASE(TstGitHubRunners, endOfVersion)
UPDRAFT_CASE(TstGitHubRunners, keys)
