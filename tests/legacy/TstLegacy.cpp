// The small client's rules, on a pretend old machine: what it accepts, runs, remembers and refuses.
#include "FakeMachine.h"
#include "UpdateFolder.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/MacBinary.h"
#include "updraft/legacy/PackManFiles.h"
#include "updraft/legacy/RiscOsFileType.h"
#include "updraft/legacy/StateFile.h"

#include <filesystem>

using namespace updraft;
using base::Json;
using legacy::Config;
using legacy::Paths;
using test::FakeMachine;
using test::UpdateFolder;
using End = legacy::RunResult::End;

class TstLegacy
{
    // One start of the program: open, check and, when asked, install.
    struct Session
    {
        Session(FakeMachine& m, const UpdateFolder& u, const Json& settings)
            : made(legacy::Engine::make(m, u.config(settings), u.state())),
              engine(*made)
        {
            REQUIRE_MESSAGE(engine.open(&why), why);
        }

        Session(FakeMachine& m, const UpdateFolder& u)
            : Session(m, u, u.settings())
        {}

        bool check() { return engine.check(&why); }

        bool install() { return engine.check(&why) && engine.install("fix", &why); }

        legacy::ProductStatus status() const { return engine.status().at(0); }

        std::string why;
        std::unique_ptr<legacy::Engine> made;
        legacy::Engine& engine;
    };

    static bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

    static std::string refusedAs(FakeMachine& m, const UpdateFolder& u, const Json& settings)
    {
        Session session(m, u, settings);

        REQUIRE(session.check());
        REQUIRE(!session.status().canInstall);

        std::string why;

        REQUIRE(!session.engine.install("fix", &why));
        REQUIRE(m.runs.empty());
        REQUIRE(session.status().installed.empty());
        return why;
    }

    static std::string refusedAs(const UpdateFolder& u)
    {
        FakeMachine machine;

        return refusedAs(machine, u, u.settings());
    }

public:
    // The publisher signs with another key; the folder's trust.json says whose it is.
    void followsTheTrustFile()
    {
        using test::TestFleet;
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");

        std::string id;

        {
            Session session(machine, folder);

            REQUIRE(session.install());
            id = session.engine.machineId();
        }

        const auto next = base::Crypto::generateKeyPair();

        folder.approveWith(next.secretKey);
        folder.policy(2, UpdateFolder::channel("2.0.0"));
        folder.release("2.0.0");

        {
            Session session(machine, folder);

            REQUIRE((!session.check() && contains(session.why, "does not trust")));
        }

        const auto dropOldest = [](TestFleet& f)
        {
            auto& certificates = f.account(UpdateFolder::kPublisher).certificates;

            certificates.erase(certificates.begin());
        };

        const auto args = [&](TestFleet& f)
        {
            f.certify(UpdateFolder::kPublisher, 90 * TestFleet::kDay, next);
            dropOldest(f);
        };

        folder.trust(args);
        folder.publishCatalogue();

        {
            Session session(machine, folder);

            REQUIRE((session.check() && !session.install() && contains(session.why, "does not trust")));
        } // the grant is from the old key

        const auto keepGrant = [&](TestFleet& f)
        {
            f.file.keptGrants.push_back(base::Crypto::sha256Hex(folder.software.catalog.packages.at(0).grant));
        };

        folder.trust(keepGrant);

        {
            Session session(machine, folder);

            REQUIRE_MESSAGE(session.install(), session.why);
            UPDRAFT_COMPARE(session.status().installed, std::string("2.0.0"));
            UPDRAFT_COMPARE(session.engine.machineId(), id);
        }

        // it is remembered, and what is not from the root changes nothing
        base::Fs::remove(folder.root() + "/trust.json");
        folder.policy(3, UpdateFolder::channel("2.0.0"));

        {
            Session session(machine, folder);

            REQUIRE_MESSAGE(session.check(), session.why);
        }

        const std::string good = folder.fleet.json();
        const std::string sig = folder.fleet.sig();

        const auto stays = [&](const std::string& json, const std::string& signature)
        {
            UpdateFolder::put(folder.root() + "/trust.json", json);
            UpdateFolder::put(folder.root() + "/trust.json.sig", signature);

            Session session(machine, folder);

            REQUIRE_MESSAGE(session.check(), session.why);

            for (const auto& [name, value] : session.engine.facts())
            {
                if (name == "Trust file")
                {
                    REQUIRE_MESSAGE(
                        value.starts_with(std::to_string(folder.fleet.file.serial) + ". The newest was refused: "),
                        value);
                }
            }
        };

        stays("nonsense", sig);
        stays(good + " ", sig);
        stays(UpdateFolder().fleet.json(), UpdateFolder().fleet.sig());

        // the file it has, with a signature that is none: nothing new, so nothing is refused
        UpdateFolder::put(folder.root() + "/trust.json", good);
        UpdateFolder::put(folder.root() + "/trust.json.sig",
                          Signatures::file(DocumentKind::Trust, good, next.secretKey));

        {
            Session session(machine, folder);

            REQUIRE_MESSAGE(session.check(), session.why);

            for (const auto& [name, value] : session.engine.facts())
            {
                if (name == "Trust file")
                {
                    UPDRAFT_COMPARE(value, std::to_string(folder.fleet.file.serial));
                }
            }
        }

        // with the old key again: refused, and why the file beside it was not used is said too
        UpdateFolder::put(folder.root() + "/trust.json", "nonsense");
        folder.approveWith({});
        folder.policy(4);

        {
            Session session(machine, folder);

            REQUIRE((!session.check() && contains(session.why, "trust.json")));
        }
    }

    // Set up with the root alone; without a trust file nobody may sign anything.
    void nothingCountsWithoutATrustFile()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");
        base::Fs::remove(folder.root() + "/trust.json");

        {
            Session session(machine, folder);

            REQUIRE((!session.check() && contains(session.why, "no trust file yet")));
        }

        folder.publishTrust();
        REQUIRE(Session(machine, folder).install());

        // the root signs trust files only
        UpdateFolder other;
        FakeMachine fakeMachine;

        other.approveWith(other.fleet.rootPair.secretKey);
        other.policy(1);
        REQUIRE(!Session(fakeMachine, other).check());
        other.approveWith({});
        other.policy(1);
        other.approveWith(other.fleet.rootPair.secretKey);
        other.release("1.0.0");
        REQUIRE(contains(refusedAs(fakeMachine, other, other.settings()), "does not trust"));
    }

    // A new root, twice, while this computer was off: it follows, remembers it, and its id stays.
    void followsTheRootsOfItsFleet()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");
        REQUIRE(Session(machine, folder).check());

        for (int i = 0; i < 2; ++i)
        {
            const auto args = [](test::TestFleet& f)
            {
                f.changeRoot();
            };

            folder.trust(args);
        }

        folder.policy(2);

        {
            Session session(machine, folder);

            REQUIRE_MESSAGE(session.check(), session.why);
        }

        base::Fs::remove(folder.root() + "/roots.json"); // not needed again

        Session session(machine, folder);

        REQUIRE_MESSAGE(session.install(), session.why);

        // without the chain nobody moves
        UpdateFolder other;
        FakeMachine fakeMachine;

        other.policy(1);
        REQUIRE(Session(fakeMachine, other).check());

        const auto changeRoot = [](test::TestFleet& f)
        {
            f.changeRoot();
            f.chain = {};
        };

        other.trust(changeRoot);
        other.policy(2);

        Session currentSession(fakeMachine, other);

        REQUIRE(currentSession.check()); // the accounts have the keys they had, and the file it knows still lists them
    }

    // Rights, dates and the machines an account is for hold here as they do for the agent.
    void anAccountIsHeldToItsRights()
    {
        using test::TestFleet;

        const auto refused = [](const std::function<void(TestFleet&)>& change,
                                base::TimePoint now = * base::Time::parseIso("2026-12-22T12:00:00Z"))
        {
            UpdateFolder folder;
            FakeMachine machine;
            machine.time = now;

            folder.policy(1);
            folder.trust(change);

            Session session(machine, folder);

            return session.check() ? std::string() : session.why;
        };

        const auto pat = [](TestFleet& f) -> Account&
        {
            return f.account(UpdateFolder::kPublisher);
        };

        const auto changeNothing = [](TestFleet&) {};

        UPDRAFT_COMPARE(refused(changeNothing), std::string());

        const auto allowReleaseOnly = [&](TestFleet& f)
        {
            pat(f).may = { Right::kRelease };
        };

        REQUIRE(contains(refused(allowReleaseOnly), "needs the right"));

        const auto limitMachines = [&](TestFleet& f)
        {
            pat(f).allMachines = false;
            pat(f).machines = { std::string(32, 'a') };
        };

        REQUIRE(contains(refused(limitMachines), "for this machine"));

        const auto archive = [](TestFleet&) {};

        REQUIRE(contains(refused(archive, *base::Time::parseIso("2027-03-05T00:00:00Z")), "certificate ended"));

        const auto changeNothingLate = [](TestFleet&) {};

        REQUIRE(contains(refused(changeNothingLate, *base::Time::parseIso("1998-01-01T00:00:00Z")),
                         "clock is wrong")); // a dead battery

        // a release the root vouches for outlives its signer
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");

        const auto args = [&](TestFleet& f)
        {
            pat(f).may = { Right::kPolicy, Right::kSoftware, Right::kGrant };
        };

        folder.trust(args);
        REQUIRE(contains(refusedAs(machine, folder, folder.settings()), "needs the right"));

        std::string why;
        const std::string manifest =
            *legacy::Files::read(machine, folder.releaseFolder("1.0.0") + "/manifest.json", 100000, &why);

        const auto keepRelease = [&](TestFleet& f)
        {
            f.file.keptReleases.push_back(base::Crypto::sha256Hex(manifest));
        };

        folder.trust(keepRelease);
        REQUIRE(Session(machine, folder).install());
    }

    void installsOnceAndRemembers()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");

        std::string seen;

        machine.onRun = [&](const legacy::RunRequest& r)
        {
            std::string why;

            seen = *legacy::Files::read(machine, r.file, 1000, &why);
        };

        Session session(machine, folder);

        UPDRAFT_COMPARE(session.status().message, std::string("Not checked"));
        REQUIRE(session.check());
        UPDRAFT_COMPARE(session.status().available, std::string("1.0.0"));
        REQUIRE(session.status().canInstall);
        REQUIRE(machine.runs.empty()); // a check runs nothing

        std::string why;

        REQUIRE_MESSAGE(session.engine.install("fix", &why), why);
        UPDRAFT_COMPARE(machine.runs.size(), std::size_t(1));
        UPDRAFT_COMPARE(machine.runs[0].file, folder.state() + "/work/package.bat");
        UPDRAFT_COMPARE(seen, std::string("@echo off\r\nrem 1.0.0\r\n"));
        REQUIRE(!legacy::Files::exists(machine, machine.runs[0].file)); // the copy goes when it is done
        UPDRAFT_COMPARE(session.status().message, std::string("Up to date"));

        Session again(machine, folder);

        UPDRAFT_COMPARE(again.status().installed, std::string("1.0.0"));
        REQUIRE(!again.install());
        UPDRAFT_COMPARE(machine.runs.size(), std::size_t(1));
    }

    void anyOtherExitCodeIsAFailure()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);

        const auto change = [](Json& a, Json&)
        {
            a.set("installer", Json()
                                   .set("type", "custom")
                                   .set("success_codes", Json(Json::Array{ 0, 5 }))
                                   .set("reboot_codes", Json(Json::Array{ 3010 })));
        };

        folder.release("1.0.0", "SETUP.EXE", change);

        for (const legacy::RunResult& r :
             { legacy::RunResult{ End::Exited, 1, {} }, { End::NotStarted, 0, "no memory" }, { End::TimedOut, 0, {} } })
        {
            machine.result = r;

            Session session(machine, folder);

            REQUIRE(!session.install());
            REQUIRE(session.status().installed.empty());
            REQUIRE(contains(session.status().message, "Failed: "));
            REQUIRE(session.status().canInstall); // a person may try again
        }

        machine.result =
        {
            End::Exited,
            5,
            {}
        };

        Session session(machine, folder);

        REQUIRE(session.install());
        UPDRAFT_COMPARE(session.status().installed, std::string("1.0.0"));
    }

    void anUnknownEndIsNeverInstalled()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");

        machine.result =
        {
            End::Unknown,
            0,
            {}
        };

        Session session(machine, folder);

        REQUIRE(session.install());
        REQUIRE(session.status().installed.empty());
        REQUIRE(contains(session.status().message, "Opened"));

        // an installer that asks questions counts the same, even when it ends well
        folder.policy(2, UpdateFolder::channel("1.1.0"));

        const auto change = [](Json& a, Json&)
        {
            a.set("installer", Json().set("type", "custom").set("attended", true));
        };

        folder.release("1.1.0", "SETUP.EXE", change);

        machine.result =
        {
            End::Exited,
            0,
            {}
        };

        Session currentSession(machine, folder);

        REQUIRE(currentSession.install());
        REQUIRE(machine.runs.back().attended);
        REQUIRE(currentSession.status().installed.empty());
    }

    void asksForTheRestartUntilItHappened()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);

        const auto change = [](Json& a, Json&)
        {
            a.set("installer", Json().set("type", "custom").set("reboot_codes", Json(Json::Array{ 3010 })));
        };

        folder.release("1.0.0", "SETUP.EXE", change);

        machine.result =
        {
            End::Exited,
            3010,
            {}
        };

        Session session(machine, folder);

        REQUIRE(session.install());
        REQUIRE(session.status().restart);
        machine.time += std::chrono::minutes(30);
        machine.uptime += 30 * 60;
        REQUIRE(Session(machine, folder).status().restart);
        machine.uptime = 60;
        REQUIRE(!Session(machine, folder).status().restart);
        UPDRAFT_COMPARE(Session(machine, folder).status().installed, std::string("1.0.0"));
    }

    void anInterruptedInstallWaitsForAPerson()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");

        std::string halfway;

        machine.onRun = [&](const legacy::RunRequest&)
        {
            std::string why;

            halfway = *legacy::Files::read(machine, folder.state() + "/state.jsn", 100000, &why);
        };

        REQUIRE(Session(machine, folder).install());
        folder.put(folder.state() + "/state.jsn", halfway); // the machine stopped while it ran

        Json automatic = folder.settings();

        automatic.set("install_mode", "auto");

        Session session(machine, folder, automatic);

        REQUIRE(contains(session.status().message, "Interrupted: 1.0.0"));
        REQUIRE(session.check());
        session.engine.installAutomatic();
        UPDRAFT_COMPARE(machine.runs.size(), std::size_t(1));
        REQUIRE(contains(session.status().message, "Interrupted: 1.0.0"));
        REQUIRE(session.install());
        UPDRAFT_COMPARE(machine.runs.size(), std::size_t(2));
    }

    void automaticTriesAVersionOnce()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");

        Json automatic = folder.settings();

        automatic.set("install_mode", "auto");

        machine.result =
        {
            End::Exited,
            1,
            {}
        };

        for (int i = 0; i < 3; ++i)
        {
            Session session(machine, folder, automatic);

            REQUIRE(session.check());
            session.engine.installAutomatic();
        }

        UPDRAFT_COMPARE(machine.runs.size(), std::size_t(1));
        folder.policy(2, UpdateFolder::channel("1.0.1"));
        folder.release("1.0.1");

        machine.result =
        {
            End::Exited,
            0,
            {}
        };

        Session session(machine, folder, automatic);

        REQUIRE(session.check());
        session.engine.installAutomatic();
        UPDRAFT_COMPARE(session.status().installed, std::string("1.0.1"));

        Session asks(machine, folder); // "ask" is the default: nothing starts by itself

        folder.policy(3, UpdateFolder::channel("1.0.2"));
        folder.release("1.0.2");
        REQUIRE(asks.check());
        asks.engine.installAutomatic();
        UPDRAFT_COMPARE(machine.runs.size(), std::size_t(2));
    }

    void whatWasTamperedWithNeverRuns()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");

        Session session(machine, folder);

        REQUIRE(session.check());
        folder.put(folder.releaseFolder("1.0.0") + "/FIX.BAT",
                   "@echo off\r\nrem 6.6.6\r\n"); // same size, other content
        REQUIRE(!session.engine.install("fix", &session.why));
        REQUIRE(contains(session.why, "not the file the publisher approved"));
        REQUIRE(!legacy::Files::exists(machine, folder.state() + "/work/package.bat"));

        folder.release("1.0.0");

        const std::string manifest = folder.releaseFolder("1.0.0") + "/manifest.json";
        std::string why;
        std::string bytes = *legacy::Files::read(machine, manifest, 100000, &why);

        folder.put(manifest, bytes + " ");
        REQUIRE(contains(refusedAs(machine, folder, folder.settings()), "signature verification failed"));

        const auto change = [](Json&, Json& mf)
        {
            mf.set("version", "0.9.0");
        };

        folder.release("1.0.0", "FIX.BAT",
                       change); // signed, but for another version
        REQUIRE(contains(refusedAs(machine, folder, folder.settings()), "describes fix 0.9.0"));

        folder.put(folder.root() + "/channels.json",
                   *legacy::Files::read(machine, folder.root() + "/channels.json", 100000, &why) + " ");

        Session currentSession(machine, folder);

        REQUIRE(!currentSession.check());
        REQUIRE(contains(currentSession.why, "signature verification failed"));
        REQUIRE(std::remove((folder.root() + "/channels.json.sig").c_str()) == 0);
        REQUIRE(!Session(machine, folder).check());
        REQUIRE(machine.runs.empty());
    }

    void anOlderPolicyNeverComesBack()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.release("1.0.0");
        folder.policy(5);
        REQUIRE(Session(machine, folder).check());
        folder.policy(4);

        Session older(machine, folder);

        REQUIRE(!older.check());
        REQUIRE(contains(older.why, "older than one that was already used"));
        folder.policy(5, UpdateFolder::channel("2.0.0"));

        Session changed(machine, folder);

        REQUIRE(!changed.check());
        REQUIRE(contains(changed.why, "changed without a new number"));
        folder.policy(5);
        REQUIRE(Session(machine, folder).check());

        Json settings = folder.settings();

        settings.set("min_policy_serial", 9);

        Session least(machine, folder, settings);

        REQUIRE(!least.check());
        folder.policy(6, {}, Json().set("format", 2).set("expires", "2026-12-22T11:00:00Z"));

        Session expired(machine, folder);

        REQUIRE(!expired.check());
        REQUIRE(contains(expired.why, "expired"));
        folder.policy(6, {}, Json().set("format", 2).set("expires", "2026-12-22T13:00:00Z"));
        REQUIRE(Session(machine, folder).check());
    }

    void damagedRecordsStopEverything()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(5);
        folder.release("1.0.0");
        REQUIRE(Session(machine, folder).install());

        const std::string current = folder.state() + "/state.jsn";
        const std::string backup = folder.state() + "/state.bak";

        REQUIRE(legacy::Files::exists(machine, backup));
        folder.put(current, "{\"format\":1");
        folder.policy(4);

        Session session(machine, folder); // the backup still knows the policy

        REQUIRE(!session.check());
        folder.put(current, "{\"format\":1");
        folder.put(backup, "");

        const auto engine = legacy::Engine::make(machine, folder.config(folder.settings()), folder.state());
        std::string why;

        REQUIRE(!engine->open(&why));
        REQUIRE(contains(why, "damaged"));

        // a damaged trust record trusts nobody, not even the good file in the folder
        legacy::State broken;
        broken.trust = R"({"format":1,"trust":"AAAA","signature":"x"})";

        folder.put(current, broken.toJson());
        folder.policy(6);

        Session currentSession(machine, folder);

        REQUIRE((!currentSession.check() && contains(currentSession.why, "damaged")));

        // stopped between the two renames: only the new file and the backup are there
        std::remove(current.c_str());

        legacy::State kept;

        kept.policies.accept("pat", 7, std::string(64, 'a'));
        folder.put(folder.state() + "/state.new", kept.toJson());

        const auto found = legacy::StateFile(machine, folder.state()).load(&why);

        REQUIRE(found);
        UPDRAFT_COMPARE(found->policies.lastSerial(), std::int64_t(7));
    }

    void nothingRunsWhenItCannotBeRecorded()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");

        Session session(machine, folder);

        REQUIRE(session.check());
        machine.diskFull = true;
        REQUIRE(!session.engine.install("fix", &session.why));
        REQUIRE(machine.runs.empty());
        machine.diskFull = false;
        REQUIRE(session.install()); // nothing had run, so nothing was held against it
    }

    void theOwnerDecidesWhatMayRun()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");

        Json off = folder.settings();

        off.set("external_installers", Json().set("enabled", false));
        REQUIRE(contains(refusedAs(machine, folder, off), "external_installers.enabled"));
        folder.offer("fix");
        REQUIRE(contains(refusedAs(machine, folder, folder.settings()), "does not allow a vendor's installer"));
        folder.withdraw("fix");
        REQUIRE(contains(refusedAs(machine, folder, folder.settings()), "not in the software catalogue"));

        Json free = folder.settings();

        free.set("external_installers", Json().set("without_grant", true));

        {
            FakeMachine own;
            UpdateFolder there;

            there.policy(1);
            there.release("1.0.0");
            there.withdraw("fix");

            Json settings = there.settings();
            Session session(own, there, settings.set("external_installers", Json().set("without_grant", true)));

            REQUIRE_MESSAGE(session.install(), session.why);
        }

        Grant gone;
        gone.kind = Grant::Kind::Withdrawn;

        folder.offer("fix", gone);
        REQUIRE(contains(refusedAs(machine, folder, free), "it was withdrawn"));
        folder.allowVendor();

        const auto change = [](Json& a, Json&)
        {
            a.set("installer", Json()
                                   .set("type", "custom")
                                   .set("license", Json()
                                                       .set("name", "ACME")
                                                       .set("text_url", "https://acme.example/l")
                                                       .set("sha256", std::string(64, 'a'))));
        };

        folder.release("1.0.0", "FIX.BAT", change);
        REQUIRE(contains(refusedAs(machine, folder, folder.settings()), "does not accept the licence ACME"));
        folder.allowVendor({}, { "ACME" });

        Session session(machine, folder, folder.settings());

        REQUIRE_MESSAGE(session.install(), session.why);
    }

    void whatItCannotCheckOrRunIsRefused()
    {
        UpdateFolder folder;

        folder.policy(1);

        const auto change = [](Json& a, Json&)
        {
            a.set("installer", Json().set("type", "custom").set("signer", Json().set("subject", "ACME")));
        };

        folder.release("1.0.0", "FIX.BAT", change);
        REQUIRE(contains(refusedAs(folder), "signature cannot be checked"));

        const auto setForeignUrl = [](Json& a, Json&)
        {
            a.erase("asset");
            a.set("url", "https://acme.example/fix.bat");
        };

        folder.release("1.0.0", "FIX.BAT", setForeignUrl);
        REQUIRE(contains(refusedAs(folder), "web address"));

        const auto useMsi = [](Json& a, Json&)
        {
            a.set("installer", Json().set("type", "msi"));
        };

        folder.release("1.0.0", "FIX.MSI", useMsi);
        REQUIRE(contains(refusedAs(folder), "No msi here"));
        folder.release("1.0.0", "FIX.COM", {});
        REQUIRE(contains(refusedAs(folder), "Cannot run .com"));
        folder.release("1.0.0", "CON.BAT", {});
        REQUIRE(contains(refusedAs(folder), "name cannot be used"));

        const auto dropInstaller = [](Json& a, Json&)
        {
            a.erase("installer");
        };

        folder.release("1.0.0", "FIX.BAT", dropInstaller);
        REQUIRE(contains(refusedAs(folder), "Updraft packages cannot be installed"));

        const auto setOtherPlatform = [](Json& a, Json&)
        {
            a.set("platform", "windows-x64");
        };

        folder.release("1.0.0", "FIX.BAT", setOtherPlatform);
        REQUIRE(contains(refusedAs(folder), "Not made for this system"));

        const auto needNewerAgent = [](Json&, Json& mf)
        {
            mf.set("min_agent", "9.0.0");
        };

        folder.release("1.0.0", "FIX.BAT", needNewerAgent);
        REQUIRE(contains(refusedAs(folder), "Needs Updraft 9.0.0"));
        folder.policy(2, UpdateFolder::channel("1.0.0").set("recalled", Json(Json::Array{ "1.0.0" })));
        REQUIRE(contains(refusedAs(folder), "recalled"));
    }

    void goingBackIsRefused()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1, UpdateFolder::channel("2.0.0"));
        folder.release("2.0.0");
        folder.release("1.0.0");
        REQUIRE(Session(machine, folder).install());
        folder.policy(2);

        Session session(machine, folder);

        REQUIRE(!session.install());
        REQUIRE(contains(session.why, "goes back to 1.0.0. The publisher names no way to uninstall it"));
        folder.policy(3, UpdateFolder::channel("3.0.0"));

        const auto change = [](Json&, Json& mf)
        {
            mf.set("upgrade_from", ">=2.5.0");
        };

        folder.release("3.0.0", "FIX.BAT", change);

        Session currentSession(machine, folder);

        REQUIRE(!currentSession.install());
        REQUIRE(contains(currentSession.why, "Cannot be installed over 2.0.0"));
        UPDRAFT_COMPARE(machine.runs.size(), std::size_t(1));
    }

    void waitsForThePublishersTime()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.release("1.0.0");

        const Json later = Json().set("version", "1.0.0").set("install_at", "2026-12-22T15:00:00Z");

        folder.policy(1, Json().set("channels", Json().set("stable", later)), Json().set("format", 2));

        Session session(machine, folder);

        REQUIRE(!session.install());
        REQUIRE(contains(session.why, "Not before 2026-12-22"));
        machine.time += std::chrono::hours(4);
        REQUIRE(session.install());
    }

    void argumentsAreFilledIn()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);

        const auto change = [](Json& a, Json&)
        {
            a.set("installer", Json()
                                   .set("type", "custom")
                                   .set("args", Json(Json::Array{ "/log={file}.log", "/dir={root}" }))
                                   .set("root", "C:\\ACME")
                                   .set("timeout_min", 5));
        };

        folder.release("1.0.0", "SETUP.EXE", change);
        REQUIRE(Session(machine, folder).install());
        UPDRAFT_COMPARE(
            machine.runs[0].args,
            (std::vector<std::string>{ "/log=" + folder.state() + "/work/package.exe.log", "/dir=C:\\ACME" }));
        UPDRAFT_COMPARE(machine.runs[0].timeoutSeconds, 300);
        folder.policy(2, UpdateFolder::channel("1.1.0"));

        const auto useNsis = [](Json& a, Json&)
        {
            a.set("installer", Json().set("type", "nsis"));
        };

        folder.release("1.1.0", "SETUP.EXE", useNsis);
        REQUIRE(Session(machine, folder).install());
        UPDRAFT_COMPARE(machine.runs[1].args, std::vector<std::string>{ "/S" });
    }

    void settingsItCannotHonourAreErrors()
    {
        UpdateFolder folder;

        const auto refused = [&](const std::string& key, Json value)
        {
            Json settings = folder.settings();

            settings.set(key, std::move(value));

            std::string why;

            REQUIRE(!Config::fromJson(settings.dump(), Paths(Paths::Style::Posix), &why));
            return why;
        };

        REQUIRE(contains(refused("report", Json().set("url", "https://fleet.example")), "report.url"));
        REQUIRE(contains(refused("report", Json().set("url", "http://fleet.example/updates")), "report.url"));
        REQUIRE(contains(refused("report", Json().set("live", true)), "does not support \"live\""));
        REQUIRE(contains(refused("enroll_code", "ABCDE"), "report.url"));
        REQUIRE(contains(refused("locks", Json(Json::Array{ "no such thing" })), "no such thing"));
        REQUIRE(contains(refused("root_certificate", "AAAA"), "root_certificate"));
        REQUIRE(contains(refused("maintenance_window", Json().set("start", "25:00").set("end", "05:00")),
                         "maintenance_window"));
        REQUIRE(contains(refused("install_schedule", Json().set("at", "3 o'clock")), "install_schedule"));
        REQUIRE(contains(refused("proxy", "socks5://proxy:1080"), "SOCKS"));
        REQUIRE(contains(refused("proxy", "proxy"), "http://server:port"));
        REQUIRE(contains(refused("external_installers", Json().set("products", Json(Json::Array{ "fix" }))),
                         "does not support \"products\""));
        REQUIRE(contains(refused("install_mode", "download-only"), "install_mode"));
        REQUIRE(contains(refused("applications", "Applications"), "full path"));
        REQUIRE(contains(refused("applications", "/Applications/../etc"), "full path"));
        REQUIRE(contains(refused("applications", 3), "applications"));
        REQUIRE(contains(refused("source", Json().set("url", "https://acme.example/updates")), "http: or gopher:"));
        REQUIRE(contains(refused("source", Json().set("url", "file:///a/../b").set("authorization", "x")),
                         "authorization"));
        REQUIRE(contains(refused("policy_path", "../channels.json"), "policy_path"));
        REQUIRE(contains(refused("policy_path", "trust.json"), "trust file"));
        REQUIRE(contains(refused("public_key", base::Crypto::toBase64(std::string(32, 'k'))),
                         "does not support \"public_key\""));
        REQUIRE(contains(refused("min_policy_serial", "3"), "min_policy_serial"));
        REQUIRE(contains(refused("external_installers", Json().set("enabled", "yes")), "true or false"));
        REQUIRE(contains(refused("external_installers", Json().set("without_grant", 1)), "true or false"));
        REQUIRE(contains(refused("products", Json(Json::Array{ Json().set("name", "a/b") })), "folder name"));
        REQUIRE(contains(refused("products", Json(Json::Array{ Json().set("name", "a"), Json().set("name", "a") })),
                         "twice"));
        REQUIRE(contains(
            refused("products",
                    Json(Json::Array{ Json().set("name", "a").set("health_check", Json(Json::Array{ "check" })) })),
            "full path"));

        Json windows = folder.settings(); // a setting for Macs only

        windows.set("applications", "C:\\Programs").set("source", Json().set("url", "file:///D:/updates"));

        std::string why;

        REQUIRE(!Config::fromJson(windows.dump(), Paths(Paths::Style::Windows), &why));
        REQUIRE(contains(why, "only the Mac clients"));
    }

    void whereApplicationsGo()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");

        Json settings = folder.settings();

        REQUIRE(Session(machine, folder, settings).install());
        UPDRAFT_COMPARE(machine.runs[0].applications, std::string());
        settings.set("applications", "/Volumes/Big/Applications");
        folder.policy(2, UpdateFolder::channel("1.1.0"));
        folder.release("1.1.0");
        REQUIRE(Session(machine, folder, settings).install());
        UPDRAFT_COMPARE(machine.runs[1].applications, std::string("/Volumes/Big/Applications"));
    }

    void pathsOfEachSystem()
    {
        std::string why;

        const auto url = [&](Paths::Style s, const char* text)
        {
            return Paths(s).fromFileUrl(text, &why).value_or("refused");
        };

        UPDRAFT_COMPARE(url(Paths::Style::Windows, "file:///D:/updates"), std::string("D:\\updates"));
        UPDRAFT_COMPARE(url(Paths::Style::Windows, "file:///D:/"), std::string("D:"));
        UPDRAFT_COMPARE(url(Paths::Style::Windows, "file://server/share/my%20files"),
                        std::string("\\\\server\\share\\my files"));
        UPDRAFT_COMPARE(url(Paths::Style::Windows, "file:///updates"), std::string("refused"));
        UPDRAFT_COMPARE(url(Paths::Style::Posix, "file:///Volumes/Updates/a"), std::string("/Volumes/Updates/a"));
        UPDRAFT_COMPARE(url(Paths::Style::Classic, "file:///Macintosh%20HD/Updates"),
                        std::string("Macintosh HD:Updates"));
        UPDRAFT_COMPARE(url(Paths::Style::Classic, "file://server/a"), std::string("refused"));
        UPDRAFT_COMPARE(url(Paths::Style::Posix, "file:///a/%2e%2e/b"), std::string("refused"));
        UPDRAFT_COMPARE(url(Paths::Style::Posix, "https://a.example/b"), std::string("refused"));
        UPDRAFT_COMPARE(url(Paths::Style::RiscOs, "file:///SDFS::RISCOSpi.$/Updates/v1.2"),
                        std::string("SDFS::RISCOSpi.$.Updates.v1/2"));
        UPDRAFT_COMPARE(url(Paths::Style::RiscOs, "file:///Updates"), std::string("refused"));
        UPDRAFT_COMPARE(url(Paths::Style::RiscOs, "file:///SDFS::RISCOSpi.$/a%5Eb"), std::string("refused"));
        UPDRAFT_COMPARE(url(Paths::Style::RiscOs, "file://server/SDFS::RISCOSpi.$"), std::string("refused"));
        UPDRAFT_COMPARE(Paths(Paths::Style::Windows).join("D:", "a"), std::string("D:\\a"));

        const Paths riscos(Paths::Style::RiscOs);

        REQUIRE((riscos.pattern("SDFS::RISCOSpi.$.Logs.*/log") && !riscos.pattern("SDFS::RISCOSpi.$.*.a/log")));
        REQUIRE(riscos.matches(riscos.nameOf("SDFS::RISCOSpi.$.Logs.*/log"), "Today.log"));
        REQUIRE((riscos.within("ADFS::4.$.Apps.!Acme", "adfs::4.$.apps") &&
                 !riscos.within("ADFS::4.$.Apps2", "ADFS::4.$.Apps")));

        const auto absolute = [](Paths::Style s, const char* path)
        {
            return Paths(s).absolute(path);
        };

        REQUIRE((absolute(Paths::Style::Posix, "/Applications") &&
                 absolute(Paths::Style::Classic, "Disk:Applications (Mac OS 9)") &&
                 absolute(Paths::Style::Windows, "C:\\a")));

        for (const char* bad : { "", "/", "a", "a/b", "/a/../b" })
        {
            REQUIRE_MESSAGE(!absolute(Paths::Style::Posix, bad), bad);
        }

        for (const char* bad : { "", "a", ":a", "Disk::a", "Disk:a::b" })
        {
            REQUIRE_MESSAGE(!absolute(Paths::Style::Classic, bad), bad);
        }

        for (const char* bad : { "", "a", "C:a", "\\a" })
        {
            REQUIRE_MESSAGE(!absolute(Paths::Style::Windows, bad), bad);
        }

        for (const char* bad : { "", ".", "..", "a/b", "a\\b", "a:b", "nul", "COM1.txt", "a.", "a ", "a?", "\x01" })
        {
            REQUIRE_MESSAGE(!Paths::validName(bad), bad);
        }

        for (const char* good : { "a", "v1.0.0", "Common.txt", "SETUP.EXE", "a b" })
        {
            REQUIRE_MESSAGE(Paths::validName(good), good);
        }
    }

    void commandLine()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);

        const auto change = [](Json&, Json& manifest)
        {
            manifest.set("notes_md", "First line\nsecond line");
        };

        folder.release("1.0.0", "FIX.BAT", change);
        folder.put(folder.state() + "/config.jsn", folder.settings().dump());

        const auto run = [&](std::vector<std::string> args)
        {
            legacy::Cli cli(machine, folder.state());
            const int code = cli.run(args);

            return std::pair(code, cli.output() + cli.view().ini());
        };

        UPDRAFT_COMPARE(run({}).first, int(legacy::Cli::Usage));
        UPDRAFT_COMPARE(run({ "install" }).first, int(legacy::Cli::Usage));
        UPDRAFT_COMPARE(run({ "check" }).first, int(legacy::Cli::Ok));
        REQUIRE(contains(run({ "check" }).second, "fix  - -> 1.0.0  Ready to install\n"));
        UPDRAFT_COMPARE(run({ "install", "other" }).first, int(legacy::Cli::Failed));
        UPDRAFT_COMPARE(run({ "install", "fix" }).first, int(legacy::Cli::Ok));
        REQUIRE(contains(run({ "status" }).second, "Installed=1.0.0"));
        folder.put(folder.state() + "/config.jsn", "{");
        UPDRAFT_COMPARE(run({ "status" }).first, int(legacy::Cli::Failed));
        REQUIRE(!contains(run({ "status" }).second, "[Software1]"));
        REQUIRE(contains(run({ "check" }).second, "Status=4Check failed\r\n"));
        std::filesystem::remove(folder.state() + "/config.jsn"); // one that is new here
        REQUIRE(contains(run({ "check" }).second, "Not set up yet\r\n"));
        REQUIRE(contains(run({ "check" }).second, "Open Settings, then join a fleet."));
    }

    // What a window shows: a word, an icon and advice for every state, and one sentence for all of them.
    void saysWhatIsGoingOn()
    {
        using K = legacy::ProductStatus::Kind;
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);
        folder.release("1.0.0");

        Session session(machine, folder);

        const auto shows = [&](K kind, const std::string& state, const std::string& headline, bool advice)
        {
            UPDRAFT_COMPARE(int(session.status().kind), int(kind));
            UPDRAFT_COMPARE(session.status().state, state);
            UPDRAFT_COMPARE(legacy::Engine::headline(session.engine.status()), headline);
            UPDRAFT_COMPARE(!session.status().advice.empty(), advice);
        };

        shows(K::Unknown, "Not checked", "Not checked yet", false);
        REQUIRE(session.check());
        shows(K::Ready, "Ready", "1 update ready", false);

        machine.result =
        {
            End::Exited,
            1,
            {}
        };

        REQUIRE(!session.install());
        shows(K::Failed, "Failed", "1 needs attention", true);

        machine.result =
        {
            End::Exited,
            0,
            {}
        };

        REQUIRE(session.install());
        shows(K::Current, "Up to date", "Everything is up to date", false);

        Json off = folder.settings();

        off.set("external_installers", Json().set("enabled", false));
        folder.policy(2, UpdateFolder::channel("1.1.0"));
        folder.release("1.1.0");

        Session blocked(machine, folder, off);

        REQUIRE(blocked.check());
        UPDRAFT_COMPARE(blocked.status().state, std::string("Blocked"));
        REQUIRE(contains(blocked.status().advice,
                         "in the settings")); // the owner's own choice, not the publisher's mistake

        std::vector<legacy::ProductStatus> two{ blocked.status(), blocked.status() };
        two[1].kind = K::Ready;
        two[1].canInstall = true;

        UPDRAFT_COMPARE(legacy::Engine::headline(two), std::string("1 update ready, 1 needs attention"));
    }

    void installAllLeavesOutWhatAsksQuestions()
    {
        for (const bool attended : { false, true })
        {
            UpdateFolder folder;
            FakeMachine machine;

            folder.policy(1);

            const auto change = [&](Json& a, Json&)
            {
                a.set("installer", Json().set("type", "custom").set("attended", attended));
            };

            folder.release("1.0.0", "SETUP.EXE", change);
            folder.put(folder.state() + "/config.jsn", folder.settings().dump());

            legacy::Cli cli(machine, folder.state());

            UPDRAFT_COMPARE(cli.run({ "install-all" }), int(legacy::Cli::Ok));
            UPDRAFT_COMPARE(machine.runs.size(), std::size_t(attended ? 0 : 1));

            const legacy::View view = cli.view();

            UPDRAFT_COMPARE(view.status.text, std::string(attended ? "1 update ready" : "Everything is up to date"));
            REQUIRE(!view.canUpdate);
            UPDRAFT_COMPARE(view.software[0].canInstall, attended);
        }
    }

    // The window is a program of its own on Windows 9x: what it reads back is what the engine said.
    void theWindowReadsWhatWasWritten()
    {
        UpdateFolder folder;
        FakeMachine machine;

        folder.policy(1);

        const auto change = [](Json&, Json& manifest)
        {
            manifest.set("notes_md",
                         "# Fix 1.0\n\n- **Fast**, see [the site](https://a.example)\n- Caf\u00e9 \u2014 `x=1`");
        };

        folder.release("1.0.0", "FIX.BAT", change);
        folder.put(folder.state() + "/config.jsn", folder.settings().dump());

        legacy::Cli cli(machine, folder.state());

        UPDRAFT_COMPARE(cli.run({ "check" }), int(legacy::Cli::Ok));

        const legacy::View view = cli.view();
        const legacy::View back = legacy::View::fromIni(view.ini());

        UPDRAFT_COMPARE(back.ini(), view.ini());
        UPDRAFT_COMPARE(back.software.size(), std::size_t(1));
        UPDRAFT_COMPARE(back.software[0].title, std::string("fix 1.0.0 is ready to install"));
        UPDRAFT_COMPARE(back.software[0].notes,
                        std::string("Fix 1.0\n\n- Fast, see the site\n- Caf? - x=1")); // plain ASCII on this machine
        UPDRAFT_COMPARE(int(back.software[0].state.tone), int(legacy::View::Tone::Accent));
        REQUIRE(back.canUpdate);
        REQUIRE(back.facts.size() >= 6);
        REQUIRE(back.history.empty());
        UPDRAFT_COMPARE(cli.run({ "install", "fix" }), int(legacy::Cli::Ok));
        UPDRAFT_COMPARE(cli.view().history.size(), std::size_t(1));
        UPDRAFT_COMPARE(cli.view().history[0].result.text, std::string("Succeeded"));

        for (int i = 0; i < 60; ++i)
        {
            // the list stays short
            machine.time += std::chrono::hours(1);
            folder.policy(2 + i, UpdateFolder::channel("1.0." + std::to_string(i + 1)));
            folder.release("1.0." + std::to_string(i + 1));
            REQUIRE(cli.run({ "install", "fix" }) == int(legacy::Cli::Ok));
        }

        UPDRAFT_COMPARE(cli.view().history.size(), legacy::State::kMaxHistory);
        UPDRAFT_COMPARE(cli.view().history[0].version, std::string("1.0.60"));
        legacy::View::fromIni("[Software1]\nState=9x\n[Software1\n=\nName"); // nonsense is not a crash

        legacy::View troubled;

        troubled.trouble = "The server's approval is over.";

        UPDRAFT_COMPARE(legacy::View::fromIni(troubled.ini()).trouble, troubled.trouble);
    }

    // What the three windows put in their systems' own controls, and when their buttons rest.
    void whatTheWindowsShow()
    {
        using legacy::Contents;
        using Action = Contents::Action;
        using Tab = Contents::Tab;
        Contents contents;

        contents.read("");
        UPDRAFT_COMPARE(contents.status(), std::string("Not checked yet"));
        UPDRAFT_COMPARE(contents.detail().title, std::string("No managed software yet"));
        REQUIRE(!contents.hasNotes());

        legacy::View noted;

        noted.software.resize(2);
        noted.software[1].notes = "Faster";

        Contents withNotes;

        withNotes.show(noted);
        withNotes.select(0);
        REQUIRE(!withNotes.hasNotes()); // it goes by the selected product
        withNotes.select(1);
        REQUIRE(withNotes.hasNotes());
        REQUIRE(contents.can(Action::Check));
        REQUIRE(!contents.can(Action::Install));
        REQUIRE(contents.selected().empty());

        legacy::View view;
        view.status = { legacy::View::Tone::Warning, "1 update ready, 1 needs attention" };
        view.canUpdate = true;

        view.software =
        {
            {
                "fonts",
                "",
                "1.2.0",
                "stable",
                { legacy::View::Tone::Accent, "Ready" },
                "fonts 1.2.0 is ready to install",
                "Not installed yet.",
                "New",
                true,
                true,
                false,
                false,
                false,
                ""
            },
            {
                "office",
                "1.0",
                "",
                "beta",
                { legacy::View::Tone::Warning, "Blocked" },
                "office cannot be installed",
                "Not allowed.",
                "",
                false,
                false,
                false,
                true,
                false,
                "0.9"
            }
        };

        view.history =
        {
            {
                "2026-12-22 20:44",
                "fonts",
                "1.1.0",
                { legacy::View::Tone::Danger, "Failed" },
                "Ended with code 5"
            }
        };

        view.facts =
        {
            {
                "Updraft",
                "0.1.0"
            }
        };

        contents.show(view);

        view.packages =
        {
            {
                "fonts",
                "Fonts",
                "1.2.0",
                "Design",
                "ACME",
                "Letters",
                "type",
                "design",
                "",
                { legacy::View::Tone::Neutral, "Available" },
                5,
                "ACME, version 1.2.0.",
                "Install",
                true,
                false,
                false
            }
        };

        contents.show(view);

        for (int i = 0; i < Contents::kTabs; ++i)
        {
            const auto& columns = Contents::columns(Tab(i));
            int all = 0;

            for (const Contents::Column& column : columns)
            {
                all += column.percent;
            }

            UPDRAFT_COMPARE(all, 100);
            REQUIRE(contents.rows(Tab(i)).empty() == (Tab(i) >= Tab::Programs)); // those the window reads itself

            for (const Contents::Row& row : contents.rows(Tab(i)))
            {
                UPDRAFT_COMPARE(row.size(), columns.size());
            }
        }

        REQUIRE((contents.rows(Tab::Updates)[0] == Contents::Row{ "fonts", "-", "1.2.0", "stable", "Ready" }));
        REQUIRE((contents.task(Action::Install).arguments == std::vector<std::string>{ "install", "fonts" }));
        REQUIRE(contents.can(Action::Install));
        contents.busy("Checking");
        UPDRAFT_COMPARE(contents.status(), std::string("Checking..."));
        contents.choose(0);

        for (int a = 0; a <= int(Action::Ask); ++a)
        {
            REQUIRE(!contents.can(Action(a)));
        }

        contents.busy("");
        contents.select(99);
        UPDRAFT_COMPARE(contents.selected(), std::string("office"));
        REQUIRE(!contents.can(Action::Install));
        REQUIRE(contents.can(Action::UpdateAll));
        view.software.erase(view.software.begin());
        contents.show(view);
        UPDRAFT_COMPARE(contents.selected(), std::string("office")); // the same product, now in another row
        contents.select(-1);
        UPDRAFT_COMPARE(contents.row(), 0);
        view.error = "cannot open channels.json";
        contents.show(view);
        UPDRAFT_COMPARE(contents.detail().text, view.error);
    }

    // Two computers nobody gave a name are still two.
    void computersWithoutAName()
    {
        UpdateFolder folder;
        UpdateFolder other;
        FakeMachine machine;

        machine.name.clear();
        folder.policy(1);
        folder.release("1.0.0");

        const auto id = [&machine](UpdateFolder& at)
        {
            at.put(at.state() + "/config.jsn", at.settings().dump());

            legacy::Cli cli(machine, at.state());

            REQUIRE(cli.run({ "status" }) == int(legacy::Cli::Ok));

            for (const auto& [name, value] : cli.view().facts)
            {
                if (name == "Machine")
                {
                    return value;
                }
            }

            return std::string();
        };

        const std::string first = id(folder);

        UPDRAFT_COMPARE(first.size(), std::size_t(32));
        machine.time += std::chrono::hours(5);
        UPDRAFT_COMPARE(id(folder), first); // it stays
        REQUIRE(id(other) != first);
        machine.name = "Library Mac";
        UPDRAFT_COMPARE(id(folder), first); // named later: still the same computer
    }

    // AppleScript's own words are in Mac Roman: they once made the records unreadable.
    void aSystemsOwnWords()
    {
        UpdateFolder folder;
        FakeMachine machine;
        machine.characters = legacy::Charset::Name::MacRoman;
        machine.result = { End::NotStarted, -1, "Expected \xd2,\xd3 but found \xd2script\xd3." };

        folder.policy(1);
        folder.release("1.0.0");
        folder.put(folder.state() + "/config.jsn", folder.settings().dump());

        legacy::Cli cli(machine, folder.state());

        UPDRAFT_COMPARE(cli.run({ "install", "fix" }), int(legacy::Cli::Failed));
        UPDRAFT_COMPARE(cli.run({ "check" }), int(legacy::Cli::Ok)); // the records can still be read
        UPDRAFT_COMPARE(cli.view().history[0].note, std::string("Expected \xd2,\xd3 but found \xd2script\xd3."));
        UPDRAFT_COMPARE(
            cli.view().software[0].text,
            std::string(
                "Failed: Expected \xd2,\xd3 but found \xd2script\xd3. Try again, or tell whoever publishes it."));

        legacy::State bad;

        bad.products["fix"].last =
        {
            legacy::Attempt::Result::Failed, *base::Version::parse("1.0.0"), machine.now(), "\xd2"
        };

        std::string why;

        REQUIRE(!legacy::StateFile(machine, folder.state()).save(bad, &why)); // and nothing like it replaces them
        UPDRAFT_COMPARE(cli.run({ "check" }), int(legacy::Cli::Ok));
    }

    void charsets()
    {
        using C = legacy::Charset;
        const std::string text = "Caf\u00e9 \u2022 \u201cx\u201d \u2014 \u4e2d";

        UPDRAFT_COMPARE(C::fromUtf8(text, C::Name::MacRoman), std::string("Caf\x8e \xa5 \xd2x\xd3 \xd1 ?"));
        UPDRAFT_COMPARE(C::fromUtf8(text, C::Name::Windows1252), std::string("Caf\xe9 \x95 \x93x\x94 \x97 ?"));
        UPDRAFT_COMPARE(C::display(text, C::Name::MacRoman), std::string("Caf\x8e \xa5 \xd2x\xd3 \xd1 ?"));
        UPDRAFT_COMPARE(C::display(text, C::Name::Windows1252), std::string("Caf\xe9 - \"x\" - ?"));
        UPDRAFT_COMPARE(C::toUtf8("Caf\x8e \xd2x\xd3", C::Name::MacRoman), std::string("Caf\u00e9 \u201cx\u201d"));
        UPDRAFT_COMPARE(C::toUtf8("Caf\xe9 \x80\x81", C::Name::Windows1252), std::string("Caf\u00e9 \u20ac?"));
        UPDRAFT_COMPARE(C::fromUtf8(text, C::Name::RiscOsLatin1), std::string("Caf\xe9 \x8f \x94x\x95 \x98 ?"));
        UPDRAFT_COMPARE(C::display(text, C::Name::RiscOsLatin1), std::string("Caf\xe9 \x8f \x94x\x95 \x98 ?"));
        UPDRAFT_COMPARE(C::toUtf8("Caf\xe9 \x80\x83", C::Name::RiscOsLatin1), std::string("Caf\u00e9 \u20ac?"));
        UPDRAFT_COMPARE(C::toUtf8("Caf\u00e9", C::Name::MacRoman), std::string("Caf\u00e9")); // UTF-8 already
        UPDRAFT_COMPARE(C::toUtf8("Caf\x8e", C::Name::Ascii), std::string("Caf?"));
        UPDRAFT_COMPARE(C::fromUtf8("a\xc3", C::Name::MacRoman), std::string("a?"));
        UPDRAFT_COMPARE(C::fromUtf8("\xff\xc0\x80z", C::Name::Ascii), std::string("???z"));
    }

    // A header as MacBinary II programs write it; the checksum of "123456789" is the CRC's published check value.
    static std::string macBinary(std::size_t data, std::size_t resources)
    {
        std::string text(128, '\0');

        const auto put = [&text](std::size_t at, std::size_t v, int bytes)
        {
            for (int i = bytes - 1; i >= 0; --i, v >>= 8)
            {
                text[at + std::size_t(i)] = char(v & 0xff);
            }
        };

        text[1] = 5;
        text.replace(2, 5, "Setup").replace(65, 8, "APPLUpTs");
        text[73] = 0x20;
        put(83, data, 4);
        put(87, resources, 4);
        text[122] = char(129);
        text[123] = char(129);
        put(124, legacy::MacBinary::crc(text.substr(0, 124)), 2);
        return text;
    }

    void macBinaryFiles()
    {
        UPDRAFT_COMPARE(int(legacy::MacBinary::crc("123456789")), 0x31c3);

        std::string why;
        const std::string good = macBinary(200, 10);
        const auto binary = legacy::MacBinary::parse(good, 128 + 256 + 128, &why);

        REQUIRE_MESSAGE(binary, why);
        UPDRAFT_COMPARE(binary->type, std::uint32_t(0x4150504c)); // 'APPL'
        REQUIRE(binary->hasIcons);
        UPDRAFT_COMPARE(binary->dataAt, std::uint32_t(128));
        UPDRAFT_COMPARE(binary->resourceAt, std::uint32_t(384));

        const std::string again = binary->header("A name", 1, 2);
        const auto read = legacy::MacBinary::parse(again, 128 + 256 + 128, &why);

        REQUIRE_MESSAGE((again.size() == 128 && read), why);
        REQUIRE((read->type == binary->type && read->creator == binary->creator && read->hasIcons));
        REQUIRE((read->dataSize == 200 && read->resourceSize == 10 && read->resourceAt == binary->resourceAt));
        REQUIRE(legacy::MacBinary::parse(good, 394, &why)); // without the last padding
        REQUIRE(!legacy::MacBinary::parse(good, 393, &why));
        REQUIRE(!legacy::MacBinary::parse(good.substr(0, 127), 512, &why));
        REQUIRE(!legacy::MacBinary::parse(macBinary(0xffffffff, 0xffffffff), 512, &why));

        for (const std::size_t at : { 0, 1, 65, 74, 82, 83, 90, 124 })
        {
            std::string bad = good;
            bad[at] = char(bad[at] ^ 0x40);

            REQUIRE(!legacy::MacBinary::parse(bad, 512, &why));
        }
    }

    void riscOsFileTypes()
    {
        using Type = legacy::RiscOsFileType;

        CHECK(Type::of("!Run,feb") == 0xfeb);
        CHECK(Type::of("data,FfD") == 0xffd);
        CHECK(Type::plain("!Run,feb") == "!Run");
        CHECK(Type::plain("Sums,2024") == "Sums,2024");
        CHECK(Type::plain("one,two") == "one,two");
        CHECK(Type::written(",feb") == -1);
        CHECK(Type::of("!RunImage") == Type::kProgram);
        CHECK(Type::of("Read me.TXT") == Type::kText);
        CHECK(Type::of(".txt") == Type::kData);
        CHECK(Type::of("whatever") == Type::kData);
    }

    // As PackMan writes them on RISC OS 5.30.
    void packMansFiles()
    {
        using Files = legacy::PackManFiles;

        std::map<std::string, std::string> texts =
        {
            {
                "Status",
                "SciCalc\t2.10\tinstalled\t\ta\nCountDown\t0.24-1\tremoved\t\tu\n"
            },
            {
                "Paths",
                "# places\nApps = <Boot$Dir>.^.Apps\nApps.Desk.!Snap = <Boot$Dir>.^.Utilities.!Snap\n"
                "RiscPkg = <Packages$Dir>.Info.@\nBoot = <Boot$Dir>.^.!Boot\n"
            },
            {
                "Info.SciCalc.Files",
                "Apps.\nApps.!SciCalc.!Run\nApps.Desk.!Snap.Read/me\nRiscPkg.Copyright\n!Boot.\n"
                "!Boot.Resources.!Net.!Run\n"
            }
        };

        bool real = true;

        const Files::Reader reader
        {
            [&](const std::string& name)
            {
                const auto found = texts.find(name);

                return found == texts.end() ? std::nullopt : std::optional(found->second);
            },
            [&](const std::string& path)
            {
                return real ? base::Text::replaceAll(path, "<Boot$Dir>.^", "SDFS::Pi.$")
                            : std::string();
            }
        };

        Files files;

        CHECK(!files.refusal("SDFS::Pi.$.Apps.!Other.!Run").empty()); // nothing was read yet
        REQUIRE(files.load(reader));
        CHECK(files.refusal("SDFS::Pi.$.Apps.!Other.!Run").empty());
        CHECK(files.refusal("sdfs::Pi.$.APPS.!SciCalc.!Run").find("SciCalc") != std::string::npos);
        CHECK(!files.refusal("SDFS::Pi.$.Apps.!SciCalc").empty()); // the folder it is in
        CHECK(files.refusal("SDFS::Pi.$.Apps.!Sci").empty());
        CHECK(!files.refusal("SDFS::Pi.$.!Boot.Resources.!Net").empty()); // a place Paths doesn't name so
        CHECK(!files.refusal("SDFS::Pi.$.Utilities.!Snap.Read/me").empty());
        CHECK(!files.refusal("<Packages$Dir>.Info.SciCalc.Copyright").empty());

        const auto good = texts;

        const auto refuses = [&]
        {
            const bool refused = !files.load(reader) && !files.refusal("SDFS::Pi.$.Apps.!Other.!Run").empty();

            texts = good;
            return refused;
        };

        for (const auto& [name, text] : good)
        {
            texts.erase(name);
            CHECK_MESSAGE(refuses(), name);
        }

        texts["Status"] = "SciCalc\t2.10\tthinking\t\ta\n";
        CHECK(refuses());
        texts["Status"] = "Sci.Calc\t2.10\tinstalled\n";
        CHECK(refuses());
        texts["Paths"] = "Apps\n";
        CHECK(refuses());
        texts["Info.SciCalc.Files"] = "Nowhere.!Run\n";
        CHECK(refuses());
        real = false;
        CHECK(refuses());
    }
};

UPDRAFT_CASE(TstLegacy, riscOsFileTypes)
UPDRAFT_CASE(TstLegacy, packMansFiles)
UPDRAFT_CASE(TstLegacy, followsTheTrustFile)
UPDRAFT_CASE(TstLegacy, nothingCountsWithoutATrustFile)
UPDRAFT_CASE(TstLegacy, followsTheRootsOfItsFleet)
UPDRAFT_CASE(TstLegacy, anAccountIsHeldToItsRights)
UPDRAFT_CASE(TstLegacy, installsOnceAndRemembers)
UPDRAFT_CASE(TstLegacy, anyOtherExitCodeIsAFailure)
UPDRAFT_CASE(TstLegacy, anUnknownEndIsNeverInstalled)
UPDRAFT_CASE(TstLegacy, asksForTheRestartUntilItHappened)
UPDRAFT_CASE(TstLegacy, anInterruptedInstallWaitsForAPerson)
UPDRAFT_CASE(TstLegacy, automaticTriesAVersionOnce)
UPDRAFT_CASE(TstLegacy, whatWasTamperedWithNeverRuns)
UPDRAFT_CASE(TstLegacy, anOlderPolicyNeverComesBack)
UPDRAFT_CASE(TstLegacy, damagedRecordsStopEverything)
UPDRAFT_CASE(TstLegacy, nothingRunsWhenItCannotBeRecorded)
UPDRAFT_CASE(TstLegacy, theOwnerDecidesWhatMayRun)
UPDRAFT_CASE(TstLegacy, whatItCannotCheckOrRunIsRefused)
UPDRAFT_CASE(TstLegacy, goingBackIsRefused)
UPDRAFT_CASE(TstLegacy, waitsForThePublishersTime)
UPDRAFT_CASE(TstLegacy, argumentsAreFilledIn)
UPDRAFT_CASE(TstLegacy, settingsItCannotHonourAreErrors)
UPDRAFT_CASE(TstLegacy, whereApplicationsGo)
UPDRAFT_CASE(TstLegacy, pathsOfEachSystem)
UPDRAFT_CASE(TstLegacy, commandLine)
UPDRAFT_CASE(TstLegacy, saysWhatIsGoingOn)
UPDRAFT_CASE(TstLegacy, installAllLeavesOutWhatAsksQuestions)
UPDRAFT_CASE(TstLegacy, macBinaryFiles)
UPDRAFT_CASE(TstLegacy, theWindowReadsWhatWasWritten)
UPDRAFT_CASE(TstLegacy, whatTheWindowsShow)
UPDRAFT_CASE(TstLegacy, charsets)
UPDRAFT_CASE(TstLegacy, aSystemsOwnWords)
UPDRAFT_CASE(TstLegacy, computersWithoutAName)
