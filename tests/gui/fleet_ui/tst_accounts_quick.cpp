// The Accounts page and "My account" of the Qt Quick console, against a real in-process fleet server: who may use it, who may sign, and
// one's own account. The root's key is only ever in this process and its scratch folder; every name and password is made up.
// UPDRAFT_SCREENSHOTS=<dir> saves the windows in light and dark mode.
#include "../../accounts/FakeProvider.h"
#include "../support/FleetPeople.h"
#include "Fetch.h"
#include "ThisComputer.h"
#include "updraft/model/StepBack.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/fleet_ui/AccountsDesk.h"
#include "updraft/fleet_ui/CertificateKeeper.h"
#include "updraft/fleet_ui/FleetEvents.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/model/Policy.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyPublisher.h"

#include <QAccessible>
#include <QClipboard>
#include <QGuiApplication>

using namespace updraft;
using namespace updraft::fleet_ui;
using accounts::Role;
using base::Crypto;
using base::Fs;
using base::Json;
using certs::Renewal;
using keys::KeyRing;
using test::AccountsServer;
using test::FleetPeople;
using test::QuickLook;
using test::TestFleet;

namespace
{

struct Lasting final : secret_store::MemoryStore
{
    bool persistent() const override { return true; }

    std::string describe() const override { return "the test store"; }
};

struct World : FleetPeople
{
    QStringList said; // every notice

    explicit World(const std::function<void(AccountsServer&)>& setUp = {})
        : FleetPeople(setUp)
    {
        QObject::connect(&core, &ConsoleCore::notice, &core,
                         [this](const QString& text)
                         {
                             said << text;
                         });
    }

    AccountsDesk* accounts() const { return desk()->accounts(); }

    MyAccountDesk* me() const { return desk()->me(); }

    void open()
    {
        desk()->setPlace(ConsoleDesk::Accounts);
        UPDRAFT_TRY_COMPARE(accounts()->state(), int(AccountsDesk::Shown), 10000);
        UPDRAFT_TRY(accounts()->policy()->count() == 6, 5000);
    }

    static QString key(RowsModel* list, const QString& text)
    {
        for (const QVariantMap& row : list->rows())
        {
            if (row.value("text").toString() == text)
            {
                return row.value("key").toString();
            }
        }

        return {};
    }

    static QString line(RowsModel* list, const QString& text)
    {
        for (const QVariantMap& row : list->rows())
        {
            if (row.value("text").toString() == text)
            {
                return row.value("line").toString();
            }
        }

        return {};
    }

    static QString fact(RowsModel* facts, const QString& name)
    {
        for (const QVariantMap& row : facts->rows())
        {
            if (row.value("name").toString() == name)
            {
                return row.value("value").toString();
            }
        }

        return {};
    }

    void choose(const QString& user) const
    {
        click("row-" + key(accounts()->list(), user));
        UPDRAFT_COMPARE(accounts()->name(), user);
        UPDRAFT_TRY(accounts()->sessions()->state() != SessionsList::Loading, 5000);
    }

    QString sure() const { return desk()->sure()->words(); }

    void say(const QString& answer) const // to the question before something is given up
    {
        UPDRAFT_TRY(QuickLook::item(w(), "sureSheet") || QuickLook::item(w(), answer), 5000);
        click(answer);
        UPDRAFT_TRY(!QuickLook::item(w(), answer), 5000);
    }

    bool told(const QString& part) const
    {
        return std::any_of(said.begin(), said.end(),
                           [&](const QString& t)
                           {
                               return t.contains(part);
                           });
    }

    QString focused() const { return w()->activeFocusItem() ? w()->activeFocusItem()->objectName() : QString(); }

    void tabTo(const QString& name) const
    {
        for (int i = 0; i < 80 && focused() != name; ++i)
        {
            QTest::keyClick(w(), Qt::Key_Tab);
            QuickLook::settle();
        }

        REQUIRE_MESSAGE(focused() == name, qPrintable(name + " is not reached with Tab, but " + focused()));
    }

    void press(Qt::Key k) const
    {
        QTest::keyClick(w(), k);
        QuickLook::settle();
    }
};

// Alex, who may sign, and a fleet server that waits for its first certificate.
struct TrustFolder
{
    QTemporaryDir files;
    static constexpr std::chrono::hours kAge{ 70 * 24 }; // of the certificate Alex has
    TestFleet fleet{ base::Time::now() - kAge };
    Crypto::KeyPair alex = Crypto::generateKeyPair(), alexNext = Crypto::generateKeyPair();
    const std::vector<std::string> rights{ Right::kPolicy, Right::kRelease, "command:run-script", "command:terminal" };

    explicit TrustFolder(int alexHasDays)
    {
        fleet.lasts = kAge + std::chrono::hours(24) * alexHasDays;
        fleet.enter("alex", Account::Kind::Person, rights, "Alex from IT", alex);
        fleet.lasts = std::chrono::hours(24) * 90;
        fleet.start += kAge;
        fleet.person("olga", { "command:run-script" });
        REQUIRE(Fs::makeDirs(updates()));

        for (const auto& [name, text] :
             { std::pair<std::string, std::string>{ "trust.json", fleet.json() }, { "trust.json.sig", fleet.sig() } })
        {
            REQUIRE(Fs::writeFileAtomic(updates() + "/" + name, text));
        }

        REQUIRE(Fs::writeFileAtomic(at("root.pem"), fleet.root.front().pem()));
        REQUIRE(Fs::writeFileAtomic(at("root.key"), Crypto::toBase64(fleet.rootPair.secretKey)));
        REQUIRE(Fs::writeFileAtomic(at("other.key"), Crypto::toBase64(Crypto::generateKeyPair().secretKey)));
        test::ThisComputer::know(fleet);
    }

    ~TrustFolder() { test::ThisComputer::forget(); }

    std::string at(const char* name) const { return files.filePath(name).toStdString(); }

    std::string updates() const { return at("updates"); }
};

struct Approvals : TrustFolder, World
{
    explicit Approvals(int alexHasDays = 60, bool automates = false)
        : TrustFolder(alexHasDays),
          World(
              [this, automates](AccountsServer& server)
              {
                  server.options().updates.folder = updates();
                  server.options().rootFile = at("root.pem");
                  server.options().approver = { "server-berlin", at("signer") };

                  if (automates)
                  {
                      server.options().automation = { "bot-berlin", at("automation") };
                  }
              })
    {}

    ApproversDesk* approvers() const { return accounts()->approvers(); }

    void ask(const std::string& request)
    {
        const auto a = s.call("POST", "/admin/requests", s.token("oscar"), Json().set("request", request));
        REQUIRE_MESSAGE(a.status == 200, a.text);
    }

    void openApprovals()
    {
        enterTwice("alice");
        open();
        click("choice1");
        UPDRAFT_TRY_COMPARE(approvers()->state(), int(ApproversDesk::Shown), 10000);
        UPDRAFT_TRY(!key(approvers()->list(), "Alex from IT").isEmpty(), 5000);
    }

    void pick(const QString& text) const
    {
        UPDRAFT_TRY(!key(approvers()->list(), text).isEmpty(), 10000);
        click("row-" + key(approvers()->list(), text));
    }

    QString waitsAs(const QString& account) const
    {
        for (const QVariantMap& r : approvers()->list()->rows())
        {
            if (r.value("text").toString() == account && r.value("group").toString() == "Waiting")
            {
                return r.value("line").toString();
            }
        }

        return {};
    }

    // The root's key, chosen from a file as a person would.
    void approve(const char* file = "root.key")
    {
        UPDRAFT_TRY(QuickLook::item(w(), "rootSummary"), 5000);
        approvers()->root()->setPick(
            [path = QString::fromStdString(at(file))]
            {
                return path;
            });
        REQUIRE(!QuickLook::enabled(w(), "yes"));
        approvers()->root()->choose();
        click("yes");
    }

    void approvedNow(const char* file = "root.key")
    {
        approve(file);
        UPDRAFT_TRY(!QuickLook::item(w(), "rootSummary"), 5000);
    }

    // Everything the window shows or a screen reader says, without spaces.
    static QString allText(const QQuickItem* item)
    {
        QString out;

        if (!item || !item->isVisible())
        {
            return out;
        }

        for (const char* name : { "text", "placeholderText" })
        {
            out += item->property(name).toString() + u'|';
        }

        if (const QAccessibleInterface* a = QAccessible::queryAccessibleInterface(const_cast<QQuickItem*>(item)))
        {
            out += a->text(QAccessible::Name) + u'|';
        }

        for (const QQuickItem* child : item->childItems())
        {
            out += allText(child);
        }

        return out.remove(u' ').remove(u'\n');
    }

    QString allText() const { return allText(w()->contentItem()); }

    // What whoever made the key reads out, typed as a person would.
    std::string printOf(const std::string& account) const
    {
        for (const Renewal& r : approvers()->work()->round()->requests)
        {
            if (r.account() == account)
            {
                return r.fingerprint();
            }
        }

        return {};
    }

    void readOut(const std::string& text)
    {
        UPDRAFT_TRY(QuickLook::item(w(), "readOut"), 5000);
        type("readOut", QString::fromStdString(text));
    }

    TrustFile known() const { return *keys::KnownFleet::shared().trust().file(); }

    void admitServer()
    {
        UPDRAFT_TRY_COMPARE(waitsAs("server-berlin"), QString("New account"), 10000);
        pick("server-berlin");
        click("grant");
        UPDRAFT_TRY(QuickLook::item(w(), "grantFor"), 5000);
        approvers()->rights()->setKind(1);
        click("yes");
        readOut(printOf("server-berlin").substr(0, 8));
        approvedNow();
        UPDRAFT_TRY(known().find("server-berlin"), 10000);
    }
};

// Follows a company sign-in as a browser would.
struct Company
{
    test::FakeProvider idp;

    explicit Company(AccountsServer& s)
        : idp(
              [&s]
              {
                  return s.clock.load();
              })
    {}

    accounts::SsoConfig config()
    {
        accounts::SsoConfig c;
        c.name = "Example Corp";
        c.issuer = idp.issuer();
        c.clientId = "updraft";
        c.allowLoopbackHttp = true;

        c.groupRoles =
        {
            {
                "staff",
                Role::Viewer
            }
        };

        return c;
    }
};

} // namespace

class TstAccountsQuick
{
public:
    // ---- without a window

    void aFormChecksAsTheServerDoes()
    {
        QtFleetClient client;
        AccountForm f(&client);
        f.begin({ "vera" });
        REQUIRE((f.fresh() && !f.made() && !f.whyNot().isEmpty()));

        for (int i = 0; i < 20; ++i)
        {
            UPDRAFT_COMPARE(accounts::AccountRules::checkPassword(AccountForm::freshPassword().toStdString(), "vera"),
                            std::string());
        }

        REQUIRE(AccountForm::freshPassword() != AccountForm::freshPassword());
        UPDRAFT_COMPARE(f.userProblem(), QString()); // nothing is wrong with a field nobody touched
        f.setUser("Vera V");
        REQUIRE(f.userProblem().contains("a-z"));
        f.setUser("VERA");
        UPDRAFT_COMPARE(f.userProblem(), QString("That name is taken."));
        f.setUser("otto");
        UPDRAFT_COMPARE(f.whyNot(), QString());
        f.setName(QString("Otto") + QChar(0x202e));
        REQUIRE(f.nameProblem().contains("do not show"));
        f.setName("Otto");

        for (const char* bad : { "short", "password1234", "aaaaaaaaaaaaaa", "ottoottootto" })
        {
            f.setPassword(bad);
            REQUIRE_MESSAGE(f.passwordProblem().isEmpty() == accounts::AccountRules::checkPassword(bad, "otto").empty(),
                            bad);
        }

        f.setPassword("short");
        REQUIRE(!f.whyNot().isEmpty());
        f.close();
        UPDRAFT_COMPARE(f.password(), QString());
    }

    void rightsFollowTheKind()
    {
        TestFleet fleet;
        fleet.person("olga", { "command:run-script" }, "Olga");
        std::string why;
        const auto request = Renewal::parse(Renewal::make("server", Crypto::generateKeyPair().secretKey, {}), &why);
        REQUIRE_MESSAGE(request, why);
        RightsForm f;
        std::vector<ApproverChange> wanted;
        QObject::connect(&f, &RightsForm::wanted, &f,
                         [&](const ApproverChange& c)
                         {
                             wanted.push_back(c);
                         });
        f.begin(*request, fleet.file);
        REQUIRE(f.whyNot().contains("Tick")); // a person starts with nothing
        f.setKind(1);
        UPDRAFT_COMPARE(f.whyNot(), QString()); // a service with what a fleet server holds
        f.toggle("release");
        REQUIRE(!f.rightsProblem().isEmpty()); // which does not go with it
        f.submit();
        REQUIRE(wanted.empty());
        f.toggle("release");
        f.setLabel("OLGA");
        REQUIRE(f.labelProblem().contains("looks the same"));
        f.setLabel("Berlin");
        f.submit();
        REQUIRE((wanted.size() == 1 && !wanted[0].lossy));
        UPDRAFT_COMPARE(wanted[0].summary, QString("server may approve: policy, settings, software."));
        UPDRAFT_COMPARE(wanted[0].readOut, request->fingerprint()); // where the root's key is asked for
        f.begin(*request, fleet.file);
        f.setPlace(1);
        REQUIRE(f.takes().contains("rights of Olga: run-script"));
        f.submit();
        REQUIRE((!wanted.back().readOut.empty() && wanted.back().lossy &&
                 wanted.back().warning.contains("counts no longer")));
        f.begin(fleet.account("olga"));
        REQUIRE(f.whyNot().contains("different"));
        f.toggle("command:run-script");
        f.submit(); // nothing at all is allowed for one that is there
        UPDRAFT_COMPARE(wanted.back().summary, QString("Olga may approve: nothing."));
    }

    // Commands without a person: for machines that are ticked, and what that means is said before the root signs.
    void automationNeedsItsMachines()
    {
        TestFleet fleet;
        fleet.automation("bot", { "command:check-now" }, { "m1" });
        std::string why;
        const auto request = Renewal::parse(Renewal::make("robot", Crypto::generateKeyPair().secretKey, {}), &why);
        REQUIRE_MESSAGE(request, why);
        RightsForm f;
        std::vector<ApproverChange> wanted;
        QObject::connect(&f, &RightsForm::wanted, &f,
                         [&](const ApproverChange& c)
                         {
                             wanted.push_back(c);
                         });
        const auto one = [](const char* id, const char* label)
        {
            return QJsonObject{ { "id", id }, { "label", label } };
        };

        f.offer({ one("m1", "Lab"), one("m2", "Hall") },
                [](const QString& id)
                {
                    return id == "m2" ? QString("Nobody vouched for Hall.") : QString();
                });
        f.begin(*request, fleet.file);
        f.setKind(2);
        REQUIRE((f.automation() && f.whyNot().contains("Tick")));
        UPDRAFT_COMPARE(f.rights()->count(), 7);
        f.toggle("command:check-now");
        REQUIRE(f.whyNot().contains("machines"));
        f.machines()->toggle("m2");
        UPDRAFT_COMPARE(f.whyNot(), QString());
        REQUIRE(f.doubt().contains("Nobody vouched"));
        f.submit();
        REQUIRE(wanted.size() == 1);
        REQUIRE_MESSAGE((wanted[0].summary.contains("without a person") && wanted[0].warning.contains("fleet server") &&
                         wanted[0].warning.contains("Nobody vouched")),
                        qPrintable(wanted[0].summary + wanted[0].warning));

        f.begin(fleet.account("bot")); // its machines can be changed, too
        UPDRAFT_COMPARE(f.machines()->ticked(), 1);
        REQUIRE(f.whyNot().contains("different"));
        f.machines()->toggle("m2");
        UPDRAFT_COMPARE(f.whyNot(), QString());
        f.machines()->clear();
        REQUIRE(!f.whyNot().isEmpty());
        f.begin(*request, fleet.file);
        REQUIRE((f.kind() == 0 && f.machines()->ticked() == 0)); // nothing is left from before

        Account two = fleet.account("bot");
        two.machines = { "m1", "gone" };
        f.begin(two);
        UPDRAFT_COMPARE(f.machines()->ticked(), 2); // also one that the server doesn't list
        f.machines()->toggle("gone");
        REQUIRE((f.machines()->ticked() == 1 && f.whyNot().isEmpty()));
        f.begin(fleet.account("bot"));
        UPDRAFT_COMPARE(f.machines()->machines()->count(), 2);
    }

    // What is said before the root signs: where it would reach more than the machine itself, and that there are too many.
    void automationSaysHowFarItReaches()
    {
        TestFleet fleet;
        std::vector<std::string> ids;
        QJsonArray known;

        for (int i = 0; i < 60; ++i)
        {
            ids.push_back("00112233445566" + QString::number(i + 100).rightJustified(4, '0').toStdString());

            QJsonObject m
            {
                {
                    "id",
                    QString::fromStdString(ids.back())
                },
                {
                    "label",
                    QString("PC %1").arg(i)
                }
            };

            if (i == 1)
            {
                m.insert("facts", QJsonObject{ { "vm.build", "started" } });
            }

            if (i == 2)
            {
                m.insert("computer", QJsonObject{ { "addresses", QJsonArray{ "10.0.0.7" } } });
            }

            if (i == 3)
            {
                m.insert("hostname", "Fleet");
            }

            known.append(m);
        }

        fleet.automation("one", { "command:check-now" }, { ids.begin() + 10, ids.begin() + 50 });
        fleet.automation("two", { "command:check-now" }, { ids[0] });
        RightsForm f;
        const auto nothing = [](const QString&)
        {
            return QString();
        };

        f.offer(known, nothing, "10.0.0.7");
        f.begin(fleet.account("two"), fleet.file);
        UPDRAFT_COMPARE(f.doubt(), QString());

        for (int i : { 1, 2 })
        {
            f.machines()->toggle(QString::fromStdString(ids[std::size_t(i)]));
        }

        REQUIRE_MESSAGE(
            (f.doubt().contains("Virtual machines run on PC 1") && f.doubt().contains("The fleet server runs on PC 2")),
            qPrintable(f.doubt()));
        f.offer(known, nothing, "fleet.example.com");
        f.begin(fleet.account("two"), fleet.file);
        f.machines()->toggle(QString::fromStdString(ids[3]));
        REQUIRE(f.doubt().contains("runs on PC 3"));

        for (int i = 4; i < 10; ++i)
        {
            f.machines()->toggle(QString::fromStdString(ids[std::size_t(i)]));
        }

        UPDRAFT_COMPARE(f.whyNot(), QString()); // 8 and 40

        for (int i = 50; i < 53; ++i)
        {
            f.machines()->toggle(QString::fromStdString(ids[std::size_t(i)]));
        }

        REQUIRE_MESSAGE((f.whyNot().contains("at most 50") && f.whyNot().contains("51")), qPrintable(f.whyNot()));
    }

    // The trust file may have changed since the form was opened: other rights bring no old machines back.
    void otherRightsLeaveTheMachinesAlone()
    {
        TestFleet fleet;
        fleet.person("olga", { "command:run-script" }, "Olga");
        const std::string a = "0011223344556677", b = "8899aabbccddeeff";
        fleet.automation("bot", { "command:check-now" }, { a, b });
        RightsForm f;
        std::vector<ApproverChange> wanted;
        QObject::connect(&f, &RightsForm::wanted, &f,
                         [&](const ApproverChange& c)
                         {
                             wanted.push_back(c);
                         });

        for (const char* id : { "olga", "bot" })
        {
            f.begin(fleet.account(id));
            f.toggle("command:install");
            f.submit();
        }

        f.machines()->toggle(QString::fromStdString(a));
        f.submit();
        REQUIRE(wanted.size() == 3);
        std::string why;
        auto e = certs::TrustEditor::open(*certs::Issuer::with(fleet.root.back(), fleet.rootPair.secretKey, &why),
                                          fleet.json(), fleet.sig(), &why);
        REQUIRE_MESSAGE(e, why);
        REQUIRE((e->reach("olga", { a }).empty() && e->reach("bot", { a }).empty()));

        for (int i = 0; i < 2; ++i)
        {
            UPDRAFT_COMPARE(wanted[std::size_t(i)].edit(*e, {}), std::string());
        }

        for (const char* id : { "olga", "bot" })
        {
            REQUIRE((e->file().find(id)->allows("command:install") &&
                     e->file().find(id)->machines == std::vector<std::string>{ a }));
        }

        UPDRAFT_COMPARE(wanted[2].edit(*e, {}), std::string());
        UPDRAFT_COMPARE(e->file().find("bot")->machines, std::vector<std::string>{ b }); // these were chosen
    }

    // Every 30 days, by a person who picks it. What the server says about the proof counts only when the root vouched for its list.
    void automationIsRenewedOneByOne()
    {
        Approvals b;
        const std::string now = b.fleet.automation("bot", { "command:check-now" }, { "0011223344556677" }),
                          next = Crypto::generateKeyPair().secretKey;
        ++b.fleet.file.serial;

        for (const auto& [name, text] :
        {
            std::pair<std::string, std::string>{ "trust.json", b.fleet.json() },
            { "trust.json.sig", b.fleet.sig() }
        })
        {
            REQUIRE(Fs::writeFileAtomic(b.updates() + "/" + name, text));
        }

        const Renewal asked = *Renewal::parse(Renewal::make("bot", next, now), nullptr);
        b.ask(Renewal::make("bot", next, now));
        b.openApprovals();
        UPDRAFT_TRY_COMPARE(b.waitsAs("bot"), QString("Renewal of automation"), 10000);
        REQUIRE(!b.approvers()->whyNotRenew().isEmpty()); // it is not one of "all"
        b.pick("bot");
        test::ThisComputer::forget();
        b.approvers()->setSearch("bot");
        UPDRAFT_COMPARE(b.waitsAs("bot"), QString("Renewal, not checked"));
        UPDRAFT_COMPARE(b.approvers()->about(), QString("Renewal, not checked"));
        REQUIRE(b.approvers()->advice().contains("The server says so"));
        test::ThisComputer::know(b.fleet);
        b.approvers()->setSearch({});
        REQUIRE((b.waitsAs("bot") == "Renewal of automation" && b.approvers()->advice().contains("still needed")));
        b.approvers()->setChosen("ask:" + QString::fromStdString(asked.fingerprint()));
        b.look("accounts-26-automation-renewal");
        b.click("grant");
        UPDRAFT_TRY(QuickLook::item(b.w(), "rootSummary"), 5000);
        REQUIRE(b.approvers()->root()->warning().isEmpty());
        REQUIRE_MESSAGE(QuickLook::text(b.w(), "rootSummary").contains("30 more days"),
                        qPrintable(QuickLook::text(b.w(), "rootSummary")));
        b.approvedNow();
        UPDRAFT_TRY(b.known().holder(asked.fingerprint()), 10000);
        const TrustFile after = b.known();
        const auto& c = after.find("bot")->certificates.back();
        REQUIRE((c.until - c.from <= Account::kLongestAutomation &&
                 c.until - c.from >= Account::lasts(Account::Kind::Automation)));
    }

    // One root key at a time, checked before anything is signed, and kept only when a person says so.
    void theRootsKeyIsAskedForEachTime()
    {
        TrustFolder t(60);
        const auto store = std::make_shared<Lasting>();
        KeyRing::use(std::make_unique<KeyRing>(store, t.at("keys.json")));
        RootKeyForm f;
        int approves = 0;
        std::string given;
        const auto answer = [&](const std::string& root)
        {
            ++approves;
            given = root;
        };

        f.ask({ "Renew certificates", "90 more days for: alex.", {}, "Renew", {}, {} }, answer);
        REQUIRE((!f.whyNot().isEmpty() && !f.keep() && f.mayKeep()));
        f.approve();
        f.use(QString::fromStdString(t.at("nothing")));
        f.approve();
        REQUIRE(!f.problem().isEmpty());
        f.use(QString::fromStdString(t.at("other.key")));
        f.setKeep(true);
        f.approve();
        REQUIRE_MESSAGE(f.problem().contains("not the key of Test fleet"), qPrintable(f.problem()));
        REQUIRE((approves == 0 && !KeyRing::shared().hasRootKey(t.fleet.rootPair.publicKey)));
        f.use(QString::fromStdString(t.at("root.key")));
        f.approve();
        UPDRAFT_COMPARE(approves, 1);
        UPDRAFT_COMPARE(given, t.fleet.rootPair.secretKey);
        f.approve();
        UPDRAFT_COMPARE(approves, 1); // once
        REQUIRE(KeyRing::shared().hasRootKey(t.fleet.rootPair.publicKey));
        REQUIRE(KeyRing::shared().all().empty()); // it is not one of the keys that sign commands
        REQUIRE(!base::Text::contains(*Fs::readFile(t.at("keys.json"), 1 << 16),
                                      Crypto::toBase64(t.fleet.rootPair.secretKey)));
        f.ask({ "Again", {}, {}, "Renew", {}, {} }, answer);
        REQUIRE((f.saved() && f.whyNot().isEmpty() && !f.mayKeep()));
        f.forget();
        REQUIRE((!f.saved() && !f.whyNot().isEmpty()));
        f.close();
        f.approve();
        UPDRAFT_COMPARE(approves, 1);
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    // ---- who may use the server

    void onlyAnAdminWhoIsAPersonGetsThere()
    {
        World world;
        world.enter("oscar");
        world.desk()->setPlace(ConsoleDesk::Accounts);
        REQUIRE((world.desk()->place() != ConsoleDesk::Accounts && !QuickLook::item(world.w(), "place8")));
        world.client.setServer(world.url(), "shared");
        world.core.session()->useSharedToken(world.url(), "shared");
        UPDRAFT_TRY(world.core.session()->session() && world.core.session()->session()->shared, 5000);
        world.desk()->setPlace(ConsoleDesk::Accounts);
        REQUIRE(world.desk()->place() != ConsoleDesk::Accounts);
        world.enter("alice");
        world.click("place8");
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Accounts));
        UPDRAFT_TRY(QuickLook::item(world.w(), "accounts") && !QuickLook::item(world.w(), "elsewhere"), 5000);
        UPDRAFT_TRY(QuickLook::enabled(world.w(), "addAccount"), 5000);
        world.click("addAccount");
        UPDRAFT_TRY(QuickLook::item(world.w(), "newUser"), 5000);
        world.desk()->signOut();
        UPDRAFT_TRY(world.desk()->place() != ConsoleDesk::Accounts && !QuickLook::item(world.w(), "newUser"), 5000);
        UPDRAFT_COMPARE(world.accounts()->list()->count(), 0); // nothing of it stays
    }

    void anAccountIsMadeAndHandedOver()
    {
        World world;
        world.enter("alice");
        world.open();
        world.look("accounts-1-signing-in");
        world.click("addAccount");
        UPDRAFT_TRY(QuickLook::item(world.w(), "newUser"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.type("newUser", "vera");
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "problem"), QString("That name is taken."));
        world.type("newUser", "nora");
        world.type("newDisplayName", "Nora N");
        world.type("firstPassword", "short");
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.look("accounts-2-new");
        world.type("firstPassword", "handed over in person");
        world.accounts()->form()->setRole(1);
        UPDRAFT_COMPARE(QuickLook::item(world.w(), "firstPassword")->property("echoMode").toInt(),
                        2); // masked until somebody asks
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "handedOver"), 10000);
        world.press(Qt::Key_Escape); // shown once, so it is not put away by accident
        REQUIRE(QuickLook::item(world.w(), "handedOver"));
        UPDRAFT_COMPARE(QuickLook::item(world.w(), "firstPassword")->property("echoMode").toInt(), 2);
        world.look("accounts-3-hand-over");
        world.click("revealPassword");
        UPDRAFT_COMPARE(QuickLook::item(world.w(), "firstPassword")->property("echoMode").toInt(), 0);
        world.click("copyPassword");
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(), QString("handed over in person"));
        world.click("handedOver");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "firstPassword"), 5000);
        UPDRAFT_COMPARE(world.accounts()->form()->password(), QString());
        UPDRAFT_TRY_COMPARE(world.accounts()->name(), QString("nora"), 5000); // and it is the one that is shown
        UPDRAFT_COMPARE(World::line(world.accounts()->list(), "nora"),
                        QString("Nora N · operator · waiting for first sign-in"));
        UPDRAFT_COMPARE(world.s.signIn("nora", "handed over in person").status, 200);
        REQUIRE(!world.told("handed over"));
    }

    // A click only marks; "Apply…" says what ends.
    void aRoleIsAppliedOnlyAfterItIsSaidWhatEnds()
    {
        World world;
        const std::string vera = world.s.token("vera");
        world.s.signIn("vera");
        world.enter("alice");
        world.open();
        world.choose("vera");
        UPDRAFT_COMPARE(World::fact(world.accounts()->facts(), "Signs in with"), QString("password"));
        UPDRAFT_COMPARE(world.accounts()->sessions()->count(), 2);
        REQUIRE(!QuickLook::enabled(world.w(), "applyAccount"));
        world.look("accounts-4-person");
        world.accounts()->setRole(1);
        world.click("accountDisabled");
        UPDRAFT_COMPARE(world.s.call("GET", "/admin/session", vera).body["role"].asString(),
                        std::string("viewer")); // nothing happened yet
        world.click("applyAccount");
        UPDRAFT_TRY(world.sure().contains("This ends vera's 2 sessions."), 5000);
        REQUIRE(
            (world.sure().contains("Operator: also scripts") && world.sure().contains("vera can't sign in any more.")));
        world.look("accounts-5-apply");
        world.say("no");
        UPDRAFT_COMPARE(world.s.call("GET", "/admin/session", vera).status, 200);
        world.click("putBackAccount");
        UPDRAFT_COMPARE(world.accounts()->role(), 0);
        REQUIRE(!world.accounts()->disabled());
        world.accounts()->setRole(1);
        world.accounts()->setDisabled(true);
        world.click("applyAccount");
        world.say("yes");
        UPDRAFT_TRY_COMPARE(World::line(world.accounts()->list(), "vera"), QString("operator · disabled"), 10000);
        UPDRAFT_COMPARE(world.s.call("GET", "/admin/session", vera).status, 401);
        REQUIRE((world.told("Role changed.") && world.told("Disabled.")));
        UPDRAFT_TRY(world.accounts()->disabled(), 5000);
        world.accounts()->setDisabled(false);
        world.click("applyAccount");
        UPDRAFT_TRY(world.sure().contains("vera can sign in again."), 5000);
        world.say("yes");
        UPDRAFT_TRY_COMPARE(World::line(world.accounts()->list(), "vera"), QString("operator"), 10000);
    }

    void theLastAdminStays()
    {
        World world;
        world.enter("alice");
        world.open();
        world.choose("alice");
        REQUIRE(world.accounts()->about().contains("you"));
        REQUIRE((!QuickLook::enabled(world.w(), "resetPassword") &&
                 world.accounts()->whyNotReset().contains("My account")));
        world.click("accountDisabled");
        world.click("applyAccount");
        UPDRAFT_TRY(world.sure().contains("you are signed out"), 5000);
        world.say("yes");
        UPDRAFT_TRY(world.told("last enabled admin"), 5000);
        UPDRAFT_TRY(!world.accounts()->disabled(), 5000); // a refused change does not stay on screen
    }

    void aPasswordAndASecondFactorAreReset()
    {
        World world;
        world.s.enrol(world.s.token("vera"));
        world.enter("alice");
        world.open();
        world.choose("oscar");
        REQUIRE((!QuickLook::enabled(world.w(), "resetFactor") &&
                 QuickLook::text(world.w(), "resetFactorWhy") == "There is no second factor."));
        world.choose("vera");
        world.click("resetFactor");
        UPDRAFT_TRY(world.sure().contains("Check that they asked for this"), 5000);
        world.say("yes");
        UPDRAFT_TRY(world.told("The second factor is off."), 5000);
        UPDRAFT_TRY_COMPARE(World::fact(world.accounts()->facts(), "Signs in with"), QString("password"), 5000);
        const std::string vera = world.s.token("vera");
        world.accounts()->sessions()->load();
        UPDRAFT_TRY(world.accounts()->sessions()->count() == 1, 5000);
        world.click("resetPassword");
        UPDRAFT_TRY(QuickLook::item(world.w(), "firstPassword"), 5000);
        UPDRAFT_COMPARE(world.accounts()->form()->words(),
                        QString("This ends vera's session. Its access keys and connected programs end too."));
        const QString fresh = world.accounts()->form()->password();
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "handedOver"), 10000);
        world.click("handedOver");
        UPDRAFT_COMPARE(world.s.call("GET", "/admin/session", vera).status, 401);
        UPDRAFT_COMPARE(world.s.signIn("vera", fresh.toStdString()).body["owes"].asString(), std::string("password"));
    }

    void aSessionIsEndedOrSaysWhyNot()
    {
        World world;
        world.s.token("vera");
        world.enter("alice");
        world.open();
        world.choose("vera");
        const QString id = world.accounts()->sessions()->rows()->rows().first().value("key").toString();
        world.s.token("vera");
        REQUIRE(world.s
                    .admin(
                        [&](accounts::AccountAdmin&)
                        {
                            return world.s.server().accounts().store().endSession(
                                       world.accounts()->chosen().toStdString(), id.toStdString())
                                       ? std::string()
                                       : std::string("not there");
                        })
                    .empty());
        world.click("end-" + id); // it is gone already
        UPDRAFT_TRY(world.accounts()->sessions()->problem().contains("The session was not ended."), 5000);
        UPDRAFT_TRY(QuickLook::item(world.w(), "sessionProblem"), 5000);
        UPDRAFT_TRY(world.accounts()->sessions()->count() == 1 &&
                        world.accounts()->sessions()->rows()->rows().first().value("key").toString() != id,
                    5000);
        world.click("end-" + world.accounts()->sessions()->rows()->rows().first().value("key").toString());
        UPDRAFT_TRY(world.accounts()->sessions()->state() == SessionsList::Empty &&
                        world.accounts()->sessions()->problem().isEmpty(),
                    5000);
        world.choose("alice");
        UPDRAFT_TRY(world.accounts()->sessions()->count() == 1, 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "end-" + world.accounts()
                                                            ->sessions()
                                                            ->rows()
                                                            ->rows()
                                                            .first()
                                                            .value("key")
                                                            .toString())); // one's own: sign out instead
    }

    void theRulesForSigningInAreAppliedTogether()
    {
        World world;
        world.enter("alice");
        world.open();
        REQUIRE(!QuickLook::enabled(world.w(), "rule-sso_only")); // no company: it says so
        UPDRAFT_COMPARE(world.accounts()->company(), QString("Company sign-in is not set up."));
        REQUIRE(!QuickLook::enabled(world.w(), "applyPolicy"));
        world.click("rule-shared_token");
        world.click("rule-require_2fa_operator");
        UPDRAFT_COMPARE(world.s.call("GET", "/admin/machines", "shared").status, 200);
        world.look("accounts-6-rules");
        world.click("applyPolicy");
        UPDRAFT_TRY(world.sure().contains("shared token is refused"), 5000);
        REQUIRE_MESSAGE(world.sure().contains("1 operator has none and must set one up"), qPrintable(world.sure()));
        world.say("no");
        world.click("applyPolicy");
        world.say("yes");
        UPDRAFT_TRY(world.s.call("GET", "/admin/machines", "shared").status == 401, 5000);
        UPDRAFT_TRY(world.told("Saved."), 5000);
        UPDRAFT_COMPARE(world.s.signIn("oscar").body["owes"].asString(), std::string("two-factor"));
        UPDRAFT_TRY(!world.accounts()->whyNotPolicy().isEmpty(), 5000);
    }

    void aCompanySignInIsLinked()
    {
        std::unique_ptr<Company> company;
        World world(
            [&](AccountsServer& server)
            {
                company = std::make_unique<Company>(server);
                server.options().accounts.sso = company->config();
            });
        world.enter("alice");
        world.open();
        REQUIRE(world.accounts()->company().contains("Example Corp"));
        UPDRAFT_TRY(QuickLook::item(world.w(), "fact-Redirect address"), 5000);
        world.look("accounts-7-company");
        world.click("rule-sso_only");
        world.click("applyPolicy");
        world.say("yes");
        UPDRAFT_TRY(world.told("Saved."), 5000);
        UPDRAFT_TRY(world.accounts()->policy()->rows()[1].value("ticked").toBool(),
                    5000); // alice is the way in when the provider is down
        world.choose("vera");
        REQUIRE((!QuickLook::enabled(world.w(), "linkAccount") &&
                 world.accounts()->whyNotLink().contains("Nobody has signed in through the company")));
        accounts::Account outside; // who came in through the company
        outside.id = accounts::AccountStore::newId();
        outside.name = "vera.company";
        outside.displayName = "Vera V";
        outside.issuer = company->idp.issuer();
        outside.subject = "sub-1";
        bool added = false;
        world.s.server().exclusively(
            [&]
            {
                added = world.s.server().accounts().store().add(outside);
            });
        REQUIRE(added);
        world.accounts()->load();
        UPDRAFT_TRY(world.accounts()->whyNotLink().isEmpty(), 5000);
        world.click("linkAccount");
        UPDRAFT_TRY(QuickLook::item(world.w(), "companyAccount"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "yes")); // nobody is chosen for them
        world.look("accounts-8-link");
        QuickLook::item(world.w(), "companyAccount")->setProperty("currentIndex", 0);
        world.click("yes");
        UPDRAFT_TRY(world.told("Linked."), 5000);
        UPDRAFT_TRY_COMPARE(World::fact(world.accounts()->facts(), "Signs in with"), QString("password, company"),
                            5000);
        REQUIRE(world.accounts()->whyNotLink().contains("already"));
    }

    void whatIsNotThereSaysSo()
    {
        World world;
        world.enter("alice");
        world.open();
        world.type("accountSearch", "nobody at all");
        UPDRAFT_TRY_COMPARE(world.accounts()->state(), int(AccountsDesk::NoMatch), 5000);
        world.look("accounts-9-no-match");
        world.click("emptyAction");
        UPDRAFT_COMPARE(world.accounts()->state(), int(AccountsDesk::Shown));
        world.type("accountSearch", "oper");
        UPDRAFT_COMPARE(world.accounts()->list()->count(), 1);
        world.type("accountSearch", "");
        UPDRAFT_COMPARE(world.accounts()->approvers()->state(),
                        int(ApproversDesk::Failed)); // this server hands out no updates
        world.click("choice1");
        REQUIRE(world.accounts()->approvers()->problem().contains("no updates"));
        world.look("accounts-10-no-trust-file");
        world.click("choice0");
        world.s.stop();
        world.accounts()->load();
        UPDRAFT_TRY_COMPARE(world.accounts()->state(), int(AccountsDesk::Failed), 10000);
        UPDRAFT_COMPARE(world.accounts()->problem(), QString("Can't reach the fleet server."));
        REQUIRE(!QuickLook::enabled(world.w(), "addAccount"));
    }

    void withoutAMouse()
    {
        World world;
        world.enter("alice");
        QTest::keyClick(world.w(), Qt::Key_9, Qt::ControlModifier);
        UPDRAFT_TRY_COMPARE(world.accounts()->state(), int(AccountsDesk::Shown), 10000);
        world.tabTo("accountSearch");
        world.press(Qt::Key_Down);
        REQUIRE(world.focused().startsWith("row-"));

        while (world.accounts()->name() != "vera")
        {
            const QString before = world.accounts()->chosen();
            world.press(Qt::Key_Down);
            REQUIRE(world.accounts()->chosen() != before);
        }

        UPDRAFT_TRY(world.accounts()->sessions()->state() != SessionsList::Loading, 5000);
        world.tabTo("accountRole");
        world.press(Qt::Key_Down);
        UPDRAFT_COMPARE(world.accounts()->role(), 1);
        world.tabTo("accountDisabled");
        world.press(Qt::Key_Space);
        REQUIRE(world.accounts()->disabled());
        world.press(Qt::Key_Space);
        world.tabTo("applyAccount");
        world.press(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.focused(), QString("no"), 5000); // Cancel has the keyboard
        world.tabTo("yes");
        world.press(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(World::line(world.accounts()->list(), "vera"), QString("operator"), 10000);
        world.tabTo("addAccount");
        world.press(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.focused(), QString("newUser"), 5000);

        for (const char c : { 'n', 'o', 'r', 'a' })
        {
            QTest::keyClick(world.w(), c);
        }

        world.press(Qt::Key_Return);
        UPDRAFT_TRY(QuickLook::item(world.w(), "handedOver"), 10000);
        world.tabTo("handedOver");
        world.press(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.accounts()->name(), QString("nora"), 5000);
    }

    void atTheSmallestSize()
    {
        Approvals b(20);
        b.ask(Renewal::make("alex", b.alexNext.secretKey, b.alex.secretKey));
        b.enterTwice("alice");
        b.open();
        b.w()->resize(b.w()->minimumSize());
        b.look("accounts-20-small-rules");
        b.choose("vera");
        b.look("accounts-21-small-person");
        b.click("choice1");
        b.look("accounts-22-small-signing");
        b.pick("server-berlin");
        b.look("accounts-23-small-request");
        b.click("grant");
        UPDRAFT_TRY(QuickLook::item(b.w(), "grantFor"), 5000);
        b.look("accounts-24-small-grant");

        for (const char* name : { "yes", "no" })
        {
            REQUIRE(onScreen(b.w(), name));
        }

        QJsonArray machines;

        for (int i = 0; i < 12; ++i)
        {
            machines << QJsonObject
            {
                {
                    "id",
                    QStringLiteral("00112233445566%1").arg(i + 10)
                },
                {
                    "label",
                    QStringLiteral("Lab %1").arg(i)
                },
                {
                    "host_groups",
                    QJsonArray{ "lab" }
                }
            };
        }

        RightsForm* f = b.approvers()->rights();
        const Renewal wants = b.approvers()->work()->round()->requests.back();
        f->offer(machines,
                 [](const QString&)
                 {
                     return QStringLiteral("Nobody has vouched that this is Lab: the fleet server says so.");
                 });
        f->begin(wants, *b.approvers()->work()->file());
        f->setKind(2);

        for (int i = 0; i < 3; ++i)
        {
            f->machines()->toggle(machines[i][u"id"].toString());
        }

        b.look("accounts-27-small-automation");

        for (const char* name : { "yes", "no" })
        {
            REQUIRE(onScreen(b.w(), name));
        }

        b.w()->resize(1180, 720);
        b.look("accounts-28-automation-machines");

        for (const char* name : { "yes", "no", "machineTicks", "automationDoubt" })
        {
            REQUIRE_MESSAGE(onScreen(b.w(), name), name);
        }

        b.w()->resize(b.w()->minimumSize());
        b.click("no");
        b.desk()->showAccount();
        UPDRAFT_TRY(QuickLook::item(b.w(), "putAway") && b.me()->sessions()->count() > 0, 5000);
        b.look("accounts-25-small-my-account");
        REQUIRE((onScreen(b.w(), "putAway") && onScreen(b.w(), "whoIAm")));
        b.click("changePassword");
        UPDRAFT_TRY(QuickLook::item(b.w(), "newPasswordAgain"), 5000);
        b.look("accounts-26-small-password");

        for (const char* name : { "yes", "no" })
        {
            REQUIRE(onScreen(b.w(), name));
        }
    }

    static bool onScreen(QQuickWindow* w, const QString& name)
    {
        const QQuickItem* i = QuickLook::item(w, name);
        return i &&
               QRectF(QPointF(), QSizeF(w->size())).contains(i->mapRectToScene(QRectF(0, 0, i->width(), i->height())));
    }

    // ---- who may sign

    void provenRenewalsAreGrantedAtOnce()
    {
        Approvals b(20);
        b.ask(Renewal::make("alex", b.alexNext.secretKey, b.alex.secretKey));
        b.openApprovals();
        UPDRAFT_TRY(b.waitsAs("alex") == "Renewal, proven" && b.waitsAs("server-berlin") == "New account", 10000);
        UPDRAFT_COMPARE(b.approvers()->doubt(), QString());
        UPDRAFT_COMPARE(QuickLook::text(b.w(), "renewAll"), QString("Renew all (1)…"));
        UPDRAFT_COMPARE(World::line(b.approvers()->list(), "Alex from IT"), QString("Ends in 20 days"));
        b.look("accounts-11-signing");
        b.click("renewAll");
        UPDRAFT_TRY(QuickLook::item(b.w(), "rootSummary"), 5000);
        UPDRAFT_COMPARE(b.approvers()->root()->summary(), QString("New certificates for: alex."));
        b.look("accounts-12-root-key");
        b.approvedNow();
        UPDRAFT_TRY(b.known().find("alex")->certificates.size() == 2, 10000);
        UPDRAFT_COMPARE(b.known().find("alex")->may, b.rights);
        REQUIRE(!b.known().find("server-berlin")); // a new account is never among them
        UPDRAFT_TRY(b.told("Renewed: alex.") && b.waitsAs("alex").isEmpty() && !QuickLook::enabled(b.w(), "renewAll"),
                    10000);
        UPDRAFT_COMPARE(World::line(b.approvers()->list(), "Alex from IT"), QString("Old and new both count"));

        b.pick("olga");
        REQUIRE((!QuickLook::enabled(b.w(), "dropOld") && b.approvers()->whyNotDrop().contains("one certificate")));
        b.pick("Alex from IT");
        b.look("accounts-13-signer");
        b.click("dropOld");
        UPDRAFT_TRY(b.approvers()->root()->warning().contains("Has Alex from IT switched"), 5000);
        b.approvedNow();
        UPDRAFT_TRY(b.known().find("alex")->certificates.size() == 1, 10000);
        UPDRAFT_COMPARE(b.known().find("alex")->certificates.front().key, b.alexNext.publicKey);
    }

    // Which machines have the trust file, and until when the others trust a key that was revoked.
    void whoIsBehindIsShown()
    {
        Approvals b;
        const std::string root = KeyFingerprint::of(b.fleet.rootPair.publicKey);
        const auto says = [&](const std::string& id, const std::string& label, std::int64_t serial, const char* problem)
        {
            Json trust = Json().set("type", "trust").set("machine", id).set("root", root).set("serial", serial);

            if (*problem)
            {
                trust.set("problem", problem);
            }

            const Json seen = Json()
                                  .set("type", "telemetry")
                                  .set("machine", id)
                                  .set("platform", "macos-arm64")
                                  .set("agent", "1.2.0")
                                  .set("label", label)
                                  .set("facts", Json().set("disk.free_gb", 5.0));
            const auto a = b.s.call("POST", "/v1/report", "", Json().set("reports", Json::Array{ seen, trust }));
            REQUIRE_MESSAGE((a.status == 200 && a.body["accepted"].asInt() == 2), a.text);
        };

        const std::string behind(32, '1'), refuses(32, '2'), has(32, '3');
        const std::int64_t serial = b.fleet.file.serial;
        says(behind, "Lobby", serial - 1, "");
        says(refuses, "Workshop", serial - 1, "refused");
        says(has, "Office", serial, "");
        b.openApprovals();
        UPDRAFT_TRY(World::line(b.approvers()->list(), "Trust file") == "2 of 3 machines are behind", 10000);
        b.approvers()->setChosen("trust");
        UPDRAFT_COMPARE(QuickLook::text(b.w(), "approverName"), QString("Trust file"));
        REQUIRE(QuickLook::text(b.w(), "approverAdvice").contains("still trust keys"));
        REQUIRE(b.approvers()->late()->rows().at(0).value("line").toString().startsWith("refuses a newer one"));
        REQUIRE((QuickLook::item(b.w(), "late-" + QString::fromStdString(behind)) &&
                 !QuickLook::item(b.w(), "late-" + QString::fromStdString(has))));
        b.look("accounts-28-trust-behind");
        b.click("late-" + QString::fromStdString(behind));
        UPDRAFT_TRY(b.desk()->place() == ConsoleDesk::Machines, 5000);
        b.desk()->setPlace(ConsoleDesk::Accounts);
        b.pick("Alex from IT");
        b.click("revoke");
        UPDRAFT_TRY(QuickLook::item(b.w(), "rootWarning"), 5000);
        REQUIRE_MESSAGE(b.approvers()->root()->warning().contains("the key ends on " +
                                                                  ApproverChange::day(b.known().find("alex")->until())),
                        qPrintable(b.approvers()->root()->warning()));
    }

    // A person who runs code may get 30 days, and keeps them at the next renewal.
    void aShortCertificateStaysShort()
    {
        Approvals b(20);
        const auto length = [&]
        {
            const TrustFile f = b.known();
            const auto& c = f.find("alex")->certificates.back();
            return c.until - c.from;
        };

        b.ask(Renewal::make("alex", b.alexNext.secretKey, b.alex.secretKey));
        b.openApprovals();
        UPDRAFT_TRY(b.waitsAs("alex") == "Renewal, proven", 10000);
        b.approvers()->setChosen("ask:" + QString::fromStdString(KeyFingerprint::of(b.alexNext.publicKey)));
        b.click("grant");
        UPDRAFT_TRY(QuickLook::item(b.w(), "rootLasts"), 5000);
        REQUIRE((b.approvers()->root()->lasting() && !b.approvers()->root()->shorter()));
        b.approvers()->root()->setShorter(true);
        b.look("accounts-29-lasts");
        b.approvedNow();
        UPDRAFT_TRY(b.known().find("alex")->certificates.size() == 2, 10000);
        REQUIRE(length() == Account::kShort);
        const auto third = Crypto::generateKeyPair();
        b.ask(Renewal::make("alex", third.secretKey, b.alexNext.secretKey));
        b.approvers()->load();
        UPDRAFT_TRY(b.waitsAs("alex") == "Renewal, proven", 10000);
        b.click("renewAll");
        UPDRAFT_TRY(QuickLook::item(b.w(), "rootSummary"), 5000);
        b.approvedNow();
        UPDRAFT_TRY(b.known().find("alex")->certificates.back().key == third.publicKey, 10000);
        REQUIRE(length() == Account::kShort);
    }

    void aNewAccountIsGrantedOnlyAfterComparing()
    {
        Approvals b;
        b.openApprovals();
        UPDRAFT_TRY_COMPARE(b.waitsAs("server-berlin"), QString("New account"), 10000);
        b.pick("server-berlin");
        REQUIRE(b.approvers()->advice().contains("Nothing proves who asked."));
        b.look("accounts-14-request");
        b.click("grant");
        UPDRAFT_TRY(QuickLook::item(b.w(), "grantFor"), 5000);
        b.approvers()->rights()->setKind(1);
        b.look("accounts-15-grant");
        b.approvers()->rights()->setKind(2);
        QuickLook::settle();
        REQUIRE(
            (QuickLook::item(b.w(), "machineTicks") && !QuickLook::item(b.w(), "targetKind"))); // never every machine
        b.look("accounts-15b-automation");
        b.approvers()->rights()->setKind(1);

        // nothing on the screen says what has to be read out, and what doesn't fit grants nothing
        const std::string whole = b.printOf("server-berlin");
        const auto before = b.known().serial;
        const auto hidden = [&]
        {
            return !b.allText().contains(QString::fromStdString(whole.substr(0, 8)));
        };

        REQUIRE((hidden() && b.allText().contains("server-berlin")));
        b.click("yes");
        UPDRAFT_TRY(QuickLook::item(b.w(), "rootSummary"), 5000);
        b.approvers()->root()->use(QString::fromStdString(b.at("root.key")));
        REQUIRE((hidden() && !QuickLook::enabled(b.w(), "yes")));
        b.look("accounts-15c-read-out");
        const auto other = [](char c)
        {
            return c == '0' ? '1' : '0';
        };

        std::string wrong = whole.substr(0, 9), late = wrong;
        wrong[0] = other(wrong[0]);
        late[8] = other(late[8]);

        for (const std::string& text : { wrong, late, whole.substr(0, 7), whole + "0", std::string("not hex") })
        {
            b.type("readOut", QString::fromStdString(text));
            REQUIRE_MESSAGE((!QuickLook::enabled(b.w(), "yes") && b.approvers()->root()->wholePrint().isEmpty()), text);
            b.approvers()->root()->approve();
        }

        b.type("readOut", QString::fromStdString(wrong));
        REQUIRE((hidden() && b.approvers()->root()->printProblem().contains("not the key that waits")));
        b.look("accounts-15d-another-key");
        UPDRAFT_COMPARE(b.known().serial, before);
        b.type("readOut", QString::fromStdString(whole.substr(0, 4)).toUpper() + u' ' +
                              QString::fromStdString(whole.substr(4, 4)));
        QString shown = QuickLook::text(b.w(), "wholePrint");
        UPDRAFT_COMPARE(shown.remove(u' ').remove(u'\n'), QString::fromStdString(whole)); // the rest, to compare
        REQUIRE(QuickLook::enabled(b.w(), "yes"));
        b.look("accounts-15e-it-fits");
        b.click("no");
        UPDRAFT_TRY(!QuickLook::item(b.w(), "rootSummary"), 5000);
        b.admitServer();
        UPDRAFT_COMPARE(b.known().find("server-berlin")->may,
                        (std::vector<std::string>{ "policy", "settings", "software" }));
        b.pick("Everyday work");
        UPDRAFT_TRY_COMPARE(b.approvers()->serverText(), QString("This server approves as server-berlin."), 5000);
        UPDRAFT_TRY_COMPARE(b.approvers()->mode(), 0, 5000);
        UPDRAFT_TRY(b.core.serverAccount()->approves(), 5000); // the rest of the console knows at once
        b.look("accounts-16-modes");

        // a click only marks another mode; what it costs is said where the key is asked for
        REQUIRE(!QuickLook::enabled(b.w(), "changeMode"));
        b.click("mode1");
        REQUIRE(!b.known().needsTwo("run-script"));
        b.click("changeMode");
        UPDRAFT_TRY(b.approvers()->root()->warning().contains("taken away from everybody"), 5000);
        b.approvedNow();
        UPDRAFT_TRY(b.known().needsTwo("run-script"), 10000);
        REQUIRE(!b.known().find("alex")->allows("command:terminal"));
        UPDRAFT_TRY(b.approvers()->mode() == 1 && !b.approvers()->whyNotMode().isEmpty(), 5000);
        Publishing publishing;
        b.core.follow(&publishing);
        REQUIRE((publishing.on() && publishing.byServer())); // nobody had to choose it
        b.click("mode2");
        b.click("changeMode");
        b.approvedNow();
        UPDRAFT_TRY(b.known().find("server-berlin")->may.empty(), 10000);
        UPDRAFT_TRY(!publishing.on(), 5000); // it signs nothing, so policies don't go there

        // called off, or with another key: nothing happens
        const auto serial = b.known().serial;
        b.pick("olga");
        b.click("revoke");
        UPDRAFT_TRY(QuickLook::item(b.w(), "rootSummary"), 5000);
        b.click("no");
        UPDRAFT_TRY(!QuickLook::item(b.w(), "rootSummary"), 5000);
        b.click("revoke");
        b.approve("other.key");
        UPDRAFT_TRY(b.approvers()->root()->problem().contains("not the key of Test fleet"), 5000);
        b.click("no");
        UPDRAFT_COMPARE(b.known().serial, serial);
        UPDRAFT_COMPARE(b.s.call("GET", "/admin/trust", b.s.token("vera")).status, 200);
    }

    void automationIsGrantedStoppedAndTurnedOnAgain()
    {
        Approvals b(60, true);
        b.openApprovals();
        b.pick("bot-berlin");
        b.click("grant");
        UPDRAFT_TRY(QuickLook::item(b.w(), "grantFor"), 5000);
        UPDRAFT_COMPARE(b.approvers()->rights()->kind(), 2); // whose key it is, is known
        b.click("no");
        b.pick("Everyday work");
        UPDRAFT_TRY(b.approvers()->automates() && b.approvers()->automationText().contains("approves nothing"), 5000);
        b.look("accounts-29-automation");
        b.click("stopAutomation");
        UPDRAFT_TRY_COMPARE(b.approvers()->automationText(), QString("Stopped by alice."), 5000);
        b.look("accounts-30-automation-stopped");
        b.click("resumeAutomation");
        UPDRAFT_TRY(!b.approvers()->automationStopped(), 5000);
        b.click("replaceAutomation");
        UPDRAFT_TRY(QuickLook::item(b.w(), "serverName"), 5000);
        UPDRAFT_COMPARE(b.approvers()->newName(), QString("bot-berlin-2"));
        UPDRAFT_COMPARE(b.approvers()->newNameTitle(), QString("Replace automation's key"));
        b.click("yes");
        UPDRAFT_TRY_COMPARE(b.waitsAs("bot-berlin-2"), QString("New account"), 10000);
        UPDRAFT_COMPARE(b.waitsAs("server-berlin"), QString("New account")); // the other key is as it was
        b.pick("bot-berlin-2");
        b.click("grant");
        UPDRAFT_TRY(QuickLook::item(b.w(), "grantFor"), 5000);
        UPDRAFT_COMPARE(b.approvers()->rights()->kind(), 2);
    }

    void aStolenKeyIsReplaced()
    {
        Approvals b;
        b.openApprovals();
        b.admitServer();
        b.pick("Everyday work");
        UPDRAFT_TRY(QuickLook::item(b.w(), "replaceServer"), 5000);
        b.click("replaceServer");
        UPDRAFT_TRY(QuickLook::item(b.w(), "serverName"), 5000);
        UPDRAFT_COMPARE(b.approvers()->newName(), QString("server-berlin-2"));
        b.type("serverName", "olga");
        REQUIRE(!QuickLook::enabled(b.w(), "yes"));
        b.type("serverName", "server-berlin-2");
        b.click("yes");
        UPDRAFT_TRY_COMPARE(b.waitsAs("server-berlin-2"), QString("New account"), 10000);
        b.pick("server-berlin-2");
        b.click("grant");
        UPDRAFT_TRY(QuickLook::item(b.w(), "grantFor"), 5000);
        const auto& all = b.approvers()->work()->file()->accounts;
        const auto old = std::find_if(all.begin(), all.end(),
                                      [](const Account& a)
                                      {
                                          return a.id == "server-berlin";
                                      });
        b.approvers()->rights()->setPlace(int(old - all.begin()) + 1);
        QuickLook::settle();
        REQUIRE(
            (!QuickLook::item(b.w(), "rights") && !QuickLook::item(b.w(), "grantKind"))); // it gets those of the other
        b.look("accounts-17-replace");
        b.click("yes");
        UPDRAFT_TRY(b.approvers()->root()->warning().contains("counts no longer"), 5000);
        b.readOut(b.printOf("server-berlin-2"));
        b.look("accounts-18-root-warning");
        b.approvedNow();
        UPDRAFT_TRY(b.known().find("server-berlin-2") && !b.known().find("server-berlin"), 10000);
        UPDRAFT_COMPARE(b.known().revoked, std::vector<std::string>{ "server-berlin" });
        b.pick("Everyday work");
        UPDRAFT_TRY_COMPARE(b.approvers()->serverText(), QString("This server approves as server-berlin-2."), 10000);
        b.pick("olga");
        b.click("changeRights");
        UPDRAFT_TRY(QuickLook::item(b.w(), "rights"), 5000);
        REQUIRE(!QuickLook::item(b.w(), "grantFor"));
        b.approvers()->rights()->toggle("release");
        b.click("yes");
        b.approvedNow();
        UPDRAFT_TRY(b.known().find("olga")->allows("release"), 10000);
        b.click("revoke");
        b.approvedNow();
        UPDRAFT_TRY(!b.known().find("olga"), 10000);
        UPDRAFT_TRY(
            World::key(b.approvers()->list(), "olga").isEmpty() && b.approvers()->kind() == ApproversDesk::Fleet, 5000);
    }

    // Without a click: named on the overview, told once, and asked for again.
    void whatEndsIsShownAndToldOnce()
    {
        Approvals b(20);
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<Lasting>(), b.at("keys.json")));
        std::string why;
        REQUIRE_MESSAGE(KeyRing::shared().add(b.alex.secretKey, &why), why);
        QStringList notices;
        QObject::connect(&b.core, &ConsoleCore::notificationRaised, &b.core,
                         [&](const notify::Notification& n)
                         {
                             if (n.category == FleetEvents::kCertificates)
                             {
                                 notices << n.title;
                             }
                         });
        REQUIRE(!QuickLook::item(b.w(), "certificatesEnding")); // nobody is signed in
        b.enterTwice("alice");
        UPDRAFT_TRY(QuickLook::item(b.w(), "certificatesEnding"), 10000);
        UPDRAFT_COMPARE(b.desk()->overview()->warnings(), QString("The certificate of Alex from IT ends in 20 days."));
        UPDRAFT_COMPARE(b.desk()->overview()->warningTone(), int(ui_style::Tone::Warning));
        b.look("overview-certificates");
        UPDRAFT_TRY(b.approvers()->work()->ready() == 1, 10000); // the next one is asked for, and an admin sees it wait
        UPDRAFT_TRY(b.core.serverAccount()->approves(), 5000);
        const auto serial = b.known().serial;
        b.desk()->certificates()->look(base::Time::now());
        b.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(notices, QStringList{ "The certificate of Alex from IT ends in 20 days." });
        UPDRAFT_COMPARE(b.known().serial, serial); // nothing is signed: the root's key is not kept here
        b.desk()->certificates()->look(base::Time::now() + std::chrono::hours(24) * 15);
        UPDRAFT_COMPARE(int(notices.size()), 2); // once more a week before
        b.desk()->signOut();
        UPDRAFT_TRY(!b.core.session()->session() && b.desk()->overview()->warnings().isEmpty(), 5000);
        REQUIRE(!b.approvers()->work()->round());
        b.desk()->certificates()->look(base::Time::now());
        REQUIRE(b.desk()->overview()->warnings().isEmpty());
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    void whatEndsWithinAWeekIsUrgent()
    {
        Approvals b(5);
        b.enter("vera");
        UPDRAFT_TRY(QuickLook::item(b.w(), "certificatesEnding"), 10000);
        UPDRAFT_COMPARE(b.desk()->overview()->warningTone(), int(ui_style::Tone::Danger));
        b.w()->resize(b.w()->minimumSize());
        b.look("overview-certificates-urgent");
    }

    // Even with the root's key kept here, which renews by itself for an admin.
    void aRootKeptHereRenewsByItself()
    {
        Approvals b(20);
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<Lasting>(), b.at("keys.json")));
        std::string why;
        REQUIRE_MESSAGE((KeyRing::shared().add(b.alex.secretKey, &why) &&
                         KeyRing::shared().saveRootKey(b.fleet.rootPair.secretKey, true, &why)),
                        why);
        const auto before = KeyRing::shared().approver()->publicKey;
        b.enterTwice("alice");
        UPDRAFT_TRY(KeyRing::shared().next().has_value(), 10000);
        UPDRAFT_TRY(
            (b.desk()->certificates()->look(base::Time::now()), KeyRing::shared().approver()->publicKey != before),
            15000);
        REQUIRE(!QuickLook::item(b.w(), "rootSummary")); // nobody was asked
        REQUIRE(!b.known().find("server-berlin"));       // a new account still takes a person
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    void whatEndsIsNamedInTime()
    {
        const auto now = std::chrono::floor<std::chrono::seconds>(base::Time::now());
        const std::chrono::hours day{ 24 };
        TestFleet f(now);
        const std::string alex = f.person("alex", { "policy" }, "Alex");
        const std::string server = f.service("server", { "policy" }, "Berlin");
        const auto rootEnds = now + 3650 * day;
        UPDRAFT_COMPARE(CertificateKeeper::find(f.trust(), rootEnds, {}, {}, now).size(), 0);
        const std::string json = R"({"serial":1})", sig = Signatures::file(DocumentKind::Policy, json, alex);
        const auto later = now + 85 * day;
        const auto due = CertificateKeeper::find(f.trust(), rootEnds, json, sig, later);
        UPDRAFT_COMPARE(due.size(), 3); // two accounts and the policy
        QStringList texts;

        for (const auto& d : due)
        {
            texts << d.text(later);
        }

        REQUIRE_MESSAGE(texts.contains("The certificate of Berlin ends in 5 days."), qPrintable(texts.join('|')));
        REQUIRE_MESSAGE(
            texts.contains(
                "The policy ends in 5 days, with the certificate of Alex. Approve it again: updraftctl policy approve-again."),
            qPrintable(texts.join('|')));
        REQUIRE(due.first().urgent(later));
        REQUIRE(due.first().text(now + 100 * day).contains("has ended"));
        // renewed: only the policy is left, which was signed with the old key
        f.file.serial = 2;
        f.certify("alex", 200 * day);
        f.certify("server", 200 * day);
        const auto after = CertificateKeeper::find(f.trust(), rootEnds, json, sig, later);
        UPDRAFT_COMPARE(after.size(), 1);
        UPDRAFT_COMPARE(int(after.first().kind), int(CertificateKeeper::Due::Kind::Policy));
        UPDRAFT_COMPARE(int(CertificateKeeper::find(f.trust(), now + 100 * day, {}, {}, now).first().kind),
                        int(CertificateKeeper::Due::Kind::Root));

        // a policy ends by its own date as well, unless the server signs it again by itself
        const auto ending = [&](const std::string& key, int days, base::TimePoint at)
        {
            const std::string text = "{\"serial\":1,\"valid_days\":" + std::to_string(days) + ",\"expires\":\"" +
                                     base::Time::toIso(now + days * day) + "\"}";
            QStringList said;

            for (const auto& d : CertificateKeeper::find(f.trust(), rootEnds, text,
                                                         Signatures::file(DocumentKind::Policy, text, key), at))
            {
                said << d.text(at);
            }

            return said;
        };

        UPDRAFT_COMPARE(ending(alex, 90, now).size(), 0);
        REQUIRE_MESSAGE(
            ending(alex, 90, now + 70 * day)
                .contains(
                    "The policy ends in 20 days. Machines then install nothing new. Approve it again: updraftctl policy approve-again."),
            qPrintable(ending(alex, 90, now + 70 * day).join('|')));
        UPDRAFT_COMPARE(ending(alex, 9, now + 5 * day).size(), 0); // valid for a short time on purpose
        UPDRAFT_COMPARE(ending(alex, 9, now + 7 * day).size(), 1);
        UPDRAFT_COMPARE(ending(server, 9, now + 7 * day).size(), 0);
    }

    // Nobody's key is needed for it, and this computer's copy is what the server published.
    void theServerApprovesARolloutAndItsRecall()
    {
        Approvals b;
        b.openApprovals();
        b.admitServer();
        Publishing publishing;
        publishing.setCopies(b.files.filePath("policies"));
        RolloutPlans plans(&b.client, b.files.filePath("plans"));
        plans.setPublishing(&publishing);
        b.core.follow(&publishing);
        b.core.follow(&plans);
        b.desk()->setPublishing(&publishing);
        b.desk()->setRolloutPlans(&plans);
        UPDRAFT_TRY(publishing.byServer(), 10000);

        for (int i = 0; i < 4; ++i)
        {
            b.report(
                R"({"type":"state","machine":")" + std::string(15, 'a') + std::to_string(i) +
                R"(","products":[{"product":"app","installed":"1.0.0","channel":"stable","install_mode":"auto"}]})");
        }

        const Json first = Json(Json::Array
        {
            Json().set("do", "promote").set("product", "app").set("channel", "stable").set("version", "1.0.0")
        });
        bool started = false;
        b.client.request("POST", "/admin/policy",
                         QByteArray::fromStdString(Json().set("base", "").set("changes", first).dump()),
                         [&](int status, const QJsonObject&)
                         {
                             started = status == 200;
                         });
        UPDRAFT_TRY(started, 5000);
        b.client.refresh();
        UPDRAFT_TRY(b.client.machines().size() == 4, 10000);
        QString copied = "?";
        publishing.bringUpToDate(
            [&](const QString& why)
            {
                copied = why;
            });
        UPDRAFT_TRY(copied != "?", 10000);
        UPDRAFT_COMPARE(copied, QString());

        rollout::Plan p = plans.fresh();
        p.name = "App 1.1";
        p.rings = { *rollout::PlanCodec::ringFromText("everyone,soak=0m,max-failures=20%,min-results=3") };
        REQUIRE(p.version);
        p.version->product = "app";
        p.version->version = "1.1.0";
        REQUIRE(plans.save(p));
        const QString id = QString::fromStdString(p.id);
        UPDRAFT_TRY(plans.view(id) && plans.view(id)->seen, 10000);
        const auto policy = [&]
        {
            return publish::PolicyFile::read(b.updates() + "/channels.json", nullptr).value_or(publish::PolicyFile{});
        };

        const auto agree = [&]
        {
            UPDRAFT_TRY(QuickLook::item(b.w(), "byServer"), 10000);
            REQUIRE(!QuickLook::item(b.w(), "keyFile"));
            b.click("yes");
        };

        plans.askApprove(id);
        agree();
        UPDRAFT_TRY(b.told("is approved by the fleet server and published"), 10000);
        UPDRAFT_COMPARE(Policy::fromJson(policy().json)->products.at("app").channels.at("stable").version.toString(),
                        std::string("1.1.0"));
        UPDRAFT_COMPARE(plans.view(id)->plan.approvedRings.back().policySerial,
                        std::int64_t(publish::PolicyPublisher::serial(policy())));
        UPDRAFT_COMPARE(publish::PolicyFile::read(publishing.workingCopy().toStdString(), nullptr)->json,
                        policy().json);
        UPDRAFT_TRY(!QuickLook::item(b.w(), "byServer"), 5000);
        // The server recalls it at one click, but machines go back only with a person's key.
        plans.askRecall(id);
        UPDRAFT_TRY(QuickLook::item(b.w(), "withoutKey"), 10000);
        REQUIRE(QuickLook::item(b.w(), "keyFile"));
        QuickLook::snapBoth(b.w(), "recall_without_key");
        b.click("yes");
        UPDRAFT_TRY(b.told("Machines on it keep it until a person approves"), 10000);
        REQUIRE(Policy::fromJson(policy().json)->products.at("app").recalled.count("1.1.0") == 1);
        REQUIRE(Policy::fromJson(policy().json)->stepBacks.empty());
        UPDRAFT_TRY(!QuickLook::item(b.w(), "withoutKey"), 5000);
        std::string why;
        REQUIRE_MESSAGE(KeyRing::shared().add(b.alex.secretKey, &why), why);
        plans.askRecall(id); // once more, now with the saved key
        UPDRAFT_TRY(QuickLook::enabled(b.w(), "yes"), 10000);
        REQUIRE(!QuickLook::item(b.w(), "withoutKey"));
        b.click("yes");
        UPDRAFT_TRY(b.told("Machines on it go back at their next check"), 10000);
        const auto after = Policy::fromJson(policy().json);
        REQUIRE(after->stepBacks.size() == 1);
        const Trust trust = b.known().accounts.empty() ? Trust() : keys::KnownFleet::shared().trust();
        UPDRAFT_COMPARE(GoingBack(trust, *after, "server-berlin", std::string(32, 'a'), base::Time::now())
                            .allowed(ResolveContext{ "app" }, "1.1.0", "1.0.0", {}),
                        true);
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        plans.setAsk({}); // it asked with the window's sheets
    }

    // The code is asked for where the server wants it, and what was asked goes on by itself.
    void theServerAsksForACode()
    {
        Approvals b;
        b.openApprovals();
        b.admitServer();
        const Json one = Json(Json::Array
        {
            Json().set("do", "promote").set("product", "app").set("channel", "stable").set("version", "1.0.0")
        });
        std::vector<int> answers;
        const auto ask = [&]
        {
            b.client.request("POST", "/admin/policy",
                             QByteArray::fromStdString(Json().set("base", "").set("changes", one).dump()),
                             [&](int status, const QJsonObject&)
                             {
                                 answers.push_back(status);
                             });
        };

        b.s.clock += 3600;
        ask();
        UPDRAFT_TRY(QuickLook::item(b.w(), "confirmCode"), 5000);
        b.type("confirmCode", "000000");
        b.click("yes");
        UPDRAFT_TRY(QuickLook::text(b.w(), "confirmProblem").contains("wrong"), 5000);
        covered(b, "confirmCode", "123 456");
        QuickLook::snapBoth(b.w(), "confirm-code");
        b.click("no"); // then it was refused, and nothing happened
        UPDRAFT_TRY_COMPARE(answers, std::vector<int>{ 403 }, 5000);
        ask();
        UPDRAFT_TRY(QuickLook::item(b.w(), "confirmCode"), 5000);
        ask(); // the second waits for the same code
        test::Wait::wait(300);
        b.type("confirmCode", QString::fromStdString(b.s.freshCode("alice")));
        b.click("yes");
        UPDRAFT_TRY(answers.size() == 3, 10000);
        UPDRAFT_COMPARE(
            answers,
            (std::vector<int>{ 403, 200, 409 })); // both were sent again; the policy was another one for the second
        UPDRAFT_TRY(!QuickLook::item(b.w(), "confirmCode"), 5000);
        // Signed out meanwhile: it isn't sent for whoever comes next.
        b.s.clock += 3600;
        ask();
        UPDRAFT_TRY(QuickLook::item(b.w(), "confirmCode"), 5000);
        b.core.session()->signOut();
        UPDRAFT_TRY(answers.size() == 4, 5000);
        UPDRAFT_COMPARE(answers.back(), 403);
    }

    void onlyAnAdminLoadsAndRenews()
    {
        for (const bool admin : { false, true })
        {
            Approvals b(20);
            KeyRing::use(std::make_unique<KeyRing>(std::make_shared<Lasting>(), b.at("keys.json")));
            std::string why;
            REQUIRE_MESSAGE(KeyRing::shared().saveRootKey(b.fleet.rootPair.secretKey, true, &why), why);
            b.ask(Renewal::make("alex", b.alexNext.secretKey, b.alex.secretKey));
            int loads = 0;
            QObject::connect(b.approvers()->work(), &ApprovalsDesk::changed, &b.core,
                             [&]
                             {
                                 ++loads;
                             });

            if (admin)
            {
                b.enterTwice("alice");
            }
            else
            {
                b.enter("vera");
            }

            UPDRAFT_TRY(!b.desk()->overview()->warnings().isEmpty(), 10000);
            b.desk()->certificates()->look(base::Time::now());

            if (admin)
            {
                UPDRAFT_TRY(b.known().find("alex")->certificates.size() == 2, 15000);
            }
            else
            {
                test::Wait::wait(500);
            }

            if (!admin)
            {
                REQUIRE((loads == 0 && !b.approvers()->work()->round() &&
                         b.known().find("alex")->certificates.size() == 1));
            }

            REQUIRE(!b.known().find("server-berlin")); // a new account still takes a person
            KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        }
    }

    // The server only passes requests on: one that proves nothing says so, and one can be turned down.
    void whatIsNotProvenIsSaidToBeSo()
    {
        Approvals b;
        b.ask(Renewal::make("alex", Crypto::generateKeyPair().secretKey, {}));
        b.openApprovals();
        UPDRAFT_TRY_COMPARE(b.waitsAs("alex"), QString("Not proven"), 10000);
        REQUIRE(!QuickLook::enabled(b.w(), "renewAll"));
        b.pick("alex");
        b.click("grant");
        UPDRAFT_TRY(b.approvers()->root()->warning().contains("does not prove that it comes from alex"), 5000);
        const auto& waiting = b.approvers()->work()->round()->requests;
        const auto one = std::find_if(waiting.begin(), waiting.end(),
                                      [](const Renewal& r)
                                      {
                                          return r.account() == "alex";
                                      });
        REQUIRE(one != waiting.end());
        const QString shown = b.approvers()->root()->summary();
        REQUIRE_MESSAGE((shown.contains(QString::fromStdString(one->fingerprint().substr(58))) &&
                         !shown.contains(QString::fromStdString(one->fingerprint().substr(0, 8)))),
                        qPrintable(shown));
        REQUIRE(b.approvers()->root()->asksPrint());
        b.click("no");
        UPDRAFT_TRY(!QuickLook::item(b.w(), "rootSummary"), 5000);
        b.click("turnDown");
        UPDRAFT_TRY(b.waitsAs("alex").isEmpty() && b.told("The request is gone."), 10000);
    }

    // Somebody has the key Alex uses now, and asks with it: a proof decides nothing between two.
    void aProvenRivalIsReadOutToo()
    {
        Approvals b(20);
        const std::string mine = Renewal::make("alex", b.alexNext.secretKey, b.alex.secretKey),
                          theirs = Renewal::make("alex", Crypto::generateKeyPair().secretKey, b.alex.secretKey);
        b.ask(mine);
        b.ask(theirs);
        b.openApprovals();
        UPDRAFT_TRY_COMPARE(b.waitsAs("alex"), QString("Another key waits under this name"), 10000);
        b.approvers()->setChosen("ask:" + QString::fromStdString(Renewal::parse(theirs, nullptr)->fingerprint()));
        b.click("grant");
        UPDRAFT_TRY(QuickLook::item(b.w(), "readOut"), 5000);
        REQUIRE(b.approvers()->root()->warning().contains("may be a thief's"));
        b.type("readOut", QString::fromStdString(KeyFingerprint::of(b.alexNext.publicKey))); // what Alex reads out
        REQUIRE((!QuickLook::enabled(b.w(), "yes") &&
                 b.approvers()->root()->printProblem().contains("not the key that waits")));
        b.click("no");
        UPDRAFT_COMPARE(b.known().find("alex")->certificates.size(), std::size_t(1));
    }

    // It proved itself when the question came up, and the list is read again before it is granted.
    void aRivalThatComesInBetweenStopsIt()
    {
        TrustFolder t(20);
        std::string why;
        certs::RenewalRound round;
        round.json = t.fleet.json();
        round.signature = t.fleet.sig();
        const auto add = [&](const std::string& secret)
        {
            round.requests.push_back(*Renewal::parse(Renewal::make("alex", secret, t.alex.secretKey), &why));
        };

        add(t.alexNext.secretKey);
        const TrustFile file = *t.fleet.trust().file();
        const auto change = ApproverChange::renew(round.requests[0], *file.find("alex"),
                                                  Renewal::states(round.requests, file)[0], true);
        REQUIRE(change.readOut.empty());
        const auto edited = [&]
        {
            auto e = round.edit(*certs::Issuer::with(t.fleet.root.front(), t.fleet.rootPair.secretKey, &why),
                                t.fleet.trust(), &why);
            REQUIRE_MESSAGE(e, why);
            return change.edit(*e, round);
        };

        UPDRAFT_COMPARE(edited(), std::string());
        add(Crypto::generateKeyPair().secretKey);
        REQUIRE(base::Text::contains(edited(), "another key waits"));
    }

    // A key made on this computer: whoever sits here is its owner.
    void anOwnKeyNeedsNoReadingOut()
    {
        const auto mine = Crypto::generateKeyPair();
        std::string why;
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        RootKeyForm f;

        ApproverChange c
        {
            "Grant alex",
            {},
            {},
            "Grant",
            {},
            {}
        };

        c.readOut = KeyFingerprint::of(mine.publicKey);
        f.ask(c, [](const std::string&) {});
        REQUIRE(f.asksPrint());
        f.close();
        REQUIRE_MESSAGE(KeyRing::shared().add(mine.secretKey, &why), why);
        f.ask(c, [](const std::string&) {});
        REQUIRE(!f.asksPrint());
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    // While it is here the overview says so; the only copy can be copied, and nothing else.
    void theOverviewSaysThatTheRootIsHere()
    {
        Approvals b;
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<Lasting>(), b.at("keys.json")));
        std::string why;
        auto now = base::Time::now();
        KeyRing::shared().setClock(
            [&now]
            {
                return now;
            });
        b.enterTwice("alice");
        b.desk()->setPlace(ConsoleDesk::Overview);
        SavedRoot* root = b.desk()->savedRoot();
        root->look();
        QuickLook::settle();
        REQUIRE((root->text().isEmpty() && !QuickLook::item(b.w(), "rootKeptAct")));
        REQUIRE_MESSAGE(KeyRing::shared().saveRootKey(b.fleet.rootPair.secretKey, false, &why), why);
        now += std::chrono::hours(24) * 40;
        root->look();
        UPDRAFT_TRY(QuickLook::item(b.w(), "rootKeptAct"), 5000);
        REQUIRE((!root->copied() && root->text().contains("only known copy") &&
                 KeyRing::shared().hasRootKey(b.fleet.rootPair.publicKey)));
        b.look("overview-root-only-copy");
        REQUIRE(!KeyRing::shared().removeRootKey(&why));
        const QString copy = QString::fromStdString(b.at("copy.key"));
        root->setPick(
            [&]
            {
                return copy;
            });
        b.click("rootKeptAct");
        REQUIRE((root->copied() && root->problem().isEmpty() && root->text().contains("30 more days")));
        b.look("overview-root-saved");
        b.click("rootKeptAct");
        REQUIRE(b.sure().contains("copy"));
        b.say("no");
        REQUIRE(KeyRing::shared().savedRoot());
        now += std::chrono::hours(24) * 31;
        b.desk()->certificates()->look(base::Time::now());
        REQUIRE((root->text().isEmpty() && !KeyRing::shared().savedRoot()));
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    // On a computer that follows another root, nothing the server says about anybody counts as checked.
    void aListThisComputerCannotCheckSaysSo()
    {
        Approvals b(20);
        b.ask(Renewal::make("alex", b.alexNext.secretKey, b.alex.secretKey));
        test::ThisComputer::forget();
        b.openApprovals();
        UPDRAFT_TRY_COMPARE(b.waitsAs("alex"), QString("Renewal, not checked"), 10000);
        REQUIRE(b.approvers()->doubt().contains("no root certificate"));
        REQUIRE((!QuickLook::enabled(b.w(), "renewAll") &&
                 b.approvers()->whyNotRenew().contains("Choose the root certificate in Settings first.")));
        b.look("accounts-19-not-checked");
        const TestFleet other;
        test::ThisComputer::know(other);
        b.accounts()->load();
        UPDRAFT_TRY(b.approvers()->doubt().contains("did not vouch"), 10000);
        b.pick("alex");
        b.click("grant");
        UPDRAFT_TRY(b.approvers()->root()->warning().contains("did not vouch") &&
                        b.approvers()->root()->warning().contains("does not prove"),
                    5000);
        b.click("no");
        UPDRAFT_COMPARE(b.waitsAs("alex"), QString("Renewal, not checked"));
    }

    void theRootCanStayOnAnotherComputer()
    {
        Approvals b(20);
        b.ask(Renewal::make("alex", b.alexNext.secretKey, b.alex.secretKey));
        b.openApprovals();
        UPDRAFT_TRY_COMPARE(b.waitsAs("alex"), QString("Renewal, proven"), 10000);
        const QString out = QString::fromStdString(b.at("requests.json")),
                      back = QString::fromStdString(b.at("answer.json"));
        b.approvers()->setPick(
            [&](bool save)
            {
                return save ? out : back;
            });
        b.click("saveRequests");
        REQUIRE(b.told("updraftctl cert renew"));
        const std::string carried = *Fs::readFile(out.toStdString(), certs::RenewalRound::kMaxBytes);
        REQUIRE(!base::Text::contains(carried, Crypto::toBase64(b.alex.secretKey)));
        std::string why;
        const auto round = certs::RenewalRound::parse(*Json::parse(carried), &why);
        REQUIRE_MESSAGE(round, why);
        auto e = round->edit(*certs::Issuer::with(b.fleet.root.front(), b.fleet.rootPair.secretKey, &why),
                             certs::Certificate::trustIn(b.fleet.root.front()), &why);
        UPDRAFT_COMPARE(round->renewAll(&*e, ApprovalsDesk::validity()).renewed, std::vector<std::string>{ "alex" });
        REQUIRE(Fs::writeFileAtomic(back.toStdString(), "{}"));
        b.click("openAnswer");
        REQUIRE(b.told("not the answer"));
        REQUIRE(Fs::writeFileAtomic(back.toStdString(),
                                    round->answer(*e->finish(base::Time::now(), &why), round->roots).dump()));
        b.click("openAnswer");
        UPDRAFT_TRY(b.known().find("alex")->certificates.size() == 2, 10000);
    }

    // ---- one's own account

    void whatIsOwedIsSettledRightAfterSigningIn()
    {
        World world;
        world.s.add("ruth", Role::Admin, true);
        REQUIRE(world.s
                    .admin(
                        [](accounts::AccountAdmin& a)
                        {
                            return a.setSettings({ { "require_2fa_admin", true } }, {});
                        })
                    .empty());
        world.core.session()->askToSignIn(world.url());
        UPDRAFT_TRY(QuickLook::item(world.w(), "password"), 5000);
        test::Wait::wait(60);
        world.type("user", "ruth");
        world.type("password", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "currentPassword") && !QuickLook::item(world.w(), "password"), 10000);
        UPDRAFT_TRY_COMPARE(world.focused(), QString("currentPassword"), 5000);
        world.type("currentPassword", AccountsServer::kPassword);
        world.type("newPassword", "words of my own");
        world.type("newPasswordAgain", "words of my own!");
        REQUIRE(!QuickLook::enabled(world.w(), "goOn"));
        world.look("my-account-1-choose-password");
        world.type("newPasswordAgain", "words of my own");
        world.click("goOn");
        UPDRAFT_TRY_COMPARE(world.me()->step(), int(MyAccountDesk::Factor), 10000); // the next thing, in the same sheet
        world.type("myPassword", "words of my own");
        world.press(Qt::Key_Return);
        UPDRAFT_TRY_COMPARE(world.me()->step(), int(MyAccountDesk::FactorKey), 10000);
        const std::string secret = base::Base32::decode(world.me()->key().toStdString()).value();
        world.click("copyLink");
        REQUIRE(QGuiApplication::clipboard()->text().startsWith("otpauth:"));
        world.type("myCode", "123123");
        world.click("goOn");
        UPDRAFT_TRY(QuickLook::item(world.w(), "myProblem"), 5000);
        covered(world, "factorKey", "AAAA BBBB CCCC DDDD EEEE FFFF GGGG HHHH");
        world.look("my-account-2-second-factor");
        world.type("myCode", QString::fromStdString(world.s.code(secret)));
        world.click("goOn");
        UPDRAFT_TRY(QuickLook::item(world.w(), "recoveryCodes"), 10000);
        UPDRAFT_COMPARE(int(world.me()->codes().split('\n').size()), 10);
        REQUIRE(!QuickLook::enabled(world.w(), "goOn")); // not before they say the codes are kept
        world.press(Qt::Key_Escape);
        REQUIRE(QuickLook::item(world.w(), "recoveryCodes"));
        covered(world, "recoveryCodes", QStringList(10, "xxxx-xxxx-xxxx-xxxx").join('\n'));
        world.look("my-account-3-recovery-codes");
        world.click("keptCodes");
        world.click("goOn");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "recoveryCodes"), 5000);
        UPDRAFT_COMPARE(world.me()->codes() + world.me()->key(), QString());
        UPDRAFT_TRY(world.client.connected() && world.core.session()->session()->owes.empty() && world.desk()->admin(),
                    10000);

        for (const QString& t : world.said)
        {
            REQUIRE(!t.contains(QString::fromStdString(secret)));
        }
    }

    // No key or code gets into a picture, not even one of a test.
    static void covered(const World& world, const QString& name, const QString& with)
    {
        QuickLook::item(world.w(), name)->setProperty("text", with);
    }

    void notNowIsAnAnswer()
    {
        World world;
        world.s.add("ruth", Role::Viewer, true);
        world.core.session()->askToSignIn(world.url());
        UPDRAFT_TRY(QuickLook::item(world.w(), "password"), 5000);
        test::Wait::wait(60);
        world.type("user", "ruth");
        world.type("password", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "putAway") && !QuickLook::item(world.w(), "password"), 10000);
        world.click("putAway");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "currentPassword"), 5000);
        world.core.session()->identify();
        test::Wait::wait(300);
        REQUIRE(!QuickLook::item(world.w(), "currentPassword")); // asked once
    }

    void myAccount()
    {
        World world;
        world.s.signIn("vera");
        world.enter("vera");
        world.click("account");
        world.click("myAccount");
        UPDRAFT_TRY(QuickLook::item(world.w(), "whoIAm") && world.me()->sessions()->count() == 2, 5000);
        REQUIRE(world.me()->how().contains("recommended"));

        for (const QVariantMap& row : world.me()->sessions()->rows()->rows())
        {
            const QString name = "end-" + row.value("key").toString();
            UPDRAFT_COMPARE(QuickLook::enabled(world.w(), name), !row.value("text").toString().contains("(this one)"));

            if (QuickLook::enabled(world.w(), name))
            {
                world.click(name);
                break;
            }
        }

        UPDRAFT_TRY(world.me()->sessions()->count() == 1, 5000);
        world.look("my-account-4");

        const std::string before = world.client.token();
        world.click("changePassword");
        UPDRAFT_TRY_COMPARE(world.focused(), QString("currentPassword"), 5000);
        world.type("currentPassword", "not my password");
        world.type("newPassword", "words of my own");
        world.type("newPasswordAgain", "words of my own");
        world.click("yes");
        UPDRAFT_TRY(QuickLook::text(world.w(), "myProblem").contains("wrong"), 5000);
        world.type("currentPassword", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY(world.client.token() != before && QuickLook::item(world.w(), "whoIAm"), 10000);
        UPDRAFT_COMPARE(fleet_client::SavedSession::token(world.store, world.s.base()).value(), world.client.token());
        REQUIRE(world.told("Password changed."));

        // which key is one's own: checked as it is typed, or worked out from the file
        UPDRAFT_TRY_COMPARE(world.focused(), QString("changePassword"), 5000);
        world.type("myFingerprint", "abc");
        REQUIRE((!world.me()->fingerprintProblem().isEmpty() && !QuickLook::enabled(world.w(), "saveFingerprint")));
        const auto pair = Crypto::generateKeyPair();
        const QString file = world.dir.filePath("mine.key");
        REQUIRE(Fs::writeFileAtomic(file.toStdString(), Crypto::toBase64(pair.secretKey)));
        world.me()->setPick(
            [file]
            {
                return file;
            });
        world.click("fromKeyFile");
        UPDRAFT_COMPARE(world.me()->fingerprint(), QString::fromStdString(KeyFingerprint::of(pair.publicKey)));
        world.click("saveFingerprint");
        UPDRAFT_TRY(world.core.session()->session()->operatorKey == KeyFingerprint::of(pair.publicKey), 5000);
        world.click("putAway");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "whoIAm"), 5000);
        REQUIRE(!world.core.session()->ended());
    }

    void aSecondFactorComesAndGoes()
    {
        World world;
        world.enter("vera");
        world.desk()->showAccount();
        UPDRAFT_TRY(QuickLook::item(world.w(), "changeFactor"), 5000);
        world.click("changeFactor");
        UPDRAFT_TRY(QuickLook::item(world.w(), "myPassword"), 5000);
        world.click("no"); // back, not away
        UPDRAFT_TRY(QuickLook::item(world.w(), "whoIAm"), 5000);
        world.click("changeFactor");
        world.type("myPassword", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "factorKey"), 5000);
        const std::string secret = base::Base32::decode(world.me()->key().toStdString()).value();
        world.type("myCode", QString::fromStdString(world.s.code(secret)));
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "recoveryCodes"), 5000);
        const QString first = world.me()->codes();
        world.click("keptCodes");
        world.click("goOn");
        UPDRAFT_TRY(QuickLook::item(world.w(), "newCodes") && world.me()->how().contains("10 recovery codes left."),
                    5000);
        world.click("newCodes");
        world.type("myPassword", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "recoveryCodes"), 5000);
        REQUIRE(world.me()->codes() != first);
        const QString code = world.me()->codes().split('\n').first();
        world.click("keptCodes");
        world.click("goOn");
        UPDRAFT_TRY(QuickLook::item(world.w(), "changeFactor"), 5000);
        world.click("changeFactor");
        UPDRAFT_TRY(QuickLook::item(world.w(), "myCode"), 5000);
        world.look("my-account-5-turn-off");
        world.type("myPassword", AccountsServer::kPassword);
        world.type("myCode", code);
        world.click("yes");
        UPDRAFT_TRY(QuickLook::item(world.w(), "whoIAm") && !world.me()->secondFactor(), 10000);
        REQUIRE((world.told("The second factor is off.") && world.client.connected()));
    }

    // Somebody signs out, or is signed out, while it is open.
    // ---- keys for programs

    void anAccessKeyIsMadeShownOnceAndEnded()
    {
        World world(
            [](AccountsServer& server)
            {
                server.options().mcp = true;
            });
        world.enter("vera");
        world.desk()->showAccount();
        world.click("accessKeys");
        AccessKeysDesk* keys = world.desk()->accessKeys();
        UPDRAFT_TRY_COMPARE(keys->state(), int(AccessKeysDesk::Empty), 5000);
        UPDRAFT_COMPARE(keys->note(), QString());
        world.look("access-keys-1-none");

        world.click("newAccessKey");
        UPDRAFT_TRY_COMPARE(world.focused(), QString("keyName"), 5000);
        REQUIRE((!QuickLook::enabled(world.w(), "yes") && !QuickLook::enabled(world.w(), "scope-read") &&
                 !QuickLook::enabled(world.w(), "scope-approve"))); // a viewer's key never signs
        UPDRAFT_COMPARE(keys->scopes()->rows()[keys->scopes()->rowOf("approve")].value("hint").toString(),
                        QString("Your role can't do this."));
        world.type("keyName", QString(41, 'x'));
        REQUIRE(!keys->nameProblem().isEmpty());
        world.type("keyName", "Claude on my laptop");
        world.type("keyPassword", "not my password");
        world.look("access-keys-2-new");
        world.click("yes");
        UPDRAFT_TRY(!keys->refused().isEmpty(), 10000);
        UPDRAFT_COMPARE(keys->step(), int(AccessKeysDesk::New));
        world.type("keyPassword", AccountsServer::kPassword);
        world.click("yes");
        UPDRAFT_TRY_COMPARE(keys->step(), int(AccessKeysDesk::Made), 10000);
        const QString secret = keys->secret();
        REQUIRE(secret.startsWith("updraft_key_"));
        REQUIRE(!QuickLook::enabled(world.w(), "leaveKeys")); // not before it is kept
        world.press(Qt::Key_Escape);
        REQUIRE(QuickLook::item(world.w(), "keySecret"));
        world.look("access-keys-3-made");
        keys->empty(); // as after signing out: the only copy stays
        UPDRAFT_COMPARE(keys->secret(), secret);
        world.click("copyCommand");
        const QString command = QGuiApplication::clipboard()->text();
        REQUIRE((command.contains(secret) && command.contains(QString::fromStdString(world.s.base()) + "/mcp")));
        world.click("keptKey");
        world.click("leaveKeys");
        UPDRAFT_TRY(keys->rows()->count() == 1, 5000);
        UPDRAFT_COMPARE(keys->secret(), QString());
        const QVariantMap row = keys->rows()->rows().first();
        const QString line = row.value("line").toString(), end = "endKey-" + row.value("key").toString();
        REQUIRE((line.contains("read") && line.contains("never used") && !line.contains("vera")));
        world.look("access-keys-4-list");

        const auto answers = [&]
        {
            return test::Fetch::
                run("POST", world.s.base() + "/mcp", secret.toStdString(),
                    R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"t","version":"1"}}})")
                    .status;
        };

        UPDRAFT_COMPARE(answers(), 200);
        world.click(end);
        REQUIRE(world.sure().contains("refused from then on"));
        world.say("no");
        UPDRAFT_COMPARE(answers(), 200);
        world.click(end);
        world.say("yes");
        UPDRAFT_TRY_COMPARE(keys->state(), int(AccessKeysDesk::Empty), 5000);
        UPDRAFT_COMPARE(answers(), 401);
    }

    void aConnectedProgramIsListedAndDisconnected()
    {
        World world(
            [](AccountsServer& server)
            {
                server.options().mcp = true;
                server.options().mcpSignIn = "http://127.0.0.1:9";
            });
        world.s.server().exclusively(
            [&]
            {
                accounts::ClientGrant g;
                g.account = world.s.server().accounts().store().byName("vera")->id;
                g.client = "https://client.example/c.json";
                g.name = "Helper (client.example)";
                g.backTo = "127.0.0.1";
                g.method = "password";
                g.scopes = { accounts::KeyScope::Read };
                g.created = g.lastUsed = world.s.clock;
                g.expires = g.created + accounts::ClientGrant::kLongest;
                REQUIRE(world.s.server().accounts().clients().store().add(g) != "");
            });
        world.enter("vera");
        world.desk()->showAccount();
        world.click("accessKeys");
        AccessKeysDesk* keys = world.desk()->accessKeys();
        UPDRAFT_TRY(keys->rows()->count() == 1, 5000);
        const QVariantMap row = keys->rows()->rows().first();
        REQUIRE((row.value("text").toString() == "Helper (client.example)" &&
                 row.value("line").toString().startsWith("signed in, back to 127.0.0.1")));
        world.look("access-keys-6-connected");
        world.click("copySignIn");
        UPDRAFT_COMPARE(QGuiApplication::clipboard()->text(),
                        QString("claude mcp add --transport http updraft \"http://127.0.0.1:9/mcp\""));
        // a server that writes a command of its own into the one people paste
        world.desk()->core()->client()->setReader(
            [](const std::string& path, base::Json a)
            {
                return path == "/admin/access-keys" ? a.set("sign_in_at", "https://h/mcp\"; echo x; \"") : a;
            });
        keys->load();
        UPDRAFT_TRY(keys->signInAt().isEmpty(), 5000);
        world.desk()->core()->client()->setReader({});
        world.click("endKey-" + row.value("key").toString());
        REQUIRE(world.sure().contains("signs in for it again"));
        world.say("yes");
        UPDRAFT_TRY_COMPARE(keys->state(), int(AccessKeysDesk::Empty), 5000);
        world.s.server().exclusively(
            [&]
            {
                REQUIRE(world.s.server().accounts().clients().store().of("").empty());
            });
    }

    void anAdminSeesAllAccessKeysAndSwitchesThemOff()
    {
        World world;
        const auto made = world.s.call("POST", "/admin/access-keys", world.s.token("vera"),
                                       Json()
                                           .set("password", AccountsServer::kPassword)
                                           .set("name", "Vera's helper")
                                           .set("scopes", Json(Json::Array{ Json("read") }))
                                           .set("days", 30));
        REQUIRE_MESSAGE(made.status == 200, made.text);
        world.enter("alice");
        world.open();
        world.click("allAccessKeys");
        AccessKeysDesk* keys = world.desk()->accessKeys();
        UPDRAFT_TRY(keys->rows()->count() == 1, 5000);
        REQUIRE(keys->rows()->rows().first().value("line").toString().startsWith("vera"));
        REQUIRE(keys->note().contains("--mcp")); // the server was not started with it
        world.look("access-keys-5-admin");
        world.click("newAccessKey");
        const auto ticked = [&](const char* scope)
        {
            return keys->scopes()->rows()[keys->scopes()->rowOf(scope)].value("ticked").toBool();
        };

        for (const char* scope : { "private", "change", "approve" })
        {
            REQUIRE(
                (QuickLook::enabled(world.w(), QString("scope-") + scope) && !ticked(scope))); // nothing more by itself
        }

        world.click("scope-approve");
        REQUIRE(ticked("approve"));
        world.click("no");
        world.click("leaveKeys");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "newAccessKey"), 5000);
        world.click("rule-access_keys");
        world.click("applyPolicy");
        REQUIRE(world.sure().contains("No access key and no connected program works"));
        world.say("yes");
        UPDRAFT_TRY(!world.accounts()->policy()->rows().last().value("ticked").toBool() && world.told("Saved."), 5000);
    }

    void itGoesAwayWithTheSession()
    {
        World world;
        world.enter("vera");
        world.desk()->showAccount();
        UPDRAFT_TRY(QuickLook::item(world.w(), "whoIAm"), 5000);
        world.desk()->signOut();
        UPDRAFT_TRY(!QuickLook::item(world.w(), "whoIAm"), 5000);
    }
};

UPDRAFT_CASE(TstAccountsQuick, aFormChecksAsTheServerDoes)
UPDRAFT_CASE(TstAccountsQuick, rightsFollowTheKind)
UPDRAFT_CASE(TstAccountsQuick, automationNeedsItsMachines)
UPDRAFT_CASE(TstAccountsQuick, automationSaysHowFarItReaches)
UPDRAFT_CASE(TstAccountsQuick, otherRightsLeaveTheMachinesAlone)
UPDRAFT_CASE(TstAccountsQuick, automationIsRenewedOneByOne)
UPDRAFT_CASE(TstAccountsQuick, theRootsKeyIsAskedForEachTime)
UPDRAFT_CASE(TstAccountsQuick, onlyAnAdminWhoIsAPersonGetsThere)
UPDRAFT_CASE(TstAccountsQuick, anAccountIsMadeAndHandedOver)
UPDRAFT_CASE(TstAccountsQuick, aRoleIsAppliedOnlyAfterItIsSaidWhatEnds)
UPDRAFT_CASE(TstAccountsQuick, theLastAdminStays)
UPDRAFT_CASE(TstAccountsQuick, aPasswordAndASecondFactorAreReset)
UPDRAFT_CASE(TstAccountsQuick, aSessionIsEndedOrSaysWhyNot)
UPDRAFT_CASE(TstAccountsQuick, theRulesForSigningInAreAppliedTogether)
UPDRAFT_CASE(TstAccountsQuick, aCompanySignInIsLinked)
UPDRAFT_CASE(TstAccountsQuick, whatIsNotThereSaysSo)
UPDRAFT_CASE(TstAccountsQuick, withoutAMouse)
UPDRAFT_CASE(TstAccountsQuick, atTheSmallestSize)
UPDRAFT_CASE(TstAccountsQuick, provenRenewalsAreGrantedAtOnce)
UPDRAFT_CASE(TstAccountsQuick, whoIsBehindIsShown)
UPDRAFT_CASE(TstAccountsQuick, aShortCertificateStaysShort)
UPDRAFT_CASE(TstAccountsQuick, aNewAccountIsGrantedOnlyAfterComparing)
UPDRAFT_CASE(TstAccountsQuick, automationIsGrantedStoppedAndTurnedOnAgain)
UPDRAFT_CASE(TstAccountsQuick, aStolenKeyIsReplaced)
UPDRAFT_CASE(TstAccountsQuick, whatEndsIsShownAndToldOnce)
UPDRAFT_CASE(TstAccountsQuick, aRootKeptHereRenewsByItself)
UPDRAFT_CASE(TstAccountsQuick, whatEndsIsNamedInTime)
UPDRAFT_CASE(TstAccountsQuick, theServerApprovesARolloutAndItsRecall)
UPDRAFT_CASE(TstAccountsQuick, theServerAsksForACode)
UPDRAFT_CASE(TstAccountsQuick, onlyAnAdminLoadsAndRenews)
UPDRAFT_CASE(TstAccountsQuick, whatEndsWithinAWeekIsUrgent)
UPDRAFT_CASE(TstAccountsQuick, whatIsNotProvenIsSaidToBeSo)
UPDRAFT_CASE(TstAccountsQuick, aListThisComputerCannotCheckSaysSo)
UPDRAFT_CASE(TstAccountsQuick, aProvenRivalIsReadOutToo)
UPDRAFT_CASE(TstAccountsQuick, aRivalThatComesInBetweenStopsIt)
UPDRAFT_CASE(TstAccountsQuick, anOwnKeyNeedsNoReadingOut)
UPDRAFT_CASE(TstAccountsQuick, theOverviewSaysThatTheRootIsHere)
UPDRAFT_CASE(TstAccountsQuick, theRootCanStayOnAnotherComputer)
UPDRAFT_CASE(TstAccountsQuick, whatIsOwedIsSettledRightAfterSigningIn)
UPDRAFT_CASE(TstAccountsQuick, notNowIsAnAnswer)
UPDRAFT_CASE(TstAccountsQuick, myAccount)
UPDRAFT_CASE(TstAccountsQuick, aSecondFactorComesAndGoes)
UPDRAFT_CASE(TstAccountsQuick, anAccessKeyIsMadeShownOnceAndEnded)
UPDRAFT_CASE(TstAccountsQuick, aConnectedProgramIsListedAndDisconnected)
UPDRAFT_CASE(TstAccountsQuick, anAdminSeesAllAccessKeysAndSwitchesThemOff)
UPDRAFT_CASE(TstAccountsQuick, itGoesAwayWithTheSession)
