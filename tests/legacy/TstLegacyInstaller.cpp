// The installer of the clients for old systems: its pages, and that it installs all or nothing.
#include "FakeComputer.h"
#include "FakeInstallerSystem.h"
#include "LegacyPackagesMachine.h"
#include "PowerCut.h"
#include "UpdateFolder.h"
#include "updraft/legacy/Installation.h"
#include "updraft/legacy/Removal.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/package/BuildOptions.h"
#include "updraft/package/Package.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Target.h"

#include <filesystem>
#include <map>

using namespace updraft;
using base::Fs;
using base::Json;
using legacy::Installation;
using legacy::Removal;
using test::UpdateFolder;
using Page = Installation::Page;

class TstLegacyInstaller
{
    static constexpr const char* kRun = "HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    static constexpr const char* kUninstall = "HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Updraft";

    static bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

    // A computer, and an installer on a disk beside it.
    struct Desk
    {
        Desk()
        {
            system.suggested = c.root + "/programs/Updraft";
            Fs::makeDirs(c.root + "/temp");
            Fs::makeDirs(c.root + "/programs");
            Fs::makeDirs(c.root + "/menu");
        }

        static std::string package(const std::string& product, const std::string& version, const std::string& script,
                                   const std::map<std::string, std::string>& payload)
        {
            const test::TempDir files;

            for (const auto& [name, text] : payload)
            {
                UpdateFolder::put(files.path() + "/client/" + name, text);
            }

            uds::CompileOptions options;
            options.target = *uds::Target::parse("windows9x-x86");
            options.payloadDir = files.path();
            options.defines["VERSION"] = version;
            options.defines["PRODUCT"] = product;
            const auto compiled = uds::compileSource("setup.uds", script, options);

            REQUIRE_MESSAGE(compiled.ok(), (compiled.diagnostics.empty() ? std::string("?")
                                                                         : compiled.diagnostics.front().toString()));

            pkg::BuildOptions buildOptions;
            buildOptions.compression = pkg::BuildOptions::Compression::Gzip;
            const std::string file = files.path() + ".upkg";

            REQUIRE(pkg::Package::build(file, { 1, product, version, "windows9x-x86" }, compiled.program->dump(), {},
                                        files.path(), buildOptions)
                        .ok());

            const std::string bytes = *Fs::readFile(file, 1 << 24);

            std::filesystem::remove(file);
            return bytes;
        }

        static Json part(const std::string& platform, const std::string& bytes)
        {
            return Json()
                .set("platform", platform)
                .set("size", std::int64_t(bytes.size()))
                .set("sha256", base::Crypto::sha256Hex(bytes));
        }

        static constexpr const char* kProgram = "the installer's own code";

        // As tools/oldsystems/box.py makes it.
        static std::string box(const std::string& version, const std::string& package,
                               const std::string& program = kProgram)
        {
            Json parts = Json::Array{};

            parts.push(part("", program));
            parts.push(part("windowsnt-x86", "another package"));
            parts.push(part("windows9x-x86", package));

            const std::string list = Json().set("version", version).set("parts", parts).dump();
            char length[16];

            std::snprintf(length, sizeof length, "%08d", int(list.size()));
            return program + "another package" + package + list + length + "UPDRAFT-BOX-1\n";
        }

        void disk(const std::string& version, const std::string& program = kProgram) const
        {
            const std::string script = *Fs::readFile(UPDRAFT_SETUP_UDS, 1 << 16);

            UpdateFolder::put(
                file(),
                box(version,
                    package("updraft-setup", version, script,
                            { { "client.exe", version }, { "UNINST.EXE", "remover" }, { "only-" + version, "x" } }),
                    program));
        }

        std::string file() const { return u.root() + "/disk/SETUP.EXE"; }

        std::string fleet(const std::string& server = "http://192.0.2.10:8081") const
        {
            const std::string path = u.root() + "/disk/config.jsn";
            Json json = u.settings();

            json.set("report", Json().set("url", server)).set("enroll_code", code);
            UpdateFolder::put(path, json.dump());
            return path;
        }

        std::string text(const std::string& name) const
        {
            return Fs::readFile(system.suggested + "/" + name, 1 << 20).value_or("-");
        }

        std::string run(const char* name) const
        {
            const auto value = c.values.read(kRun, name);

            return value ? value->shown() : "-";
        }

        // Every file and value of the computer.
        std::map<std::string, std::string> all() const
        {
            std::map<std::string, std::string> out;

            for (const auto& e : std::filesystem::recursive_directory_iterator(c.root))
            {
                out[e.path().string()] =
                    e.is_directory() ? "/" : Fs::readFile(e.path().string(), 1 << 20).value_or("?");
            }

            for (const auto& [key, values] : c.values.all)
            {
                for (const auto& [name, value] : values)
                {
                    out[key + "|" + name] = value.bytes;
                }
            }

            return out;
        }

        Installation installer() { return Installation(m, system, file()); }

        // Every page with Next.
        std::string install()
        {
            Installation i = installer();

            through(i);
            return i.trouble();
        }

        static void through(Installation& i)
        {
            for (int n = 0; n < 6 && i.page() != Page::Installing; ++n)
            {
                REQUIRE_MESSAGE(i.mayGoOn(), i.whyNot());
                i.goOn();
            }

            i.install();
            REQUIRE(i.page() == Page::Finished);
        }

        std::string remove(bool all = false)
        {
            Removal r(m, system, system.suggested);

            r.setAll(all);
            REQUIRE_MESSAGE(r.whyNot().empty(), r.whyNot());
            r.goOn();
            r.remove();
            said = r.text();
            return r.trouble();
        }

        UpdateFolder u;
        std::string said; // at the end of the last removal
        const std::string code =
            EnrollCode::from(base::Crypto::randomBytes(EnrollCode::kHalf), base::Crypto::generateKeyPair().secretKey)
                ->text();
        FakeComputer c
        {
            Fs::cleanPath(u.root() + "/../computer")
        };
        LegacyPackagesMachine m{ c };
        FakeInstallerSystem system;
    };

public:
    void goesThroughItsPages()
    {
        Desk d;

        d.disk("1.0.0");

        Installation i = d.installer();

        REQUIRE((i.page() == Page::Welcome && i.title() == "Install Updraft" && contains(i.text(), "1.0.0")));
        REQUIRE((i.mayGoOn() && !i.mayGoBack() && i.mayCancel() && i.nextLabel() == "&Next >"));
        i.goOn();
        REQUIRE((i.page() == Page::Folder && i.mayGoBack() && i.folder() == d.system.suggested));
        i.setFolder("programs");
        UPDRAFT_COMPARE(i.whyNot(), std::string("Write the whole path."));
        i.goOn();
        REQUIRE(i.page() == Page::Folder);
        i.setFolder(d.system.suggested);
        i.goOn();
        REQUIRE((i.page() == Page::Options && i.starts() && !i.joins()));
        i.goOn();
        REQUIRE((i.page() == Page::Ready && i.nextLabel() == "&Install" && contains(i.text(), "every start")));
        i.goBack();
        i.setStarts(false);
        i.goOn();
        REQUIRE(!contains(i.text(), "every start"));
        i.install(); // not before its page
        REQUIRE(i.page() == Page::Ready);
        i.goOn();
        REQUIRE((i.page() == Page::Installing && !i.mayGoOn() && !i.mayGoBack() && !i.mayCancel()));
        i.install();
        REQUIRE_MESSAGE(i.worked(), i.trouble());
        REQUIRE((i.title() == "Finished" && i.nextLabel() == "&Finish" && !i.mayCancel() && i.mayGoOn()));
    }

    void putsInWhatWasChosen()
    {
        Desk d;

        d.disk("1.0.0");
        UPDRAFT_COMPARE(d.install(), std::string());
        UPDRAFT_COMPARE(d.text("client.exe"), std::string("1.0.0"));
        REQUIRE(Fs::existsAny(d.c.root + "/menu/Updraft.lnk"));
        REQUIRE(d.c.values.exists(kUninstall));
        REQUIRE(contains(d.run("Updraft"), "Updraft.exe\" /tray"));
        UPDRAFT_COMPARE(d.system.service, std::string("starts"));
        REQUIRE(!Fs::existsAny(d.c.root + "/temp/UPDRAFT.UPK"));
        REQUIRE(d.system.done == std::vector<std::string>{ "stop", "resume" });
    }

    // The installer for a 68K Mac: its program is in the resource fork, and in the data fork there are only packages.
    void aProgramThatIsNotInTheFile()
    {
        Desk d;

        d.disk("1.0.0", "");
        UPDRAFT_COMPARE(d.install(), std::string());
        UPDRAFT_COMPARE(d.text("client.exe"), std::string("1.0.0"));
    }

    void leavesOutWhatTheSystemHasNot()
    {
        Desk d;

        d.disk("1.0.0");
        d.system.menu = false;
        UPDRAFT_COMPARE(d.install(), std::string());
        REQUIRE(!Fs::existsAny(d.c.root + "/menu/Updraft.lnk"));
        REQUIRE(!d.c.values.exists(kUninstall));
    }

    void saysWhatItCouldNotDo()
    {
        Desk d;

        d.disk("1.0.0");
        d.system.advises = "There are no icons.";

        Installation i = d.installer();

        Desk::through(i);
        REQUIRE_MESSAGE(i.worked(), i.trouble());
        REQUIRE(contains(i.text(), "is installed.\n\nThere are no icons."));
    }

    void updatesWhatIsThere()
    {
        Desk d;

        d.disk("1.0.0");
        UPDRAFT_COMPARE(d.install(), std::string());
        UpdateFolder::put(d.system.suggested + "/config.jsn", "{\"mine\":1}");
        UpdateFolder::put(d.system.suggested + "/state.jsn", "history");
        d.disk("1.1.0");
        d.system.beside = d.fleet();

        Installation i = d.installer();

        REQUIRE((i.updates() && i.title() == "Update Updraft" && contains(i.text(), "Updraft 1.0.0")));
        REQUIRE(!i.joins()); // it has settings of its own
        i.goOn();
        REQUIRE(i.page() == Page::Options); // where it is, is known
        REQUIRE(i.starts());
        i.goBack();
        REQUIRE(i.page() == Page::Welcome);
        Desk::through(i);
        REQUIRE_MESSAGE(i.worked(), i.trouble());
        UPDRAFT_COMPARE(d.text("client.exe"), std::string("1.1.0"));
        UPDRAFT_COMPARE(d.text("config.jsn"), std::string("{\"mine\":1}"));
        UPDRAFT_COMPARE(d.text("state.jsn"), std::string("history"));
        UPDRAFT_COMPARE(d.text("only-1.0.0"), std::string("-"));
    }

    void remembersTheChoiceOnAnUpdate()
    {
        Desk d;

        d.disk("1.0.0");
        UPDRAFT_COMPARE(d.install(), std::string());

        Installation i = d.installer();

        i.goOn();
        i.setStarts(false);
        Desk::through(i);
        REQUIRE_MESSAGE(i.worked(), i.trouble());
        UPDRAFT_COMPARE(d.run("Updraft"), std::string("-"));
        UPDRAFT_COMPARE(d.system.service, std::string("there"));
        REQUIRE(!d.installer().starts());
    }

    // Both bars move, and the log says each step.
    void saysWhatItDoes()
    {
        Desk d;

        d.disk("1.0.0");

        legacy::SetupWork work;

        d.m.work = &work;

        std::vector<std::string> files;
        int most = -1;

        work.changed = [&]
        {
            most = std::max(most, work.percent());

            if (!work.fileLine().empty() && work.filePercent() == 100 &&
                (files.empty() || files.back() != work.fileLine()))
            {
                files.push_back(work.fileLine());
            }
        };

        Installation i = d.installer();

        Desk::through(i);
        REQUIRE_MESSAGE(i.worked(), i.trouble());
        UPDRAFT_COMPARE(most, 100);
        REQUIRE(std::ranges::find(files, "File: client.exe") != files.end());
        UPDRAFT_COMPARE(work.allLine(), std::string("Finishing"));
        UPDRAFT_COMPARE(i.logFile(), d.system.suggested + "/install.log");

        const std::string log = d.text("install.log");
        for (const char* part :
        {
            "Updraft 1.0.0", "Started 2", "Checking", "Copying", "client.exe", "Shortcut ", "CurrentVersion\\Run",
            "Installed", "Ended 2"
        })
        {
            REQUIRE_MESSAGE(contains(log, part), log);
        }

        legacy::SetupWork removal;

        d.m.work = &removal;
        UPDRAFT_COMPARE(d.remove(true), std::string());
        REQUIRE(!Fs::existsAny(d.system.suggested));

        const std::string gone = Fs::readFile(d.c.root + "/temp/install.log", 1 << 20).value_or("-");

        REQUIRE_MESSAGE((contains(gone, "Removed ") && contains(gone, "Uninstalled")), gone);
        UPDRAFT_COMPARE(removal.percent(), 100);
    }

    // It says why, too. The folder is gone again, so the log is where files for a while are.
    void leavesALogWhenItFails()
    {
        Desk d;

        d.disk("1.0.0");
        d.system.broken = true;

        legacy::SetupWork work;

        d.m.work = &work;

        Installation i = d.installer();

        Desk::through(i);
        REQUIRE(!i.worked());
        UPDRAFT_COMPARE(i.logFile(), d.c.root + "/temp/install.log");
        REQUIRE(contains(Fs::readFile(i.logFile(), 1 << 20).value_or("-"), "Not installed: The new program"));
    }

    // A Mac's folder for temporary files can't be seen.
    void theSystemMayNameThePlaceOfTheLog()
    {
        Desk d;

        d.disk("1.0.0");
        d.system.broken = true;
        d.system.logs = d.c.root;

        legacy::SetupWork work;

        d.m.work = &work;

        Installation i = d.installer();

        Desk::through(i);
        UPDRAFT_COMPARE(i.logFile(), d.c.root + "/install.log");
        REQUIRE(contains(work.text("|"), "|Ended "));
    }

    void anOlderOneIsRefused()
    {
        Desk d;

        d.disk("2.0.0");
        UPDRAFT_COMPARE(d.install(), std::string());
        d.disk("1.0.0");

        const Installation i = d.installer();

        REQUIRE((!i.mayGoOn() && contains(i.whyNot(), "newer")));
        d.system.suggested += "-other";

        Installation other = d.installer();

        other.goOn();
        other.setFolder(d.c.root + "/programs/Updraft");
        REQUIRE((other.updates() && contains(other.whyNot(), "newer")));
    }

    void anotherProgramsFolder()
    {
        Desk d;

        d.disk("1.0.0");
        UpdateFolder::put(d.system.suggested + "/letters.doc", "x");

        Installation i = d.installer();

        i.goOn();
        REQUIRE((!i.mayGoOn() && contains(i.whyNot(), "other files")));
        UpdateFolder::put(d.system.suggested + "/config.jsn", "{}"); // left by an uninstalled client
        REQUIRE(i.mayGoOn());
    }

    void damagedContents()
    {
        Desk d;

        d.disk("1.0.0");

        const std::string good = *Fs::readFile(d.file(), 1 << 24);

        UpdateFolder::put(d.file(), good.substr(0, good.size() / 2));
        UPDRAFT_COMPARE(d.installer().whyNot(), std::string(legacy::InstallerBox::kDamaged));
        REQUIRE(!contains(d.installer().text(), "Version"));

        for (const std::size_t at : { std::size_t(3), good.size() / 2 })
        {
            std::string bad = good;
            bad[at] = char(bad[at] ^ 1);

            UpdateFolder::put(d.file(), bad);

            const auto before = d.all();

            UPDRAFT_COMPARE(d.install(), std::string(legacy::InstallerBox::kDamaged));
            REQUIRE(d.all() == before);
        }
    }

    void refusesTheWrongSystem()
    {
        Desk d;

        d.disk("1.0.0");
        d.system.refuses = "Use the .msi";

        const Installation i = d.installer();

        REQUIRE((!i.mayGoOn() && i.whyNot() == "Use the .msi"));
    }

    // Whatever fails, first or on an update: the computer is as it was.
    void aFailureChangesNothing()
    {
        using Break = void (*)(Desk&);

        const Break breaks[] =
        {
            [](Desk& d)
            {
                d.system.broken = true;
            },
            [](Desk& d)
            {
                d.system.unsettled = "no service";
            },
            [](Desk& d)
            {
                d.system.stays = "Updraft is working";
            },
            [](Desk& d)
            {
                d.m.diskFull = true;
            }
        };

        for (const Break& broken : breaks)
        {
            Desk d;

            d.disk("1.0.0");

            const auto empty = d.all();

            broken(d);
            REQUIRE(!d.install().empty());
            REQUIRE(d.all() == empty);
            REQUIRE(d.system.service.empty());
        }

        for (const Break& broken : breaks)
        {
            Desk d;

            d.disk("1.0.0");
            UPDRAFT_COMPARE(d.install(), std::string());

            const auto before = d.all();

            d.disk("1.1.0");
            broken(d);
            REQUIRE(!d.install().empty());
            REQUIRE(d.all() == before);
            REQUIRE(d.system.done.back() == "resume");
        }
    }

    // The power goes at every change in turn. The next install then works, and nothing of the first is left over.
    void cutOffAnywhere()
    {
        int cuts = 0;

        for (int at = 1; at < 200; ++at)
        {
            Desk d;

            d.disk("1.0.0");
            d.c.changesLeft = at;

            try
            {
                UPDRAFT_COMPARE(d.install(), std::string());
                break;
            }
            catch (const PowerCut&)
            {
                ++cuts;
            }

            d.c.changesLeft = -1;
            UPDRAFT_COMPARE(d.install(), std::string());
            UPDRAFT_COMPARE(d.text("client.exe"), std::string("1.0.0"));
            UPDRAFT_COMPARE(d.remove(true), std::string());
            REQUIRE(!Fs::existsAny(d.system.suggested));
        }

        REQUIRE((cuts > 10 && cuts < 199));
    }

    void joinsAFleet()
    {
        Desk d;

        d.disk("1.0.0");
        d.system.beside = d.fleet();

        Installation i = d.installer();

        REQUIRE((i.joins() && contains(i.fleetText(), "fingerprint")));
        Desk::through(i);
        REQUIRE_MESSAGE(i.worked(), i.trouble());
        REQUIRE(contains(d.text("config.jsn"), d.code));
    }

    void aFileOfNoFleet()
    {
        Desk d;

        d.disk("1.0.0");
        d.system.beside = d.fleet("https://new.example.com");

        Installation i = d.installer();

        REQUIRE(!i.joins()); // not offered
        i.goOn();
        i.goOn();
        i.setJoins(true);
        REQUIRE((!i.mayGoOn() && i.fleetIsWrong() && contains(i.whyNot(), "newer systems")));
        i.setFleetFile("");
        REQUIRE((!i.mayGoOn() && contains(i.whyNot(), "Choose")));
        i.setJoins(false);
        REQUIRE(i.mayGoOn());
    }

    // The file is another one by the time it is used.
    void aFleetThatChangedMeanwhile()
    {
        Desk d;

        d.disk("1.0.0");

        const auto before = d.all();

        d.system.beside = d.fleet();

        Installation i = d.installer();

        d.fleet("http://192.0.2.99");
        Desk::through(i);
        REQUIRE(!i.worked());
        REQUIRE(d.all() == before);
    }

    void removesAllOfIt()
    {
        Desk d;
        const auto empty = d.all();

        d.disk("1.0.0");
        UPDRAFT_COMPARE(d.install(), std::string());
        UPDRAFT_COMPARE(d.remove(), std::string());
        UPDRAFT_COMPARE(d.said, std::string("Updraft is gone."));
        UPDRAFT_COMPARE(d.install(), std::string());
        UpdateFolder::put(d.system.suggested + "/config.jsn", "{}");
        UpdateFolder::put(d.system.suggested + "/state.jsn", "history");
        UpdateFolder::put(d.system.suggested + "/work/a/b", "x");
        UPDRAFT_COMPARE(d.remove(), std::string());
        REQUIRE(contains(d.said, "are in " + d.system.suggested));
        UPDRAFT_COMPARE(d.text("client.exe"), std::string("-"));
        UPDRAFT_COMPARE(d.text("state.jsn"), std::string("history"));
        REQUIRE(!Fs::existsAny(d.system.suggested + "/work"));
        REQUIRE((d.run("Updraft") == "-" && !d.c.values.exists(kUninstall) && d.system.service.empty()));
        UPDRAFT_COMPARE(d.install(), std::string());
        UPDRAFT_COMPARE(d.remove(true), std::string());
        REQUIRE(d.all() == empty);
    }

    void anEmptyFolderHoldsNoSettings()
    {
        Desk d;

        d.disk("1.0.0");
        UPDRAFT_COMPARE(d.install(), std::string());
        d.c.inUse = d.system.suggested;
        UPDRAFT_COMPARE(d.remove(), std::string());
        REQUIRE((Fs::existsAny(d.system.suggested) && contains(d.said, "is gone") && !contains(d.said, "settings")));
    }

    // The client replaced itself: its own record has the newer files.
    void removesAClientThatUpdatedItself()
    {
        Desk d;
        const auto empty = d.all();

        d.disk("1.0.0");
        UPDRAFT_COMPARE(d.install(), std::string());

        const std::string self = d.u.root() + "/self.upkg";

        UpdateFolder::put(self, Desk::package("updraft", "1.2.0", *Fs::readFile(UPDRAFT_SELF_UDS, 1 << 16),
                                              { { "client.exe", "1.2.0" }, { "more.dll", "new" } }));

        legacy::Setup setup(d.m, d.system.suggested);

        legacy::Setup::Order order
        {
            "updraft",
            "1.2.0",
            "1.0.0",
            "upgrade"
        };

        order.into = d.system.suggested;

        bool restart = false;

        UPDRAFT_COMPARE(setup.install(self, order, &restart), std::string());
        UPDRAFT_COMPARE(setup.keep(), std::string());
        UPDRAFT_COMPARE(d.text("more.dll"), std::string("new"));
        UPDRAFT_COMPARE(d.remove(true), std::string());
        REQUIRE(d.all() == empty);
    }

    void aRemovalThatFailsChangesNothing()
    {
        Desk d;

        d.disk("1.0.0");
        UPDRAFT_COMPARE(d.install(), std::string());

        const auto before = d.all();

        d.system.stays = "Updraft is working";
        UPDRAFT_COMPARE(d.remove(), std::string("Updraft is working"));
        REQUIRE((d.all() == before && !d.system.service.empty()));
    }

    void removesNothingItDoesNotKnow()
    {
        Desk d;
        const Removal r(d.m, d.system, d.system.suggested);

        REQUIRE(contains(r.whyNot(), "no record"));
    }
};

UPDRAFT_CASE(TstLegacyInstaller, goesThroughItsPages)
UPDRAFT_CASE(TstLegacyInstaller, putsInWhatWasChosen)
UPDRAFT_CASE(TstLegacyInstaller, aProgramThatIsNotInTheFile)
UPDRAFT_CASE(TstLegacyInstaller, leavesOutWhatTheSystemHasNot)
UPDRAFT_CASE(TstLegacyInstaller, saysWhatItCouldNotDo)
UPDRAFT_CASE(TstLegacyInstaller, updatesWhatIsThere)
UPDRAFT_CASE(TstLegacyInstaller, remembersTheChoiceOnAnUpdate)
UPDRAFT_CASE(TstLegacyInstaller, saysWhatItDoes)
UPDRAFT_CASE(TstLegacyInstaller, leavesALogWhenItFails)
UPDRAFT_CASE(TstLegacyInstaller, theSystemMayNameThePlaceOfTheLog)
UPDRAFT_CASE(TstLegacyInstaller, anOlderOneIsRefused)
UPDRAFT_CASE(TstLegacyInstaller, anotherProgramsFolder)
UPDRAFT_CASE(TstLegacyInstaller, damagedContents)
UPDRAFT_CASE(TstLegacyInstaller, refusesTheWrongSystem)
UPDRAFT_CASE(TstLegacyInstaller, aFailureChangesNothing)
UPDRAFT_CASE(TstLegacyInstaller, cutOffAnywhere)
UPDRAFT_CASE(TstLegacyInstaller, joinsAFleet)
UPDRAFT_CASE(TstLegacyInstaller, aFileOfNoFleet)
UPDRAFT_CASE(TstLegacyInstaller, aFleetThatChangedMeanwhile)
UPDRAFT_CASE(TstLegacyInstaller, removesAllOfIt)
UPDRAFT_CASE(TstLegacyInstaller, anEmptyFolderHoldsNoSettings)
UPDRAFT_CASE(TstLegacyInstaller, removesAClientThatUpdatedItself)
UPDRAFT_CASE(TstLegacyInstaller, aRemovalThatFailsChangesNothing)
UPDRAFT_CASE(TstLegacyInstaller, removesNothingItDoesNotKnow)
