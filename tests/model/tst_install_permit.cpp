// Whether a release may be installed by its grant, and whether an update may be undone: the rules of the agent and of the clients for old systems.
#include "Test.h"
#include "TestCatalogue.h"
#include "updraft/base/Text.h"
#include "updraft/model/InstallPermit.h"
#include "updraft/model/UndoRule.h"

using namespace updraft;
using base::Text;
using base::Version;
using test::TestCatalogue;

class TstInstallPermit {
    static Artifact package() { return {}; }
    static Artifact vendors(const std::string &url = {}, const std::string &licence = {})
    {
        Artifact a;
        a.url = url;
        a.installer = InstallerSpec{};
        if (!licence.empty()) a.installer->license = InstallerSpec::License{licence, "https://acme.example/licence"};
        return a;
    }
    static std::string why(const Artifact &a, std::optional<Grant> grant, const std::function<void(InstallPermit::Facts &)> &change = {})
    {
        InstallPermit::Facts f{a, true, true, std::move(grant), "it was withdrawn", {}, {}};
        if (change) change(f);
        const auto no = InstallPermit::refusal(f);
        return no ? (no->settings ? "settings: " : "") + no->why : "";
    }
    static bool contains(const std::string &s, std::string_view part) { return Text::contains(s, part); }

public:
    void packages()
    {
        const auto notNeeded = [](InstallPermit::Facts &f) { f.needed = false; f.vendors = false; };
        CHECK_EQ(why(package(), TestCatalogue::release()), "");
        CHECK(contains(why(package(), {}), "Not allowed for this computer: it was withdrawn"));
        CHECK(contains(why(package(), TestCatalogue::system({{"apt", "fix"}})), "system package"));
        CHECK_EQ(why(package(), {}, notNeeded), "");
        CHECK_EQ(why(package(), TestCatalogue::release(), [](auto &f) { f.vendors = false; }), "");
    }

    void vendorsInstallers()
    {
        const Grant g = TestCatalogue::vendor({"acme.example"}, {"ACME"});
        CHECK_EQ(why(vendors(), g), "");
        CHECK(contains(why(vendors(), g, [](auto &f) { f.vendors = false; }), "settings: "));
        // it needs one also where a package would not
        CHECK(contains(why(vendors(), {}, [](auto &f) { f.needed = false; }), "Not allowed for this computer"));
        CHECK(contains(why(vendors(), TestCatalogue::release()), "does not allow a vendor's installer"));
        CHECK(!why(vendors(), TestCatalogue::system({{"apt", "fix"}})).empty());
    }

    void licencesAndServers()
    {
        const Grant g = TestCatalogue::vendor({"acme.example"}, {"ACME"});
        CHECK_EQ(why(vendors({}, "ACME"), g), "");
        CHECK(contains(why(vendors({}, "Other"), g), "does not accept the licence Other"));
        CHECK_EQ(why(vendors({}, "Other"), g, [](auto &f) { f.accepted = {"Other"}; }), "");
        const Artifact there = vendors("https://acme.example/fix.exe");
        CHECK_EQ(why(there, g, [](auto &f) { f.server = "acme.example"; }), "");
        CHECK(contains(why(there, g, [](auto &f) { f.server = "evil.example"; }), "does not name the server evil.example"));
        CHECK(!why(there, g).empty());                     // an address nobody could read
    }

    void undoing()
    {
        const base::TimePoint now = *base::Time::parseIso("2026-12-24T12:00:00Z");
        const auto v = [](const char *text) { return *Version::parse(text); };
        const auto undo = [&](const std::function<void(UndoRule::Facts &)> &change) {
            UndoRule::Facts f{v("2.0.0"), v("1.0.0"), v("1.0.0"), true, now - std::chrono::hours(1)};
            change(f);
            return UndoRule::refusal(f, now);
        };
        CHECK_EQ(undo([](auto &) {}), "");
        CHECK_EQ(undo([&](auto &f) { f.installed = now - std::chrono::hours(72) + std::chrono::seconds(1); }), "");
        CHECK(contains(undo([&](auto &f) { f.installed = now - std::chrono::hours(72); }), "more than 72 hours ago"));
        CHECK(contains(undo([&](auto &f) { f.hours = 1; }), "more than 1 hours ago"));
        CHECK(contains(undo([](auto &f) { f.hours = 0; }), "turned off"));
        CHECK(contains(undo([&](auto &f) { f.to = v("0.9.0"); }), "not the version installed before"));
        CHECK(contains(undo([](auto &f) { f.previous.reset(); }), "not the version installed before"));
        CHECK(contains(undo([](auto &f) { f.allowed = false; }), "does not allow going back from 2.0.0"));
        // unknown is never yes
        CHECK(contains(undo([](auto &f) { f.installed.reset(); }), "is not known"));
        CHECK(contains(undo([&](auto &f) { f.installed = now + std::chrono::hours(1); }), "is not known"));
    }
};

UPDRAFT_CASE(TstInstallPermit, packages)
UPDRAFT_CASE(TstInstallPermit, vendorsInstallers)
UPDRAFT_CASE(TstInstallPermit, licencesAndServers)
UPDRAFT_CASE(TstInstallPermit, undoing)
