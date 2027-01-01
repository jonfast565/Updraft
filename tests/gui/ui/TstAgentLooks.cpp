// How the agent's window looks with made-up facts: an agent that answers, and nothing else.
#include "../support/QuickLook.h"
#include "AgentLooksSink.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/Server.h"
#include "updraft/quick_style/Look.h"
#include "updraft/ui/AgentWindow.h"
#include "updraft/ui/Moments.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui/WorkWords.h"

#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QVariant>

#include <algorithm>
#include <mutex>

using namespace updraft;
using updraft::test::QuickLook;

class TstAgentLooks : public QObject
{
public:
    // An agent that answers with what it was given.
    class Agent
    {
    public:
        explicit Agent(bool people = true)
            : m_name("updraft-looks-" + std::to_string(QCoreApplication::applicationPid())),
              m_server(m_reactor,
                       [this](const std::string& m, const base::Json&)
                       {
                           return answer(m);
                       }),
              m_people(m_reactor,
                       [this](const std::string& m, const base::Json& p)
                       {
                           asked << QString::fromStdString(m + ' ' + p["name"].asString());
                           last = p;
                           return refusals.count(m) ? ipc::Reply::fail(refusals[m]) : answer(m);
                       })
        {
            std::string err;

            REQUIRE_MESSAGE(m_server.listen(m_name, false, &err), err);

            if (people)
            {
                REQUIRE_MESSAGE(m_people.listen(ipc::Client::portalName(m_name), false, &err), err);
            }
        }

        QString name() const { return QString::fromStdString(m_name); }

        ipc::Server& server() { return m_server; }

        ipc::Server& people() { return m_people; } // the socket for whoever sits there

        base::Json last; // what the last question there said
        std::map<std::string, std::string> refusals;
        QStringList asked;  // over the people's socket: what, and which
        QStringList obeyed; // by either
        std::map<std::string, std::string> answers
        {
            {
                "status",
                R"({"state":"working","lastCheck":"2026-12-23T10:00:00Z","maintenanceWindow":true,"machineId":"3f9c2a7be1d04c55","platform":"macos-arm64","policySerial":42})"
            },
            {
                "listProducts",
                R"j({"products":[
                {"name":"Print Agent","installed":"3.4.1","previous":"3.4.0","channel":"stable","action":"none","target":"3.4.1","repairable":true},
                {"name":"Acme App","installed":"1.0.0","channel":"stable","action":"upgrade","target":"2.0.0","repairable":true,"pending":{"version":"2.0.0","from":"1.0.0","reason":"approval",
                 "notes":"### Offline mode\nKeep working without a network. Your changes are sent when you are back.\n\n### Also new\n- Sync is **twice as fast**\n- Fixed a crash when a project name had an emoji\n\n[Full changelog](https://example.com/changes)"}},
                {"name":"Beta Tools","installed":"1.1.0","channel":"beta","action":"upgrade","target":"1.2.0"},
                {"name":"Field Notes","installed":"5.0.2","channel":"stable","action":"none","target":"5.0.2"}]})j"
            },
            {
                "computer",
                R"j({"name":"studio-mac.local","maker":"Apple Inc.","model":"Mac mini (Mac16,10)","serial":"C02XY1234","system":"macOS 27.2","processor":"Apple M4","user":"kim","addresses":["192.0.2.7"],"macs":["aa:bb:cc:dd:ee:ff"]})j"
            },
            {
                "work",
                R"({"work":[{"job":7,"kind":"install","action":"update","product":"Beta Tools","version":"1.2.0","state":"running","phase":"install","can":["stop","pause"]}]})"
            }
        };

    private:
        ipc::Reply answer(const std::string& m)
        {
            obeyed << QString::fromStdString(m);

            return ipc::Reply::ok(answers.count(m) ? *base::Json::parse(answers[m]) : base::Json());
        }

        std::string m_name;
        io::QtReactor m_reactor;
        ipc::Server m_server;
        ipc::Server m_people;
    };

    void updates()
    {
        Agent service;
        QSettings settings(m_dir.filePath("s.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({ service.name() });
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());

        win.show();
        QuickLook::snapBoth(win.window(), "0-not-running");
        agent.start();
        UPDRAFT_TRY(win.desk()->updates()->rowCount() == 4, 5000);
        service.server().broadcast(
            "jobProgress",
            *base::Json::parse(
                R"({"job":7,"product":"Beta Tools","kind":"update","version":"1.2.0","phase":"install","progress":0.4,"number":2,"of":3,"opIndex":1,"opCount":5,"remaining":41,"elapsed":20,"detail":"Copying files"})"));
        UPDRAFT_TRY(!agent.progress().isEmpty(), 5000);
        win.desk()->updates()->select(ui::UpdatesModel::productKey("Acme App"));
        UPDRAFT_COMPARE(QuickLook::unnamed(win.window()), QString());
        QuickLook::snapBoth(win.window(), "1-ready");
        win.desk()->updates()->select(ui::UpdatesModel::productKey("Beta Tools"));
        QuickLook::snapBoth(win.window(), "2-installing");
        win.desk()->updates()->select(ui::UpdatesModel::productKey("Print Agent"));
        QuickLook::snapBoth(win.window(), "3-up-to-date");
    }

    // Whatever is chosen, every word stays readable on everything it stands on.
    void anyColourCanBeRead()
    {
        using quick_style::Palette;

        UPDRAFT_COMPARE(Palette(false).selected, QColor(0xe8effc)); // nothing chosen: as designed
        UPDRAFT_COMPARE(Palette(true).ground, QColor(0x111826));

        for (const bool dark : { false, true })
        {
            REQUIRE((Palette(dark).accent == Palette::standardMain(dark) &&
                     Palette(dark).muted == Palette::standardGray(dark)));
        }

        QList<QColor> all;

        for (int h = 0; h < 360; h += 30)
        {
            for (int s : { 0, 90, 255 })
            {
                for (int l : { 0, 60, 128, 200, 255 })
                {
                    all << QColor::fromHsl(h, s, l);
                }
            }
        }

        double least = 21;
        double edge = 21;

        for (const bool dark : { false, true })
        {
            for (const QColor& main : all)
            {
                for (const QColor& gray : { main, QColor(), QColor(0x5c5c5c) })
                {
                    const Palette palette(dark, main, gray);

                    least = std::min(least, leastContrast(palette));
                    edge = std::min(
                    {
                        edge, Palette::contrast(palette.edge, palette.page),
                        Palette::contrast(palette.edge, palette.ground)
                    });
                    least = std::min(least, Palette::contrast(palette.onAccent, palette.accent));
                }
            }
        }

        REQUIRE_MESSAGE(least >= 4.5, least);
        REQUIRE_MESSAGE(edge >= 3, edge);
        UPDRAFT_COMPARE(Palette(false, QColor(0x7048c6)).accent,
                        QColor(0x7048c6)); // one that can be read is used as it is
        REQUIRE(Palette(false, QColor(Qt::yellow)).accent != QColor(Qt::yellow));
    }

    void coloursAreChosenAndKept()
    {
        using quick_style::Theme;
        const QString file = m_dir.filePath("look.ini");
        Theme* theme = Theme::instance();

        theme->force(false);
        theme->keepIn(std::make_unique<QSettings>(file, QSettings::IniFormat));

        Agent service;
        QSettings settings(m_dir.filePath("c.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({ service.name() });
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());

        win.show();
        agent.start();
        UPDRAFT_TRY(win.desk()->updates()->rowCount() == 4, 5000);

        QQuickWindow* window = win.window();

        win.showPlace(ui::AgentDesk::Computer);
        QuickLook::settle();

        const auto fact = [&](const QString& value)
        {
            for (const QVariant& f : win.desk()->facts())
            {
                if (f.toMap().value("value") == value)
                {
                    return true;
                }
            }

            return false;
        };

        UPDRAFT_TRY((fact("C02XY1234") && fact("aa:bb:cc:dd:ee:ff")), 5000);
        QuickLook::settle();
        QuickLook::snapBoth(window, "16-this-computer");

        const auto open = [&]
        {
            REQUIRE(QuickLook::click(window, "colorsOpen"));
            UPDRAFT_TRY(QuickLook::item(window, "hex0"), 5000);
            test::Wait::wait(200);
        };

        const auto type = [&](const QString& field, const QString& text)
        {
            REQUIRE(QuickLook::click(window, field));
            QTest::keySequence(window, QKeySequence::SelectAll);

            for (const QChar c : text)
            {
                QTest::keyClick(window, c.toLatin1());
            }

            QuickLook::settle();
        };

        open();
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "17-colors");
        type("hex0", "#12");
        REQUIRE(!QuickLook::enabled(window, "yes"));
        UPDRAFT_COMPARE(theme->accent(), QColor(0x2356d8)); // nothing changes until it is saved
        REQUIRE(QuickLook::click(window, "swatch03"));
        UPDRAFT_COMPARE(QuickLook::text(window, "hex0"), QString("#7048c6"));
        REQUIRE(QuickLook::click(window, "swatch12"));
        REQUIRE(QuickLook::click(window, "swatch23"));
        type("hex3", "b4b4b4");
        QuickLook::snapBoth(window, "18-colors-other");
        REQUIRE(QuickLook::click(window, "yes"));
        UPDRAFT_TRY(!QuickLook::item(window, "hex0"), 5000);
        UPDRAFT_COMPARE(theme->accent(), QColor(0x7048c6));
        UPDRAFT_COMPARE(theme->muted(), QColor(0x6b5a4b));
        QuickLook::snapBoth(window, "19-this-computer-violet");
        theme->force(true);
        UPDRAFT_COMPARE(theme->accent(), QColor(0xbda4ff));
        UPDRAFT_COMPARE(theme->muted(), QColor(0xb4b4b4));
        theme->force(false);

        QSettings other(file, QSettings::IniFormat); // as the console does

        UPDRAFT_COMPARE(other.value("dark/gray").toString(), QString("#b4b4b4"));
        other.setValue("light/main", "#0b7285");
        other.setValue("light/gray", "red; not a color");
        other.sync();
        emit qGuiApp->applicationStateChanged(Qt::ApplicationActive);
        UPDRAFT_COMPARE(theme->accent(), QColor(0x0b7285));
        UPDRAFT_COMPARE(theme->muted(), QColor(0x4c5c74));
        open();
        REQUIRE(QuickLook::click(window, "link"));
        REQUIRE(QuickLook::click(window, "yes"));
        UPDRAFT_COMPARE(theme->accent(), QColor(0x2356d8));
        UPDRAFT_TRY(QSettings(file, QSettings::IniFormat).allKeys().isEmpty(), 1000);
        open();
        type("hex0", "#ffff00");
        REQUIRE(QuickLook::enabled(window, "yes"));
        UPDRAFT_COMPARE(QuickLook::text(window, "hex0"), QString("#ffff00"));
        QuickLook::snapBoth(window, "20-colors-unreadable");
        REQUIRE(QuickLook::click(window, "no"));
        UPDRAFT_COMPARE(theme->accent(), QColor(0x2356d8));
        theme->keepIn(nullptr);
    }

    void thisComputersHealth()
    {
        Agent service;
        service.answers["portal"] = R"({"enabled":false,"serial":-1,"total":0,"packages":[]})";
        service.answers["selfService"] = R"({"health":true})";
        service.answers["health"] = R"({"looking":true,"advice":null})";
        QSettings settings(m_dir.filePath("h.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({ service.name() });
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());

        win.show();
        agent.start();
        win.desk()->software()->start();

        ui::HealthDesk* health = win.desk()->health();

        UPDRAFT_TRY(health->offered(), 5000);
        win.showPlace(ui::AgentDesk::Computer);
        UPDRAFT_TRY((health->shown() && health->looking() && QuickLook::item(win.window(), "healthWaiting")), 5000);
        QuickLook::snapBoth(win.window(), "21-health-looking");
        service.answers["health"] =
            R"j({"looking":false,"at":"2026-12-25T10:00:00Z","uptime_s":900000,"restart":true,"cpu_percent":12.4,"memory":{"used_gb":9.5,"total_gb":16},
            "disks":{"volumes":[{"name":"system","shown":"/","total_gb":460.4,"used_gb":431},{"name":"photos","shown":"/Volumes/Photos","total_gb":1000,"used_gb":310}],
                     "disks":[{"name":"disk0","model":"APPLE SSD AP0512Z","size_gb":460,"health":"good"},{"name":"disk4","model":"Old Disk 1TB","size_gb":1000,"health":"failing"},{"name":"disk5","size_gb":8,"health":"unknown","reason":"no-tool"}]},
            "advice":{"at":"2026-12-25T09:58:00Z","items":[{"title":"FileVault is off","text":"Open System Settings, Privacy & Security, and turn on FileVault."}]}})j";
        service.people().broadcast("healthChanged", base::Json::Object{});
        UPDRAFT_TRY(health->needs().size() == 3, 5000);
        UPDRAFT_COMPARE(health->needs()[0].toMap()["title"].toString(), QString("The disk Old Disk 1TB is failing"));
        UPDRAFT_COMPARE(health->needs()[1].toMap()["title"].toString(), QString("System disk is almost full"));
        REQUIRE((health->verdict().isEmpty() && !health->fleetNote().isEmpty()));
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(win.window()), QString());
        QuickLook::snapBoth(win.window(), "22-health-needs");

        std::string& said = service.answers["health"]; // markup from outside stays the characters it is

        said.replace(said.find("turn on FileVault"), 17, "turn on <b>FileVault</b>");
        service.people().broadcast("healthChanged", base::Json::Object{});
        UPDRAFT_TRY(health->advice()[0].toMap()["text"].toString().contains("<b>FileVault</b>"), 5000);
        service.answers["health"] =
            R"j({"looking":false,"at":"2026-12-25T10:00:00Z","uptime_s":90,"restart":false,"disks":{"volumes":[{"name":"system","shown":"/","total_gb":460,"used_gb":100}],"disks":[]},"advice":null})j";
        service.people().broadcast("healthChanged", base::Json::Object{});
        UPDRAFT_TRY(!health->verdict().isEmpty(), 5000);
        QuickLook::snapBoth(win.window(), "23-health-fine");
        win.showPlace(ui::AgentDesk::History);
        UPDRAFT_TRY(!health->shown(), 5000); // nobody looks: nothing is asked
    }

    // Which scripts run by themselves and when next: nothing else of them, and nothing to change.
    void scriptsThatAreScheduled()
    {
        Agent service;
        QSettings settings(m_dir.filePath("t.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({ service.name() });
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());

        win.show();
        agent.start();
        UPDRAFT_TRY(win.desk()->updates()->rowCount() == 4, 5000);
        win.showPlace(ui::AgentDesk::Computer);
        QuickLook::settle();
        REQUIRE(!QuickLook::item(win.window(), "schedules")); // no heading for what there is none of

        const QDateTime soon = QDateTime::currentDateTime().addDays(1);

        service.answers["schedules"] = R"({"schedules":[{"id":"cmd-1","name":"Clean <b>up</b>","next":")" +
                                       soon.toUTC().toString(Qt::ISODate).toStdString() +
                                       R"("},{"id":"cmd-2","name":"Monthly report"}]})";
        service.server().broadcast("schedulesChanged", base::Json(base::Json::Object{}));
        UPDRAFT_TRY(QuickLook::item(win.window(), "schedules"), 5000);

        const auto& rows = win.desk()->scripts()->rows()->rows();

        UPDRAFT_COMPARE(rows[0]["name"].toString(), QString("Clean <b>up</b>"));
        UPDRAFT_COMPARE(rows[0]["next"].toString(), "Next: " + ui::Moments::ahead(soon));
        UPDRAFT_COMPARE(rows[1]["next"].toString(), QString("Paused"));
        UPDRAFT_COMPARE(QuickLook::unnamed(win.window()), QString());
        QuickLook::snapBoth(win.window(), "scheduled-scripts");
        service.answers["schedules"] = R"({"schedules":[]})";
        service.server().broadcast("schedulesChanged", base::Json(base::Json::Object{}));
        UPDRAFT_TRY(!QuickLook::item(win.window(), "schedules"), 5000);
    }

    // Every page is always there, in the order of the old clients' tabs; one with nothing to show says why.
    void operationsWithFiles()
    {
        Agent service;
        const QByteArray one =
            R"j({"command":"files:12","kind":"files","state":"running","action":"send","name":"report.pdf","more":3,"by":"Anna","away":false,"progress":0.3,"bytes":12582912,"total":41943040,"speed":3145728,"remaining":9,"can":["stop","pause"]})j";
        const QByteArray two =
            R"j({"command":"files:13","kind":"files","state":"queued","action":"delete","name":"old <b>logs</b>","more":0,"by":"Anna","away":false,"progress":-0.001,"can":["stop","pause"]})j";

        service.answers["work"] = R"({"work":[)" + one.toStdString() + "," + two.toStdString() + "]}";

        QSettings settings(m_dir.filePath("o.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({ service.name() });
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());

        win.show();
        agent.start();
        UPDRAFT_TRY(win.desk()->files()->count() == 2, 5000);
        REQUIRE(win.desk()->updates()->rowCount() == 4); // none of them is an update

        ui::FilesAtWork* files = win.desk()->files();
        const QVariantMap first = files->rows()->rows()[0];

        UPDRAFT_COMPARE(first["text"].toString(), QStringLiteral("Receiving report.pdf and 3 more from Anna"));
        UPDRAFT_COMPARE(first["line"].toString(),
                        QStringLiteral("12.0 MiB of 40.0 MiB, 3.00 MiB a second, about 0:09 left"));
        UPDRAFT_COMPARE(first["progress"].toDouble(), 0.3);
        UPDRAFT_COMPARE(files->progress(), 0.15);
        UPDRAFT_COMPARE(files->summary(), QStringLiteral("1 running, 2 in all"));
        REQUIRE((first["canPause"].toBool() && first["canStop"].toBool() && !first["canResume"].toBool()));
        UPDRAFT_COMPARE(files->rows()->rows()[1]["text"].toString(),
                        QStringLiteral("Deleting old <b>logs</b> for Anna"));
        REQUIRE(files->rows()->rows()[1]["progress"].toDouble() < 0);
        REQUIRE(QuickLook::click(win.window(), "place" + QString::number(ui::AgentDesk::Files)));
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(win.window()), QString());
        QuickLook::snapBoth(win.window(), "files-at-work");
        REQUIRE(QuickLook::click(win.window(), "stop-files:12"));
        UPDRAFT_COMPARE(files->question(), QStringLiteral("Stop this? Receiving report.pdf and 3 more from Anna"));
        UPDRAFT_TRY(QuickLook::item(win.window(), "stopFiles") || win.window()->findChild<QObject*>("stopFiles"), 2000);
        files->stop();
        UPDRAFT_TRY(service.obeyed.contains("stopFile"), 5000);
    }

    void pagesOfEveryAgent()
    {
        Agent service(false); // no software to choose and no self-service: the agent opens no line for them
        QSettings settings(m_dir.filePath("e.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({ service.name() });
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());

        win.show();
        QuickLook::settle();

        const int places[] =
        {
            ui::AgentDesk::Updates, ui::AgentDesk::Software, ui::AgentDesk::History, ui::AgentDesk::Computer,
            ui::AgentDesk::Programs, ui::AgentDesk::Files, ui::AgentDesk::Settings
        };

        qreal last = -1;
        for (const int place : places)
        {
            const QQuickItem* item = QuickLook::item(win.window(), "place" + QString::number(place));

            REQUIRE(item);
            REQUIRE(item->y() > last);
            last = item->y();
        }

        REQUIRE(QuickLook::click(win.window(), "place4"));
        UPDRAFT_COMPARE(win.desk()->programsOff(), QString("The updater is not running."));
        REQUIRE(QuickLook::item(win.window(), "programsOff"));
        agent.start();
        UPDRAFT_TRY(win.desk()->online(), 5000);
        UPDRAFT_COMPARE(win.desk()->programsOff(), QString("An administrator has not switched this on."));
        UPDRAFT_COMPARE(win.desk()->softwareOff(), win.desk()->programsOff());
        QuickLook::snapBoth(win.window(), "26-programs-off");
        REQUIRE(QuickLook::click(win.window(), "place3"));
        win.desk()->software()->start();
        UPDRAFT_TRY(QuickLook::item(win.window(), "softwareFailed"), 5000);
        UPDRAFT_COMPARE(QuickLook::unnamed(win.window()), QString());
        QuickLook::snapBoth(win.window(), "27-software-off");
    }

    void onesOwnPrograms()
    {
        Agent service;
        service.answers["selfService"] = R"({"health":false,"programs":true,"services":true})";
        service.answers["services"] =
            R"j({"known":true,"services":[{"name":"org.cups.cupsd","title":"Printing","state":"running","doing":false},{"name":"com.example.sync","title":"","state":"failed","doing":false,"result":"did-not-stay"}]})j";
        QSettings settings(m_dir.filePath("p.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({ service.name() });
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());
        ui::ProgramsDesk* desk = win.desk()->programs();
        std::vector<manage::Process> all;

        const char* names[] =
        {
            "Mail", "Browser", "Editor", "Music", "Notes", "Calendar", "Terminal", "updraft", "loginwindow", "Photos",
            "Chat"
        };

        for (std::uint64_t i = 0; i < std::size(names); ++i)
        {
            manage::Process one;
            one.pid = 100 + i;
            one.started = 5;
            one.name = names[i];
            one.memory = (40 + (i * 7919) % 900) << 20;
            one.fixed = i == 7 ? "own-process" : i == 8 ? "session-process" : "";

            all.push_back(one);
        }

        std::mutex lock;
        QStringList ended;
        std::string answer = "busy";

        const auto readPrograms = [&]
        {
            const std::lock_guard guard(lock);

            for (auto& p : all)
            {
                p.cpuMs += p.pid % 5 * 37;
            }

            return all;
        };

        const auto endProgram = [&](std::uint64_t pid, std::uint64_t, bool force)
        {
            const std::lock_guard guard(lock);

            ended << (force ? "kill " : "end ") + QString::number(pid);

            if (answer.empty())
            {
                const auto hasPid = [&](const auto& p)
                {
                    return p.pid == pid;
                };

                std::erase_if(all, hasPid);
            }

            return answer;
        };

        desk->setSource({ readPrograms, endProgram, true });
        win.show();

        QQuickWindow* window = win.window();

        agent.start();
        win.desk()->software()->start();
        UPDRAFT_TRY(desk->offered(), 5000);
        win.showPlace(ui::AgentDesk::Programs);
        UPDRAFT_TRY((desk->state() == ui::ProgramsDesk::Filled && desk->services().size() == 2), 5000);

        const auto first = [&]
        {
            return desk->rows()->rows()[0]["name"].toString();
        };

        const auto byMemory = [](const auto& a, const auto& b)
        {
            return a.memory < b.memory;
        };

        const auto biggest = std::ranges::max_element(all, byMemory);

        UPDRAFT_COMPARE(first(), QString::fromStdString(biggest->name));
        REQUIRE(!QuickLook::enabled(window, "programEnd"));
        desk->choose("107/5");
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::text(window, "programWhy"), ui::ProgramsDesk::reasonText("own-process"));
        desk->choose("101/5");
        UPDRAFT_TRY(desk->rows()->rows()[0]["load"].toString() != QString(), 8000); // from the second look on
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "24-programs");
        REQUIRE(QuickLook::click(window, "programEnd"));
        test::Wait::wait(200);
        QuickLook::snapBoth(window, "25-programs-end");
        REQUIRE(QuickLook::click(window, "no"));
        REQUIRE(ended.isEmpty());
        test::Wait::wait(200);
        REQUIRE(QuickLook::click(window, "programEnd"));
        test::Wait::wait(200);
        REQUIRE(QuickLook::click(window, "yes"));
        UPDRAFT_TRY(desk->said().contains("still running"), 5000);

        {
            const std::lock_guard guard(lock);

            answer.clear();
        }

        test::Wait::wait(200);
        REQUIRE(QuickLook::click(window, "programKill"));
        test::Wait::wait(200);
        REQUIRE(QuickLook::click(window, "yes"));
        UPDRAFT_TRY((desk->said() == "Browser has ended." && desk->rows()->count() == 10), 5000);
        REQUIRE((ended == QStringList{ "end 101", "kill 101" } && desk->chosen().isEmpty()));
        desk->setSearch("nothing like it");
        REQUIRE(desk->state() == ui::ProgramsDesk::NoMatch);
        desk->setSearch("");
        desk->setSort(ui::ProgramsDesk::ByName);
        UPDRAFT_COMPARE(first(), QString("Calendar"));
        test::Wait::wait(200);
        REQUIRE(QuickLook::click(window, "restart-org.cups.cupsd"));
        test::Wait::wait(200);
        UPDRAFT_COMPARE(desk->question(), QString("Restart org.cups.cupsd?"));
        REQUIRE(QuickLook::click(window, "yes"));
        UPDRAFT_TRY(service.asked.contains("restartService org.cups.cupsd"), 5000);
        win.showPlace(ui::AgentDesk::Updates);
        UPDRAFT_TRY(!desk->shown(), 5000);
    }

    // The smallest window with much to show: every control is inside it, and a long name or error is not cut off
    // without a way to read it.
    void smallest()
    {
        Agent service;
        std::string& products = service.answers["listProducts"];
        const std::string name = "Acme App";
        const std::string longer = "Acme Workstation Companion for Field Engineers";

        for (size_t at = 0; (at = products.find(name, at)) != std::string::npos; at += longer.size())
        {
            products.replace(at, name.size(), longer);
        }

        QSettings settings(m_dir.filePath("t.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({ service.name() });
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());

        win.show();
        agent.start();
        UPDRAFT_TRY(win.desk()->updates()->rowCount() == 4, 5000);
        service.server().broadcast(
            "jobProgress",
            *base::Json::parse(
                R"({"job":7,"product":"Beta Tools","kind":"update","version":"1.2.0","phase":"install","progress":0.4,"opIndex":1,"opCount":5,"remaining":41,"elapsed":20,"detail":"Copying files"})"));
        UPDRAFT_TRY(!agent.progress().isEmpty(), 5000);
        win.desk()->updates()->select(ui::UpdatesModel::productKey(QString::fromStdString(longer)));
        updraft::test::Wait::wait(100);

        for (const auto& [name, sheet] : { std::pair{ "skip", "yes" }, std::pair{ "more", "channel" } })
        {
            // by keyboard alone: opened with Return, closed with Escape
            QuickLook::item(win.window(), name)->forceActiveFocus(Qt::TabFocusReason);
            QTest::keyClick(win.window(), Qt::Key_Return);
            updraft::test::Wait::wait(300);

            const QQuickItem* opened = QuickLook::item(win.window(), sheet);

            REQUIRE_MESSAGE((opened && opened->isVisible()), sheet);
            QTest::keyClick(win.window(), Qt::Key_Escape);
            updraft::test::Wait::wait(300);
            opened = QuickLook::item(win.window(), sheet);
            REQUIRE_MESSAGE((!opened || !opened->isVisible()), sheet);
        }

        win.window()->resize(win.window()->minimumSize());
        win.desk()->updates()->select(ui::UpdatesModel::productKey(QString::fromStdString(longer)));
        updraft::test::Wait::wait(200);

        for (const char* n : { "install", "later", "skip", "more", "check", "pauseIcon" })
        {
            REQUIRE_MESSAGE(inside(win.window(), n), n);
        }

        const QQuickItem* title = QuickLook::item(win.window(), "name");

        REQUIRE(!title->property("truncated").toBool());
        QuickLook::snapBoth(win.window(), "17-smallest-ready");
        win.desk()->updates()->select(ui::UpdatesModel::productKey("Beta Tools"));
        updraft::test::Wait::wait(200);
        REQUIRE(QuickLook::click(win.window(), "steps"));
        updraft::test::Wait::wait(200);

        for (const char* n : { "hold", "stop", "steps", "log" })
        {
            REQUIRE_MESSAGE(inside(win.window(), n), n);
        }

        QuickLook::snapBoth(win.window(), "18-smallest-installing");
    }

    // Shown, and not past the window's right or left edge (down, a page scrolls).
    static bool inside(QQuickWindow* w, const QString& name)
    {
        const QQuickItem* item = QuickLook::item(w, name);

        if (!item || !item->isVisible())
        {
            return false;
        }

        const QRectF toScene = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));

        return toScene.left() >= 0 && toScene.right() <= w->width() && toScene.top() < w->height();
    }

    // UPDRAFT_FRAMES=<dir>: an install from the click to its end, as numbered pictures at 20 a second (for a film).
    void film()
    {
        const QString dir = qEnvironmentVariable("UPDRAFT_FRAMES");

        if (dir.isEmpty())
        {
            return;
        }

        QDir().mkpath(dir);

        Agent service;
        std::string& status = service.answers["status"];

        const auto become = [&status](const std::string& from, const std::string& to)
        {
            status.replace(status.find(from), from.size(), to);
        };

        become("working", "idle");
        service.answers["work"] = R"({"work":[]})";

        QSettings settings(m_dir.filePath("f.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({ service.name() });
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());

        win.show();
        agent.start();
        UPDRAFT_TRY(win.desk()->updates()->rowCount() == 4, 5000);
        quick_style::Theme::instance()->force(false);

        int frame = 0;

        const auto shoot = [&](int frames)
        {
            for (int i = 0; i < frames; ++i)
            {
                updraft::test::Wait::wait(50);
                win.window()->grabWindow().save(dir + QStringLiteral("/%1.png").arg(frame++, 4, 10, QLatin1Char('0')));
            }
        };

        const auto step = [&](double done, int op)
        {
            base::Json parsed = *base::Json::parse(
                R"({"job":8,"product":"Acme App","kind":"update","version":"2.0.0","phase":"install","opCount":5,"elapsed":3})");

            service.server().broadcast("jobProgress", parsed.set("progress", done)
                                                          .set("opIndex", op)
                                                          .set("remaining", 12.0 * (1 - done))
                                                          .set("detail", "Step " + std::to_string(op + 1)));
        };

        shoot(24);
        become("idle", "working");
        service.answers["work"] =
            R"({"work":[{"job":8,"kind":"install","action":"update","product":"Acme App","version":"2.0.0","state":"running","phase":"install","can":["stop","pause"]}]})";

        for (int i = 0; i <= 50; ++i)
        {
            step(i / 50.0, std::min(4, i / 10));
            shoot(2);
        }

        become("working", "idle");

        std::string& products = service.answers["listProducts"];
        products =
            R"({"products":[{"name":"Acme App","installed":"2.0.0","previous":"1.0.0","channel":"stable","action":"none","target":"2.0.0","repairable":true},
            {"name":"Print Agent","installed":"3.4.1","channel":"stable","action":"none","target":"3.4.1"},{"name":"Field Notes","installed":"5.0.2","channel":"stable","action":"none","target":"5.0.2"}]})";

        service.answers["work"] = R"({"work":[]})";
        service.server().broadcast(
            "jobFinished",
            *base::Json::parse(
                R"({"job":8,"product":"Acme App","version":"2.0.0","kind":"update","state":"succeeded","ok":true})"));
        shoot(24);
        quick_style::Theme::instance()->force(true);
        shoot(24);
    }

    void askingForHelp()
    {
        Agent service;
        service.answers["selfService"] = R"({"health":false,"programs":false,"services":false,"help":true})";
        service.answers["help"] = R"({"requests":[],"left":5,"shared":false})";
        service.answers["helpProblems"] =
            R"j({"token":"abc","problems":[{"at":"2026-12-25T09:12:00Z","text":"Acme App: the installer ended with code 1603"},{"at":"2026-12-24T17:40:00Z","text":"The fleet server could not be reached"}]})j";
        QSettings settings(m_dir.filePath("a.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({ service.name() });
        ui::TrayController tray(&agent, &settings);
        ui::AgentWindow win(&agent, tray.notifier());
        ui::HelpDesk* help = win.desk()->help();

        win.show();

        QQuickWindow* window = win.window();

        agent.start();
        REQUIRE(!QuickLook::item(window, "helpAsk"));
        win.desk()->software()->start();
        UPDRAFT_TRY(help->offered(), 5000);
        win.showPlace(ui::AgentDesk::Computer);
        UPDRAFT_TRY(QuickLook::enabled(window, "helpAsk"), 5000);
        REQUIRE(QuickLook::click(window, "helpAsk"));
        UPDRAFT_TRY(QuickLook::item(window, "helpSubject"), 5000);
        REQUIRE((!QuickLook::enabled(window, "yes") && help->whyNotSend() == "Choose what it is about."));
        help->setSubject(5);
        UPDRAFT_COMPARE(help->whyNotSend(), QString("Say what it is about."));
        help->setSubject(1);

        QQuickItem* note = QuickLook::item(window, "helpNote");

        REQUIRE(note);
        note->setProperty("text", QString(1001, 'x'));
        REQUIRE((!help->noteProblem().isEmpty() && !QuickLook::enabled(window, "yes")));
        note->setProperty("text", "Acme App doesn't start since this morning.");
        REQUIRE(QuickLook::click(window, "helpAttach"));
        UPDRAFT_TRY(help->problems().size() == 2, 5000);
        test::Wait::wait(100);
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "26-help-ask");
        service.refusals["askForHelp"] = "problems-gone";
        REQUIRE(QuickLook::click(window, "yes"));
        UPDRAFT_TRY(!help->refused().isEmpty(), 5000);
        REQUIRE(QuickLook::item(window, "helpNote")); // it stays open, and so does what was typed
        UPDRAFT_TRY(QuickLook::enabled(window, "yes"), 5000);
        service.refusals.clear();
        service.answers["help"] = R"j({"requests":[
            {"id":"b","subject":"program","note":"Acme App doesn't start since this morning.","state":"waiting","changed":"2026-12-25T10:00:00Z"},
            {"id":"a","subject":"device","note":"The printer on floor 2 says <b>paper jam</b>.","state":"taken","changed":"2026-12-24T10:00:00Z"},
            {"id":"9","subject":"network","note":"","state":"closed","changed":"2026-12-20T10:00:00Z"}],"left":0,"shared":true})j";
        REQUIRE(QuickLook::click(window, "yes"));
        UPDRAFT_TRY(!QuickLook::item(window, "helpNote"), 5000);
        UPDRAFT_TRY(help->requests().size() == 3, 5000);
        REQUIRE(service.asked.filter("askForHelp").size() == 2);
        REQUIRE(
            (help->requests()[1].toMap()["note"].toString().contains("<b>") && help->words().contains("Everybody")));
        REQUIRE((!QuickLook::enabled(window, "helpAsk") && !help->whyNot().isEmpty())); // the sixth today
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        service.answers["help"].replace(service.answers["help"].find("<b>paper jam</b>"), 16, "paper jam");
        service.people().broadcast("helpChanged", base::Json::Object{});
        UPDRAFT_TRY(!help->requests()[1].toMap()["note"].toString().contains("<b>"), 5000);
        QuickLook::snapBoth(window, "27-help-asked");

        REQUIRE(!tray.helpAction()->isVisible());
        tray.setHelp(true);
        REQUIRE(tray.helpAction()->isVisible());
    }

    // Administrator for a time: at once where it was allowed, else by asking; the time left, and its end.
    void administratorForATime()
    {
        Agent service;
        service.answers["selfService"] =
            R"({"health":false,"programs":false,"services":false,"help":true,"rights":true})";
        service.answers["rights"] = R"({"account":"kim","known":true,"admin":false,"may":0,"ask":true,"doing":false})";
        QSettings settings(m_dir.filePath("r.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent({ service.name() });
        ui::TrayController tray(&agent, &settings);
        AgentLooksSink sink;
        notify::Notifier notifier(&sink, &settings);

        for (const auto& c : ui::TrayController::notificationCategories())
        {
            notifier.addCategory(c);
        }

        ui::AgentWindow win(&agent, &notifier);
        const QStringList& told = sink.keys;
        ui::RightsDesk* rights = win.desk()->rights();

        win.show();

        QQuickWindow* window = win.window();

        agent.start();
        win.desk()->software()->start();
        win.showPlace(ui::AgentDesk::Computer);
        UPDRAFT_TRY(QuickLook::enabled(window, "rightsAsk"), 5000);
        REQUIRE((!QuickLook::item(window, "rightsBecome") && !QuickLook::item(window, "rightsEnd")));
        REQUIRE(QuickLook::click(window, "rightsAsk"));
        UPDRAFT_TRY(QuickLook::item(window, "rightsReason"), 5000);
        REQUIRE((!QuickLook::enabled(window, "yes") && rights->whyNotSend() == "Say what for."));
        UPDRAFT_COMPARE(rights->lengths().first() + " " + rights->lengths().last(), QString("15 minutes 7 days"));
        rights->setReason(QString(201, 'x'));
        REQUIRE((!rights->reasonProblem().isEmpty() && !QuickLook::enabled(window, "yes")));
        rights->setReason("Installing the label printer");
        rights->setLength(3);
        test::Wait::wait(100);
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "28-rights-ask");
        service.refusals["askForRights"] = "too-many";
        REQUIRE(QuickLook::click(window, "yes"));
        UPDRAFT_TRY(QuickLook::text(window, "rightsRefused").contains("too many"), 5000);
        service.refusals.clear();
        UPDRAFT_TRY(QuickLook::enabled(window, "yes"), 5000);
        REQUIRE(QuickLook::click(window, "yes"));
        UPDRAFT_TRY(!QuickLook::item(window, "rightsReason"), 5000);
        REQUIRE((service.last["minutes"].asInt() == 120 || service.asked.last().startsWith("rights")));

        service.answers["rights"] =
            R"({"account":"kim","known":true,"admin":false,"may":240,"ask":true,"doing":false})"; // allowed ahead
        service.people().broadcast("rightsChanged", base::Json::Object{});
        UPDRAFT_TRY(QuickLook::enabled(window, "rightsBecome"), 5000);
        QuickLook::snapBoth(window, "29-rights-may");
        REQUIRE(QuickLook::click(window, "rightsBecome"));
        UPDRAFT_TRY(QuickLook::item(window, "rightsReason"), 5000);
        REQUIRE((!rights->asking() && rights->reason().isEmpty() && rights->lengths().last() == "4 hours" &&
                 rights->lengths()[rights->length()] == "1 hour"));
        rights->setReason("A driver");
        REQUIRE(told.isEmpty());
        service.answers["rights"] =
            R"({"account":"kim","known":true,"admin":true,"may":240,"ask":true,"doing":false,"state":"running","left_s":3600,"minutes":60})";
        UPDRAFT_TRY(QuickLook::enabled(window, "yes"), 5000);
        REQUIRE(QuickLook::click(window, "yes"));
        UPDRAFT_TRY(QuickLook::item(window, "rightsEnd"), 5000);
        REQUIRE(service.asked.filter("becomeAdmin").size() == 1);
        REQUIRE((!QuickLook::item(window, "rightsBecome") && !QuickLook::item(window, "rightsAsk")));
        UPDRAFT_COMPARE(rights->line(), QString("Administrator for 1 hour more"));
        QuickLook::settle();
        UPDRAFT_COMPARE(QuickLook::unnamed(window), QString());
        QuickLook::snapBoth(window, "30-rights-running");
        UPDRAFT_COMPARE(told, QStringList{ "rights/begin" });

        service.answers["rights"] =
            R"({"account":"kim","known":true,"admin":true,"may":240,"ask":true,"doing":false,"state":"running","left_s":299,"minutes":60})";
        service.people().broadcast("rightsChanged", base::Json::Object{});
        UPDRAFT_TRY(told.contains("rights/soon"), 8000); // said once, by the desk's own clock
        service.answers["rights"] =
            R"({"account":"kim","known":true,"admin":true,"may":240,"ask":true,"doing":false,"state":"kept","left_s":0,"minutes":60,"trouble":"failed"})";
        service.people().broadcast("rightsChanged", base::Json::Object{});
        UPDRAFT_TRY(rights->tone() == int(ui_style::Tone::Danger), 5000);
        REQUIRE((QuickLook::enabled(window, "rightsEnd") && rights->line().contains("could not be taken back")));
        REQUIRE(QuickLook::click(window, "rightsEnd"));
        UPDRAFT_TRY(service.asked.filter("endRights").size() == 1, 5000);
        service.answers["rights"] = R"({"account":"kim","known":true,"admin":false,"may":0,"ask":false,"doing":false})";
        service.people().broadcast("rightsChanged", base::Json::Object{});
        UPDRAFT_TRY(!rights->shown(), 5000);
        UPDRAFT_COMPARE(told.last(), QString("rights/end"));
        REQUIRE(told.count("rights/soon") == 1);

        tray.setRights("Administrator for 42 minutes more");
        REQUIRE((tray.rightsAction()->isVisible() && tray.rightsAction()->text().contains("42")));
        tray.setRights({});
        REQUIRE(!tray.rightsAction()->isVisible());
    }

private:
    // Of any word on anything it can stand on.
    static double leastContrast(const quick_style::Palette& palette)
    {
        double least = 21;

        for (const QColor& on :
             { palette.page, palette.ground, palette.raised, palette.selected, palette.soft, palette.quiet })
        {
            for (const QColor& word : { palette.ink, palette.muted, palette.accent })
            {
                least = std::min(least, quick_style::Palette::contrast(word, on));
            }
        }

        return least;
    }

    QTemporaryDir m_dir;
};

UPDRAFT_CASE(TstAgentLooks, updates)
UPDRAFT_CASE(TstAgentLooks, smallest)
UPDRAFT_CASE(TstAgentLooks, anyColourCanBeRead)
UPDRAFT_CASE(TstAgentLooks, coloursAreChosenAndKept)
UPDRAFT_CASE(TstAgentLooks, film)
UPDRAFT_CASE(TstAgentLooks, thisComputersHealth)
UPDRAFT_CASE(TstAgentLooks, scriptsThatAreScheduled)
UPDRAFT_CASE(TstAgentLooks, operationsWithFiles)
UPDRAFT_CASE(TstAgentLooks, pagesOfEveryAgent)
UPDRAFT_CASE(TstAgentLooks, onesOwnPrograms)
UPDRAFT_CASE(TstAgentLooks, askingForHelp)
UPDRAFT_CASE(TstAgentLooks, administratorForATime)
