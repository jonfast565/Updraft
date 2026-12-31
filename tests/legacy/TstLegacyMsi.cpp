// The client that came by an .msi and replaces itself with a newer one. Windows Installer is played: it puts there what
// the package says, or doesn't.
#include "FakeComputer.h"
#include "LegacyPackagesMachine.h"
#include "UpdateFolder.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/Crypto.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/MsiSteps.h"

using namespace updraft;
using base::Fs;
using base::Json;
using test::UpdateFolder;
using End = legacy::RunResult::End;

class TstLegacyMsi
{
    static bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

    static inline const std::string kMine = base::BuildVersion::text();
    static inline const std::string kNext = "1000.0.0";

    struct Computer
    {
        Computer()
        {
            settings = u.settings();
            settings.set("products", Json(Json::Array{ Json().set("name", "fix").set("self", true) }));
            m.client = u.state() + "/client";
            m.way = legacy::Host::OwnWay::Msi;
            UpdateFolder::put(m.client, kMine);
            UpdateFolder::put(kept(kMine), kMine);

            m.onRun = [this](const legacy::RunRequest& r)
            {
                windowsInstaller(r);
            };

            m.onInstalled = [this](const legacy::RunRequest& r)
            {
                const bool asks = r.args.size() == 2 && r.args[0] == "is-version";

                return legacy::RunResult{ End::Exited, asks && program() != r.args[1] ? 1 : 0, {} };
            };
        }

        void windowsInstaller(const legacy::RunRequest& r)
        {
            m.result =
            {
                End::Exited,
                codes.empty() ? 0 : codes.front(),
                {}
            };

            if (!codes.empty())
            {
                codes.erase(codes.begin());
            }

            if (m.result.exitCode == 0)
            {
                UpdateFolder::put(m.client, *Fs::readFile(r.file, 100));
            }
        }

        void publish(const std::string& version, const std::string& holds, const std::string& kind = "-msi")
        {
            const auto change = [&](Json& a, Json&)
            {
                a.erase("installer");
                a.set("platform", "windows9x-x86" + kind);
                a.set("size", std::int64_t(holds.size())).set("sha256", base::Crypto::sha256Hex(holds));
            };

            const std::string name = kind.empty() ? "FIX.UPKG" : "FIX.MSI";

            u.release(version, name, change);
            UpdateFolder::put(u.releaseFolder(version) + "/" + name, holds);
            u.policy(++serial, UpdateFolder::channel(version));
        }

        bool run(const std::vector<std::string>& args)
        {
            UpdateFolder::put(u.state() + "/config.jsn", settings.dump());

            legacy::Cli cli(m, u.state());
            const int code = cli.run(args);

            view = legacy::View::fromIni(cli.view().ini());
            why = cli.error();
            return code == legacy::Cli::Ok;
        }

        const legacy::View::Software& fix() const { return view.software.at(0); }

        std::string program() const { return Fs::readFile(m.client, 100).value_or("-"); }

        std::string kept(const std::string& version) const { return u.state() + "/msi/" + version + ".msi"; }

        bool keeps(const std::string& version) const { return Fs::existsAny(kept(version)); }

        UpdateFolder u;
        FakeComputer c
        {
            Fs::cleanPath(u.root() + "/../computer")
        };
        LegacyPackagesMachine m{ c };
        Json settings;
        legacy::View view;
        std::string why;
        std::vector<int> codes; // that Windows Installer ends with, one after the other
        int serial = 1;
    };

public:
    void aCopyRunsTheNewerOne()
    {
        Computer computer;

        computer.publish(kNext, kNext);
        REQUIRE_MESSAGE(computer.run({ "install", "fix" }), computer.why);
        REQUIRE(computer.m.runs.empty()); // it would stop the service this client is

        const legacy::RunRequest copy = computer.m.installedRuns.back();

        UPDRAFT_COMPARE(copy.file, computer.u.state() + "/next/client");
        UPDRAFT_COMPARE(Fs::readFile(copy.file, 100).value_or("-"), kMine);
        REQUIRE(copy.attended);
        REQUIRE((copy.args == std::vector<std::string>{ "replace", "fix", kNext }));

        REQUIRE_MESSAGE(computer.run(copy.args), computer.why);
        UPDRAFT_COMPARE(computer.m.runs.size(), std::size_t(1));
        REQUIRE((computer.m.runs[0].type == InstallerSpec::Type::Msi));
        UPDRAFT_COMPARE(computer.m.runs[0].file, computer.kept(kNext));
        UPDRAFT_COMPARE(computer.program(), kNext);
        UPDRAFT_COMPARE(computer.fix().installed, kNext);
        REQUIRE(computer.keeps(kNext));
        REQUIRE(!computer.keeps(kMine));
    }

    void oneThatDoesNotWorkIsPutBack()
    {
        Computer computer;

        computer.publish(kNext, "broken");
        REQUIRE(computer.run({ "check" }));
        REQUIRE(!computer.run({ "replace", "fix", kNext }));
        REQUIRE_MESSAGE(contains(computer.why, "does not run on this computer, back to " + kMine), computer.why);

        const auto& back = computer.m.runs.at(1);

        UPDRAFT_COMPARE(back.file, computer.kept(kMine));
        REQUIRE((back.args ==
                 std::vector<std::string>{ "MSIRESTARTMANAGERCONTROL=Disable", "GOBACK=1", "REINSTALLMODE=amus" }));
        UPDRAFT_COMPARE(computer.program(), kMine);
        REQUIRE(computer.keeps(kMine));
        REQUIRE(!computer.keeps(kNext));
        REQUIRE(computer.run({ "check" }));
        UPDRAFT_COMPARE(computer.fix().installed, kMine);
        UPDRAFT_COMPARE(computer.fix().state.text, std::string("Failed"));
    }

    // Windows Installer puts everything back itself when a step of its own fails.
    void itsOwnFailuresAreSaid()
    {
        for (const auto& [code, said] : std::map<int, std::string>
        {
            { 1603, "Windows Installer ended with 1603" },
            { 1618, "Another installation is going on" }
        })
        {
            Computer computer;

            computer.publish(kNext, kNext);
            computer.codes = { code };
            REQUIRE(!computer.run({ "replace", "fix", kNext }));
            REQUIRE_MESSAGE(contains(computer.why, said), computer.why);
            UPDRAFT_COMPARE(computer.m.runs.size(), std::size_t(1));
            UPDRAFT_COMPARE(computer.program(), kMine);
            REQUIRE(!computer.keeps(kNext));
        }

        Computer restarts;

        restarts.publish(kNext, kNext);
        restarts.codes = { 3010 };
        REQUIRE_MESSAGE(restarts.run({ "replace", "fix", kNext }), restarts.why);
        UPDRAFT_COMPARE(restarts.m.runs.size(), std::size_t(1));
    }

    void onlyWhatFitsIsTaken()
    {
        Computer plain; // an Updraft package would change files that Windows Installer keeps account of

        plain.publish(kNext, kNext, "");
        REQUIRE(!plain.run({ "install", "fix" }));
        REQUIRE_MESSAGE(contains(plain.why, "windows9x-x86-msi"), plain.why);

        Computer other;
        other.m.way = legacy::Host::OwnWay::InPlace;

        other.publish(kNext, kNext);
        REQUIRE(!other.run({ "install", "fix" }));

        Computer noWayBack;

        std::filesystem::remove(noWayBack.kept(kMine));
        noWayBack.publish(kNext, kNext);
        REQUIRE(!noWayBack.run({ "install", "fix" }));
        REQUIRE_MESSAGE(contains(noWayBack.why, "not here to go back to"), noWayBack.why);
        REQUIRE(noWayBack.m.installedRuns.empty());
    }

    void aChangedFileIsNotRun()
    {
        Computer computer;

        computer.publish(kNext, kNext);
        UpdateFolder::put(computer.u.releaseFolder(kNext) + "/FIX.MSI", "1000.0.1");
        REQUIRE(!computer.run({ "replace", "fix", kNext }));
        REQUIRE(computer.m.runs.empty());
        UPDRAFT_COMPARE(computer.program(), kMine);
        REQUIRE(computer.keeps(kMine));
    }

    void whatThePackageLetsItDo()
    {
        Computer computer;

        std::filesystem::remove(computer.kept(kMine));

        const std::string package = computer.u.root() + "/Updraft.msi";

        UpdateFolder::put(package, "package");

        const std::string state = computer.u.state();

        UPDRAFT_COMPARE(legacy::MsiSteps::in(computer.m, state, package, ""), std::string());
        UPDRAFT_COMPARE(Fs::readFile(computer.kept(kMine), 100).value_or("-"), std::string("package"));

        // it runs from there when the client updates itself
        UPDRAFT_COMPARE(legacy::MsiSteps::in(computer.m, state, computer.kept(kMine), ""), std::string());
        UPDRAFT_COMPARE(Fs::readFile(computer.kept(kMine), 100).value_or("-"), std::string("package"));

        const std::string config = computer.u.root() + "/config.jsn";

        UpdateFolder::put(config, "{}");
        REQUIRE(!legacy::MsiSteps::in(computer.m, state, package, config).empty());
        REQUIRE(!Fs::existsAny(state + "/config.jsn"));
        REQUIRE(!legacy::MsiSteps::in(computer.m, state, package, computer.u.root() + "/none.jsn").empty());
        UpdateFolder::put(state + "/config.jsn", computer.settings.dump());
        UPDRAFT_COMPARE(legacy::MsiSteps::in(computer.m, state, package, config), std::string()); // it has settings

        legacy::MsiSteps::out(computer.m, state);
        REQUIRE(!computer.keeps(kMine));
        REQUIRE(Fs::existsAny(state + "/config.jsn"));
    }

    // It is only built and tried on Windows: here at least that it names what the client knows.
    void thePackageFitsTheClient()
    {
        const std::string wxs = *Fs::readFile(UPDRAFT_OLD_WXS, 1 << 20);

        REQUIRE(contains(wxs, "InstallerVersion=\"110\""));
        REQUIRE(contains(wxs, "ExeCommand=\"" + std::string(legacy::MsiSteps::kIn) + " "));
        REQUIRE(contains(wxs, "ExeCommand=\"" + std::string(legacy::MsiSteps::kOut) + "\""));
        REQUIRE(contains(wxs, "ServiceInstall Name=\"Updraft\""));
        REQUIRE(contains(wxs, "Name=\"InstalledBy\" Type=\"string\" Value=\"msi\""));

        for (const char* book : { "Updraft.hlp", "Updraft.chm" }) // HelpViewer opens them
        {
            REQUIRE_MESSAGE(contains(wxs, book), book);
        }

        for (const char* newer : { "Bitness=\"", "MsiRMFilesInUse", "Segoe", "64Folder" })
        {
            REQUIRE_MESSAGE(!contains(wxs, newer), newer);
        }
    }

    void onlyForItself()
    {
        Computer computer;

        computer.settings.set("products", Json(Json::Array{ Json().set("name", "fix") }));
        computer.publish(kNext, kNext);
        REQUIRE(!computer.run({ "replace", "fix", kNext }));
        REQUIRE(computer.m.runs.empty());
    }
};

UPDRAFT_CASE(TstLegacyMsi, aCopyRunsTheNewerOne)
UPDRAFT_CASE(TstLegacyMsi, oneThatDoesNotWorkIsPutBack)
UPDRAFT_CASE(TstLegacyMsi, itsOwnFailuresAreSaid)
UPDRAFT_CASE(TstLegacyMsi, onlyWhatFitsIsTaken)
UPDRAFT_CASE(TstLegacyMsi, aChangedFileIsNotRun)
UPDRAFT_CASE(TstLegacyMsi, onlyForItself)
UPDRAFT_CASE(TstLegacyMsi, thePackageFitsTheClient)
UPDRAFT_CASE(TstLegacyMsi, whatThePackageLetsItDo)
