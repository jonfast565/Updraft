// The software portal on an old computer: what the catalogue offers, choosing it, removing it, asking for it.
#include "updraft/lite/Catalogue.h"
#include "updraft/lite/Cli.h"

#include "LiteFixture.h"

using namespace updraft;
using base::Fs;
using base::Json;
using lite::Cli;
using lite::SoftwareStatus;
using test::FakeMachine;
using test::TestCatalogue;
using test::UpdateFolder;
using End = lite::RunResult::End;

class TstLitePortal {
    static bool contains(const std::string &s, std::string_view part) { return s.find(part) != std::string::npos; }

    // Nothing in its settings but where the catalogue is: "fix" is there for whoever wants it.
    struct Computer {
        Computer()
        {
            settings = u.settings();
            settings.erase("products");
            settings.set("install_mode", "auto");
            u.policy(1);
            u.release("1.0.0", "FIX.BAT", kRemovable);
        }
        static void kRemovable(Json &a, Json &) { a.set("installer", Json().set("type", "custom").set("root", "/opt/acme").set("uninstall", Json().set("program", "{root}/remove").set("args", Json(Json::Array{"/quiet"})))); }

        lite::Engine &start()
        {
            engine = std::make_unique<lite::Engine>(m, u.config(settings), u.state());
            REQUIRE_MESSAGE(engine->open(&why), why);
            return *engine;
        }
        lite::Engine &checked()
        {
            lite::Engine &e = start();
            REQUIRE_MESSAGE(e.check(&why), why);
            return e;
        }
        SoftwareStatus fix()
        {
            for (const SoftwareStatus &s : engine->software()) if (s.id == "fix") return s;
            return {};
        }
        std::string installAnswer() { checked(); return fix().install; }
        void newer(const std::string &version, int serial) { u.release(version, "FIX.BAT", kRemovable); u.policy(serial, UpdateFolder::channel(version)); }
        Json state() const { return Json::parse(Fs::readFile(u.state() + "/state.jsn", 1 << 22).value_or("")).value_or(Json()); }

        UpdateFolder u;
        FakeMachine m;
        Json settings;
        std::string why;
        std::unique_ptr<lite::Engine> engine;
    };

public:
    void offersAndInstalls()
    {
        Computer c;
        c.u.offer("fix", TestCatalogue::vendor(), [](Catalog::Package &p) { p.summary = "Mends things"; p.publisher = "ACME"; });
        c.checked();
        SoftwareStatus s = c.fix();
        UPDRAFT_COMPARE(s.name + ", " + s.summary + ", " + s.publisher + ", " + s.version + ", " + s.state, std::string("The fix, Mends things, ACME, 1.0.0, available"));
        UPDRAFT_COMPARE(s.install + "|" + s.remove + "|" + s.request, std::string("|not-installed|not-needed"));
        c.engine->installAutomatic();
        REQUIRE((c.m.runs.empty() && c.engine->status().empty()));        // offered, never installed by itself

        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
        UPDRAFT_COMPARE(c.m.runs.size(), std::size_t(1));
        s = c.fix();
        UPDRAFT_COMPARE(s.installed + " " + s.state + " " + s.install + "|" + s.remove, std::string("1.0.0 installed installed|"));
        REQUIRE(!c.engine->get("fix", &c.why));

        // from now on it is a product like any other
        c.newer("1.1.0", 2);
        c.checked();
        UPDRAFT_COMPARE(c.fix().state, std::string("update"));
        UPDRAFT_COMPARE(c.engine->status().at(0).available, std::string("1.1.0"));
        c.engine->installAutomatic();
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.1.0"));
    }

    void whyNot()
    {
        Computer c;
        const auto offered = [&](const std::function<void(Catalog::Package &)> &change, Grant g = TestCatalogue::vendor()) {
            c.u.withdraw("fix");
            c.u.offer("fix", std::move(g), change);
            return c.installAnswer() + (c.fix().id.empty() ? " hidden" : "");
        };
        UPDRAFT_COMPARE(offered({}), std::string());
        UPDRAFT_COMPARE(offered([](Catalog::Package &p) { p.audience = {"lab"}; }), std::string(" hidden"));
        UPDRAFT_COMPARE(offered([](Catalog::Package &p) { p.platforms = {"macos-arm64"}; }), std::string(" hidden"));
        UPDRAFT_COMPARE(offered([](Catalog::Package &p) { p.listed = false; }), std::string(" hidden"));
        UPDRAFT_COMPARE(offered({}, TestCatalogue::system({{"apt", "fix"}})), std::string(" hidden"));
        REQUIRE((!c.engine->get("fix", &c.why) && !c.engine->get("other", &c.why)));
        UPDRAFT_COMPARE(c.why, std::string("It is not offered to this computer."));
        c.settings.set("host_groups", Json(Json::Array{"lab"}));
        UPDRAFT_COMPARE(offered([](Catalog::Package &p) { p.audience = {"lab"}; }), std::string());
        c.settings.set("external_installers", Json().set("enabled", false));
        UPDRAFT_COMPARE(c.installAnswer(), std::string("vendor-off"));
        c.settings.erase("external_installers");
        c.settings.set("portal", Json().set("enabled", false));
        c.settings.set("products", Json(Json::Array{Json().set("name", "other")}));
        UPDRAFT_COMPARE(c.installAnswer(), std::string("off"));
        c.settings.erase("portal");
        c.settings.set("products", Json(Json::Array{Json().set("name", "fix")}));
        UPDRAFT_COMPARE(c.installAnswer(), std::string("managed"));
        REQUIRE(!c.engine->remove("fix", &c.why));                        // the next check would bring it back
        c.settings.erase("products");
        c.u.policy(2, Json().set("channels", Json().set("beta", Json().set("version", "1.0.0"))));
        UPDRAFT_COMPARE(c.installAnswer(), std::string("no-version"));
        REQUIRE(c.m.runs.empty());
    }

    // The first install that fails leaves an offer, not a product that is tried at every check.
    void aFailedChoiceIsForgotten()
    {
        Computer c;
        c.checked();
        c.m.result = {End::Exited, 4, {}};
        REQUIRE(!c.engine->get("fix", &c.why));
        UPDRAFT_COMPARE(c.fix().state, std::string("available"));
        REQUIRE((c.engine->status().empty() && c.state()["chosen"].size() == 0));
        c.checked();
        c.engine->installAutomatic();
        UPDRAFT_COMPARE(c.m.runs.size(), std::size_t(1));
        c.m.result = {End::Exited, 0, {}};
        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
    }

    void aLicenceHasToBeAccepted()
    {
        Computer c;
        const auto licensed = [](Json &a, Json &) { a.set("installer", Json().set("type", "custom").set("license", Json().set("name", "ACME").set("text_url", "https://acme.example/l").set("sha256", std::string(64, 'a')))); };
        c.u.release("1.0.0", "FIX.BAT", licensed);
        c.checked();
        REQUIRE((!c.engine->get("fix", &c.why) && contains(c.why, "does not accept the licence ACME")));
        c.u.allowVendor({}, {"ACME"});
        c.checked();
        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
    }

    void removesAVendorsProgram()
    {
        Computer c;
        c.checked();
        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
        c.start();                                                        // without the network: what it needs was kept
        c.m.installedResult = {End::Exited, 2, {}};
        REQUIRE(!c.engine->remove("fix", &c.why));
        UPDRAFT_COMPARE(c.engine->status().at(0).installed, std::string("1.0.0"));
        REQUIRE(contains(c.engine->status().at(0).message, "Could not be removed"));
        c.m.installedResult = {End::Exited, 0, {}};
        REQUIRE_MESSAGE(c.engine->remove("fix", &c.why), c.why);
        UPDRAFT_COMPARE(c.m.installedRuns.back().file, std::string("/opt/acme/remove"));
        REQUIRE((c.m.installedRuns.back().args == std::vector<std::string>{"/quiet"}));
        REQUIRE((c.engine->status().empty() && c.state()["products"].size() == 0));
        c.checked();                                                      // and it does not come back
        c.engine->installAutomatic();
        UPDRAFT_COMPARE(c.m.runs.size(), std::size_t(1));
        UPDRAFT_COMPARE(c.fix().state, std::string("available"));
    }

    // Without a way to do it, that is said before anything is touched.
    void someAreRemovedByHand()
    {
        Computer c;
        c.u.release("1.0.0", "FIX.BAT", [](Json &a, Json &) { a.set("installer", Json().set("type", "custom")); });
        c.checked();
        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
        UPDRAFT_COMPARE(c.fix().remove, std::string("by-hand"));
        REQUIRE((!c.engine->remove("fix", &c.why) && contains(c.why, "by hand")));
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        c.u.offer("fix", TestCatalogue::vendor(), [](Catalog::Package &p) { p.removable = false; });
        c.checked();
        UPDRAFT_COMPARE(c.fix().remove, std::string("not-removable"));
    }

    // The computer stops while the vendor's uninstaller runs: nobody knows how it ended, and nobody says it is gone.
    void anInterruptedRemovalIsNotCalledDone()
    {
        Computer c;
        c.checked();
        REQUIRE(c.engine->get("fix", &c.why));
        Json s = c.state();
        Json p = s["products"]["fix"];
        s.set("products", Json().set("fix", p.set("removing", true)));
        c.u.put(c.u.state() + "/state.jsn", s.dump());
        c.start();
        UPDRAFT_COMPARE(c.engine->status().at(0).installed, std::string("1.0.0"));
        REQUIRE_MESSAGE(contains(c.engine->status().at(0).message, "it may be half removed"), c.engine->status().at(0).message);
    }

    void aWithdrawnOneStaysAsItIs()
    {
        Computer c;
        c.checked();
        REQUIRE(c.engine->get("fix", &c.why));
        c.u.withdraw("fix");
        c.newer("1.1.0", 2);
        c.checked();
        UPDRAFT_COMPARE(c.fix().state + " " + c.fix().installed, std::string("withdrawn 1.0.0"));
        c.engine->installAutomatic();
        UPDRAFT_COMPARE(c.m.runs.size(), std::size_t(1));                 // no updates any more
        REQUIRE_MESSAGE(c.engine->remove("fix", &c.why), c.why);          // but it can go
    }

    // Only the newest one that was signed counts, whatever is in the folder or on the disk.
    void whichCatalogueCounts()
    {
        Computer c;
        const std::string file = c.u.root() + "/catalog.json", kept = c.u.state() + "/catalog.jsn";
        const std::string first = *Fs::readFile(file, 1 << 20), firstSig = *Fs::readFile(file + ".sig", 1 << 20);
        c.u.offer("fix", TestCatalogue::vendor(), [](Catalog::Package &p) { p.name = "Second"; });
        const std::string second = *Fs::readFile(file, 1 << 20), secondSig = *Fs::readFile(file + ".sig", 1 << 20);
        c.checked();
        const auto name = [&] { return c.fix().name; };
        const auto put = [&](const std::string &text, const std::string &sig) { c.u.put(file, text); c.u.put(file + ".sig", sig); c.checked(); };
        put(first, firstSig);
        UPDRAFT_COMPARE(name(), std::string("Second"));
        put(second + " ", secondSig);
        UPDRAFT_COMPARE(name(), std::string("Second"));
        put(second, "nonsense");
        UPDRAFT_COMPARE(name(), std::string("Second"));
        Fs::remove(file);
        Fs::remove(file + ".sig");
        c.checked();
        UPDRAFT_COMPARE(name(), std::string("Second"));                    // the one it knows

        c.u.put(kept, first);                                              // what somebody puts on the disk is not taken for it
        c.u.put(c.u.state() + "/catalog.sig", firstSig);
        c.start();
        REQUIRE(name().empty());
        put(second, secondSig);
        UPDRAFT_COMPARE(name(), std::string("Second"));

        // signed by somebody who may not
        c.u.trust([](test::TestFleet &f) { f.account(UpdateFolder::kPublisher).may = {Right::kRelease, Right::kPolicy, Right::kSoftware}; });
        UPDRAFT_COMPARE(c.installAnswer(), std::string());
        REQUIRE(name().empty());                                          // no grant counts, so there is nothing to offer
        REQUIRE((!c.engine->get("fix", &c.why) && c.m.runs.empty()));
    }

    void asksForIt()
    {
        Computer c;
        c.u.offer("fix", TestCatalogue::vendor(), [](Catalog::Package &p) { p.approval = true; });
        c.checked();
        UPDRAFT_COMPARE(c.fix().install + " " + c.fix().state + " " + c.fix().request, std::string("approval available off"));   // there is nobody to ask
        REQUIRE((!c.engine->get("fix", &c.why) && !c.engine->ask("fix", "please", &c.why)));
        REQUIRE(c.m.runs.empty());
    }

    void fromTheCommandLine()
    {
        Computer c;
        c.u.put(c.u.state() + "/config.jsn", c.settings.dump());
        const auto run = [&](const std::vector<std::string> &args) {
            Cli cli(c.m, c.u.state());
            const int code = cli.run(args);
            return std::to_string(code) + " " + cli.output();
        };
        REQUIRE_MESSAGE(contains(run({"software"}), "fix  1.0.0  available  The fix"), run({"software"}));
        REQUIRE(run({"get", "fix"}).starts_with(std::to_string(Cli::Ok)));
        REQUIRE(contains(run({"software"}), "fix  1.0.0  installed  The fix"));
        REQUIRE(run({"remove", "fix"}).starts_with(std::to_string(Cli::Ok)));
        REQUIRE(contains(run({"software"}), "available"));
        REQUIRE(!run({"remove", "fix"}).starts_with(std::to_string(Cli::Ok)));
        REQUIRE(!run({"get"}).starts_with(std::to_string(Cli::Ok)));
    }
};

UPDRAFT_CASE(TstLitePortal, offersAndInstalls)
UPDRAFT_CASE(TstLitePortal, whyNot)
UPDRAFT_CASE(TstLitePortal, aFailedChoiceIsForgotten)
UPDRAFT_CASE(TstLitePortal, aLicenceHasToBeAccepted)
UPDRAFT_CASE(TstLitePortal, removesAVendorsProgram)
UPDRAFT_CASE(TstLitePortal, someAreRemovedByHand)
UPDRAFT_CASE(TstLitePortal, anInterruptedRemovalIsNotCalledDone)
UPDRAFT_CASE(TstLitePortal, aWithdrawnOneStaysAsItIs)
UPDRAFT_CASE(TstLitePortal, whichCatalogueCounts)
UPDRAFT_CASE(TstLitePortal, asksForIt)
UPDRAFT_CASE(TstLitePortal, fromTheCommandLine)
