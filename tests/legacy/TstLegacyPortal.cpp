// The software portal on an old computer: what the catalogue offers, choosing it, removing it, asking for it.
#include "FakeMachine.h"
#include "UpdateFolder.h"
#include "updraft/base/Crypto.h"
#include "updraft/legacy/Catalogue.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/SoftwareIcons.h"
#include "updraft/legacy/State.h"
#include "updraft/model/AssignedRecord.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/model/SoftwareIcon.h"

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
            legacy::Engine& engine = start();

            REQUIRE_MESSAGE(engine.check(&why), why);
            return engine;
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
            SettingsKeeper keeper = SettingsKeeper::parse(all["settings"].asString());

            REQUIRE(
                keeper.offer(
                {
                    SettingsSchema::Part::Software, ++serial, "aaaaaaaa", m.time,
                    Json().set("assigned", *Json::parse(assigned)).set("declined", *Json::parse(denied))
                }));
            REQUIRE(Fs::writeFileAtomic(u.state() + "/state.jsn", all.set("settings", keeper.dump()).dump()));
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
        Computer computer;

        const auto change = [](Catalog::Package& p)
        {
            p.summary = "Mends things";
            p.publisher = "ACME";
        };

        computer.u.offer("fix", TestCatalogue::vendor(), change);
        computer.checked();

        SoftwareStatus status = computer.fix();

        UPDRAFT_COMPARE(status.name + ", " + status.summary + ", " + status.publisher + ", " + status.version + ", " +
                            status.state,
                        std::string("The fix, Mends things, ACME, 1.0.0, available"));
        UPDRAFT_COMPARE(status.install + "|" + status.remove + "|" + status.request,
                        std::string("|not-installed|not-needed"));
        computer.engine->installAutomatic();
        REQUIRE((computer.m.runs.empty() && computer.engine->status().empty())); // offered, never installed by itself

        REQUIRE_MESSAGE(computer.engine->get("fix", &computer.why), computer.why);
        UPDRAFT_COMPARE(computer.m.runs.size(), std::size_t(1));
        status = computer.fix();
        UPDRAFT_COMPARE(status.installed + " " + status.state + " " + status.install + "|" + status.remove,
                        std::string("1.0.0 installed installed|"));
        REQUIRE(!computer.engine->get("fix", &computer.why));

        // from now on it is a product like any other
        computer.newer("1.1.0", 2);
        computer.checked();
        UPDRAFT_COMPARE(computer.fix().state, std::string("update"));
        UPDRAFT_COMPARE(computer.engine->status().at(0).available, std::string("1.1.0"));
        computer.engine->installAutomatic();
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.1.0"));
    }

    // The fleet server fetches its releases from GitHub: the grant names the repository, and nothing changes here.
    void followedByTheServer()
    {
        Computer computer;

        computer.u.offer("fix", TestCatalogue::vendor({}, {}, "acme/fix"));
        computer.checked();
        UPDRAFT_COMPARE(computer.fix().state, std::string("available"));
        REQUIRE_MESSAGE(computer.engine->get("fix", &computer.why), computer.why);
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
    }

    // Put here by the fleet, although nobody here chose it, may choose it or sees it.
    void theFleetPutsItHere()
    {
        Computer computer;

        computer.settings.set("install_mode", "ask");

        const auto change = [](Catalog::Package& p)
        {
            p.approval = true;
            p.listed = false;
        };

        computer.u.offer("fix", TestCatalogue::vendor(), change);
        computer.checked();

        const auto round = [&]
        {
            computer.checked();
            computer.engine->installAutomatic();
        };

        computer.assign(R"({"fix":{"number":1,"required":true},"unknown":{"number":1,"required":false}})");
        round();
        UPDRAFT_COMPARE(computer.fix().installed + " " + computer.fix().remove, std::string("1.0.0 required"));
        REQUIRE((computer.state()["chosen"]["fix"]["fleet"].asBool() && computer.state()["chosen"].size() == 1));
        round();
        REQUIRE((!computer.engine->remove("fix", &computer.why) && computer.m.runs.size() == 1));

        computer.assign(R"({"fix":{"number":2,"required":false}})"); // once: whoever is here may take it off again
        round();
        REQUIRE_MESSAGE(computer.engine->remove("fix", &computer.why), computer.why);
        round();
        UPDRAFT_COMPARE(computer.recorded(2, false), std::string("removed"));
        REQUIRE(!computer.state()["products"]["fix"].contains("installed"));
        computer.assign(R"({"fix":{"number":3,"required":false}})"); // the fleet asks again
        round();
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));
        computer.assign("{}");
        round();
        UPDRAFT_COMPARE(computer.fix().installed + "|" + computer.fix().remove, std::string("1.0.0|"));
    }

    void assignedButNotNow()
    {
        Computer computer;

        computer.checked();

        const auto round = [&]
        {
            computer.m.time += std::chrono::minutes(31);
            computer.checked();
            computer.engine->installAutomatic();
        };

        const auto runs = [&]
        {
            return computer.m.runs.size();
        };

        computer.assign(R"({"fix":{"number":1,"required":false}})");
        computer.settings.set("locks", Json(Json::Array{ "assigned" }));
        round();
        REQUIRE(runs() == 0); // its owner doesn't let the fleet
        computer.settings.erase("locks");
        computer.checked();
        REQUIRE(computer.engine->pause(true, &computer.why));
        round();
        REQUIRE((runs() == 0 && computer.recorded(1, false).empty())); // it waits, and has not tried
        REQUIRE(computer.engine->pause(false, &computer.why));
        computer.m.result.exitCode = 1;

        for (int i = 0; i < 5; ++i)
        {
            round();
        }

        UPDRAFT_COMPARE(runs(), std::size_t(AssignedRecord::kTries));
        UPDRAFT_COMPARE(computer.recorded(1, false), std::string("failed"));
        REQUIRE(computer.state()["chosen"].size() == 0);
        computer.m.result.exitCode = 0;
        computer.assign(R"({"fix":{"number":2,"required":false}})");
        round();
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));

        // one whose installer asks questions waits for somebody, and is not tried
        Computer otherComputer;

        const auto change = [](Json& a, Json&)
        {
            a.set("installer", Json().set("type", "custom").set("attended", true));
        };

        otherComputer.u.release("1.0.0", "FIX.BAT", change);
        otherComputer.checked();
        otherComputer.assign(R"({"fix":{"number":1,"required":false}})");
        otherComputer.checked();
        otherComputer.engine->installAutomatic();
        REQUIRE((otherComputer.m.runs.empty() && otherComputer.recorded(1, false).empty()));
    }

    void whyNot()
    {
        Computer computer;

        const auto offered =
            [&](const std::function<void(Catalog::Package&)>& change, Grant g = TestCatalogue::vendor())
        {
            computer.u.withdraw("fix");
            computer.u.offer("fix", std::move(g), change);

            const std::string answer = computer.installAnswer(); // it starts the engine that fix() asks

            return answer + (computer.fix().id.empty() ? " hidden" : "");
        };

        UPDRAFT_COMPARE(offered({}), std::string());

        const auto limitAudience = [](Catalog::Package& p)
        {
            p.audience = { "lab" };
        };

        UPDRAFT_COMPARE(offered(limitAudience), std::string(" hidden"));

        const auto limitPlatforms = [](Catalog::Package& p)
        {
            p.platforms = { "macos-arm64" };
        };

        UPDRAFT_COMPARE(offered(limitPlatforms), std::string(" hidden"));

        const auto unlist = [](Catalog::Package& p)
        {
            p.listed = false;
        };

        UPDRAFT_COMPARE(offered(unlist), std::string(" hidden"));
        UPDRAFT_COMPARE(offered({}, TestCatalogue::system({ { "apt", "fix" } })), std::string(" hidden"));
        REQUIRE((!computer.engine->get("fix", &computer.why) && !computer.engine->get("other", &computer.why)));
        UPDRAFT_COMPARE(computer.why, std::string("It is not offered to this computer."));
        computer.settings.set("host_groups", Json(Json::Array{ "lab" }));

        const auto allowAudience = [](Catalog::Package& p)
        {
            p.audience = { "lab" };
        };

        UPDRAFT_COMPARE(offered(allowAudience), std::string());
        computer.settings.set("external_installers", Json().set("enabled", false));
        UPDRAFT_COMPARE(computer.installAnswer(), std::string("vendor-off"));
        computer.settings.erase("external_installers");
        computer.settings.set("portal", Json().set("enabled", false));
        computer.settings.set("products", Json(Json::Array{ Json().set("name", "other") }));
        UPDRAFT_COMPARE(computer.installAnswer(), std::string("off"));
        computer.settings.erase("portal");
        computer.settings.set("products", Json(Json::Array{ Json().set("name", "fix") }));
        UPDRAFT_COMPARE(computer.installAnswer(), std::string("managed"));
        REQUIRE(!computer.engine->remove("fix", &computer.why)); // the next check would bring it back
        computer.settings.erase("products");
        computer.u.policy(2, Json().set("channels", Json().set("beta", Json().set("version", "1.0.0"))));
        UPDRAFT_COMPARE(computer.installAnswer(), std::string("no-version"));
        REQUIRE(computer.m.runs.empty());
    }

    static std::string plain(char shade) { return std::string(SoftwareIcon::kPlainBytes, shade); }

    // The pictures come with a check, are kept, and are never anything but what the catalogue names. Without one there
    // is a drawn one.
    void pictures()
    {
        Computer c;
        const std::string good = plain(1);
        const std::string other = plain(2);
        const std::string hash = base::Crypto::sha256Hex(good);
        const std::string otherHash = base::Crypto::sha256Hex(other);

        const auto offer = [&](const std::string& id, const std::string& icon)
        {
            const auto change = [&](Catalog::Package& p)
            {
                p.icon = p.iconPlain = icon;
            };

            c.u.offer(id, TestCatalogue::vendor(), change);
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
        const auto black = std::ranges::count(dots, '\0') / 3;

        REQUIRE((black > 400 && black < 624 && black + std::ranges::count(dots, '\xff') / 3 == 1024));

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
        legacy::View::Package package;
        package.state.text = "Words";

        const auto said = [&](Standing s)
        {
            package.rank = int(s);
            return package.said();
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

        const std::string plain = Icons::picture("", "", "security");
        const std::string tick = Icons::marked(plain, Mark::Tick);
        const std::string lock = Icons::marked(plain, Mark::Lock);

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

    // What the windows show: the same software as icons and as a list, found, filtered, sorted and chosen in the same
    // way.
    void theShelf()
    {
        using legacy::Contents;
        using Action = Contents::Action;
        Computer computer;

        const auto offer = [&](const char* id, const char* name, const char* category,
                               const std::function<void(Catalog::Package&)>& change = {})
        {
            const auto describe = [&](Catalog::Package& p)
            {
                p.name = name;
                p.category = category;
                p.summary = "Something by us";
                p.publisher = "ACME";

                if (change)
                {
                    change(p);
                }
            };

            computer.u.offer(id, TestCatalogue::vendor(), describe);
        };

        computer.u.software.catalog.categories =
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

        const auto issued = [](Catalog::Package& p)
        {
            p.tags = { "repair" };
        };

        offer("fix", "The fix", "databases", issued);

        const auto needApproval = [](Catalog::Package& p)
        {
            p.approval = true;
        };

        offer("vault", "Vault", "security", needApproval);

        const auto setPublisher = [](Catalog::Package& p)
        {
            p.publisher = "Others";
        };

        offer("none", "ant", "development", setPublisher);
        computer.u.sign(
            DocumentKind::Policy, computer.u.root() + "/channels.json",
            Json()
                .set("serial", 2)
                .set("products",
                     Json().set("fix", UpdateFolder::channel("1.0.0")).set("vault", UpdateFolder::channel("3.1.0")))
                .dump());
        computer.settings.set("report", Json().set("url", "http://127.0.0.1:9").set("requests", true));
        computer.u.put(computer.u.state() + "/config.jsn", computer.settings.dump());

        legacy::Cli cli(computer.m, computer.u.state());
        Contents contents;

        contents.read("");
        UPDRAFT_COMPARE(contents.detail(Contents::Tab::Software).title,
                        std::string("Nothing is offered to this computer yet."));

        const auto run = [&](std::vector<std::string> words)
        {
            const int code = cli.run(words);

            INFO(cli.error());

            const std::string ini = cli.view().ini();

            UPDRAFT_COMPARE(legacy::View::fromIni(ini).ini(), ini);
            contents.read(ini);
            return code;
        };

        const auto names = [&]
        {
            std::string all;

            for (int i = 0; i < contents.shelf().count(); ++i)
            {
                all += contents.shelf().at(i).name + ";";
            }

            return all;
        };

        REQUIRE_MESSAGE(run({ "check" }) == int(Cli::Ok), cli.error());

        legacy::Shelf& shelf = contents.shelf();

        UPDRAFT_COMPARE(names(), std::string("ant;The fix;Vault;"));

        using By = legacy::Shelf::By;

        REQUIRE((shelf.choices(By::Category) ==
                 std::vector<std::string>{ "All Software", "Databases", "Development", "Security" }));
        REQUIRE((shelf.choices(By::Publisher) == std::vector<std::string>{ "Any Publisher", "ACME", "Others" }));
        UPDRAFT_COMPARE(shelf.narrowed(), std::string("All Software"));
        UPDRAFT_COMPARE(shelf.at(1).top, std::string("development"));
        REQUIRE((contents.rows(Contents::Tab::Software)[1] ==
                 Contents::Row{ "The fix", "1.0.0", "Databases", "ACME", "" }));
        shelf.sort(legacy::Shelf::State);
        REQUIRE_MESSAGE(names().ends_with("ant;"), names()); // one without a version last
        shelf.sort(legacy::Shelf::State);
        REQUIRE_MESSAGE(names().starts_with("ant;"), names());
        shelf.sort(legacy::Shelf::Name);
        shelf.seek(" acme  FIX ");
        UPDRAFT_COMPARE(names(), std::string("The fix;"));
        shelf.seek("nothing like it");
        UPDRAFT_COMPARE(contents.detail(Contents::Tab::Software).title, std::string("Nothing matches."));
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
            REQUIRE(!contents.can(a)); // nothing is chosen
        }

        contents.choose(1);
        UPDRAFT_COMPARE(contents.mainButton(Contents::Tab::Software).title, std::string("Install"));
        REQUIRE((contents.can(Action::Get) && !contents.can(Action::Ask) && !contents.can(Action::Remove)));
        UPDRAFT_COMPARE(contents.detail(Contents::Tab::Software).text,
                        std::string("Something by us\nACME, version 1.0.0."));
        UPDRAFT_COMPARE(run(contents.task(Action::Get).arguments), int(Cli::Ok));
        UPDRAFT_COMPARE(shelf.chosen()->state.text, std::string("Installed")); // still chosen
        REQUIRE((!contents.can(Action::Get) && contents.can(Action::Remove) &&
                 contents.mainButton(Contents::Tab::Software).title.empty()));
        REQUIRE(!contents.question(Action::Remove, computer.m.time)->line);
        shelf.filter(By::State, int(SoftwareOffer::Wanted::Installed));
        UPDRAFT_COMPARE(names(), std::string("The fix;"));
        shelf.showAll();

        computer.m.installedResult =
        {
            End::Exited,
            5,
            {}
        };

        UPDRAFT_COMPARE(run(contents.task(Action::Remove).arguments), int(Cli::Failed));
        UPDRAFT_COMPARE(contents.detail(Contents::Tab::Software).title, std::string("Could not finish"));
        contents.choose(0);
        UPDRAFT_COMPARE(contents.detail(Contents::Tab::Software).title, std::string("ant")); // the next one can be read
        REQUIRE(!contents.can(Action::Get));
        contents.choose(2);
        UPDRAFT_COMPARE(contents.mainButton(Contents::Tab::Software).title, std::string("Ask..."));
        REQUIRE((contents.can(Action::Ask) && !contents.can(Action::Get)));

        const auto question = contents.question(Action::Ask, computer.m.time);

        REQUIRE((question && question->line));
        UPDRAFT_COMPARE(Contents::problem(Action::Ask, "", computer.m.time), std::string());
        UPDRAFT_COMPARE(Contents::problem(Action::Ask, "for the caf\xe9", computer.m.time), std::string());
        REQUIRE(!Contents::problem(Action::Ask, std::string(201, 'x'), computer.m.time).empty());
        run(contents.task(Action::Ask, "for me").arguments);
        UPDRAFT_COMPARE(shelf.chosen()->state.text, std::string("Asked for"));
        REQUIRE((!contents.can(Action::Ask) &&
                 contains(Fs::readFile(computer.u.state() + "/state.jsn", 1 << 22).value_or(""), "for me")));
    }

    // The first install that fails leaves an offer, not a product that is tried at every check.
    void aFailedChoiceIsForgotten()
    {
        Computer computer;

        computer.checked();

        computer.m.result =
        {
            End::Exited,
            4,
            {}
        };

        REQUIRE(!computer.engine->get("fix", &computer.why));
        UPDRAFT_COMPARE(computer.fix().state, std::string("available"));
        REQUIRE((computer.engine->status().empty() && computer.state()["chosen"].size() == 0));
        computer.checked();
        computer.engine->installAutomatic();
        UPDRAFT_COMPARE(computer.m.runs.size(), std::size_t(1));

        computer.m.result =
        {
            End::Exited,
            0,
            {}
        };

        REQUIRE_MESSAGE(computer.engine->get("fix", &computer.why), computer.why);
    }

    void aLicenceHasToBeAccepted()
    {
        Computer computer;

        const auto licensed = [](Json& a, Json&)
        {
            a.set("installer", Json()
                                   .set("type", "custom")
                                   .set("license", Json()
                                                       .set("name", "ACME")
                                                       .set("text_url", "https://acme.example/l")
                                                       .set("sha256", std::string(64, 'a'))));
        };

        computer.u.release("1.0.0", "FIX.BAT", licensed);
        computer.checked();
        REQUIRE((!computer.engine->get("fix", &computer.why) &&
                 contains(computer.why, "does not accept the licence ACME")));
        computer.u.allowVendor({}, { "ACME" });
        computer.checked();
        REQUIRE_MESSAGE(computer.engine->get("fix", &computer.why), computer.why);
    }

    void removesAVendorsProgram()
    {
        Computer computer;

        computer.checked();
        REQUIRE_MESSAGE(computer.engine->get("fix", &computer.why), computer.why);
        computer.start(); // without the network: what it needs was kept

        computer.m.installedResult =
        {
            End::Exited,
            2,
            {}
        };

        REQUIRE(!computer.engine->remove("fix", &computer.why));
        UPDRAFT_COMPARE(computer.engine->status().at(0).installed, std::string("1.0.0"));
        REQUIRE(contains(computer.engine->status().at(0).message, "Could not be removed"));

        computer.m.installedResult =
        {
            End::Exited,
            0,
            {}
        };

        REQUIRE_MESSAGE(computer.engine->remove("fix", &computer.why), computer.why);
        UPDRAFT_COMPARE(computer.m.installedRuns.back().file, std::string("/opt/acme/remove"));
        REQUIRE((computer.m.installedRuns.back().args == std::vector<std::string>{ "/quiet" }));
        REQUIRE((computer.engine->status().empty() && computer.state()["products"].size() == 0));
        computer.checked(); // and it does not come back
        computer.engine->installAutomatic();
        UPDRAFT_COMPARE(computer.m.runs.size(), std::size_t(1));
        UPDRAFT_COMPARE(computer.fix().state, std::string("available"));
    }

    // Without a way to do it, that is said before anything is touched.
    void someAreRemovedByHand()
    {
        Computer computer;

        const auto change = [](Json& a, Json&)
        {
            a.set("installer", Json().set("type", "custom"));
        };

        computer.u.release("1.0.0", "FIX.BAT", change);
        computer.checked();
        REQUIRE_MESSAGE(computer.engine->get("fix", &computer.why), computer.why);
        UPDRAFT_COMPARE(computer.fix().remove, std::string("by-hand"));
        REQUIRE((!computer.engine->remove("fix", &computer.why) && contains(computer.why, "by hand")));
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.0.0"));

        const auto forbidRemoval = [](Catalog::Package& p)
        {
            p.removable = false;
        };

        computer.u.offer("fix", TestCatalogue::vendor(), forbidRemoval);
        computer.checked();
        UPDRAFT_COMPARE(computer.fix().remove, std::string("not-removable"));
    }

    // The computer stops while the vendor's uninstaller runs: nobody knows how it ended, and nobody says it is gone.
    void anInterruptedRemovalIsNotCalledDone()
    {
        Computer computer;

        computer.checked();
        REQUIRE(computer.engine->get("fix", &computer.why));

        Json state = computer.state();
        Json fix = state["products"]["fix"];

        state.set("products", Json().set("fix", fix.set("removing", true)));
        computer.u.put(computer.u.state() + "/state.jsn", state.dump());
        computer.start();
        UPDRAFT_COMPARE(computer.engine->status().at(0).installed, std::string("1.0.0"));
        REQUIRE_MESSAGE(contains(computer.engine->status().at(0).message, "it may be half removed"),
                        computer.engine->status().at(0).message);
    }

    // Going back runs the vendor's code again, so unlike with an Updraft package somebody still has to allow it.
    void aVendorsInstallerNeedsItsGrantToGoBack()
    {
        Computer computer;

        computer.checked();
        REQUIRE_MESSAGE(computer.engine->get("fix", &computer.why), computer.why);
        computer.newer("1.1.0", 2);
        computer.checked();
        computer.engine->installAutomatic();
        UPDRAFT_COMPARE(computer.fix().installed, std::string("1.1.0"));
        computer.u.withdraw("fix");
        computer.checked();

        const std::size_t runs = computer.m.runs.size();
        const std::size_t removed = computer.m.installedRuns.size();

        REQUIRE(!computer.engine->rollBack("fix", &computer.why));
        REQUIRE_MESSAGE(contains(computer.why, "Not allowed for this computer"), computer.why);
        REQUIRE((computer.m.runs.size() == runs && computer.m.installedRuns.size() == removed));
    }

    void aWithdrawnOneStaysAsItIs()
    {
        Computer computer;

        computer.checked();
        REQUIRE(computer.engine->get("fix", &computer.why));
        computer.u.withdraw("fix");
        computer.newer("1.1.0", 2);
        computer.checked();
        UPDRAFT_COMPARE(computer.fix().state + " " + computer.fix().installed, std::string("withdrawn 1.0.0"));
        computer.engine->installAutomatic();
        UPDRAFT_COMPARE(computer.m.runs.size(), std::size_t(1));                      // no updates any more
        REQUIRE_MESSAGE(computer.engine->remove("fix", &computer.why), computer.why); // but it can go
    }

    // Between the check and the click the catalogue ran out: what was on offer is not installed any more.
    void anOfferOutlivesItsGrant()
    {
        Computer computer;

        computer.settings.set("products", Json(Json::Array{ Json().set("name", "fix") }));
        computer.u.software.catalog.expires = computer.m.time + std::chrono::hours(1);
        computer.u.publishCatalogue();
        computer.checked();
        computer.m.time += std::chrono::hours(2);
        REQUIRE(!computer.engine->install("fix", &computer.why));
        REQUIRE(contains(computer.why, "Not allowed for this computer: the software catalogue expired"));
        REQUIRE(computer.m.runs.empty());
    }

    // Only the newest one that was signed counts, whatever is in the folder or on the disk.
    void whichCatalogueCounts()
    {
        Computer computer;
        const std::string file = computer.u.root() + "/catalog.json";
        const std::string kept = computer.u.state() + "/catalog.jsn";
        const std::string first = *Fs::readFile(file, 1 << 20);
        const std::string firstSig = *Fs::readFile(file + ".sig", 1 << 20);

        const auto change = [](Catalog::Package& p)
        {
            p.name = "Second";
        };

        computer.u.offer("fix", TestCatalogue::vendor(), change);

        const std::string second = *Fs::readFile(file, 1 << 20);
        const std::string secondSig = *Fs::readFile(file + ".sig", 1 << 20);

        computer.checked();

        const auto name = [&]
        {
            return computer.fix().name;
        };

        const auto put = [&](const std::string& text, const std::string& sig)
        {
            computer.u.put(file, text);
            computer.u.put(file + ".sig", sig);
            computer.checked();
        };

        put(first, firstSig);
        UPDRAFT_COMPARE(name(), std::string("Second"));
        put(second + " ", secondSig);
        UPDRAFT_COMPARE(name(), std::string("Second"));
        put(second, "nonsense");
        UPDRAFT_COMPARE(name(), std::string("Second"));
        Fs::remove(file);
        Fs::remove(file + ".sig");
        computer.checked();
        UPDRAFT_COMPARE(name(), std::string("Second")); // the one it knows

        computer.u.put(kept, first); // what somebody puts on the disk is not taken for it
        computer.u.put(computer.u.state() + "/catalog.sig", firstSig);
        computer.start();
        REQUIRE(name().empty());
        put(second, secondSig);
        UPDRAFT_COMPARE(name(), std::string("Second"));

        // signed by somebody who may not
        const auto args = [](test::TestFleet& f)
        {
            f.account(UpdateFolder::kPublisher).may = { Right::kRelease, Right::kPolicy, Right::kSoftware };
        };

        computer.u.trust(args);
        UPDRAFT_COMPARE(computer.installAnswer(), std::string());
        REQUIRE(name().empty()); // no grant counts, so there is nothing to offer
        REQUIRE((!computer.engine->get("fix", &computer.why) && computer.m.runs.empty()));
    }

    void asksForIt()
    {
        Computer computer;

        const auto change = [](Catalog::Package& p)
        {
            p.approval = true;
        };

        computer.u.offer("fix", TestCatalogue::vendor(), change);
        computer.checked();
        UPDRAFT_COMPARE(computer.fix().install + " " + computer.fix().state + " " + computer.fix().request,
                        std::string("approval available off")); // there is nobody to ask
        REQUIRE((!computer.engine->get("fix", &computer.why) && !computer.engine->ask("fix", "please", &computer.why)));
        REQUIRE(computer.m.runs.empty());
    }

    // The server says 1.0.0 once 2.0.0 is gone from here: that is going back, too.
    void anOlderOneAfterItWasRemoved()
    {
        Computer computer;
        std::string server;

        const auto args = [&](test::TestFleet& f)
        {
            server = f.service("server", { Right::kPolicy });
        };

        computer.u.trust(args);
        computer.newer("2.0.0", 2);
        computer.checked();
        REQUIRE_MESSAGE(computer.engine->get("fix", &computer.why), computer.why);
        REQUIRE_MESSAGE(computer.engine->remove("fix", &computer.why), computer.why);
        UPDRAFT_COMPARE(computer.state()["had"]["fix"].asString(), std::string("2.0.0"));

        const auto says = [&](int serial, const std::string& version)
        {
            const std::string text =
                Json().set("serial", serial).set("products", Json().set("fix", UpdateFolder::channel(version))).dump();
            const std::string file = computer.u.root() + "/channels.json";

            UpdateFolder::put(file, text);
            UpdateFolder::put(file + ".sig", Signatures::file(DocumentKind::Policy, text, server));
            computer.checked();
        };

        says(3, "1.0.0");
        UPDRAFT_COMPARE(computer.fix().install, std::string("goes-back"));
        REQUIRE(!computer.engine->get("fix", &computer.why));
        REQUIRE(computer.fix().installed.empty());
        says(4, "2.0.0");
        REQUIRE_MESSAGE(computer.engine->get("fix", &computer.why), computer.why);
        computer.engine.reset();

        Json broken = computer.state();

        REQUIRE(legacy::State::fromJson(broken.dump(), &computer.why));
        REQUIRE(!legacy::State::fromJson(broken.set("had", Json().set("fix", "new")).dump(),
                                         &computer.why)); // not taken for "it never had one"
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
        Computer computer;

        computer.u.put(computer.u.state() + "/config.jsn", computer.settings.dump());

        const auto run = [&](const std::vector<std::string>& args)
        {
            Cli cli(computer.m, computer.u.state());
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
UPDRAFT_CASE(TstLegacyPortal, followedByTheServer)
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
