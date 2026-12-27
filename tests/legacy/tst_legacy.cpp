// The small client's rules, on a pretend old machine: what it accepts, runs, remembers and refuses.
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/MacBinary.h"

#include "LegacyFixture.h"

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
            : engine(m, u.config(settings), u.state())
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
        legacy::Engine engine;
    };

    static bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

    static std::string refusedAs(FakeMachine& m, const UpdateFolder& u, const Json& settings)
    {
        Session s(m, u, settings);
        REQUIRE(s.check());
        REQUIRE(!s.status().canInstall);
        std::string why;
        REQUIRE(!s.engine.install("fix", &why));
        REQUIRE(m.runs.empty());
        REQUIRE(s.status().installed.empty());
        return why;
    }

    static std::string refusedAs(const UpdateFolder& u)
    {
        FakeMachine m;
        return refusedAs(m, u, u.settings());
    }

public:
    // The publisher signs with another key; the folder's trust.json says whose it is.
    void followsTheTrustFile()
    {
        using test::TestFleet;
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        std::string id;

        {
            Session s(m, u);
            REQUIRE(s.install());
            id = s.engine.machineId();
        }

        const auto next = base::Crypto::generateKeyPair();
        u.approveWith(next.secretKey);
        u.policy(2, UpdateFolder::channel("2.0.0"));
        u.release("2.0.0");

        {
            Session s(m, u);
            REQUIRE((!s.check() && contains(s.why, "does not trust")));
        }

        const auto dropOldest = [](TestFleet& f)
        {
            auto& c = f.account(UpdateFolder::kPublisher).certificates;
            c.erase(c.begin());
        };

        u.trust(
            [&](TestFleet& f)
            {
                f.certify(UpdateFolder::kPublisher, 90 * TestFleet::kDay, next);
                dropOldest(f);
            });
        u.publishCatalogue();

        {
            Session s(m, u);
            REQUIRE((s.check() && !s.install() && contains(s.why, "does not trust")));
        } // the grant is from the old key

        u.trust(
            [&](TestFleet& f)
            {
                f.file.keptGrants.push_back(base::Crypto::sha256Hex(u.software.catalog.packages.at(0).grant));
            });

        {
            Session s(m, u);
            REQUIRE_MESSAGE(s.install(), s.why);
            UPDRAFT_COMPARE(s.status().installed, std::string("2.0.0"));
            UPDRAFT_COMPARE(s.engine.machineId(), id);
        }

        // it is remembered, and what is not from the root changes nothing
        base::Fs::remove(u.root() + "/trust.json");
        u.policy(3, UpdateFolder::channel("2.0.0"));

        {
            Session s(m, u);
            REQUIRE_MESSAGE(s.check(), s.why);
        }

        const std::string good = u.fleet.json(), sig = u.fleet.sig();
        const auto stays = [&](const std::string& json, const std::string& signature)
        {
            UpdateFolder::put(u.root() + "/trust.json", json);
            UpdateFolder::put(u.root() + "/trust.json.sig", signature);
            Session s(m, u);
            REQUIRE_MESSAGE(s.check(), s.why);

            for (const auto& [name, value] : s.engine.facts())
            {
                if (name == "Trust file")
                {
                    REQUIRE_MESSAGE(
                        value.starts_with(std::to_string(u.fleet.file.serial) + ". The newest was refused: "), value);
                }
            }
        };

        stays("nonsense", sig);
        stays(good + " ", sig);
        stays(UpdateFolder().fleet.json(), UpdateFolder().fleet.sig());

        // the file it has, with a signature that is none: nothing new, so nothing is refused
        UpdateFolder::put(u.root() + "/trust.json", good);
        UpdateFolder::put(u.root() + "/trust.json.sig", Signatures::file(DocumentKind::Trust, good, next.secretKey));

        {
            Session s(m, u);
            REQUIRE_MESSAGE(s.check(), s.why);

            for (const auto& [name, value] : s.engine.facts())
            {
                if (name == "Trust file")
                {
                    UPDRAFT_COMPARE(value, std::to_string(u.fleet.file.serial));
                }
            }
        }

        // with the old key again: refused, and why the file beside it was not used is said too
        UpdateFolder::put(u.root() + "/trust.json", "nonsense");
        u.approveWith({});
        u.policy(4);

        {
            Session s(m, u);
            REQUIRE((!s.check() && contains(s.why, "trust.json")));
        }
    }

    // Set up with the root alone; without a trust file nobody may sign anything.
    void nothingCountsWithoutATrustFile()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        base::Fs::remove(u.root() + "/trust.json");

        {
            Session s(m, u);
            REQUIRE((!s.check() && contains(s.why, "no trust file yet")));
        }

        u.publishTrust();
        REQUIRE(Session(m, u).install());

        // the root signs trust files only
        UpdateFolder other;
        FakeMachine n;
        other.approveWith(other.fleet.rootPair.secretKey);
        other.policy(1);
        REQUIRE(!Session(n, other).check());
        other.approveWith({});
        other.policy(1);
        other.approveWith(other.fleet.rootPair.secretKey);
        other.release("1.0.0");
        REQUIRE(contains(refusedAs(n, other, other.settings()), "does not trust"));
    }

    // A new root, twice, while this computer was off: it follows, remembers it, and its id stays.
    void followsTheRootsOfItsFleet()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        REQUIRE(Session(m, u).check());

        for (int i = 0; i < 2; ++i)
        {
            u.trust(
                [](test::TestFleet& f)
                {
                    f.changeRoot();
                });
        }

        u.policy(2);

        {
            Session s(m, u);
            REQUIRE_MESSAGE(s.check(), s.why);
        }

        base::Fs::remove(u.root() + "/roots.json"); // not needed again
        Session s(m, u);
        REQUIRE_MESSAGE(s.install(), s.why);
        // without the chain nobody moves
        UpdateFolder other;
        FakeMachine n;
        other.policy(1);
        REQUIRE(Session(n, other).check());
        other.trust(
            [](test::TestFleet& f)
            {
                f.changeRoot();
                f.chain = {};
            });
        other.policy(2);
        Session t(n, other);
        REQUIRE(t.check()); // the accounts have the keys they had, and the file it knows still lists them
    }

    // Rights, dates and the machines an account is for hold here as they do for the agent.
    void anAccountIsHeldToItsRights()
    {
        using test::TestFleet;
        const auto refused = [](const std::function<void(TestFleet&)>& change,
                                base::TimePoint now = * base::Time::parseIso("2026-12-22T12:00:00Z"))
        {
            UpdateFolder u;
            FakeMachine m;
            m.time = now;
            u.policy(1);
            u.trust(change);
            Session s(m, u);
            return s.check() ? std::string() : s.why;
        };

        const auto pat = [](TestFleet& f) -> Account&
        {
            return f.account(UpdateFolder::kPublisher);
        };

        UPDRAFT_COMPARE(refused([](TestFleet&) {}), std::string());
        REQUIRE(contains(refused(
                             [&](TestFleet& f)
                             {
                                 pat(f).may = { Right::kRelease };
                             }),
                         "needs the right"));
        REQUIRE(contains(refused(
                             [&](TestFleet& f)
                             {
                                 pat(f).allMachines = false;
                                 pat(f).machines = { std::string(32, 'a') };
                             }),
                         "for this machine"));
        REQUIRE(
            contains(refused([](TestFleet&) {}, *base::Time::parseIso("2027-03-05T00:00:00Z")), "certificate ended"));
        REQUIRE(contains(refused([](TestFleet&) {}, *base::Time::parseIso("1998-01-01T00:00:00Z")),
                         "clock is wrong")); // a dead battery

        // a release the root vouches for outlives its signer
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        u.trust(
            [&](TestFleet& f)
            {
                pat(f).may = { Right::kPolicy, Right::kSoftware, Right::kGrant };
            });
        REQUIRE(contains(refusedAs(m, u, u.settings()), "needs the right"));
        std::string why;
        const std::string manifest = *legacy::Files::read(m, u.releaseFolder("1.0.0") + "/manifest.json", 100000, &why);
        u.trust(
            [&](TestFleet& f)
            {
                f.file.keptReleases.push_back(base::Crypto::sha256Hex(manifest));
            });
        REQUIRE(Session(m, u).install());
    }

    void installsOnceAndRemembers()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        std::string seen;
        m.onRun = [&](const legacy::RunRequest& r)
        {
            std::string why;
            seen = *legacy::Files::read(m, r.file, 1000, &why);
        };

        Session s(m, u);
        UPDRAFT_COMPARE(s.status().message, std::string("Not checked"));
        REQUIRE(s.check());
        UPDRAFT_COMPARE(s.status().available, std::string("1.0.0"));
        REQUIRE(s.status().canInstall);
        REQUIRE(m.runs.empty()); // a check runs nothing
        std::string why;
        REQUIRE_MESSAGE(s.engine.install("fix", &why), why);
        UPDRAFT_COMPARE(m.runs.size(), std::size_t(1));
        UPDRAFT_COMPARE(m.runs[0].file, u.state() + "/work/package.bat");
        UPDRAFT_COMPARE(seen, std::string("@echo off\r\nrem 1.0.0\r\n"));
        REQUIRE(!legacy::Files::exists(m, m.runs[0].file)); // the copy goes when it is done
        UPDRAFT_COMPARE(s.status().message, std::string("Up to date"));

        Session again(m, u);
        UPDRAFT_COMPARE(again.status().installed, std::string("1.0.0"));
        REQUIRE(!again.install());
        UPDRAFT_COMPARE(m.runs.size(), std::size_t(1));
    }

    void anyOtherExitCodeIsAFailure()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0", "SETUP.EXE",
                  [](Json& a, Json&)
                  {
                      a.set("installer", Json()
                                             .set("type", "custom")
                                             .set("success_codes", Json(Json::Array{ 0, 5 }))
                                             .set("reboot_codes", Json(Json::Array{ 3010 })));
                  });

        for (const legacy::RunResult& r :
             { legacy::RunResult{ End::Exited, 1, {} }, { End::NotStarted, 0, "no memory" }, { End::TimedOut, 0, {} } })
        {
            m.result = r;
            Session s(m, u);
            REQUIRE(!s.install());
            REQUIRE(s.status().installed.empty());
            REQUIRE(contains(s.status().message, "Failed: "));
            REQUIRE(s.status().canInstall); // a person may try again
        }

        m.result =
        {
            End::Exited,
            5,
            {}
        };

        Session s(m, u);
        REQUIRE(s.install());
        UPDRAFT_COMPARE(s.status().installed, std::string("1.0.0"));
    }

    void anUnknownEndIsNeverInstalled()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");

        m.result =
        {
            End::Unknown,
            0,
            {}
        };

        Session s(m, u);
        REQUIRE(s.install());
        REQUIRE(s.status().installed.empty());
        REQUIRE(contains(s.status().message, "Opened"));

        // an installer that asks questions counts the same, even when it ends well
        u.policy(2, UpdateFolder::channel("1.1.0"));
        u.release("1.1.0", "SETUP.EXE",
                  [](Json& a, Json&)
                  {
                      a.set("installer", Json().set("type", "custom").set("attended", true));
                  });

        m.result =
        {
            End::Exited,
            0,
            {}
        };

        Session t(m, u);
        REQUIRE(t.install());
        REQUIRE(m.runs.back().attended);
        REQUIRE(t.status().installed.empty());
    }

    void asksForTheRestartUntilItHappened()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0", "SETUP.EXE",
                  [](Json& a, Json&)
                  {
                      a.set("installer", Json().set("type", "custom").set("reboot_codes", Json(Json::Array{ 3010 })));
                  });

        m.result =
        {
            End::Exited,
            3010,
            {}
        };

        Session s(m, u);
        REQUIRE(s.install());
        REQUIRE(s.status().restart);
        m.time += std::chrono::minutes(30);
        m.uptime += 30 * 60;
        REQUIRE(Session(m, u).status().restart);
        m.uptime = 60;
        REQUIRE(!Session(m, u).status().restart);
        UPDRAFT_COMPARE(Session(m, u).status().installed, std::string("1.0.0"));
    }

    void anInterruptedInstallWaitsForAPerson()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        std::string halfway;
        m.onRun = [&](const legacy::RunRequest&)
        {
            std::string why;
            halfway = *legacy::Files::read(m, u.state() + "/state.jsn", 100000, &why);
        };

        REQUIRE(Session(m, u).install());
        u.put(u.state() + "/state.jsn", halfway); // the machine stopped while it ran
        Json automatic = u.settings();
        automatic.set("install_mode", "auto");
        Session s(m, u, automatic);
        REQUIRE(contains(s.status().message, "Interrupted: 1.0.0"));
        REQUIRE(s.check());
        s.engine.installAutomatic();
        UPDRAFT_COMPARE(m.runs.size(), std::size_t(1));
        REQUIRE(contains(s.status().message, "Interrupted: 1.0.0"));
        REQUIRE(s.install());
        UPDRAFT_COMPARE(m.runs.size(), std::size_t(2));
    }

    void automaticTriesAVersionOnce()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        Json automatic = u.settings();
        automatic.set("install_mode", "auto");

        m.result =
        {
            End::Exited,
            1,
            {}
        };

        for (int i = 0; i < 3; ++i)
        {
            Session s(m, u, automatic);
            REQUIRE(s.check());
            s.engine.installAutomatic();
        }

        UPDRAFT_COMPARE(m.runs.size(), std::size_t(1));
        u.policy(2, UpdateFolder::channel("1.0.1"));
        u.release("1.0.1");

        m.result =
        {
            End::Exited,
            0,
            {}
        };

        Session s(m, u, automatic);
        REQUIRE(s.check());
        s.engine.installAutomatic();
        UPDRAFT_COMPARE(s.status().installed, std::string("1.0.1"));

        Session asks(m, u); // "ask" is the default: nothing starts by itself
        u.policy(3, UpdateFolder::channel("1.0.2"));
        u.release("1.0.2");
        REQUIRE(asks.check());
        asks.engine.installAutomatic();
        UPDRAFT_COMPARE(m.runs.size(), std::size_t(2));
    }

    void whatWasTamperedWithNeverRuns()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        Session s(m, u);
        REQUIRE(s.check());
        u.put(u.releaseFolder("1.0.0") + "/FIX.BAT", "@echo off\r\nrem 6.6.6\r\n"); // same size, other content
        REQUIRE(!s.engine.install("fix", &s.why));
        REQUIRE(contains(s.why, "not the file the publisher approved"));
        REQUIRE(!legacy::Files::exists(m, u.state() + "/work/package.bat"));

        u.release("1.0.0");
        const std::string manifest = u.releaseFolder("1.0.0") + "/manifest.json";
        std::string why;
        std::string bytes = *legacy::Files::read(m, manifest, 100000, &why);
        u.put(manifest, bytes + " ");
        REQUIRE(contains(refusedAs(m, u, u.settings()), "signature verification failed"));
        u.release("1.0.0", "FIX.BAT",
                  [](Json&, Json& mf)
                  {
                      mf.set("version", "0.9.0");
                  }); // signed, but for another version
        REQUIRE(contains(refusedAs(m, u, u.settings()), "describes fix 0.9.0"));

        u.put(u.root() + "/channels.json", *legacy::Files::read(m, u.root() + "/channels.json", 100000, &why) + " ");
        Session t(m, u);
        REQUIRE(!t.check());
        REQUIRE(contains(t.why, "signature verification failed"));
        REQUIRE(std::remove((u.root() + "/channels.json.sig").c_str()) == 0);
        REQUIRE(!Session(m, u).check());
        REQUIRE(m.runs.empty());
    }

    void anOlderPolicyNeverComesBack()
    {
        UpdateFolder u;
        FakeMachine m;
        u.release("1.0.0");
        u.policy(5);
        REQUIRE(Session(m, u).check());
        u.policy(4);
        Session older(m, u);
        REQUIRE(!older.check());
        REQUIRE(contains(older.why, "older than one that was already used"));
        u.policy(5, UpdateFolder::channel("2.0.0"));
        Session changed(m, u);
        REQUIRE(!changed.check());
        REQUIRE(contains(changed.why, "changed without a new number"));
        u.policy(5);
        REQUIRE(Session(m, u).check());

        Json settings = u.settings();
        settings.set("min_policy_serial", 9);
        Session least(m, u, settings);
        REQUIRE(!least.check());
        u.policy(6, {}, Json().set("format", 2).set("expires", "2026-12-22T11:00:00Z"));
        Session expired(m, u);
        REQUIRE(!expired.check());
        REQUIRE(contains(expired.why, "expired"));
        u.policy(6, {}, Json().set("format", 2).set("expires", "2026-12-22T13:00:00Z"));
        REQUIRE(Session(m, u).check());
    }

    void damagedRecordsStopEverything()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(5);
        u.release("1.0.0");
        REQUIRE(Session(m, u).install());
        const std::string current = u.state() + "/state.jsn", backup = u.state() + "/state.bak";
        REQUIRE(legacy::Files::exists(m, backup));
        u.put(current, "{\"format\":1");
        u.policy(4);
        Session s(m, u); // the backup still knows the policy
        REQUIRE(!s.check());
        u.put(current, "{\"format\":1");
        u.put(backup, "");
        legacy::Engine e(m, u.config(u.settings()), u.state());
        std::string why;
        REQUIRE(!e.open(&why));
        REQUIRE(contains(why, "damaged"));
        // a damaged trust record trusts nobody, not even the good file in the folder
        legacy::State broken;
        broken.trust = R"({"format":1,"trust":"AAAA","signature":"x"})";
        u.put(current, broken.toJson());
        u.policy(6);
        Session t(m, u);
        REQUIRE((!t.check() && contains(t.why, "damaged")));
        // stopped between the two renames: only the new file and the backup are there
        std::remove(current.c_str());
        legacy::State kept;
        kept.policies.accept("pat", 7, std::string(64, 'a'));
        u.put(u.state() + "/state.new", kept.toJson());
        const auto found = legacy::StateFile(m, u.state()).load(&why);
        REQUIRE(found);
        UPDRAFT_COMPARE(found->policies.lastSerial(), std::int64_t(7));
    }

    void nothingRunsWhenItCannotBeRecorded()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        Session s(m, u);
        REQUIRE(s.check());
        m.diskFull = true;
        REQUIRE(!s.engine.install("fix", &s.why));
        REQUIRE(m.runs.empty());
        m.diskFull = false;
        REQUIRE(s.install()); // nothing had run, so nothing was held against it
    }

    void theOwnerDecidesWhatMayRun()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        Json off = u.settings();
        off.set("external_installers", Json().set("enabled", false));
        REQUIRE(contains(refusedAs(m, u, off), "external_installers.enabled"));
        u.offer("fix");
        REQUIRE(contains(refusedAs(m, u, u.settings()), "does not allow a vendor's installer"));
        u.withdraw("fix");
        REQUIRE(contains(refusedAs(m, u, u.settings()), "not in the software catalogue"));
        Json free = u.settings();
        free.set("external_installers", Json().set("without_grant", true));

        {
            FakeMachine own;
            UpdateFolder there;
            there.policy(1);
            there.release("1.0.0");
            there.withdraw("fix");
            Json o = there.settings();
            Session s(own, there, o.set("external_installers", Json().set("without_grant", true)));
            REQUIRE_MESSAGE(s.install(), s.why);
        }

        Grant gone;
        gone.kind = Grant::Kind::Withdrawn;
        u.offer("fix", gone);
        REQUIRE(contains(refusedAs(m, u, free), "it was withdrawn"));
        u.allowVendor();

        u.release("1.0.0", "FIX.BAT",
                  [](Json& a, Json&)
                  {
                      a.set("installer", Json()
                                             .set("type", "custom")
                                             .set("license", Json()
                                                                 .set("name", "ACME")
                                                                 .set("text_url", "https://acme.example/l")
                                                                 .set("sha256", std::string(64, 'a'))));
                  });
        REQUIRE(contains(refusedAs(m, u, u.settings()), "does not accept the licence ACME"));
        u.allowVendor({}, { "ACME" });
        Session s(m, u, u.settings());
        REQUIRE_MESSAGE(s.install(), s.why);
    }

    void whatItCannotCheckOrRunIsRefused()
    {
        UpdateFolder u;
        u.policy(1);
        u.release("1.0.0", "FIX.BAT",
                  [](Json& a, Json&)
                  {
                      a.set("installer", Json().set("type", "custom").set("signer", Json().set("subject", "ACME")));
                  });
        REQUIRE(contains(refusedAs(u), "signature cannot be checked"));
        u.release("1.0.0", "FIX.BAT",
                  [](Json& a, Json&)
                  {
                      a.erase("asset");
                      a.set("url", "https://acme.example/fix.bat");
                  });
        REQUIRE(contains(refusedAs(u), "web address"));
        u.release("1.0.0", "FIX.MSI",
                  [](Json& a, Json&)
                  {
                      a.set("installer", Json().set("type", "msi"));
                  });
        REQUIRE(contains(refusedAs(u), "No msi here"));
        u.release("1.0.0", "FIX.COM", {});
        REQUIRE(contains(refusedAs(u), "Cannot run .com"));
        u.release("1.0.0", "CON.BAT", {});
        REQUIRE(contains(refusedAs(u), "name cannot be used"));
        u.release("1.0.0", "FIX.BAT",
                  [](Json& a, Json&)
                  {
                      a.erase("installer");
                  });
        REQUIRE(contains(refusedAs(u), "Updraft packages cannot be installed"));
        u.release("1.0.0", "FIX.BAT",
                  [](Json& a, Json&)
                  {
                      a.set("platform", "windows-x64");
                  });
        REQUIRE(contains(refusedAs(u), "Not made for this system"));
        u.release("1.0.0", "FIX.BAT",
                  [](Json&, Json& mf)
                  {
                      mf.set("min_agent", "9.0.0");
                  });
        REQUIRE(contains(refusedAs(u), "Needs Updraft 9.0.0"));
        u.policy(2, UpdateFolder::channel("1.0.0").set("recalled", Json(Json::Array{ "1.0.0" })));
        REQUIRE(contains(refusedAs(u), "recalled"));
    }

    void goingBackIsRefused()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1, UpdateFolder::channel("2.0.0"));
        u.release("2.0.0");
        u.release("1.0.0");
        REQUIRE(Session(m, u).install());
        u.policy(2);
        Session s(m, u);
        REQUIRE(!s.install());
        REQUIRE(contains(s.why, "goes back to 1.0.0. The publisher names no way to uninstall it"));
        u.policy(3, UpdateFolder::channel("3.0.0"));
        u.release("3.0.0", "FIX.BAT",
                  [](Json&, Json& mf)
                  {
                      mf.set("upgrade_from", ">=2.5.0");
                  });
        Session t(m, u);
        REQUIRE(!t.install());
        REQUIRE(contains(t.why, "Cannot be installed over 2.0.0"));
        UPDRAFT_COMPARE(m.runs.size(), std::size_t(1));
    }

    void waitsForThePublishersTime()
    {
        UpdateFolder u;
        FakeMachine m;
        u.release("1.0.0");
        const Json later = Json().set("version", "1.0.0").set("install_at", "2026-12-22T15:00:00Z");
        u.policy(1, Json().set("channels", Json().set("stable", later)), Json().set("format", 2));
        Session s(m, u);
        REQUIRE(!s.install());
        REQUIRE(contains(s.why, "Not before 2026-12-22"));
        m.time += std::chrono::hours(4);
        REQUIRE(s.install());
    }

    void argumentsAreFilledIn()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0", "SETUP.EXE",
                  [](Json& a, Json&)
                  {
                      a.set("installer", Json()
                                             .set("type", "custom")
                                             .set("args", Json(Json::Array{ "/log={file}.log", "/dir={root}" }))
                                             .set("root", "C:\\ACME")
                                             .set("timeout_min", 5));
                  });
        REQUIRE(Session(m, u).install());
        UPDRAFT_COMPARE(m.runs[0].args,
                        (std::vector<std::string>{ "/log=" + u.state() + "/work/package.exe.log", "/dir=C:\\ACME" }));
        UPDRAFT_COMPARE(m.runs[0].timeoutSeconds, 300);
        u.policy(2, UpdateFolder::channel("1.1.0"));
        u.release("1.1.0", "SETUP.EXE",
                  [](Json& a, Json&)
                  {
                      a.set("installer", Json().set("type", "nsis"));
                  });
        REQUIRE(Session(m, u).install());
        UPDRAFT_COMPARE(m.runs[1].args, std::vector<std::string>{ "/S" });
    }

    void settingsItCannotHonourAreErrors()
    {
        UpdateFolder u;
        const auto refused = [&](const std::string& key, Json value)
        {
            Json c = u.settings();
            c.set(key, std::move(value));
            std::string why;
            REQUIRE(!Config::fromJson(c.dump(), Paths(Paths::Style::Posix), &why));
            return why;
        };

        REQUIRE(contains(refused("report", Json().set("url", "https://fleet.example")), "report.url"));
        REQUIRE(contains(refused("report", Json().set("url", "http://fleet.example/updates")), "report.url"));
        REQUIRE(contains(refused("report", Json().set("live", true)), "does not support \"live\""));
        REQUIRE(contains(refused("enrol_code", "ABCDE"), "report.url"));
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

        Json windows = u.settings(); // a setting for Macs only
        windows.set("applications", "C:\\Programs").set("source", Json().set("url", "file:///D:/updates"));
        std::string why;
        REQUIRE(!Config::fromJson(windows.dump(), Paths(Paths::Style::Windows), &why));
        REQUIRE(contains(why, "only the Mac clients"));
    }

    void whereApplicationsGo()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        Json c = u.settings();
        REQUIRE(Session(m, u, c).install());
        UPDRAFT_COMPARE(m.runs[0].applications, std::string());
        c.set("applications", "/Volumes/Big/Applications");
        u.policy(2, UpdateFolder::channel("1.1.0"));
        u.release("1.1.0");
        REQUIRE(Session(m, u, c).install());
        UPDRAFT_COMPARE(m.runs[1].applications, std::string("/Volumes/Big/Applications"));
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
        UPDRAFT_COMPARE(Paths(Paths::Style::Windows).join("D:", "a"), std::string("D:\\a"));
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
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0", "FIX.BAT",
                  [](Json&, Json& manifest)
                  {
                      manifest.set("notes_md", "First line\nsecond line");
                  });
        u.put(u.state() + "/config.jsn", u.settings().dump());
        const auto run = [&](std::vector<std::string> args)
        {
            legacy::Cli c(m, u.state());
            const int code = c.run(args);
            return std::pair(code, c.output() + c.view().ini());
        };

        UPDRAFT_COMPARE(run({}).first, int(legacy::Cli::Usage));
        UPDRAFT_COMPARE(run({ "install" }).first, int(legacy::Cli::Usage));
        UPDRAFT_COMPARE(run({ "check" }).first, int(legacy::Cli::Ok));
        REQUIRE(contains(run({ "check" }).second, "fix  - -> 1.0.0  Ready to install\n"));
        UPDRAFT_COMPARE(run({ "install", "other" }).first, int(legacy::Cli::Failed));
        UPDRAFT_COMPARE(run({ "install", "fix" }).first, int(legacy::Cli::Ok));
        REQUIRE(contains(run({ "status" }).second, "Installed=1.0.0"));
        u.put(u.state() + "/config.jsn", "{");
        UPDRAFT_COMPARE(run({ "status" }).first, int(legacy::Cli::Failed));
        REQUIRE(!contains(run({ "status" }).second, "[Software1]"));
        REQUIRE(contains(run({ "check" }).second, "Status=4Check failed\r\n"));
    }

    // What a window shows: a word, an icon and advice for every state, and one sentence for all of them.
    void saysWhatIsGoingOn()
    {
        using K = legacy::ProductStatus::Kind;
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0");
        Session s(m, u);
        const auto shows = [&](K kind, const std::string& state, const std::string& headline, bool advice)
        {
            UPDRAFT_COMPARE(int(s.status().kind), int(kind));
            UPDRAFT_COMPARE(s.status().state, state);
            UPDRAFT_COMPARE(legacy::Engine::headline(s.engine.status()), headline);
            UPDRAFT_COMPARE(!s.status().advice.empty(), advice);
        };

        shows(K::Unknown, "Not checked", "Not checked yet", false);
        REQUIRE(s.check());
        shows(K::Ready, "Ready", "1 update ready", false);

        m.result =
        {
            End::Exited,
            1,
            {}
        };

        REQUIRE(!s.install());
        shows(K::Failed, "Failed", "1 needs attention", true);

        m.result =
        {
            End::Exited,
            0,
            {}
        };

        REQUIRE(s.install());
        shows(K::Current, "Up to date", "Everything is up to date", false);

        Json off = u.settings();
        off.set("external_installers", Json().set("enabled", false));
        u.policy(2, UpdateFolder::channel("1.1.0"));
        u.release("1.1.0");
        Session blocked(m, u, off);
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
            UpdateFolder u;
            FakeMachine m;
            u.policy(1);
            u.release("1.0.0", "SETUP.EXE",
                      [&](Json& a, Json&)
                      {
                          a.set("installer", Json().set("type", "custom").set("attended", attended));
                      });
            u.put(u.state() + "/config.jsn", u.settings().dump());
            legacy::Cli c(m, u.state());
            UPDRAFT_COMPARE(c.run({ "install-all" }), int(legacy::Cli::Ok));
            UPDRAFT_COMPARE(m.runs.size(), std::size_t(attended ? 0 : 1));
            const legacy::View v = c.view();
            UPDRAFT_COMPARE(v.status.text, std::string(attended ? "1 update ready" : "Everything is up to date"));
            REQUIRE(!v.canUpdate);
            UPDRAFT_COMPARE(v.software[0].canInstall, attended);
        }
    }

    // The window is a program of its own on Windows 9x: what it reads back is what the engine said.
    void theWindowReadsWhatWasWritten()
    {
        UpdateFolder u;
        FakeMachine m;
        u.policy(1);
        u.release("1.0.0", "FIX.BAT",
                  [](Json&, Json& manifest)
                  {
                      manifest.set(
                          "notes_md",
                          "# Fix 1.0\n\n- **Fast**, see [the site](https://a.example)\n- Caf\u00e9 \u2014 `x=1`");
                  });
        u.put(u.state() + "/config.jsn", u.settings().dump());
        legacy::Cli c(m, u.state());
        UPDRAFT_COMPARE(c.run({ "check" }), int(legacy::Cli::Ok));
        const legacy::View v = c.view(), back = legacy::View::fromIni(v.ini());
        UPDRAFT_COMPARE(back.ini(), v.ini());
        UPDRAFT_COMPARE(back.software.size(), std::size_t(1));
        UPDRAFT_COMPARE(back.software[0].title, std::string("fix 1.0.0 is ready to install"));
        UPDRAFT_COMPARE(back.software[0].notes,
                        std::string("Fix 1.0\n\n- Fast, see the site\n- Caf? - x=1")); // plain ASCII on this machine
        UPDRAFT_COMPARE(int(back.software[0].state.tone), int(legacy::View::Tone::Accent));
        REQUIRE(back.canUpdate);
        REQUIRE(back.facts.size() >= 6);
        REQUIRE(back.history.empty());
        UPDRAFT_COMPARE(c.run({ "install", "fix" }), int(legacy::Cli::Ok));
        UPDRAFT_COMPARE(c.view().history.size(), std::size_t(1));
        UPDRAFT_COMPARE(c.view().history[0].result.text, std::string("Succeeded"));

        for (int i = 0; i < 60; ++i)
        { // the list stays short
            m.time += std::chrono::hours(1);
            u.policy(2 + i, UpdateFolder::channel("1.0." + std::to_string(i + 1)));
            u.release("1.0." + std::to_string(i + 1));
            REQUIRE(c.run({ "install", "fix" }) == int(legacy::Cli::Ok));
        }

        UPDRAFT_COMPARE(c.view().history.size(), legacy::State::kMaxHistory);
        UPDRAFT_COMPARE(c.view().history[0].version, std::string("1.0.60"));
        legacy::View::fromIni("[Software1]\nState=9x\n[Software1\n=\nName"); // nonsense is not a crash
    }

    // What the three windows put in their systems' own controls, and when their buttons rest.
    void whatTheWindowsShow()
    {
        using legacy::Contents;
        using Action = Contents::Action;
        using Tab = Contents::Tab;
        Contents c;
        c.read("");
        UPDRAFT_COMPARE(c.status(), std::string("Not checked yet"));
        UPDRAFT_COMPARE(c.detail().title, std::string("No managed software yet"));
        REQUIRE(!c.hasNotes());
        legacy::View noted;
        noted.software.resize(2);
        noted.software[1].notes = "Faster";
        Contents withNotes;
        withNotes.show(noted);
        withNotes.select(0);
        REQUIRE(!withNotes.hasNotes()); // it goes by the selected product
        withNotes.select(1);
        REQUIRE(withNotes.hasNotes());
        REQUIRE(c.can(Action::Check));
        REQUIRE(!c.can(Action::Install));
        REQUIRE(c.selected().empty());

        legacy::View v;
        v.status = { legacy::View::Tone::Warning, "1 update ready, 1 needs attention" };
        v.canUpdate = true;

        v.software =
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

        v.history =
        {
            {
                "2026-12-22 20:44",
                "fonts",
                "1.1.0",
                { legacy::View::Tone::Danger, "Failed" },
                "Ended with code 5"
            }
        };

        v.facts =
        {
            {
                "Updraft",
                "0.1.0"
            }
        };

        c.show(v);

        v.packages =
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

        c.show(v);

        for (int i = 0; i < Contents::kTabs; ++i)
        {
            const auto& columns = Contents::columns(Tab(i));
            int all = 0;

            for (const Contents::Column& column : columns)
            {
                all += column.percent;
            }

            UPDRAFT_COMPARE(all, 100);
            REQUIRE(c.rows(Tab(i)).empty() == (Tab(i) == Tab::Programs)); // those the window reads itself

            for (const Contents::Row& row : c.rows(Tab(i)))
            {
                UPDRAFT_COMPARE(row.size(), columns.size());
            }
        }

        REQUIRE((c.rows(Tab::Updates)[0] == Contents::Row{ "fonts", "-", "1.2.0", "stable", "Ready" }));
        REQUIRE((c.task(Action::Install).arguments == std::vector<std::string>{ "install", "fonts" }));
        REQUIRE(c.can(Action::Install));
        c.busy("Checking");
        UPDRAFT_COMPARE(c.status(), std::string("Checking..."));
        c.choose(0);

        for (int a = 0; a <= int(Action::Ask); ++a)
        {
            REQUIRE(!c.can(Action(a)));
        }

        c.busy("");
        c.select(99);
        UPDRAFT_COMPARE(c.selected(), std::string("office"));
        REQUIRE(!c.can(Action::Install));
        REQUIRE(c.can(Action::UpdateAll));
        v.software.erase(v.software.begin());
        c.show(v);
        UPDRAFT_COMPARE(c.selected(), std::string("office")); // the same product, now in another row
        c.select(-1);
        UPDRAFT_COMPARE(c.row(), 0);
        v.error = "cannot open channels.json";
        c.show(v);
        UPDRAFT_COMPARE(c.detail().text, v.error);
    }

    // Two computers nobody gave a name are still two.
    void computersWithoutAName()
    {
        UpdateFolder u, other;
        FakeMachine m;
        m.name.clear();
        u.policy(1);
        u.release("1.0.0");
        const auto id = [&m](UpdateFolder& at)
        {
            at.put(at.state() + "/config.jsn", at.settings().dump());
            legacy::Cli c(m, at.state());
            REQUIRE(c.run({ "status" }) == int(legacy::Cli::Ok));

            for (const auto& [name, value] : c.view().facts)
            {
                if (name == "Machine")
                {
                    return value;
                }
            }

            return std::string();
        };

        const std::string first = id(u);
        UPDRAFT_COMPARE(first.size(), std::size_t(32));
        m.time += std::chrono::hours(5);
        UPDRAFT_COMPARE(id(u), first); // it stays
        REQUIRE(id(other) != first);
        m.name = "Library Mac";
        UPDRAFT_COMPARE(id(u), first); // named later: still the same computer
    }

    // AppleScript's own words are in Mac Roman: they once made the records unreadable.
    void aSystemsOwnWords()
    {
        UpdateFolder u;
        FakeMachine m;
        m.characters = legacy::Charset::Name::MacRoman;
        m.result = { End::NotStarted, -1, "Expected \xd2,\xd3 but found \xd2script\xd3." };
        u.policy(1);
        u.release("1.0.0");
        u.put(u.state() + "/config.jsn", u.settings().dump());
        legacy::Cli c(m, u.state());
        UPDRAFT_COMPARE(c.run({ "install", "fix" }), int(legacy::Cli::Failed));
        UPDRAFT_COMPARE(c.run({ "check" }), int(legacy::Cli::Ok)); // the records can still be read
        UPDRAFT_COMPARE(c.view().history[0].note, std::string("Expected \xd2,\xd3 but found \xd2script\xd3."));
        UPDRAFT_COMPARE(
            c.view().software[0].text,
            std::string(
                "Failed: Expected \xd2,\xd3 but found \xd2script\xd3. Try again, or tell whoever publishes it."));
        legacy::State bad;
        bad.products["fix"].last = { legacy::Attempt::Result::Failed, *base::Version::parse("1.0.0"), m.now(), "\xd2" };
        std::string why;
        REQUIRE(!legacy::StateFile(m, u.state()).save(bad, &why)); // and nothing like it replaces them
        UPDRAFT_COMPARE(c.run({ "check" }), int(legacy::Cli::Ok));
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
        UPDRAFT_COMPARE(C::toUtf8("Caf\u00e9", C::Name::MacRoman), std::string("Caf\u00e9")); // UTF-8 already
        UPDRAFT_COMPARE(C::toUtf8("Caf\x8e", C::Name::Ascii), std::string("Caf?"));
        UPDRAFT_COMPARE(C::fromUtf8("a\xc3", C::Name::MacRoman), std::string("a?"));
        UPDRAFT_COMPARE(C::fromUtf8("\xff\xc0\x80z", C::Name::Ascii), std::string("???z"));
    }

    // A header as MacBinary II programs write it; the checksum of "123456789" is the CRC's published check value.
    static std::string macBinary(std::size_t data, std::size_t resources)
    {
        std::string h(128, '\0');
        const auto put = [&h](std::size_t at, std::size_t v, int bytes)
        {
            for (int i = bytes - 1; i >= 0; --i, v >>= 8)
            {
                h[at + std::size_t(i)] = char(v & 0xff);
            }
        };

        h[1] = 5;
        h.replace(2, 5, "Setup").replace(65, 8, "APPLUpTs");
        h[73] = 0x20;
        put(83, data, 4);
        put(87, resources, 4);
        h[122] = char(129);
        h[123] = char(129);
        put(124, legacy::MacBinary::crc(h.substr(0, 124)), 2);
        return h;
    }

    void macBinaryFiles()
    {
        UPDRAFT_COMPARE(int(legacy::MacBinary::crc("123456789")), 0x31c3);
        std::string why;
        const std::string good = macBinary(200, 10);
        const auto m = legacy::MacBinary::parse(good, 128 + 256 + 128, &why);
        REQUIRE_MESSAGE(m, why);
        UPDRAFT_COMPARE(m->type, std::uint32_t(0x4150504c)); // 'APPL'
        REQUIRE(m->hasIcons);
        UPDRAFT_COMPARE(m->dataAt, std::uint32_t(128));
        UPDRAFT_COMPARE(m->resourceAt, std::uint32_t(384));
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
};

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
