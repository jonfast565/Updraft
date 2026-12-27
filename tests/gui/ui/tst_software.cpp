// "Get software" with made-up facts: a portal that answers and nothing else. The same packages as icons and as a list, looking for one,
// installing, removing, asking, pictures that are not what they say, and a window that only the portal's socket answers.
#include "../support/QuickLook.h"
#include "updraft/base/Crypto.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ipc/Client.h"
#include "updraft/ipc/Server.h"
#include "updraft/pictures/IconFiles.h"
#include "updraft/quick_style/Items.h"
#include "updraft/quick_style/ReleaseNotes.h"
#include "updraft/ui/AgentWindow.h"
#include "updraft/ui/TrayController.h"

#include <QAction>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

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
        pictures::Picture p(size, size);

        for (int y = 0; y < size; ++y)
        {
            for (int x = 0; x < size; ++x)
            {
                const bool mark = std::abs(x - y) < size / 10 || std::abs(size - 1 - x - y) < size / 10;
                p.set(x, y, std::uint8_t(mark ? 255 : red), std::uint8_t(mark ? 255 : green),
                      std::uint8_t(mark ? 255 : blue), 255);
            }
        }

        return pictures::IconFiles::of(p).png;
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
            Json p = Json()
                         .set("id", id)
                         .set("name", name)
                         .set("publisher", publisher)
                         .set("category", category)
                         .set("version", version)
                         .set("summary", summary);
            p.set("state", "available")
                .set("installed", "")
                .set("install", "")
                .set("remove", "not-installed")
                .set("request", "not-needed")
                .set("system", false)
                .set("tags", id == "vscode" || id == "figma" ? Json(Json::Array{ "team" }) : Json(Json::Array{}));

            if (!png.empty())
            {
                const std::string hash = base::Crypto::sha256Hex(png);
                p.set("icon", hash);
                icons[hash] = png;
            }

            packages.push_back(p);
        }

        void changed() { m_server.broadcast("portalChanged", Json(Json::Object{})); }

        ipc::Server& server() { return m_server; }

        std::vector<Json> packages;
        std::map<std::string, std::string> icons;
        std::vector<std::string> asked; // what was asked of it, but for looking
        bool enabled = true, expired = false;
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
                Json d = at(id);
                return ipc::Reply::ok(
                    d.set("description",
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

            Json o = Json()
                         .set("enabled", enabled)
                         .set("serial", 3)
                         .set("total", double(packages.size()))
                         .set("packages", part);

            if (i < packages.size())
            {
                o.set("next", double(i));
            }

            if (expired)
            {
                o.set("expired", true);
            }

            const auto group = [](const char* id, const char* name, const char* parent)
            {
                return Json().set("id", id).set("name", name).set("parent", parent);
            };

            o.set("categories",
                  Json(Json::Array
                  {
                      group("browsers", "Browsers", ""), group("communication", "Communication", ""),
                      group("development", "Development", ""), group("databases", "Databases", "development"),
                      group("design", "Design & media", ""), group("security", "Security", ""),
                      group("drivers", "Drivers & system", ""), group("games", "Games", "")
                  }));
            o.set("collections", Json(Json::Array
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
            return ipc::Reply::ok(o);
        }

        std::string m_name;
        io::QtReactor m_reactor;
        ipc::Server m_server;
    };

    // The window with its tray. The agent's main socket is not there: this is what an ordinary user of a managed computer has.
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
            QObject::connect(win.desk(), &ui::AgentDesk::changed, &tray,
                             [this]
                             {
                                 tray.setPortal(win.desk()->managed(), software->offered());
                             });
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
        Desk d(portal.name());
        d.open();
        // only the portal answers: the window opens here, and says who has the updates
        UPDRAFT_COMPARE(d.win.desk()->place(), int(ui::AgentDesk::Software));
        UPDRAFT_COMPARE(d.win.desk()->state(), QString("Managed updates"));
        REQUIRE((d.tray.softwareAction()->isVisible() && d.tray.checkAction()->isEnabled() &&
                 !d.tray.pauseAction()->isEnabled()));

        const QStringList all
        {
            "Blender", "Figma", "Firefox", "KeePassXC", "Label Printer Driver", "PostgreSQL Client Tools", "Slack",
            "Visual Studio Code"
        };

        UPDRAFT_COMPARE(d.names(), all);

        for (const Json& p : portal.packages)
        {
            REQUIRE_MESSAGE(d.shown("package:" + QString::fromStdString(p["id"].asString())), p["id"].asString());
        }

        UPDRAFT_TRY(!d.shelf->data(d.shelf->index(0), SoftwareShelf::PictureRole).value<QImage>().isNull(), 5000);
        // how each stands: a mark, nothing, or words
        const auto marked = [&](int row, bool quiet, int badge)
        {
            const QModelIndex at = d.shelf->index(row);
            return d.shelf->data(at, SoftwareShelf::QuietRole).toBool() == quiet &&
                   d.shelf->data(at, SoftwareShelf::BadgeRole).toInt() == badge;
        };

        using Mark = quick_style::IconItem;
        REQUIRE((marked(0, true, Mark::None) && marked(1, true, Mark::Lock) &&
                 marked(2, true, Mark::Tick)));                                  // Blender, Figma, Firefox
        REQUIRE((marked(4, false, Mark::None) && marked(6, false, Mark::None))); // not available yet, an update
        UPDRAFT_COMPARE(QuickLook::unnamed(d.w), QString());
        QuickLook::snapBoth(d.w, "30-software-icons");
        REQUIRE(d.click("asList"));
        UPDRAFT_COMPARE(d.names(), all);

        for (const Json& p : portal.packages)
        {
            REQUIRE_MESSAGE(d.shown("package:" + QString::fromStdString(p["id"].asString())), p["id"].asString());
        }

        UPDRAFT_COMPARE(QuickLook::unnamed(d.w), QString());
        QuickLook::snapBoth(d.w, "31-software-list");
        REQUIRE(d.view()->value("software/view").toString() == "list"); // remembered on this computer
        REQUIRE(d.click("sort4"));
        UPDRAFT_COMPARE(d.names().first(), QString("Slack")); // the update first
        REQUIRE(d.click("sort0"));
        REQUIRE(d.click("sort0"));
        UPDRAFT_COMPARE(d.names().first(), QString("Visual Studio Code"));
        QuickLook::snapBoth(d.w, "32-software-list-sorted");
        d.w->resize(1180, 640);
        d.software->openPackage("firefox");
        test::Wait::wait(200);
        UPDRAFT_COMPARE(QuickLook::unnamed(d.w), QString());
        QuickLook::snapBoth(d.w, "33-software-wide-list");
        REQUIRE(d.click("asIcons"));
        QuickLook::snapBoth(d.w, "34-software-wide-icons");
    }

    void byKeyboard()
    {
        Portal portal;
        portal.listen();
        Desk d(portal.name());
        d.open();
        QQuickItem* grid = QuickLook::item(d.w, "software");
        REQUIRE(grid);
        grid->forceActiveFocus(Qt::TabFocusReason);
        const auto press = [&](int key)
        {
            QTest::keyClick(d.w, Qt::Key(key));
            QuickLook::settle();
            return d.shelf->current();
        };

        const int across = grid->property("across").toInt();
        REQUIRE(across > 2);
        UPDRAFT_COMPARE(press(Qt::Key_Right), QString("blender"));
        UPDRAFT_COMPARE(press(Qt::Key_Right), QString("figma"));
        UPDRAFT_COMPARE(press(Qt::Key_Left), QString("blender"));
        UPDRAFT_COMPARE(d.shelf->rowOf(press(Qt::Key_Down)), across);
        UPDRAFT_COMPARE(press(Qt::Key_Up), QString("blender"));
        UPDRAFT_COMPARE(press(Qt::Key_Up), QString("blender")); // there is nothing above
        UPDRAFT_COMPARE(press(Qt::Key_End), QString("vscode"));
        UPDRAFT_COMPARE(press(Qt::Key_Home), QString("blender"));
        UPDRAFT_COMPARE(press(Qt::Key_F), QString("figma"));
        UPDRAFT_COMPARE(press(Qt::Key_I), QString("figma"));
        UPDRAFT_COMPARE(press(Qt::Key_R), QString("firefox")); // "fir"
        QuickLook::snapBoth(d.w, "35-software-keyboard");
        REQUIRE(!d.software->isOpen());
        press(Qt::Key_Return);
        REQUIRE((d.software->isOpen() && d.text("packageName") == "Firefox"));
        press(Qt::Key_Escape);
        REQUIRE(!d.software->isOpen());
        test::Wait::wait(1000);
        press(Qt::Key_S);
        UPDRAFT_COMPARE(d.shelf->current(), QString("slack")); // the keyboard is back where it was
        QTest::keySequence(d.w, QKeySequence::Find);

        for (const char c : std::string("editor"))
        {
            QTest::keyClick(d.w, c);
        }

        UPDRAFT_COMPARE(d.names(), QStringList{ "Visual Studio Code" });
    }

    void lookingForOne()
    {
        Portal portal;
        portal.each = 3; // it comes in parts
        portal.listen();
        Desk d(portal.name());
        d.open();
        UPDRAFT_COMPARE(d.shelf->total(), 8);
        UPDRAFT_COMPARE(d.shelf->filters(), (QStringList
        {
            "All software", "Browsers", "Communication", "Development", "Development: Databases", "Design & media",
            "Security", "Drivers & system", "Collection: New developer"
        }));
        REQUIRE(!d.shown("softwareMoreFilters"));
        REQUIRE(d.click("softwareFilters"));
        QuickLook::snapBoth(d.w, "36-software-filters");
        d.shelf->setWanted(int(SoftwareOffer::Wanted::Installed));
        UPDRAFT_COMPARE(d.names(), (QStringList{ "Firefox", "Slack" }));
        UPDRAFT_COMPARE(d.text("softwareFilters"), QString("Filters (1)"));
        // they go together, and with the words
        d.shelf->setPublisher(int(d.shelf->publishers().indexOf(d.shelf->item("slack")->publisher)));
        UPDRAFT_COMPARE(d.names(), QStringList{ "Slack" });
        d.shelf->setFilter(1);
        REQUIRE(d.shown("softwareNoMatch"));
        d.shelf->setFilter(0);
        d.shelf->setSearch("firefox");
        UPDRAFT_COMPARE(d.shelf->rowCount(), 0);
        REQUIRE(d.click("softwareClear"));
        UPDRAFT_COMPARE(d.shelf->rowCount(), 8);
        REQUIRE((!d.shown("softwareMoreFilters") && d.shelf->search().isEmpty()));
        REQUIRE(d.shelf->tags().size() > 1);
        d.shelf->setTag(1);
        REQUIRE((d.shelf->rowCount() > 0 && d.shelf->rowCount() < 8));

        for (int i = 0; i < d.shelf->rowCount(); ++i)
        {
            REQUIRE(d.shelf->item(d.shelf->keyAt(i))->tags.contains(d.shelf->tags().at(1)));
        }

        d.shelf->setWanted(99); // there is no such one
        UPDRAFT_COMPARE(d.shelf->wanted(), 0);
        d.shelf->clearFilters();
        d.shelf->setFilter(3); // with what is under it
        UPDRAFT_COMPARE(d.names(), (QStringList{ "PostgreSQL Client Tools", "Visual Studio Code" }));
        d.shelf->setSearch("microsoft code");
        UPDRAFT_COMPARE(d.names(), QStringList{ "Visual Studio Code" });
        d.shelf->setSearch("nothing like it");
        QuickLook::settle();
        REQUIRE(d.shown("softwareNoMatch"));
        QuickLook::snapBoth(d.w, "36-software-nothing-found");
        REQUIRE(d.click("emptyAction"));
        UPDRAFT_COMPARE(d.shelf->rowCount(), 8);
        // a change keeps what is looked for
        d.shelf->setWanted(int(SoftwareOffer::Wanted::Installed));
        portal.at("figma").set("state", "installed").set("installed", "1");
        portal.changed();
        UPDRAFT_TRY(d.names() == (QStringList{ "Figma", "Firefox", "Slack" }), 5000);
    }

    void installing()
    {
        Portal portal;
        portal.listen();
        Desk d(portal.name());
        d.open();
        REQUIRE(d.click("package:vscode"));
        UPDRAFT_COMPARE(d.text("packageName"), QString("Visual Studio Code"));
        UPDRAFT_TRY(!d.software->homepage().isEmpty(), 5000);
        QuickLook::snapBoth(d.w, "37-software-package");
        UPDRAFT_COMPARE(d.text("get"), QString("Install"));
        REQUIRE(d.click("get"));
        d.software->act(); // a second click on a button that waits
        UPDRAFT_TRY(d.software->working(), 5000);
        UPDRAFT_COMPARE(portal.asked, std::vector<std::string>{ "portalInstall vscode" });
        portal.server().broadcast(
            "portalProgress",
            Json().set("id", "vscode").set("phase", "download").set("progress", 0.42).set("remaining", 70));
        UPDRAFT_TRY(d.software->progress() > 0.4, 5000);
        UPDRAFT_COMPARE(d.text("packageLine"), QString("Downloading, about 1:10 left"));
        QuickLook::snapBoth(d.w, "38-software-installing");
        REQUIRE(d.click("back"));
        QuickLook::snapBoth(d.w, "39-software-installing-icons");
        portal.at("vscode").set("state", "available").set("install", "").set("failed", "install");
        portal.changed();
        UPDRAFT_TRY(!d.software->working(), 5000);
        REQUIRE(d.click("package:vscode"));
        UPDRAFT_COMPARE(d.text("packageWhy"), QString("The last install did not work."));
        REQUIRE(d.click("back"));
        REQUIRE(d.click("package:printer")); // off, and why
        REQUIRE(
            (!QuickLook::enabled(d.w, "get") && d.text("packageWhy") == "There is no version for this computer yet."));
        QuickLook::snapBoth(d.w, "40-software-not-yet");
        REQUIRE(d.click("back"));
        REQUIRE(d.click("package:firefox"));
        REQUIRE((!d.shown("get") && d.shown("removePackage")));
        QString opened;
        const auto was = std::exchange(quick_style::ReleaseNotes::opener(),
                                       [&opened](const QUrl& u)
                                       {
                                           opened = u.toString();
                                       });
        REQUIRE(d.click("website"));
        quick_style::ReleaseNotes::opener() = was;
        UPDRAFT_COMPARE(opened, QString("https://www.example.org/firefox"));
        REQUIRE(d.click("removePackage"));
        QuickLook::snapBoth(d.w, "41-software-remove");
        REQUIRE(d.answer(false));
        UPDRAFT_COMPARE(portal.asked.size(), std::size_t(1));
        REQUIRE((d.click("removePackage") && d.answer(true)));
        UPDRAFT_TRY(portal.asked.back() == "portalRemove firefox", 5000);
    }

    void asking()
    {
        Portal portal;
        portal.listen();
        Desk d(portal.name());
        d.open();
        REQUIRE(d.click("package:figma"));
        UPDRAFT_COMPARE(d.text("get"), QString("Ask for it…"));
        REQUIRE(d.click("get"));
        test::Wait::wait(250);
        UPDRAFT_COMPARE(QuickLook::unnamed(d.w), QString());
        QuickLook::item(d.w, "requestNote")->setProperty("text", QString(301, 'x'));
        QuickLook::settle();
        REQUIRE(!QuickLook::enabled(d.w, "yes"));
        QuickLook::item(d.w, "requestNote")->setProperty("text", "for the drawings");
        QuickLook::settle();
        QuickLook::snapBoth(d.w, "42-software-ask");
        REQUIRE(d.answer(true));
        UPDRAFT_TRY(portal.asked == std::vector<std::string>{ "portalRequest figma for the drawings" }, 5000);
        UPDRAFT_TRY(d.text("packageWhy") == "Requested. An administrator decides.", 5000);
        REQUIRE(!QuickLook::enabled(d.w, "get"));
        portal.at("figma").set("request", "").set("declined", true);
        portal.changed();
        UPDRAFT_TRY(d.text("packageWhy") == "An administrator denied it. You can ask again.", 5000);
        REQUIRE(QuickLook::enabled(d.w, "get"));
    }

    void aCollection()
    {
        Portal portal;
        portal.listen();
        Desk d(portal.name());
        d.open();
        REQUIRE(!d.shown("all"));
        d.shelf->setFilterKey("collection:new");
        test::Wait::wait(100);
        UPDRAFT_COMPARE(d.names().size(), 4);
        UPDRAFT_COMPARE(d.text("all"), QString("Install 2…"));
        REQUIRE(d.click("all"));
        test::Wait::wait(250);
        UPDRAFT_COMPARE(
            d.software->consequence(),
            QString("Installs 2: Visual Studio Code, PostgreSQL Client Tools.\nAsks an administrator for 1: Figma."));
        QuickLook::snapBoth(d.w, "43-software-collection");
        REQUIRE(portal.asked.empty());
        REQUIRE(d.answer(true));
        UPDRAFT_TRY(portal.asked.size() == 3, 5000);
        UPDRAFT_TRY(d.software->allText().isEmpty(), 5000);
    }

    // Loading, nothing offered, unreadable, gone. And a picture that is not what the catalogue named, or too large, is a tile.
    void otherStates()
    {
        Portal portal;
        const std::string hash = portal.at("firefox")["icon"].asString(),
                          tall = std::string(pictures::Picture(64, 300).toPng());
        portal.icons[hash] = portal.icons[portal.at("figma")["icon"].asString()];
        portal.icons[base::Crypto::sha256Hex(tall)] = tall;
        portal.at("blender").set("icon", base::Crypto::sha256Hex(tall));
        portal.at("vscode").set("name", "<b>Visual</b> <img src='https://example.org/x.png'>");
        portal.problem = "the state database is locked";
        Desk d(portal.name());
        REQUIRE((!d.software->offered() && !d.tray.softwareAction()->isVisible()));
        d.win.showPlace(ui::AgentDesk::Software);
        test::Wait::wait(100);
        UPDRAFT_COMPARE(d.shelf->state(), SoftwareShelf::Loading);
        d.software->start();
        test::Wait::wait(100);
        REQUIRE(d.shown("softwareFailed"));
        portal.listen();
        UPDRAFT_TRY(d.software->failure() == "the state database is locked", 5000);
        QuickLook::snapBoth(d.w, "44-software-failed");
        portal.problem.clear();
        REQUIRE(d.click("emptyAction"));
        UPDRAFT_TRY(d.shelf->state() == SoftwareShelf::Shown, 5000);
        const auto image = [&](const char* id)
        {
            return d.shelf->data(d.shelf->index(d.shelf->rowOf(id)), SoftwareShelf::PictureRole).value<QImage>();
        };

        UPDRAFT_TRY(!image("figma").isNull(), 5000);
        test::Wait::wait(200);
        REQUIRE((image("firefox").isNull() && image("blender").isNull()));
        portal.expired = true;
        portal.changed();
        UPDRAFT_TRY(!d.software->notice().isEmpty(), 5000);
        QuickLook::snapBoth(d.w, "45-software-expired");
        portal.packages.clear();
        portal.changed();
        UPDRAFT_TRY(d.shown("softwareEmpty"), 5000);
        QuickLook::snapBoth(d.w, "46-software-empty");
        portal.enabled = false;
        portal.changed();
        UPDRAFT_TRY(!d.software->offered(), 5000);
    }

    // The smallest window: everything is in it, with nothing cut off that can't be read elsewhere.
    void smallest()
    {
        Portal portal;
        portal.at("vscode").set("name", "Acme Workstation Companion for Field Engineers");
        portal.listen();
        Desk d(portal.name());
        d.open();
        d.w->resize(d.w->minimumSize());
        test::Wait::wait(200);
        const auto inside = [&](const char* name)
        {
            const QQuickItem* i = QuickLook::item(d.w, name);

            if (!i)
            {
                return false;
            }

            const QRectF r = i->mapRectToScene(QRectF(0, 0, i->width(), i->height()));
            return r.left() >= 0 && r.right() <= d.w->width();
        };

        for (const char* n : { "softwareSearch", "softwareFilter", "asIcons", "asList", "software", "place3" })
        {
            REQUIRE_MESSAGE(inside(n), n);
        }

        QuickLook::snapBoth(d.w, "47-software-smallest-icons");
        d.shelf->setIcons(false);
        test::Wait::wait(200);
        QuickLook::snapBoth(d.w, "48-software-smallest-list");
        d.software->openPackage("vscode");
        test::Wait::wait(200);

        for (const char* n : { "back", "get", "website" })
        {
            REQUIRE_MESSAGE(inside(n), n);
        }

        REQUIRE(!QuickLook::item(d.w, "packageName")->property("truncated").toBool());
        QuickLook::snapBoth(d.w, "49-software-smallest-package");
        d.w->resize(760, 480);
        d.software->close();
        d.shelf->setIcons(true);
        test::Wait::wait(200);
        QuickLook::snapBoth(d.w, "50-software-760");
    }
};

UPDRAFT_CASE(TstSoftware, bothViews)
UPDRAFT_CASE(TstSoftware, byKeyboard)
UPDRAFT_CASE(TstSoftware, lookingForOne)
UPDRAFT_CASE(TstSoftware, installing)
UPDRAFT_CASE(TstSoftware, asking)
UPDRAFT_CASE(TstSoftware, aCollection)
UPDRAFT_CASE(TstSoftware, otherStates)
UPDRAFT_CASE(TstSoftware, smallest)
