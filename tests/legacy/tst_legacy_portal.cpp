// The software portal on an old computer: what the catalogue offers, choosing it, removing it, asking for it.
#include "updraft/legacy/Catalogue.h"
#include "updraft/base/Crypto.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/SoftwareIcons.h"
#include "updraft/legacy/State.h"
#include "updraft/model/MachineSettings.h"
#include "updraft/model/SoftwareIcon.h"

#include "LegacyFixture.h"

using namespace updraft;
using base::Fs;
using base::Json;
using legacy::Cli;
using legacy::SoftwareStatus;
using test::FakeMachine;
using test::TestCatalogue;
using test::UpdateFolder;
using End = legacy::RunResult::End;

class TstLegacyPortal
{
    static bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

    // Nothing in its settings but where the catalogue is: "fix" is there for whoever wants it.
    struct Computer
    {
        Computer()
        {
            settings = u.settings();
            settings.erase("products");
            settings.set("install_mode", "auto");
            u.policy(1);
            u.release("1.0.0", "FIX.BAT", kRemovable);
        }

        static void kRemovable(Json& a, Json&)
        {
            a.set("installer",
                  Json()
                      .set("type", "custom")
                      .set("root", "/opt/acme")
                      .set("uninstall",
                           Json().set("program", "{root}/remove").set("args", Json(Json::Array{ "/quiet" }))));
        }

        legacy::Engine& start()
        {
            engine = std::make_unique<legacy::Engine>(m, u.config(settings), u.state());
            REQUIRE_MESSAGE(engine->open(&why), why);
            return *engine;
        }

        legacy::Engine& checked()
        {
            legacy::Engine& e = start();
            REQUIRE_MESSAGE(e.check(&why), why);
            return e;
        }

        SoftwareStatus fix()
        {
            for (const SoftwareStatus& s : engine->software())
            {
                if (s.id == "fix")
                {
                    return s;
                }
            }

            return {};
        }

        std::string installAnswer()
        {
            checked();
            return fix().install;
        }

        void newer(const std::string& version, int serial)
        {
            u.release(version, "FIX.BAT", kRemovable);
            u.policy(serial, UpdateFolder::channel(version));
        }

        Json state() const
        {
            return Json::parse(Fs::readFile(u.state() + "/state.jsn", 1 << 22).value_or("")).value_or(Json());
        }

        // What the fleet puts on it, as an answer of its server would have left it.
        void assign(const char* assigned, const char* denied = "[]")
        {
            engine.reset();
            Json all = state();
            SettingsKeeper k = SettingsKeeper::parse(all["settings"].asString());
            REQUIRE(k.offer(
            {
                SettingsSchema::Part::Software, ++serial, "aaaaaaaa", m.time,
                Json().set("assigned", *Json::parse(assigned)).set("declined", *Json::parse(denied))
            }));
            REQUIRE(Fs::writeFileAtomic(u.state() + "/state.jsn", all.set("settings", k.dump()).dump()));
        }

        std::string recorded(int number, bool required) const
        {
            return AssignedRecord::parse(state()["assigned"].dump()).why("fix", { number, required });
        }

        UpdateFolder u;
        FakeMachine m;
        std::int64_t serial = 0;
        Json settings;
        std::string why;
        std::unique_ptr<legacy::Engine> engine;
    };

public:
    void offersAndInstalls()
    {
        Computer c;
        c.u.offer("fix", TestCatalogue::vendor(),
                  [](Catalog::Package& p)
                  {
                      p.summary = "Mends things";
                      p.publisher = "ACME";
                  });
        c.checked();
        SoftwareStatus s = c.fix();
        UPDRAFT_COMPARE(s.name + ", " + s.summary + ", " + s.publisher + ", " + s.version + ", " + s.state,
                        std::string("The fix, Mends things, ACME, 1.0.0, available"));
        UPDRAFT_COMPARE(s.install + "|" + s.remove + "|" + s.request, std::string("|not-installed|not-needed"));
        c.engine->installAutomatic();
        REQUIRE((c.m.runs.empty() && c.engine->status().empty())); // offered, never installed by itself

        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
        UPDRAFT_COMPARE(c.m.runs.size(), std::size_t(1));
        s = c.fix();
        UPDRAFT_COMPARE(s.installed + " " + s.state + " " + s.install + "|" + s.remove,
                        std::string("1.0.0 installed installed|"));
        REQUIRE(!c.engine->get("fix", &c.why));

        // from now on it is a product like any other
        c.newer("1.1.0", 2);
        c.checked();
        UPDRAFT_COMPARE(c.fix().state, std::string("update"));
        UPDRAFT_COMPARE(c.engine->status().at(0).available, std::string("1.1.0"));
        c.engine->installAutomatic();
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.1.0"));
    }

    // Put here by the fleet, although nobody here chose it, may choose it or sees it.
    void theFleetPutsItHere()
    {
        Computer c;
        c.settings.set("install_mode", "ask");
        c.u.offer("fix", TestCatalogue::vendor(),
                  [](Catalog::Package& p)
                  {
                      p.approval = true;
                      p.listed = false;
                  });
        c.checked();
        const auto round = [&]
        {
            c.checked();
            c.engine->installAutomatic();
        };

        c.assign(R"({"fix":{"number":1,"required":true},"unknown":{"number":1,"required":false}})");
        round();
        UPDRAFT_COMPARE(c.fix().installed + " " + c.fix().remove, std::string("1.0.0 required"));
        REQUIRE((c.state()["chosen"]["fix"]["fleet"].asBool() && c.state()["chosen"].size() == 1));
        round();
        REQUIRE((!c.engine->remove("fix", &c.why) && c.m.runs.size() == 1));

        c.assign(R"({"fix":{"number":2,"required":false}})"); // once: whoever is here may take it off again
        round();
        REQUIRE_MESSAGE(c.engine->remove("fix", &c.why), c.why);
        round();
        UPDRAFT_COMPARE(c.recorded(2, false), std::string("removed"));
        REQUIRE(!c.state()["products"]["fix"].contains("installed"));
        c.assign(R"({"fix":{"number":3,"required":false}})"); // the fleet asks again
        round();
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        c.assign("{}");
        round();
        UPDRAFT_COMPARE(c.fix().installed + "|" + c.fix().remove, std::string("1.0.0|"));
    }

    void assignedButNotNow()
    {
        Computer c;
        c.checked();
        const auto round = [&]
        {
            c.m.time += std::chrono::minutes(31);
            c.checked();
            c.engine->installAutomatic();
        };

        const auto runs = [&]
        {
            return c.m.runs.size();
        };

        c.assign(R"({"fix":{"number":1,"required":false}})");
        c.settings.set("locks", Json(Json::Array{ "assigned" }));
        round();
        REQUIRE(runs() == 0); // its owner doesn't let the fleet
        c.settings.erase("locks");
        c.checked();
        REQUIRE(c.engine->pause(true, &c.why));
        round();
        REQUIRE((runs() == 0 && c.recorded(1, false).empty())); // it waits, and has not tried
        REQUIRE(c.engine->pause(false, &c.why));
        c.m.result.exitCode = 1;

        for (int i = 0; i < 5; ++i)
        {
            round();
        }

        UPDRAFT_COMPARE(runs(), std::size_t(AssignedRecord::kTries));
        UPDRAFT_COMPARE(c.recorded(1, false), std::string("failed"));
        REQUIRE(c.state()["chosen"].size() == 0);
        c.m.result.exitCode = 0;
        c.assign(R"({"fix":{"number":2,"required":false}})");
        round();
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        // one whose installer asks questions waits for somebody, and is not tried
        Computer q;
        q.u.release("1.0.0", "FIX.BAT",
                    [](Json& a, Json&)
                    {
                        a.set("installer", Json().set("type", "custom").set("attended", true));
                    });
        q.checked();
        q.assign(R"({"fix":{"number":1,"required":false}})");
        q.checked();
        q.engine->installAutomatic();
        REQUIRE((q.m.runs.empty() && q.recorded(1, false).empty()));
    }

    void whyNot()
    {
        Computer c;
        const auto offered =
            [&](const std::function<void(Catalog::Package&)>& change, Grant g = TestCatalogue::vendor())
        {
            c.u.withdraw("fix");
            c.u.offer("fix", std::move(g), change);
            return c.installAnswer() + (c.fix().id.empty() ? " hidden" : "");
        };

        UPDRAFT_COMPARE(offered({}), std::string());
        UPDRAFT_COMPARE(offered(
                            [](Catalog::Package& p)
                            {
                                p.audience = { "lab" };
                            }),
                        std::string(" hidden"));
        UPDRAFT_COMPARE(offered(
                            [](Catalog::Package& p)
                            {
                                p.platforms = { "macos-arm64" };
                            }),
                        std::string(" hidden"));
        UPDRAFT_COMPARE(offered(
                            [](Catalog::Package& p)
                            {
                                p.listed = false;
                            }),
                        std::string(" hidden"));
        UPDRAFT_COMPARE(offered({}, TestCatalogue::system({ { "apt", "fix" } })), std::string(" hidden"));
        REQUIRE((!c.engine->get("fix", &c.why) && !c.engine->get("other", &c.why)));
        UPDRAFT_COMPARE(c.why, std::string("It is not offered to this computer."));
        c.settings.set("host_groups", Json(Json::Array{ "lab" }));
        UPDRAFT_COMPARE(offered(
                            [](Catalog::Package& p)
                            {
                                p.audience = { "lab" };
                            }),
                        std::string());
        c.settings.set("external_installers", Json().set("enabled", false));
        UPDRAFT_COMPARE(c.installAnswer(), std::string("vendor-off"));
        c.settings.erase("external_installers");
        c.settings.set("portal", Json().set("enabled", false));
        c.settings.set("products", Json(Json::Array{ Json().set("name", "other") }));
        UPDRAFT_COMPARE(c.installAnswer(), std::string("off"));
        c.settings.erase("portal");
        c.settings.set("products", Json(Json::Array{ Json().set("name", "fix") }));
        UPDRAFT_COMPARE(c.installAnswer(), std::string("managed"));
        REQUIRE(!c.engine->remove("fix", &c.why)); // the next check would bring it back
        c.settings.erase("products");
        c.u.policy(2, Json().set("channels", Json().set("beta", Json().set("version", "1.0.0"))));
        UPDRAFT_COMPARE(c.installAnswer(), std::string("no-version"));
        REQUIRE(c.m.runs.empty());
    }

    static std::string plain(char shade) { return std::string(SoftwareIcon::kPlainBytes, shade); }

    // The pictures come with a check, are kept, and are never anything but what the catalogue names. Without one there is a drawn one.
    void pictures()
    {
        Computer c;
        const std::string good = plain(1), other = plain(2), hash = base::Crypto::sha256Hex(good),
                          otherHash = base::Crypto::sha256Hex(other);
        const auto offer = [&](const std::string& id, const std::string& icon)
        {
            c.u.offer(id, TestCatalogue::vendor(),
                      [&](Catalog::Package& p)
                      {
                          p.icon = p.iconPlain = icon;
                      });
        };

        const auto kept = [&](const std::string& h)
        {
            return Fs::readFile(c.u.state() + "/icons/" + legacy::SoftwareIcons::file(h), 1 << 20).value_or("");
        };

        UPDRAFT_COMPARE(legacy::SoftwareIcons::file(hash).size(), std::size_t(12)); // for Windows 3.1
        offer("fix", hash);
        offer("second", otherHash);
        c.u.put(c.u.root() + "/icons/" + hash + ".raw", good);
        c.u.put(c.u.root() + "/icons/" + otherHash + ".raw", good); // not what it is called
        c.u.put(c.u.state() + "/config.jsn", c.settings.dump());
        legacy::Cli cli(c.m, c.u.state());
        UPDRAFT_COMPARE(cli.run({ "check" }), int(Cli::Ok));
        REQUIRE((kept(hash) == good && kept(otherHash).empty()));
        c.u.put(c.u.root() + "/icons/" + otherHash + ".raw", other + "x");
        cli.run({ "check" });
        REQUIRE(kept(otherHash).empty());
        c.u.put(c.u.root() + "/icons/" + otherHash + ".raw", other);
        c.u.put(c.u.state() + "/icons/" + legacy::SoftwareIcons::file(hash), "damaged");
        cli.run({ "check" });
        REQUIRE((kept(hash) == good && kept(otherHash) == other));
        c.u.withdraw("second");
        cli.run({ "check" });
        REQUIRE((kept(hash) == good && kept(otherHash).empty())); // gone with its package

        using legacy::SoftwareIcons;
        REQUIRE(SoftwareIcons::picture(good, hash, "security") == good);
        const std::string box = SoftwareIcons::picture("", "", "");

        for (const char* category :
        {
            "browsers", "communication", "design", "development", "drivers", "productivity", "security", "utilities"
        })
        {
            const std::string drawn = SoftwareIcons::picture(other, hash, category);
            UPDRAFT_COMPARE(drawn.size(), SoftwareIcon::kPlainBytes);
            REQUIRE((drawn != box && drawn != other));
        }

        // on the screens there are
        const SoftwareIcon::Pixel white
        {
            255,
            255,
            255,
            255
        };

        using Colours = SoftwareIcons::Colours;
        UPDRAFT_COMPARE(SoftwareIcons::on(box, 16, white, Colours::All).size(), std::size_t(3 * 16 * 16));
        UPDRAFT_COMPARE(SoftwareIcons::on(box, 32, white, Colours::All).substr(0, 3), std::string("\x1f\x4f\xb5"));
        std::string half;

        for (std::size_t i = 0; i < SoftwareIcon::kPlainBytes; i += 4)
        {
            half += std::string("\0\0\0\x80", 4);
        }

        UPDRAFT_COMPARE(int(static_cast<unsigned char>(SoftwareIcons::on(half, 32, white, Colours::All)[0])), 127);
        const std::string dots = SoftwareIcons::on(half, 32, white, Colours::BlackAndWhite);
        const auto black = std::count(dots.begin(), dots.end(), '\0') / 3;
        REQUIRE((black > 400 && black < 624 && black + std::count(dots.begin(), dots.end(), '\xff') / 3 == 1024));

        for (const char c : SoftwareIcons::on(box, 32, white, Colours::Sixteen))
        {
            REQUIRE((c == 0 || c == char(0x80) || c == char(0xc0) || c == char(0xff)));
        }

        REQUIRE((SoftwareIcons::picture(good.substr(1), hash, "") == box &&
                 SoftwareIcons::picture("", hash, "our-own") == box));
    }

    // What can be had says nothing, two states are a mark on the large picture, and the rest keeps its words.
    void marks()
    {
        using Mark = SoftwareOffer::Mark;
        using Standing = SoftwareOffer::Standing;
        using Icons = legacy::SoftwareIcons;
        legacy::View::Package p;
        p.state.text = "Words";
        const auto said = [&](Standing s)
        {
            p.rank = int(s);
            return p.said();
        };

        for (const Standing s : { Standing::Available, Standing::Installed, Standing::NeedsApproval })
        {
            UPDRAFT_COMPARE(said(s), std::string());
        }

        for (const Standing s :
        {
            Standing::UpdateReady, Standing::Waiting, Standing::Withdrawn, Standing::Asked, Standing::Unavailable,
            Standing(99), Standing(-1)
        })
        {
            UPDRAFT_COMPARE(said(s), std::string("Words"));
        }

        const std::string plain = Icons::picture("", "", "security"), tick = Icons::marked(plain, Mark::Tick),
                          lock = Icons::marked(plain, Mark::Lock);
        REQUIRE((Icons::marked(plain, Mark::Nothing) == plain && Icons::marked(plain, Mark::Words) == plain &&
                 Icons::marked("short", Mark::Tick) == "short"));
        REQUIRE((tick != plain && lock != plain && tick != lock && tick.size() == plain.size()));
        const std::size_t large = 4 * SoftwareIcon::kLarge * SoftwareIcon::kLarge;
        REQUIRE((tick.substr(large) == plain.substr(large) && tick.substr(0, large / 2) == plain.substr(0, large / 2)));

        for (const auto colours :
             { Icons::Colours::Sixteen, Icons::Colours::BlackAndWhite }) // told apart on every screen
        {
            REQUIRE(Icons::on(tick, SoftwareIcon::kLarge, { 255, 255, 255, 255 }, colours) !=
                    Icons::on(lock, SoftwareIcon::kLarge, { 255, 255, 255, 255 }, colours));
        }

        const auto fits = [](const std::string& s)
        {
            return s.size() <= 10;
        };

        using Lines = std::vector<std::string>;
        REQUIRE((legacy::Shelf::wrapped("Font Pack", fits) == Lines{ "Font Pack" }));
        REQUIRE(
            (legacy::Shelf::wrapped("Letter Writer Professional", fits) == Lines{ "Letter", "Writer Professional" }));
        REQUIRE((legacy::Shelf::wrapped("Extraordinarily long", fits) == Lines{ "Extraordinarily long" }));
        UPDRAFT_COMPARE(legacy::Host::windowsName(4, 0, false, "4.0"), std::string("Windows 95 (4.0)"));
        UPDRAFT_COMPARE(legacy::Host::windowsName(4, 0, true, "4.0.1381"), std::string("Windows NT 4.0.1381"));
        UPDRAFT_COMPARE(legacy::Host::windowsName(6, 2, true, "6.2.9200"), std::string("Windows 6.2.9200"));
    }

    // What the windows show: the same software as icons and as a list, found, filtered, sorted and chosen in the same way.
    void theShelf()
    {
        using legacy::Contents;
        using Action = Contents::Action;
        Computer c;
        const auto offer = [&](const char* id, const char* name, const char* category,
                               const std::function<void(Catalog::Package&)>& change = {})
        {
            c.u.offer(id, TestCatalogue::vendor(),
                      [&](Catalog::Package& p)
                      {
                          p.name = name;
                          p.category = category;
                          p.summary = "Something by us";
                          p.publisher = "ACME";

                          if (change)
                          {
                              change(p);
                          }
                      });
        };

        c.u.software.catalog.categories =
        {
            {
                "development",
                "Development",
                ""
            },
            {
                "databases",
                "Databases",
                "development"
            },
            {
                "security",
                "Security",
                ""
            }
        };

        offer("fix", "The fix", "databases",
              [](Catalog::Package& p)
              {
                  p.tags = { "repair" };
              });
        offer("vault", "Vault", "security",
              [](Catalog::Package& p)
              {
                  p.approval = true;
              });
        offer("none", "ant", "development",
              [](Catalog::Package& p)
              {
                  p.publisher = "Others";
              });
        c.u.sign(
            DocumentKind::Policy, c.u.root() + "/channels.json",
            Json()
                .set("serial", 2)
                .set("products",
                     Json().set("fix", UpdateFolder::channel("1.0.0")).set("vault", UpdateFolder::channel("3.1.0")))
                .dump());
        c.settings.set("report", Json().set("url", "http://127.0.0.1:9").set("requests", true));
        c.u.put(c.u.state() + "/config.jsn", c.settings.dump());
        legacy::Cli cli(c.m, c.u.state());
        Contents w;
        w.read("");
        UPDRAFT_COMPARE(w.detail(Contents::Tab::Software).title,
                        std::string("Nothing is offered to this computer yet."));
        const auto run = [&](std::vector<std::string> words)
        {
            const int code = cli.run(words);
            INFO(cli.error());
            const std::string ini = cli.view().ini();
            UPDRAFT_COMPARE(legacy::View::fromIni(ini).ini(), ini);
            w.read(ini);
            return code;
        };

        const auto names = [&]
        {
            std::string all;

            for (int i = 0; i < w.shelf().count(); ++i)
            {
                all += w.shelf().at(i).name + ";";
            }

            return all;
        };

        REQUIRE_MESSAGE(run({ "check" }) == int(Cli::Ok), cli.error());
        legacy::Shelf& shelf = w.shelf();
        UPDRAFT_COMPARE(names(), std::string("ant;The fix;Vault;"));
        using By = legacy::Shelf::By;
        REQUIRE((shelf.choices(By::Category) ==
                 std::vector<std::string>{ "All Software", "Databases", "Development", "Security" }));
        REQUIRE((shelf.choices(By::Publisher) == std::vector<std::string>{ "Any Publisher", "ACME", "Others" }));
        UPDRAFT_COMPARE(shelf.narrowed(), std::string("All Software"));
        UPDRAFT_COMPARE(shelf.at(1).top, std::string("development"));
        REQUIRE((w.rows(Contents::Tab::Software)[1] == Contents::Row{ "The fix", "1.0.0", "Databases", "ACME", "" }));
        shelf.sort(legacy::Shelf::State);
        REQUIRE_MESSAGE(names().ends_with("ant;"), names()); // one without a version last
        shelf.sort(legacy::Shelf::State);
        REQUIRE_MESSAGE(names().starts_with("ant;"), names());
        shelf.sort(legacy::Shelf::Name);
        shelf.seek(" acme  FIX ");
        UPDRAFT_COMPARE(names(), std::string("The fix;"));
        shelf.seek("nothing like it");
        UPDRAFT_COMPARE(w.detail(Contents::Tab::Software).title, std::string("Nothing matches."));
        shelf.seek("");
        shelf.filter(By::Category, 1);
        UPDRAFT_COMPARE(names(), std::string("The fix;"));
        shelf.filter(By::Category, 0);
        shelf.filter(By::Publisher, 1);
        UPDRAFT_COMPARE(names(), std::string("The fix;Vault;"));
        shelf.filter(By::State, int(SoftwareOffer::Wanted::Approval)); // they go together, and with the words
        UPDRAFT_COMPARE(names(), std::string("Vault;"));
        UPDRAFT_COMPARE(shelf.narrowed(), std::string("Needs Approval, ACME"));
        shelf.seek("fix");
        UPDRAFT_COMPARE(shelf.count(), 0);
        shelf.showAll();
        UPDRAFT_COMPARE(shelf.count(), 3);
        shelf.seek("repair"); // a tag
        UPDRAFT_COMPARE(names(), std::string("The fix;"));
        shelf.icons(false);
        UPDRAFT_COMPARE(names(), std::string("The fix;"));
        shelf.seek("");
        shelf.filter(By::State, 99);
        UPDRAFT_COMPARE(shelf.starting("VA"), 2);
        UPDRAFT_COMPARE(shelf.starting("x"), -1);

        for (const Action a : { Action::Get, Action::Remove, Action::Ask })
        {
            REQUIRE(!w.can(a)); // nothing is chosen
        }

        w.choose(1);
        UPDRAFT_COMPARE(w.mainButton(Contents::Tab::Software).title, std::string("Install"));
        REQUIRE((w.can(Action::Get) && !w.can(Action::Ask) && !w.can(Action::Remove)));
        UPDRAFT_COMPARE(w.detail(Contents::Tab::Software).text, std::string("Something by us\nACME, version 1.0.0."));
        UPDRAFT_COMPARE(run(w.task(Action::Get).arguments), int(Cli::Ok));
        UPDRAFT_COMPARE(shelf.chosen()->state.text, std::string("Installed")); // still chosen
        REQUIRE((!w.can(Action::Get) && w.can(Action::Remove) && w.mainButton(Contents::Tab::Software).title.empty()));
        REQUIRE(!w.question(Action::Remove, c.m.time)->line);
        shelf.filter(By::State, int(SoftwareOffer::Wanted::Installed));
        UPDRAFT_COMPARE(names(), std::string("The fix;"));
        shelf.showAll();

        c.m.installedResult =
        {
            End::Exited,
            5,
            {}
        };

        UPDRAFT_COMPARE(run(w.task(Action::Remove).arguments), int(Cli::Failed));
        UPDRAFT_COMPARE(w.detail(Contents::Tab::Software).title, std::string("Could not finish"));
        w.choose(0);
        UPDRAFT_COMPARE(w.detail(Contents::Tab::Software).title, std::string("ant")); // the next one can be read
        REQUIRE(!w.can(Action::Get));
        w.choose(2);
        UPDRAFT_COMPARE(w.mainButton(Contents::Tab::Software).title, std::string("Ask..."));
        REQUIRE((w.can(Action::Ask) && !w.can(Action::Get)));
        const auto question = w.question(Action::Ask, c.m.time);
        REQUIRE((question && question->line));
        UPDRAFT_COMPARE(Contents::problem(Action::Ask, "", c.m.time), std::string());
        UPDRAFT_COMPARE(Contents::problem(Action::Ask, "for the caf\xe9", c.m.time), std::string());
        REQUIRE(!Contents::problem(Action::Ask, std::string(201, 'x'), c.m.time).empty());
        run(w.task(Action::Ask, "for me").arguments);
        UPDRAFT_COMPARE(shelf.chosen()->state.text, std::string("Asked for"));
        REQUIRE((!w.can(Action::Ask) &&
                 contains(Fs::readFile(c.u.state() + "/state.jsn", 1 << 22).value_or(""), "for me")));
    }

    // The first install that fails leaves an offer, not a product that is tried at every check.
    void aFailedChoiceIsForgotten()
    {
        Computer c;
        c.checked();

        c.m.result =
        {
            End::Exited,
            4,
            {}
        };

        REQUIRE(!c.engine->get("fix", &c.why));
        UPDRAFT_COMPARE(c.fix().state, std::string("available"));
        REQUIRE((c.engine->status().empty() && c.state()["chosen"].size() == 0));
        c.checked();
        c.engine->installAutomatic();
        UPDRAFT_COMPARE(c.m.runs.size(), std::size_t(1));

        c.m.result =
        {
            End::Exited,
            0,
            {}
        };

        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
    }

    void aLicenceHasToBeAccepted()
    {
        Computer c;
        const auto licensed = [](Json& a, Json&)
        {
            a.set("installer", Json()
                                   .set("type", "custom")
                                   .set("license", Json()
                                                       .set("name", "ACME")
                                                       .set("text_url", "https://acme.example/l")
                                                       .set("sha256", std::string(64, 'a'))));
        };

        c.u.release("1.0.0", "FIX.BAT", licensed);
        c.checked();
        REQUIRE((!c.engine->get("fix", &c.why) && contains(c.why, "does not accept the licence ACME")));
        c.u.allowVendor({}, { "ACME" });
        c.checked();
        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
    }

    void removesAVendorsProgram()
    {
        Computer c;
        c.checked();
        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
        c.start(); // without the network: what it needs was kept

        c.m.installedResult =
        {
            End::Exited,
            2,
            {}
        };

        REQUIRE(!c.engine->remove("fix", &c.why));
        UPDRAFT_COMPARE(c.engine->status().at(0).installed, std::string("1.0.0"));
        REQUIRE(contains(c.engine->status().at(0).message, "Could not be removed"));

        c.m.installedResult =
        {
            End::Exited,
            0,
            {}
        };

        REQUIRE_MESSAGE(c.engine->remove("fix", &c.why), c.why);
        UPDRAFT_COMPARE(c.m.installedRuns.back().file, std::string("/opt/acme/remove"));
        REQUIRE((c.m.installedRuns.back().args == std::vector<std::string>{ "/quiet" }));
        REQUIRE((c.engine->status().empty() && c.state()["products"].size() == 0));
        c.checked(); // and it does not come back
        c.engine->installAutomatic();
        UPDRAFT_COMPARE(c.m.runs.size(), std::size_t(1));
        UPDRAFT_COMPARE(c.fix().state, std::string("available"));
    }

    // Without a way to do it, that is said before anything is touched.
    void someAreRemovedByHand()
    {
        Computer c;
        c.u.release("1.0.0", "FIX.BAT",
                    [](Json& a, Json&)
                    {
                        a.set("installer", Json().set("type", "custom"));
                    });
        c.checked();
        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
        UPDRAFT_COMPARE(c.fix().remove, std::string("by-hand"));
        REQUIRE((!c.engine->remove("fix", &c.why) && contains(c.why, "by hand")));
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.0.0"));
        c.u.offer("fix", TestCatalogue::vendor(),
                  [](Catalog::Package& p)
                  {
                      p.removable = false;
                  });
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
        REQUIRE_MESSAGE(contains(c.engine->status().at(0).message, "it may be half removed"),
                        c.engine->status().at(0).message);
    }

    // Going back runs the vendor's code again, so unlike with an Updraft package somebody still has to allow it.
    void aVendorsInstallerNeedsItsGrantToGoBack()
    {
        Computer c;
        c.checked();
        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
        c.newer("1.1.0", 2);
        c.checked();
        c.engine->installAutomatic();
        UPDRAFT_COMPARE(c.fix().installed, std::string("1.1.0"));
        c.u.withdraw("fix");
        c.checked();
        const std::size_t runs = c.m.runs.size(), removed = c.m.installedRuns.size();
        REQUIRE(!c.engine->rollBack("fix", &c.why));
        REQUIRE_MESSAGE(contains(c.why, "Not allowed for this computer"), c.why);
        REQUIRE((c.m.runs.size() == runs && c.m.installedRuns.size() == removed));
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
        UPDRAFT_COMPARE(c.m.runs.size(), std::size_t(1));        // no updates any more
        REQUIRE_MESSAGE(c.engine->remove("fix", &c.why), c.why); // but it can go
    }

    // Between the check and the click the catalogue ran out: what was on offer is not installed any more.
    void anOfferOutlivesItsGrant()
    {
        Computer c;
        c.settings.set("products", Json(Json::Array{ Json().set("name", "fix") }));
        c.u.software.catalog.expires = c.m.time + std::chrono::hours(1);
        c.u.publishCatalogue();
        c.checked();
        c.m.time += std::chrono::hours(2);
        REQUIRE(!c.engine->install("fix", &c.why));
        REQUIRE(contains(c.why, "Not allowed for this computer: the software catalogue expired"));
        REQUIRE(c.m.runs.empty());
    }

    // Only the newest one that was signed counts, whatever is in the folder or on the disk.
    void whichCatalogueCounts()
    {
        Computer c;
        const std::string file = c.u.root() + "/catalog.json", kept = c.u.state() + "/catalog.jsn";
        const std::string first = *Fs::readFile(file, 1 << 20), firstSig = *Fs::readFile(file + ".sig", 1 << 20);
        c.u.offer("fix", TestCatalogue::vendor(),
                  [](Catalog::Package& p)
                  {
                      p.name = "Second";
                  });
        const std::string second = *Fs::readFile(file, 1 << 20), secondSig = *Fs::readFile(file + ".sig", 1 << 20);
        c.checked();
        const auto name = [&]
        {
            return c.fix().name;
        };

        const auto put = [&](const std::string& text, const std::string& sig)
        {
            c.u.put(file, text);
            c.u.put(file + ".sig", sig);
            c.checked();
        };

        put(first, firstSig);
        UPDRAFT_COMPARE(name(), std::string("Second"));
        put(second + " ", secondSig);
        UPDRAFT_COMPARE(name(), std::string("Second"));
        put(second, "nonsense");
        UPDRAFT_COMPARE(name(), std::string("Second"));
        Fs::remove(file);
        Fs::remove(file + ".sig");
        c.checked();
        UPDRAFT_COMPARE(name(), std::string("Second")); // the one it knows

        c.u.put(kept, first); // what somebody puts on the disk is not taken for it
        c.u.put(c.u.state() + "/catalog.sig", firstSig);
        c.start();
        REQUIRE(name().empty());
        put(second, secondSig);
        UPDRAFT_COMPARE(name(), std::string("Second"));

        // signed by somebody who may not
        c.u.trust(
            [](test::TestFleet& f)
            {
                f.account(UpdateFolder::kPublisher).may = { Right::kRelease, Right::kPolicy, Right::kSoftware };
            });
        UPDRAFT_COMPARE(c.installAnswer(), std::string());
        REQUIRE(name().empty()); // no grant counts, so there is nothing to offer
        REQUIRE((!c.engine->get("fix", &c.why) && c.m.runs.empty()));
    }

    void asksForIt()
    {
        Computer c;
        c.u.offer("fix", TestCatalogue::vendor(),
                  [](Catalog::Package& p)
                  {
                      p.approval = true;
                  });
        c.checked();
        UPDRAFT_COMPARE(c.fix().install + " " + c.fix().state + " " + c.fix().request,
                        std::string("approval available off")); // there is nobody to ask
        REQUIRE((!c.engine->get("fix", &c.why) && !c.engine->ask("fix", "please", &c.why)));
        REQUIRE(c.m.runs.empty());
    }

    // The server says 1.0.0 once 2.0.0 is gone from here: that is going back, too.
    void anOlderOneAfterItWasRemoved()
    {
        Computer c;
        std::string server;
        c.u.trust(
            [&](test::TestFleet& f)
            {
                server = f.service("server", { Right::kPolicy });
            });
        c.newer("2.0.0", 2);
        c.checked();
        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
        REQUIRE_MESSAGE(c.engine->remove("fix", &c.why), c.why);
        UPDRAFT_COMPARE(c.state()["had"]["fix"].asString(), std::string("2.0.0"));
        const auto says = [&](int serial, const std::string& version)
        {
            const std::string text = Json()
                                         .set("serial", serial)
                                         .set("products", Json().set("fix", UpdateFolder::channel(version)))
                                         .dump(),
                              file = c.u.root() + "/channels.json";
            UpdateFolder::put(file, text);
            UpdateFolder::put(file + ".sig", Signatures::file(DocumentKind::Policy, text, server));
            c.checked();
        };

        says(3, "1.0.0");
        UPDRAFT_COMPARE(c.fix().install, std::string("goes-back"));
        REQUIRE(!c.engine->get("fix", &c.why));
        REQUIRE(c.fix().installed.empty());
        says(4, "2.0.0");
        REQUIRE_MESSAGE(c.engine->get("fix", &c.why), c.why);
        c.engine.reset();
        Json broken = c.state();
        REQUIRE(legacy::State::fromJson(broken.dump(), &c.why));
        REQUIRE(!legacy::State::fromJson(broken.set("had", Json().set("fix", "new")).dump(),
                                         &c.why)); // not taken for "it never had one"
    }

    // A note is a person's text: it arrives as one word, whatever is in it.
    void wordsOfACommandLine()
    {
        UPDRAFT_COMPARE(Cli::commandLine({ "get", "fix" }), std::string("get fix"));
        UPDRAFT_COMPARE(Cli::commandLine({ "ask", "fix", "say \"hi\" & go" }),
                        std::string("ask fix \"say \\\"hi\\\" & go\""));
        UPDRAFT_COMPARE(Cli::commandLine({ "", "C:\\a b\\", "\\\"", "a\\b" }),
                        std::string("\"\" \"C:\\a b\\\\\" \"\\\\\\\"\" a\\b"));
    }

    void fromTheCommandLine()
    {
        Computer c;
        c.u.put(c.u.state() + "/config.jsn", c.settings.dump());
        const auto run = [&](const std::vector<std::string>& args)
        {
            Cli cli(c.m, c.u.state());
            const int code = cli.run(args);
            return std::to_string(code) + " " + cli.output();
        };

        REQUIRE_MESSAGE(contains(run({ "software" }), "fix  1.0.0  available  The fix"), run({ "software" }));
        REQUIRE(run({ "get", "fix" }).starts_with(std::to_string(Cli::Ok)));
        REQUIRE(contains(run({ "software" }), "fix  1.0.0  installed  The fix"));
        REQUIRE(run({ "remove", "fix" }).starts_with(std::to_string(Cli::Ok)));
        REQUIRE(contains(run({ "software" }), "available"));
        REQUIRE(!run({ "remove", "fix" }).starts_with(std::to_string(Cli::Ok)));
        REQUIRE(!run({ "get" }).starts_with(std::to_string(Cli::Ok)));
    }
};

UPDRAFT_CASE(TstLegacyPortal, offersAndInstalls)
UPDRAFT_CASE(TstLegacyPortal, theFleetPutsItHere)
UPDRAFT_CASE(TstLegacyPortal, assignedButNotNow)
UPDRAFT_CASE(TstLegacyPortal, whyNot)
UPDRAFT_CASE(TstLegacyPortal, aFailedChoiceIsForgotten)
UPDRAFT_CASE(TstLegacyPortal, aLicenceHasToBeAccepted)
UPDRAFT_CASE(TstLegacyPortal, removesAVendorsProgram)
UPDRAFT_CASE(TstLegacyPortal, someAreRemovedByHand)
UPDRAFT_CASE(TstLegacyPortal, anInterruptedRemovalIsNotCalledDone)
UPDRAFT_CASE(TstLegacyPortal, aVendorsInstallerNeedsItsGrantToGoBack)
UPDRAFT_CASE(TstLegacyPortal, aWithdrawnOneStaysAsItIs)
UPDRAFT_CASE(TstLegacyPortal, anOfferOutlivesItsGrant)
UPDRAFT_CASE(TstLegacyPortal, whichCatalogueCounts)
UPDRAFT_CASE(TstLegacyPortal, asksForIt)
UPDRAFT_CASE(TstLegacyPortal, fromTheCommandLine)
UPDRAFT_CASE(TstLegacyPortal, pictures)
UPDRAFT_CASE(TstLegacyPortal, theShelf)
UPDRAFT_CASE(TstLegacyPortal, marks)
UPDRAFT_CASE(TstLegacyPortal, wordsOfACommandLine)
UPDRAFT_CASE(TstLegacyPortal, anOlderOneAfterItWasRemoved)
