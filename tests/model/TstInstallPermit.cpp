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
        Artifact a;
        a.url = url;
        a.installer = InstallerSpec{};

        if (!licence.empty())
        {
            a.installer->license = InstallerSpec::License
            {
                licence,
                "https://acme.example/licence"
            };
        }

        return a;
    }

    static std::string why(const Artifact& a, std::optional<Grant> grant,
                           const std::function<void(InstallPermit::Facts&)>& change = {})
    {
        InstallPermit::Facts f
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
            change(f);
        }

        const auto no = InstallPermit::refusal(f);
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
        const Grant g = TestCatalogue::vendor({ "acme.example" }, { "ACME" });
        CHECK_EQ(why(vendors(), g), "");
        const auto change = [](auto& f)
        {
            f.vendors = false;
        };

        CHECK(contains(why(vendors(), g, change), "settings: "));
        // it needs one also where a package would not
        const auto l1 = [](auto& f)
        {
            f.needed = false;
        };

        CHECK(contains(why(vendors(), {}, l1), "Not allowed for this computer"));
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
        const auto l1 = [&](auto& f)
        {
            free(f);
            f.withdrawn = true;
        };

        CHECK(contains(why(there, {}, l1), "it was withdrawn"));
        const auto l2 = [&](auto& f)
        {
            free(f);
            f.vendors = false;
        };

        CHECK(contains(why(there, {}, l2), "settings: "));
        const auto l3 = [&](auto& f)
        {
            free(f);
            f.server.clear();
        };

        CHECK(contains(why(there, {}, l3), "cannot be read"));
        const auto l4 = [](auto& f)
        {
            f.optional = true;
        };

        CHECK(!why(package(), {},
                   l4).empty()); // it is about vendors' installers only

        const auto servers = [&](std::optional<Grant> g, bool optional, bool withdrawn = false)
        {
            InstallPermit::Facts f
            {
                there,
                true,
                false,
                std::move(g),
                {},
                {},
                "acme.example"
            };

            f.optional = optional;
            f.withdrawn = withdrawn;
            return InstallPermit::servers(f);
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
        const Grant g = TestCatalogue::vendor({ "acme.example" }, { "ACME" });
        CHECK_EQ(why(vendors({}, "ACME"), g), "");
        CHECK(contains(why(vendors({}, "Other"), g), "does not accept the licence Other"));
        const auto change = [](auto& f)
        {
            f.accepted = { "Other" };
        };

        CHECK_EQ(why(vendors({}, "Other"), g, change), "");
        const Artifact there = vendors("https://acme.example/fix.exe");
        const auto l1 = [](auto& f)
        {
            f.server = "acme.example";
        };

        CHECK_EQ(why(there, g, l1), "");
        const auto l2 = [](auto& f)
        {
            f.server = "evil.example";
        };

        CHECK(contains(why(there, g, l2), "does not name the server evil.example"));
        CHECK(!why(there, g).empty()); // an address nobody could read
    }

    void undoing()
    {
        const base::TimePoint now = *base::Time::parseIso("2026-12-24T12:00:00Z");
        const auto v = [](const char* text)
        {
            return *Version::parse(text);
        };

        const auto undo = [&](const std::function<void(UndoRule::Facts&)>& change)
        {
            UndoRule::Facts f
            {
                v("2.0.0"),
                v("1.0.0"),
                v("1.0.0"),
                true,
                now - std::chrono::hours(1)
            };

            change(f);
            return UndoRule::refusal(f, now);
        };

        const auto why = [](auto&) {};
        CHECK_EQ(undo(why), "");
        const auto l1 = [&](auto& f)
        {
            f.installed = now - std::chrono::hours(72) + std::chrono::seconds(1);
        };

        CHECK_EQ(undo(l1), "");
        const auto l2 = [&](auto& f)
        {
            f.installed = now - std::chrono::hours(72);
        };

        CHECK(contains(undo(l2), "more than 72 hours ago"));
        const auto l3 = [&](auto& f)
        {
            f.hours = 1;
        };

        CHECK(contains(undo(l3), "more than 1 hours ago"));
        const auto l4 = [](auto& f)
        {
            f.hours = 0;
        };

        CHECK(contains(undo(l4), "turned off"));
        const auto l5 = [&](auto& f)
        {
            f.to = v("0.9.0");
        };

        CHECK(contains(undo(l5), "not the version installed before"));
        const auto l6 = [](auto& f)
        {
            f.previous.reset();
        };

        CHECK(contains(undo(l6), "not the version installed before"));
        const auto l7 = [](auto& f)
        {
            f.allowed = false;
        };

        CHECK(contains(undo(l7), "does not allow going back from 2.0.0"));
        // unknown is never yes
        const auto l8 = [](auto& f)
        {
            f.installed.reset();
        };

        CHECK(contains(undo(l8), "is not known"));
        const auto l9 = [&](auto& f)
        {
            f.installed = now + std::chrono::hours(1);
        };

        CHECK(contains(undo(l9), "is not known"));
    }
};

UPDRAFT_CASE(TstInstallPermit, packages)
UPDRAFT_CASE(TstInstallPermit, vendorsInstallers)
UPDRAFT_CASE(TstInstallPermit, withoutAGrant)
UPDRAFT_CASE(TstInstallPermit, licencesAndServers)
UPDRAFT_CASE(TstInstallPermit, undoing)
