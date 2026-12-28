// Whether a release may be installed by its grant, and whether an update may be undone: the rules of the agent and of
// the clients for old systems.
#include "support/Test.h"
#include "support/TestCatalogue.h"
#include "updraft/base/Text.h"
#include "updraft/model/InstallPermit.h"
#include "updraft/model/UndoRule.h"

using namespace updraft;
using base::Text;
using base::Version;
using test::TestCatalogue;

class TstInstallPermit
{
    static Artifact package() { return {}; }

    static Artifact vendors(const std::string& url = {}, const std::string& licence = {})
    {
        Artifact artifact;
        artifact.url = url;
        artifact.installer = InstallerSpec{};

        if (!licence.empty())
        {
            artifact.installer->license = InstallerSpec::License
            {
                licence,
                "https://acme.example/licence"
            };
        }

        return artifact;
    }

    static std::string why(const Artifact& a, std::optional<Grant> grant,
                           const std::function<void(InstallPermit::Facts&)>& change = {})
    {
        InstallPermit::Facts facts
        {
            a,
            true,
            true,
            std::move(grant),
            "it was withdrawn",
            {},
            {}
        };

        if (change)
        {
            change(facts);
        }

        const auto no = InstallPermit::refusal(facts);

        return no ? (no->settings ? "settings: " : "") + no->why : "";
    }

    static bool contains(const std::string& s, std::string_view part) { return Text::contains(s, part); }

public:
    void packages()
    {
        const auto notNeeded = [](InstallPermit::Facts& f)
        {
            f.needed = false;
            f.vendors = false;
        };

        CHECK_EQ(why(package(), TestCatalogue::release()), "");
        CHECK(contains(why(package(), {}), "Not allowed for this computer: it was withdrawn"));
        CHECK(contains(why(package(), TestCatalogue::system({ { "apt", "fix" } })), "system package"));
        CHECK_EQ(why(package(), {}, notNeeded), "");

        const auto change = [](auto& f)
        {
            f.vendors = false;
        };

        CHECK_EQ(why(package(), TestCatalogue::release(), change), "");
    }

    void vendorsInstallers()
    {
        const Grant grant = TestCatalogue::vendor({ "acme.example" }, { "ACME" });

        CHECK_EQ(why(vendors(), grant), "");

        const auto change = [](auto& f)
        {
            f.vendors = false;
        };

        CHECK(contains(why(vendors(), grant, change), "settings: "));

        // it needs one also where a package would not
        const auto setNotNeeded = [](auto& f)
        {
            f.needed = false;
        };

        CHECK(contains(why(vendors(), {}, setNotNeeded), "Not allowed for this computer"));
        CHECK(contains(why(vendors(), TestCatalogue::release()), "does not allow a vendor's installer"));
        CHECK(!why(vendors(), TestCatalogue::system({ { "apt", "fix" } })).empty());
    }

    // Only where a computer's settings say so, and never for what somebody took back.
    void withoutAGrant()
    {
        const auto free = [](InstallPermit::Facts& f)
        {
            f.needed = false;
            f.optional = true;
            f.server = "acme.example";
        };

        const Artifact there = vendors("https://acme.example/fix.exe", "ACME");

        CHECK_EQ(why(there, {}, free), "");
        CHECK_EQ(why(there, TestCatalogue::release(), free), "");

        const auto change = [&](auto& f)
        {
            free(f);
            f.server.clear();
        };

        CHECK_EQ(why(vendors(), {}, change), "");

        const auto withdraw = [&](auto& f)
        {
            free(f);
            f.withdrawn = true;
        };

        CHECK(contains(why(there, {}, withdraw), "it was withdrawn"));

        const auto turnVendorsOff = [&](auto& f)
        {
            free(f);
            f.vendors = false;
        };

        CHECK(contains(why(there, {}, turnVendorsOff), "settings: "));

        const auto dropServer = [&](auto& f)
        {
            free(f);
            f.server.clear();
        };

        CHECK(contains(why(there, {}, dropServer), "cannot be read"));

        const auto setOptional = [](auto& f)
        {
            f.optional = true;
        };

        CHECK(!why(package(), {},
                   setOptional).empty()); // it is about vendors' installers only

        const auto servers = [&](std::optional<Grant> g, bool optional, bool withdrawn = false)
        {
            InstallPermit::Facts facts
            {
                there,
                true,
                false,
                std::move(g),
                {},
                {},
                "acme.example"
            };

            facts.optional = optional;
            facts.withdrawn = withdrawn;
            return InstallPermit::servers(facts);
        };

        CHECK((servers({}, true) == std::vector<std::string>{ "acme.example" })); // a redirect leads nowhere else
        CHECK((servers(TestCatalogue::vendor({ "cdn.example" }, {}), true) ==
               std::vector<std::string>{ "cdn.example", "acme.example" }));
        CHECK((servers(TestCatalogue::vendor({ "cdn.example" }, {}), false) ==
               std::vector<std::string>{ "cdn.example" }));
        CHECK((servers({}, false).empty() && servers({}, true, true).empty()));
    }

    void licencesAndServers()
    {
        const Grant grant = TestCatalogue::vendor({ "acme.example" }, { "ACME" });

        CHECK_EQ(why(vendors({}, "ACME"), grant), "");
        CHECK(contains(why(vendors({}, "Other"), grant), "does not accept the licence Other"));

        const auto change = [](auto& f)
        {
            f.accepted = { "Other" };
        };

        CHECK_EQ(why(vendors({}, "Other"), grant, change), "");

        const Artifact there = vendors("https://acme.example/fix.exe");

        const auto setNamedServer = [](auto& f)
        {
            f.server = "acme.example";
        };

        CHECK_EQ(why(there, grant, setNamedServer), "");

        const auto setForeignServer = [](auto& f)
        {
            f.server = "evil.example";
        };

        CHECK(contains(why(there, grant, setForeignServer), "does not name the server evil.example"));
        CHECK(!why(there, grant).empty()); // an address nobody could read
    }

    void undoing()
    {
        const base::TimePoint now = *base::Time::parseIso("2026-12-24T12:00:00Z");

        const auto one = [](const char* text)
        {
            return *Version::parse(text);
        };

        const auto undo = [&](const std::function<void(UndoRule::Facts&)>& change)
        {
            UndoRule::Facts facts
            {
                one("2.0.0"),
                one("1.0.0"),
                one("1.0.0"),
                true,
                now - std::chrono::hours(1)
            };

            change(facts);
            return UndoRule::refusal(facts, now);
        };

        const auto why = [](auto&) {};

        CHECK_EQ(undo(why), "");

        const auto setJustInTime = [&](auto& f)
        {
            f.installed = now - std::chrono::hours(72) + std::chrono::seconds(1);
        };

        CHECK_EQ(undo(setJustInTime), "");

        const auto setTooLate = [&](auto& f)
        {
            f.installed = now - std::chrono::hours(72);
        };

        CHECK(contains(undo(setTooLate), "more than 72 hours ago"));

        const auto setOneHour = [&](auto& f)
        {
            f.hours = 1;
        };

        CHECK(contains(undo(setOneHour), "more than 1 hours ago"));

        const auto setNoHours = [](auto& f)
        {
            f.hours = 0;
        };

        CHECK(contains(undo(setNoHours), "turned off"));

        const auto setOtherTarget = [&](auto& f)
        {
            f.to = one("0.9.0");
        };

        CHECK(contains(undo(setOtherTarget), "not the version installed before"));

        const auto dropPrevious = [](auto& f)
        {
            f.previous.reset();
        };

        CHECK(contains(undo(dropPrevious), "not the version installed before"));

        const auto forbidGoingBack = [](auto& f)
        {
            f.allowed = false;
        };

        CHECK(contains(undo(forbidGoingBack), "does not allow going back from 2.0.0"));

        // unknown is never yes
        const auto dropInstalledTime = [](auto& f)
        {
            f.installed.reset();
        };

        CHECK(contains(undo(dropInstalledTime), "is not known"));

        const auto setFutureTime = [&](auto& f)
        {
            f.installed = now + std::chrono::hours(1);
        };

        CHECK(contains(undo(setFutureTime), "is not known"));
    }
};

UPDRAFT_CASE(TstInstallPermit, packages)
UPDRAFT_CASE(TstInstallPermit, vendorsInstallers)
UPDRAFT_CASE(TstInstallPermit, withoutAGrant)
UPDRAFT_CASE(TstInstallPermit, licencesAndServers)
UPDRAFT_CASE(TstInstallPermit, undoing)
