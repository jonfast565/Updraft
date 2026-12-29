// "Get software" with made-up facts: a portal that answers and nothing else. The same packages as icons and as a list,
// looking for one, installing, removing, asking, pictures that are not what they say, and a window that only the
// portal's socket answers.
#include "../support/QuickLook.h"
#include "updraft/base/Crypto.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/Server.h"
#include "updraft/pictures/IconFiles.h"
#include "updraft/quick_style/IconItem.h"
#include "updraft/quick_style/ReleaseNotes.h"
#include "updraft/ui/AgentWindow.h"
#include "updraft/ui/TrayController.h"

#include <QAction>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

using namespace updraft;
using base::Json;
using software_ui::SoftwareShelf;
using updraft::test::QuickLook;

class TstSoftware : public QObject
{
public:
    // A square with a mark in it, so that one can be told from another.
    static std::string picture(int red, int green, int blue, int size = 256)
    {
        pictures::Picture currentPicture(size, size);

        for (int y = 0; y < size; ++y)
        {
            for (int x = 0; x < size; ++x)
            {
                const bool mark = std::abs(x - y) < size / 10 || std::abs(size - 1 - x - y) < size / 10;

                currentPicture.set(x, y, std::uint8_t(mark ? 255 : red), std::uint8_t(mark ? 255 : green),
                                   std::uint8_t(mark ? 255 : blue), 255);
            }
        }

        return pictures::IconFiles::of(currentPicture).png;
    }

    class Portal
    {
    public:
        Portal()
            : m_name("updraft-shop-" + std::to_string(QCoreApplication::applicationPid())),
              m_server(m_reactor,
                       [this](const std::string& m, const Json& p)
                       {
                           return answer(m, p);
                       })
        {
            add("firefox", "Firefox", "Mozilla", "browsers", "142.0.1", picture(230, 110, 30),
                "The web browser that is not a data company.");
            add("figma", "Figma", "Figma", "design", "125.8.8", picture(160, 80, 220), "Design together.");
            add("blender", "Blender", "Blender Foundation", "design", "4.5.2", picture(30, 110, 180),
                "3D modelling, animation and rendering.");
            add("postgres", "PostgreSQL Client Tools", "PostgreSQL Global Development Group", "databases", "17.5", {},
                "psql and friends.");
            add("vscode", "Visual Studio Code", "Microsoft", "development", "1.104.0", picture(20, 120, 210),
                "An editor for code.");
            add("slack", "Slack", "Slack Technologies", "communication", "4.46", picture(80, 20, 80),
                "Messages for teams.");
            add("keepass", "KeePassXC", "KeePassXC Team", "security", "2.7.10", {}, "Keeps passwords.");
            add("printer", "Label Printer Driver", "Acme", "drivers", "3.1", {}, "For the printers in the hall.");
            at("firefox")
                .set("state", "installed")
                .set("installed", "142.0.1")
                .set("install", "installed")
                .set("remove", "");
            at("figma").set("install", "approval").set("request", "");
            at("slack").set("state", "update").set("installed", "4.40").set("remove", "");
            at("printer").set("state", "unavailable").set("install", "no-version");
        }

        void listen()
        {
            std::string err;

            REQUIRE_MESSAGE(m_server.listen(ipc::Client::portalName(m_name), false, &err), err);
        }

        QString name() const { return QString::fromStdString(m_name); }

        Json& at(const std::string& id)
        {
            for (Json& p : packages)
            {
                if (p["id"].asString() == id)
                {
                    return p;
                }
            }

            REQUIRE_MESSAGE(false, id);
            return packages.front();
        }

        void add(const std::string& id, const std::string& name, const std::string& publisher,
                 const std::string& category, const std::string& version, const std::string& png,
                 const std::string& summary)
        {
            Json json = Json()
                            .set("id", id)
                            .set("name", name)
                            .set("publisher", publisher)
                            .set("category", category)
                            .set("version", version)
                            .set("summary", summary);

            json.set("state", "available")
                .set("installed", "")
                .set("install", "")
                .set("remove", "not-installed")
                .set("request", "not-needed")
                .set("system", false)
                .set("tags", id == "vscode" || id == "figma" ? Json(Json::Array{ "team" }) : Json(Json::Array{}));

            if (!png.empty())
            {
                const std::string hash = base::Crypto::sha256Hex(png);

                json.set("icon", hash);
                icons[hash] = png;
            }

            packages.push_back(json);
        }

        void changed() { m_server.broadcast("portalChanged", Json(Json::Object{})); }

        void checking(bool on) { m_server.broadcast("portalChecking", Json().set("on", on)); }

        ipc::Server& server() { return m_server; }

        std::vector<Json> packages;
        std::map<std::string, std::string> icons;
        std::vector<std::string> asked; // what was asked of it, but for looking
        bool enabled = true;
        bool expired = false;
        std::string problem;
        std::size_t each = 1000; // packages in one answer

    private:
        ipc::Reply answer(const std::string& m, const Json& p)
        {
            const std::string id = p["id"].asString();

            if (m == "portal")
            {
                return problem.empty() ? list(std::size_t(p["offset"].asInt())) : ipc::Reply::fail(problem);
            }

            if (m == "portalPackage")
            {
                Json one = at(id);

                return ipc::Reply::ok(
                    one.set("description",
                            "It opens pages.\n\n- Blocks **trackers**\n- Syncs between computers\n\n<b>no markup</b>")
                        .set("homepage", "https://www.example.org/" + id)
                        .set("licenses", Json(Json::Array{ "MPL-2.0" }))
                        .set("by", "person"));
            }

            if (m == "portalIcon")
            {
                return ipc::Reply::ok(
                    Json().set("icon", p["icon"]).set("png", base::Crypto::toBase64(icons[p["icon"].asString()])));
            }

            if (m == "selfService")
            {
                return ipc::Reply::ok(Json().set("health", false));
            }

            if (m == "rights")
            {
                return ipc::Reply::fail("off");
            }

            asked.push_back(m + " " + id + (p["note"].asString().empty() ? "" : " " + p["note"].asString()));

            if (m == "portalInstall" || m == "portalRemove")
            {
                at(id).set("state", "working").set("install", "working").set("remove", "working");
            }

            if (m == "portalRequest")
            {
                at(id).set("request", "asked");
            }

            return ipc::Reply::ok();
        }

        ipc::Reply list(std::size_t from)
        {
            Json part = Json::Array{};
            std::size_t i = from;

            for (; i < packages.size() && i < from + each; ++i)
            {
                part.push(packages[i]);
            }

            Json json = Json()
                            .set("enabled", enabled)
                            .set("serial", 3)
                            .set("total", double(packages.size()))
                            .set("packages", part);

            if (i < packages.size())
            {
                json.set("next", double(i));
            }

            if (expired)
            {
                json.set("expired", true);
            }

            const auto group = [](const char* id, const char* name, const char* parent)
            {
                return Json().set("id", id).set("name", name).set("parent", parent);
            };

            json.set("categories",
                     Json(Json::Array
                     {
                         group("browsers", "Browsers", ""), group("communication", "Communication", ""),
                         group("development", "Development", ""), group("databases", "Databases", "development"),
                         group("design", "Design & media", ""), group("security", "Security", ""),
                         group("drivers", "Drivers & system", ""), group("games", "Games", "")
                     }));
            json.set("collections", Json(Json::Array
            {
                Json()
                    .set("id", "new")
                    .set("name", "New developer")
                    .set("summary", "")
                    .set("packages", Json(Json::Array
                    {
                        "vscode", "postgres", "firefox", "figma"
                    }))
            }));
            return ipc::Reply::ok(json);
        }

        std::string m_name;
        io::QtReactor m_reactor;
        ipc::Server m_server;
    };

    // The window with its tray. The agent's main socket is not there: this is what an ordinary user of a managed
    // computer has.
    struct Desk
    {
        explicit Desk(const QString& agentName)
            : agent({ agentName }),
              settings(m_dir.filePath("t.ini"), QSettings::IniFormat),
              tray(&agent, &settings),
              win(&agent, tray.notifier()),
              software(win.desk()->software()),
              shelf(software->shelf()),
              w(win.window())
        {
            software->setRetryMs(50);
            software->keepIn(view());

            const auto onChanged = [this]
            {
                tray.setPortal(win.desk()->managed(), software->offered());
                tray.setChecking(win.desk()->checking());
            };

            QObject::connect(win.desk(), &ui::AgentDesk::changed, &tray, onChanged);
        }

        std::unique_ptr<QSettings> view() const
        {
            return std::make_unique<QSettings>(m_dir.filePath("view.ini"), QSettings::IniFormat);
        }

        void open()
        {
            software->start();
            UPDRAFT_TRY(shelf->state() == SoftwareShelf::Shown, 5000);
            win.show();
            UPDRAFT_TRY(w->isActive(), 5000);
            test::Wait::wait(150);
        }

        QStringList names() const
        {
            QStringList all;

            for (int i = 0; i < shelf->rowCount(); ++i)
            {
                all << shelf->data(shelf->index(i), SoftwareShelf::NameRole).toString();
            }

            return all;
        }

        bool click(const QString& name) const
        {
            const bool ok = QuickLook::click(w, name);

            test::Wait::wait(60);
            return ok;
        }

        QString text(const char* name) const { return QuickLook::text(w, name); }

        bool shown(const QString& name) const { return QuickLook::item(w, name); }

        bool answer(bool yes) const
        {
            test::Wait::wait(250);

            const bool ok = click(yes ? "yes" : "no");

            test::Wait::wait(250);
            return ok;
        }

    private:
        QTemporaryDir m_dir;

    public:
        ui::QtAgentClient agent;
        QSettings settings;
        ui::TrayController tray;
        ui::AgentWindow win;
        ui::SoftwareDesk* software;
        SoftwareShelf* shelf;
        QQuickWindow* w;
    };

    void bothViews()
    {
        Portal portal;

        portal.listen();

        Desk desk(portal.name());

        desk.open();

        // only the portal answers: the window opens here, and says who has the updates
        UPDRAFT_COMPARE(desk.win.desk()->place(), int(ui::AgentDesk::Software));
        UPDRAFT_COMPARE(desk.win.desk()->state(), QString("Managed updates"));
        REQUIRE((desk.tray.softwareAction()->isVisible() && desk.tray.checkAction()->isEnabled() &&
                 !desk.tray.pauseAction()->isEnabled()));

        const QStringList all
        {
            "Blender", "Figma", "Firefox", "KeePassXC", "Label Printer Driver", "PostgreSQL Client Tools", "Slack",
            "Visual Studio Code"
        };

        UPDRAFT_COMPARE(desk.names(), all);

        for (const Json& p : portal.packages)
        {
            REQUIRE_MESSAGE(desk.shown("package:" + QString::fromStdString(p["id"].asString())), p["id"].asString());
        }

        UPDRAFT_TRY(!desk.shelf->data(desk.shelf->index(0), SoftwareShelf::PictureRole).value<QImage>().isNull(), 5000);

        // how each stands: a mark, nothing, or words
        const auto marked = [&](int row, bool quiet, int badge)
        {
            const QModelIndex at = desk.shelf->index(row);

            return desk.shelf->data(at, SoftwareShelf::QuietRole).toBool() == quiet &&
                   desk.shelf->data(at, SoftwareShelf::BadgeRole).toInt() == badge;
        };

        using Mark = quick_style::IconItem;

        REQUIRE((marked(0, true, Mark::None) && marked(1, true, Mark::Lock) &&
                 marked(2, true, Mark::Tick)));                                  // Blender, Figma, Firefox
        REQUIRE((marked(4, false, Mark::None) && marked(6, false, Mark::None))); // not available yet, an update
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());
        QuickLook::snapBoth(desk.w, "30-software-icons");
        REQUIRE(desk.click("asList"));
        UPDRAFT_COMPARE(desk.names(), all);

        for (const Json& p : portal.packages)
        {
            REQUIRE_MESSAGE(desk.shown("package:" + QString::fromStdString(p["id"].asString())), p["id"].asString());
        }

        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());
        QuickLook::snapBoth(desk.w, "31-software-list");
        REQUIRE(desk.view()->value("software/view").toString() == "list"); // remembered on this computer
        REQUIRE(desk.click("sort4"));
        UPDRAFT_COMPARE(desk.names().first(), QString("Slack")); // the update first
        REQUIRE(desk.click("sort0"));
        REQUIRE(desk.click("sort0"));
        UPDRAFT_COMPARE(desk.names().first(), QString("Visual Studio Code"));
        QuickLook::snapBoth(desk.w, "32-software-list-sorted");
        desk.w->resize(1180, 640);
        desk.software->openPackage("firefox");
        test::Wait::wait(200);
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());
        QuickLook::snapBoth(desk.w, "33-software-wide-list");
        REQUIRE(desk.click("asIcons"));
        QuickLook::snapBoth(desk.w, "34-software-wide-icons");
    }

    void byKeyboard()
    {
        Portal portal;

        portal.listen();

        Desk desk(portal.name());

        desk.open();

        QQuickItem* grid = QuickLook::item(desk.w, "software");

        REQUIRE(grid);
        grid->forceActiveFocus(Qt::TabFocusReason);

        const auto press = [&](int key)
        {
            QTest::keyClick(desk.w, Qt::Key(key));
            QuickLook::settle();
            return desk.shelf->current();
        };

        const int across = grid->property("across").toInt();

        REQUIRE(across > 2);
        UPDRAFT_COMPARE(press(Qt::Key_Right), QString("blender"));
        UPDRAFT_COMPARE(press(Qt::Key_Right), QString("figma"));
        UPDRAFT_COMPARE(press(Qt::Key_Left), QString("blender"));
        UPDRAFT_COMPARE(desk.shelf->rowOf(press(Qt::Key_Down)), across);
        UPDRAFT_COMPARE(press(Qt::Key_Up), QString("blender"));
        UPDRAFT_COMPARE(press(Qt::Key_Up), QString("blender")); // there is nothing above
        UPDRAFT_COMPARE(press(Qt::Key_End), QString("vscode"));
        UPDRAFT_COMPARE(press(Qt::Key_Home), QString("blender"));
        UPDRAFT_COMPARE(press(Qt::Key_F), QString("figma"));
        UPDRAFT_COMPARE(press(Qt::Key_I), QString("figma"));
        UPDRAFT_COMPARE(press(Qt::Key_R), QString("firefox")); // "fir"
        QuickLook::snapBoth(desk.w, "35-software-keyboard");
        REQUIRE(!desk.software->isOpen());
        press(Qt::Key_Return);
        REQUIRE((desk.software->isOpen() && desk.text("packageName") == "Firefox"));
        press(Qt::Key_Escape);
        REQUIRE(!desk.software->isOpen());
        test::Wait::wait(1000);
        press(Qt::Key_S);
        UPDRAFT_COMPARE(desk.shelf->current(), QString("slack")); // the keyboard is back where it was
        QTest::keySequence(desk.w, QKeySequence::Find);

        for (const char c : std::string("editor"))
        {
            QTest::keyClick(desk.w, c);
        }

        UPDRAFT_COMPARE(desk.names(), QStringList{ "Visual Studio Code" });
    }

    void lookingForOne()
    {
        Portal portal;
        portal.each = 3; // it comes in parts

        portal.listen();

        Desk desk(portal.name());

        desk.open();
        UPDRAFT_COMPARE(desk.shelf->total(), 8);
        UPDRAFT_COMPARE(desk.shelf->filters(), (QStringList
        {
            "All software", "Browsers", "Communication", "Development", "Development: Databases", "Design & media",
            "Security", "Drivers & system", "Collection: New developer"
        }));
        REQUIRE(!desk.shown("softwareMoreFilters"));
        REQUIRE(desk.click("softwareFilters"));
        QuickLook::snapBoth(desk.w, "36-software-filters");
        desk.shelf->setWanted(int(SoftwareOffer::Wanted::Installed));
        UPDRAFT_COMPARE(desk.names(), (QStringList{ "Firefox", "Slack" }));
        UPDRAFT_COMPARE(desk.text("softwareFilters"), QString("Filters (1)"));

        // they go together, and with the words
        desk.shelf->setPublisher(int(desk.shelf->publishers().indexOf(desk.shelf->item("slack")->publisher)));
        UPDRAFT_COMPARE(desk.names(), QStringList{ "Slack" });
        desk.shelf->setFilter(1);
        REQUIRE(desk.shown("softwareNoMatch"));
        desk.shelf->setFilter(0);
        desk.shelf->setSearch("firefox");
        UPDRAFT_COMPARE(desk.shelf->rowCount(), 0);
        REQUIRE(desk.click("softwareClear"));
        UPDRAFT_COMPARE(desk.shelf->rowCount(), 8);
        REQUIRE((!desk.shown("softwareMoreFilters") && desk.shelf->search().isEmpty()));
        REQUIRE(desk.shelf->tags().size() > 1);
        desk.shelf->setTag(1);
        REQUIRE((desk.shelf->rowCount() > 0 && desk.shelf->rowCount() < 8));

        for (int i = 0; i < desk.shelf->rowCount(); ++i)
        {
            REQUIRE(desk.shelf->item(desk.shelf->keyAt(i))->tags.contains(desk.shelf->tags().at(1)));
        }

        desk.shelf->setWanted(99); // there is no such one
        UPDRAFT_COMPARE(desk.shelf->wanted(), 0);
        desk.shelf->clearFilters();
        desk.shelf->setFilter(3); // with what is under it
        UPDRAFT_COMPARE(desk.names(), (QStringList{ "PostgreSQL Client Tools", "Visual Studio Code" }));
        desk.shelf->setSearch("microsoft code");
        UPDRAFT_COMPARE(desk.names(), QStringList{ "Visual Studio Code" });
        desk.shelf->setSearch("nothing like it");
        QuickLook::settle();
        REQUIRE(desk.shown("softwareNoMatch"));
        QuickLook::snapBoth(desk.w, "36-software-nothing-found");
        REQUIRE(desk.click("emptyAction"));
        UPDRAFT_COMPARE(desk.shelf->rowCount(), 8);

        // a change keeps what is looked for
        desk.shelf->setWanted(int(SoftwareOffer::Wanted::Installed));
        portal.at("figma").set("state", "installed").set("installed", "1");
        portal.changed();
        UPDRAFT_TRY(desk.names() == (QStringList{ "Figma", "Firefox", "Slack" }), 5000);
    }

    void installing()
    {
        Portal portal;

        portal.listen();

        Desk desk(portal.name());

        desk.open();
        REQUIRE(desk.click("package:vscode"));
        UPDRAFT_COMPARE(desk.text("packageName"), QString("Visual Studio Code"));
        UPDRAFT_TRY(!desk.software->homepage().isEmpty(), 5000);
        QuickLook::snapBoth(desk.w, "37-software-package");
        UPDRAFT_COMPARE(desk.text("get"), QString("Install"));
        REQUIRE(desk.click("get"));
        desk.software->act(); // a second click on a button that waits
        UPDRAFT_TRY(desk.software->working(), 5000);
        UPDRAFT_COMPARE(portal.asked, std::vector<std::string>{ "portalInstall vscode" });
        portal.server().broadcast(
            "portalProgress",
            Json().set("id", "vscode").set("phase", "download").set("progress", 0.42).set("remaining", 70));
        UPDRAFT_TRY(desk.software->progress() > 0.4, 5000);
        UPDRAFT_COMPARE(desk.text("packageLine"), QString("Downloading, about 1:10 left"));
        QuickLook::snapBoth(desk.w, "38-software-installing");
        REQUIRE(desk.click("back"));
        QuickLook::snapBoth(desk.w, "39-software-installing-icons");
        portal.at("vscode").set("state", "available").set("install", "").set("failed", "install");
        portal.changed();
        UPDRAFT_TRY(!desk.software->working(), 5000);
        REQUIRE(desk.click("package:vscode"));
        UPDRAFT_COMPARE(desk.text("packageWhy"), QString("The last install did not work."));
        REQUIRE(desk.click("back"));
        REQUIRE(desk.click("package:printer")); // off, and why
        REQUIRE((!QuickLook::enabled(desk.w, "get") &&
                 desk.text("packageWhy") == "There is no version for this computer yet."));
        QuickLook::snapBoth(desk.w, "40-software-not-yet");
        REQUIRE(desk.click("back"));
        REQUIRE(desk.click("package:firefox"));
        REQUIRE((!desk.shown("get") && desk.shown("removePackage")));

        QString opened;

        const auto body = [&opened](const QUrl& u)
        {
            opened = u.toString();
        };

        const auto was = std::exchange(quick_style::ReleaseNotes::opener(), body);

        REQUIRE(desk.click("website"));
        quick_style::ReleaseNotes::opener() = was;
        UPDRAFT_COMPARE(opened, QString("https://www.example.org/firefox"));
        REQUIRE(desk.click("removePackage"));
        QuickLook::snapBoth(desk.w, "41-software-remove");
        REQUIRE(desk.answer(false));
        UPDRAFT_COMPARE(portal.asked.size(), std::size_t(1));
        REQUIRE((desk.click("removePackage") && desk.answer(true)));
        UPDRAFT_TRY(portal.asked.back() == "portalRemove firefox", 5000);
    }

    void asking()
    {
        Portal portal;

        portal.listen();

        Desk desk(portal.name());

        desk.open();
        REQUIRE(desk.click("package:figma"));
        UPDRAFT_COMPARE(desk.text("get"), QString("Ask for it…"));
        REQUIRE(desk.click("get"));
        test::Wait::wait(250);
        UPDRAFT_COMPARE(QuickLook::unnamed(desk.w), QString());
        QuickLook::item(desk.w, "requestNote")->setProperty("text", QString(301, 'x'));
        QuickLook::settle();
        REQUIRE(!QuickLook::enabled(desk.w, "yes"));
        QuickLook::item(desk.w, "requestNote")->setProperty("text", "for the drawings");
        QuickLook::settle();
        QuickLook::snapBoth(desk.w, "42-software-ask");
        REQUIRE(desk.answer(true));
        UPDRAFT_TRY(portal.asked == std::vector<std::string>{ "portalRequest figma for the drawings" }, 5000);
        UPDRAFT_TRY(desk.text("packageWhy") == "Requested. An administrator decides.", 5000);
        REQUIRE(!QuickLook::enabled(desk.w, "get"));
        portal.at("figma").set("request", "").set("declined", true);
        portal.changed();
        UPDRAFT_TRY(desk.text("packageWhy") == "An administrator denied it. You can ask again.", 5000);
        REQUIRE(QuickLook::enabled(desk.w, "get"));
    }

    void aCollection()
    {
        Portal portal;

        portal.listen();

        Desk desk(portal.name());

        desk.open();
        REQUIRE(!desk.shown("all"));
        desk.shelf->setFilterKey("collection:new");
        test::Wait::wait(100);
        UPDRAFT_COMPARE(desk.names().size(), 4);
        UPDRAFT_COMPARE(desk.text("all"), QString("Install 2…"));
        REQUIRE(desk.click("all"));
        test::Wait::wait(250);
        UPDRAFT_COMPARE(
            desk.software->consequence(),
            QString("Installs 2: Visual Studio Code, PostgreSQL Client Tools.\nAsks an administrator for 1: Figma."));
        QuickLook::snapBoth(desk.w, "43-software-collection");
        REQUIRE(portal.asked.empty());
        REQUIRE(desk.answer(true));
        UPDRAFT_TRY(portal.asked.size() == 3, 5000);
        UPDRAFT_TRY(desk.software->allText().isEmpty(), 5000);
    }

    // Loading, nothing offered, unreadable, gone. And a picture that is not what the catalogue named, or too large, is
    // a tile.
    void otherStates()
    {
        Portal portal;
        const std::string hash = portal.at("firefox")["icon"].asString();
        const std::string tall = std::string(pictures::Picture(64, 300).toPng());
        portal.icons[hash] = portal.icons[portal.at("figma")["icon"].asString()];
        portal.icons[base::Crypto::sha256Hex(tall)] = tall;

        portal.at("blender").set("icon", base::Crypto::sha256Hex(tall));
        portal.at("vscode").set("name", "<b>Visual</b> <img src='https://example.org/x.png'>");
        portal.problem = "the state database is locked";

        Desk desk(portal.name());

        REQUIRE((!desk.software->offered() && !desk.tray.softwareAction()->isVisible()));
        desk.win.showPlace(ui::AgentDesk::Software);
        test::Wait::wait(100);
        UPDRAFT_COMPARE(desk.shelf->state(), SoftwareShelf::Loading);
        desk.software->start();
        test::Wait::wait(100);
        REQUIRE(desk.shown("softwareFailed"));
        portal.listen();
        UPDRAFT_TRY(desk.software->failure() == "the state database is locked", 5000);
        QuickLook::snapBoth(desk.w, "44-software-failed");
        portal.problem.clear();
        REQUIRE(desk.click("emptyAction"));
        UPDRAFT_TRY(desk.shelf->state() == SoftwareShelf::Shown, 5000);

        const auto image = [&](const char* id)
        {
            return desk.shelf->data(desk.shelf->index(desk.shelf->rowOf(id)), SoftwareShelf::PictureRole)
                .value<QImage>();
        };

        UPDRAFT_TRY(!image("figma").isNull(), 5000);
        test::Wait::wait(200);
        REQUIRE((image("firefox").isNull() && image("blender").isNull()));
        portal.expired = true;
        portal.changed();
        UPDRAFT_TRY(!desk.software->notice().isEmpty(), 5000);
        QuickLook::snapBoth(desk.w, "45-software-expired");
        portal.packages.clear();
        portal.changed();
        UPDRAFT_TRY(desk.shown("softwareEmpty"), 5000);
        QuickLook::snapBoth(desk.w, "46-software-empty");
        portal.enabled = false;
        portal.changed();
        UPDRAFT_TRY(!desk.software->offered(), 5000);
    }

    // The smallest window: everything is in it, with nothing cut off that can't be read elsewhere.
    // Where an administrator manages the updates, a check shows from its start to its end all the same.
    void aCheckShows()
    {
        Portal portal;

        portal.listen();

        Desk desk(portal.name());

        desk.open();
        desk.win.showPlace(ui::AgentDesk::Updates);
        UPDRAFT_TRY(desk.win.desk()->managed() && QuickLook::enabled(desk.w, "check"), 5000);
        UPDRAFT_TRY(!runs(desk), 5000);
        REQUIRE(desk.click("check"));
        UPDRAFT_TRY(std::ranges::find(portal.asked, "checkNow ") != portal.asked.end(), 5000);
        portal.checking(true);
        UPDRAFT_TRY(runs(desk) && !QuickLook::enabled(desk.w, "check"), 5000);
        UPDRAFT_COMPARE(QuickLook::text(desk.w, "check"), QStringLiteral("Checking"));
        REQUIRE(!desk.tray.checkAction()->isEnabled());
        UPDRAFT_COMPARE(desk.tray.checkAction()->text(), QStringLiteral("Checking for updates"));
        test::Wait::wait(300);
        QuickLook::snapBoth(desk.w, "51-checking");
        test::Wait::wait(700);
        REQUIRE(runs(desk)); // for as long as it takes
        portal.checking(false);
        UPDRAFT_TRY(!runs(desk) && QuickLook::enabled(desk.w, "check"), 5000);
        UPDRAFT_COMPARE(desk.tray.checkAction()->text(), QStringLiteral("Check for updates"));
    }

    static bool runs(const Desk& desk)
    {
        const QQuickItem* line = QuickLook::item(desk.w, "working");

        return line && line->property("shown").toBool();
    }

    void smallest()
    {
        Portal portal;

        portal.at("vscode").set("name", "Acme Workstation Companion for Field Engineers");
        portal.listen();

        Desk desk(portal.name());

        desk.open();
        desk.w->resize(desk.w->minimumSize());
        test::Wait::wait(200);

        const auto inside = [&](const char* name)
        {
            const QQuickItem* item = QuickLook::item(desk.w, name);

            if (!item)
            {
                return false;
            }

            const QRectF toScene = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));

            return toScene.left() >= 0 && toScene.right() <= desk.w->width();
        };

        for (const char* n : { "softwareSearch", "softwareFilter", "asIcons", "asList", "software", "place3" })
        {
            REQUIRE_MESSAGE(inside(n), n);
        }

        QuickLook::snapBoth(desk.w, "47-software-smallest-icons");
        desk.shelf->setIcons(false);
        test::Wait::wait(200);
        QuickLook::snapBoth(desk.w, "48-software-smallest-list");
        desk.software->openPackage("vscode");
        test::Wait::wait(200);

        for (const char* n : { "back", "get", "website" })
        {
            REQUIRE_MESSAGE(inside(n), n);
        }

        REQUIRE(!QuickLook::item(desk.w, "packageName")->property("truncated").toBool());
        QuickLook::snapBoth(desk.w, "49-software-smallest-package");
        desk.w->resize(760, 480);
        desk.software->close();
        desk.shelf->setIcons(true);
        test::Wait::wait(200);
        QuickLook::snapBoth(desk.w, "50-software-760");
    }
};

UPDRAFT_CASE(TstSoftware, bothViews)
UPDRAFT_CASE(TstSoftware, byKeyboard)
UPDRAFT_CASE(TstSoftware, lookingForOne)
UPDRAFT_CASE(TstSoftware, installing)
UPDRAFT_CASE(TstSoftware, asking)
UPDRAFT_CASE(TstSoftware, aCollection)
UPDRAFT_CASE(TstSoftware, otherStates)
UPDRAFT_CASE(TstSoftware, aCheckShows)
UPDRAFT_CASE(TstSoftware, smallest)
