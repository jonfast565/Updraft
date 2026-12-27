// Sending a command from the console, without its window: what each step needs, who is reached, what has to be agreed to,
// and what arrives at a real in-process fleet server.
#include "../support/FleetServerTest.h"
#include "FleetServer.h"
#include "Fetch.h"
#include "Test.h"
#include "Operators.h"
#include "ThisComputer.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet_ui/SendDesk.h"
#include "updraft/fleet_ui/SentCommand.h"
#include "updraft/fleet_ui/SendForms.h"
#include "updraft/fleet_ui/TimesForm.h"
#include "updraft/secret_store/SecretStore.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using fleet::CommandAction;
using keys::KeyRing;
using test::Operator;
using test::Operators;

namespace
{

const QString kLab = "0123456789abcdef", kLobby = "fedcba9876543210";

struct World
{
    Operator alex{ "Alex", { "message", "install", "restart", "packages", "check-now", "uninstall" } },
        sam{ "Sam", { "install" } };
    test::ThisComputer here; // knows no fleet yet
    test::TestFleet fleet;
    QTemporaryDir dir;
    FleetServer server
    {
        [this]
        {
            FleetServer::Options o;
            o.adminToken = "admin";
            o.rootFile =
                file("root.pem", QByteArray::fromStdString(fleet.root.front().pem())).toStdString();
            o.updates.folder = dir.filePath("updates").toStdString();
            REQUIRE(QDir().mkpath(dir.filePath("updates")));
            file("updates/trust.json", QByteArray::fromStdString(fleet.json()));
            file("updates/trust.json.sig", QByteArray::fromStdString(fleet.sig()));
            test::ThisComputer::know(fleet);
            return o;
        }()
    };
    QtFleetClient client;
    ConsoleCore core{ &client };
    SendDesk desk{ &core };

    explicit World(int machines = 2, const std::vector<std::string>& needsTwo = {})
        : fleet(Operators::fleet({ &alex, &sam }, needsTwo))
    {
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        report(kLab, "windows-x64", "Lab host", "1.0.0", R"({"collect.lists":"nginx"})");
        report(kLobby, "macos-arm64", "Lobby", "2.0.0", "{}");

        for (int i = 2; i < machines; ++i)
        {
            report(QStringLiteral("%1").arg(i, 16, 16, QChar(u'0')), "linux-x64", QStringLiteral("Box %1").arg(i),
                   "1.0.0", "{}");
        }

        REQUIRE(client.setServer(QUrl(base()), "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY_COMPARE(int(client.machines().size()), machines, 10000);
    }

    QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.port()); }

    void post(const std::string& report) const
    {
        UPDRAFT_COMPARE(
            test::Fetch::run("POST", base().toStdString() + "/v1/report", "", R"({"reports":[)" + report + "]}").status,
            200);
    }

    void report(const QString& id, const std::string& platform, const QString& name, const std::string& version,
                const std::string& facts) const
    {
        const std::string who = R"("machine":")" + id.toStdString() + R"(","platform":")" + platform + "\"";
        post(R"({"type":"telemetry",)" + who + R"(,"agent":"1.2.0","label":")" + name.toStdString() +
             R"(","host_groups":["lab"],"facts":)" + facts + "}");
        post(R"({"type":"state",)" + who + R"(,"agent":"1.2.0","products":[{"product":"acme-app","installed":")" +
             version + R"(","channel":"stable"}]})");
    }

    QString file(const QString& name, const QByteArray& text) const
    {
        QFile f(dir.filePath(name));
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(text);
        return f.fileName();
    }

    QString key(const Operator& o) const
    {
        return file(QString::fromStdString(o.label) + ".key",
                    QByteArray::fromStdString(base::Crypto::toBase64(o.pair.secretKey)));
    }

    int count(const char* path, const char* list) const
    {
        return int((*base::Json::parse(test::Fetch::run("GET", base().toStdString() + path, "admin").body))[list]
                       .array()
                       .size());
    }

    int sent() const { return count("/admin/commands", "commands"); }

    bool nothingInstalled(const QString& machine) const
    {
        for (const QJsonValue& m : client.machines())
        {
            if (m[u"id"].toString() == machine)
            {
                return m[u"products"][0][u"installed"].toString().isEmpty();
            }
        }

        return false;
    }

    void install(const QString& version, const PushTarget& t = {})
    {
        desk.begin({ CommandAction::Install, "acme-app", version, std::nullopt, t });
    }

    static PushTarget only(const QString& id) { return { false, {}, { id.toStdString() } }; }
};

} // namespace

class TstSend : public QObject
{
public:
    // Names machines report are chosen; one is typed only for machines that report none.
    void accountsAreChosenNotTyped()
    {
        World w;
        const auto accounts = [&](const QString& id, const char* names)
        {
            w.post(R"({"type":"accounts","machine":")" + id.toStdString() + R"(","report":{"accounts":[)" + names +
                   "]}}");
        };

        const QString first = w.client.machines()[0][u"id"].toString();
        accounts(
            first,
            R"({"name":"root","enabled":"yes","admin":"yes","fixed":"system"},{"name":"anna","enabled":"yes","admin":"no"})");
        w.desk.begin({ CommandAction::LocalAccount, {}, {}, std::nullopt, {} });
        auto* form = w.desk.formOf<LocalAccountForm>();
        UPDRAFT_TRY(form->names().size() == 2, 5000);
        UPDRAFT_COMPARE(
            form->names(),
            (QStringList{ "anna", "Another name…" })); // others report none; the system's own is never offered
        REQUIRE((form->chosen() == -1 && !form->typing() && !form->problem().isEmpty()));
        form->setChosen(0);
        REQUIRE((form->name() == "anna" && form->problem().isEmpty()));
        form->setChosen(1);
        REQUIRE((form->typing() && form->name().isEmpty() && !form->nameHint().isEmpty()));
        form->setName("zoe");

        const QJsonObject one
        {
            {
                "accounts",
                QJsonObject
                {
                    {
                        "accounts",
                        QJsonArray
                        {
                            QJsonObject
                            {
                                { "name", "anna" },
                                { "enabled", "yes" },
                                { "admin", "no" }
                            }
                        }
                    }
                }
            }
        };

        REQUIRE_MESSAGE(!form->refusal(one).isEmpty(), "it has no such account");
        REQUIRE(form->refusal({}).isEmpty()); // unknown there: the machine decides
        form->setMachines({ one });
        UPDRAFT_COMPARE(form->names(), QStringList{ "anna" });
    }

    void eachStepSaysWhatItNeeds()
    {
        World w;
        w.desk.begin({});
        UPDRAFT_COMPARE(w.desk.target()->kind(), int(TargetModel::Nobody)); // nobody until one says so
        auto* form = w.desk.formOf<ActionForm>();
        UPDRAFT_COMPARE(form->product(), QString("acme-app")); // the only one there is
        REQUIRE(w.desk.whyNot().contains("version"));
        form->setVersion("two");
        UPDRAFT_COMPARE(w.desk.whyNot(), form->versionProblem());
        w.desk.next();
        UPDRAFT_COMPARE(w.desk.step(), int(SendDesk::What));
        form->setVersion("2.0.0");
        w.desk.next();
        UPDRAFT_COMPARE(w.desk.step(), int(SendDesk::For));
        REQUIRE(!w.desk.whyNot().isEmpty());
        w.desk.goTo(SendDesk::Review);
        UPDRAFT_COMPARE(w.desk.step(), int(SendDesk::For));
        w.desk.target()->setKind(TargetModel::Groups);
        REQUIRE(w.desk.whyNot().contains("group"));
        w.desk.target()->groups()->toggle("lab");
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
        UPDRAFT_COMPARE(w.desk.reach(), QString("1 machine will receive it; 1 won't do it"));
        UPDRAFT_COMPARE(w.desk.refusals()[0].toMap()["why"].toString(), QString("Already on 2.0.0"));
        w.desk.next();
        UPDRAFT_COMPARE(w.desk.step(), int(SendDesk::Review));
        REQUIRE(w.desk.whyNot().contains("key"));
        w.desk.next();
        UPDRAFT_COMPARE(w.sent(), 0);
    }

    void aMessageIsCheckedAndArrives()
    {
        World w;
        w.desk.begin({ CommandAction::Message, {}, {}, std::nullopt, World::only(kLab) });
        auto* form = w.desk.formOf<MessageForm>();
        UPDRAFT_COMPARE(form->titleProblem(), QString()); // nothing is typed yet
        REQUIRE(!w.desk.whyNot().isEmpty());
        form->setTitle(QString(81, 'a'));
        REQUIRE(!form->titleProblem().isEmpty());
        form->setTitle("Printer moved");
        form->setText(QString(501, 'a'));
        REQUIRE(!form->textProblem().isEmpty());
        form->setText("It is on the 2nd floor now.");
        UPDRAFT_COMPARE(form->room(), QString("473 characters left"));
        UPDRAFT_COMPARE(w.desk.sentence(), QString("Message: Printer moved"));
        form->setUrgent(true);
        UPDRAFT_COMPARE(w.desk.sentence(), QString("Urgent message: Printer moved"));
        w.desk.next();
        UPDRAFT_COMPARE(w.desk.step(), int(SendDesk::Review));
        w.desk.key()->use(w.key(w.alex));
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
        w.desk.next();
        UPDRAFT_TRY_COMPARE(w.sent(), 1, 10000);
        w.client.refresh();
        UPDRAFT_TRY_COMPARE(w.client.commands().size(), 1, 10000);
        UPDRAFT_COMPARE(SentCommand::describe(w.client.commands()[0].toObject()), QString("Message: Printer moved"));
        w.desk.begin({ CommandAction::Message, {}, {}, std::nullopt, {} });
        UPDRAFT_COMPARE(form->title() + form->text(), QString()); // the next one starts empty
    }

    void timesAreCheckedAsTheyAreTyped()
    {
        using Kind = fleet::TaskSchedule::Kind;
        TimesForm f;
        f.begin("clean.sh");
        REQUIRE((!f.on() && f.problem().isEmpty() && !f.schedule()));
        f.setOn(true);
        UPDRAFT_COMPARE(f.problem(), QString());
        const auto daily = f.schedule();
        REQUIRE((daily && daily->kind == Kind::Daily && daily->atMinute == 180 && daily->windowMinutes == 120 &&
                 daily->days.empty()));
        f.setName(" ");
        REQUIRE((!f.nameProblem().isEmpty() && f.dateProblem().isEmpty()));
        f.setName("Clean up");

        for (const char* bad : { "", "3:00", "24:00", "03:00:00", "soon" })
        {
            f.setTime(bad);
            REQUIRE_MESSAGE(!f.timeProblem().isEmpty(), bad);
        }

        f.setTime("22:30");
        f.toggleDay(0);
        f.toggleDay(4);
        f.toggleDay(4);

        for (const char* bad : { "", "2026-13-01", "2020-01-01", "2099-01-01", "1.2.2027" })
        {
            f.setDate(bad);
            REQUIRE_MESSAGE(!f.dateProblem().isEmpty(), bad);
            REQUIRE(!f.schedule());
        }

        const QDate last = QDate::currentDate().addDays(10);
        f.setDate(last.toString(Qt::ISODate));
        const auto s = f.schedule();
        REQUIRE(s);
        REQUIRE((s->atMinute == 22 * 60 + 30 && s->days == std::set<int>{ 1 } && s->name == "Clean up"));
        TimesForm same; // sent again, it starts from the same
        same.begin("other", s);
        REQUIRE(same.schedule() == s);
        UPDRAFT_COMPARE(same.date(), last.toString(Qt::ISODate));
        f.setKind(TimesForm::Once);
        UPDRAFT_COMPARE(f.date(), QDate::currentDate().addDays(1).toString(Qt::ISODate));
        REQUIRE((f.schedule() && f.schedule()->kind == Kind::Once));
        f.setKind(TimesForm::Every);
        f.setTime("nonsense"); // it has none
        f.setInterval(0);
        REQUIRE((f.schedule() && f.schedule()->everyMinutes == 15));
    }

    void daysInWordsAreShownAsTheyAreTyped()
    {
        TimesForm f;
        f.begin("clean.sh");
        f.setOn(true);
        f.setKind(TimesForm::Words);
        UPDRAFT_COMPARE(f.problem(), QString());
        UPDRAFT_COMPARE(f.next().size(), qsizetype(6));
        UPDRAFT_COMPARE(f.months().size(), qsizetype(2));

        for (const QString& example : f.examples())
        {
            f.setRule(example);
            REQUIRE_MESSAGE((f.problem().isEmpty() && !f.next().isEmpty()), qPrintable(example + ": " + f.problem()));
        }

        for (const char* bad :
             { "", "every weekday", "every Blursday at 03:00", "every day at 9", "every day at 09:00 and 09:05" })
        {
            f.setRule(bad);
            REQUIRE_MESSAGE(!f.ruleProblem().isEmpty(), bad);
            REQUIRE((f.dateProblem().isEmpty() && f.timeProblem().isEmpty() && f.next().isEmpty() && !f.schedule()));
        }

        f.setRule("every other Friday at 22:00");

        for (const char* bad : { "", "soon", "2026-02-30", "2020-01-01" })
        {
            f.setFrom(bad);
            REQUIRE_MESSAGE(!f.fromProblem().isEmpty(), bad);
            REQUIRE(!f.schedule());
        }

        // a start in the past is kept when it is sent again: the same Fridays
        const QDate today = QDate::currentDate(), friday = today.addDays(-21 - (today.dayOfWeek() + 2) % 7);
        UPDRAFT_COMPARE(friday.dayOfWeek(), 5);
        f.setFrom(friday.toString(Qt::ISODate));
        const auto s = f.schedule();
        REQUIRE(s);
        TimesForm same;
        same.begin("other", s);
        UPDRAFT_COMPARE(same.kind(), int(TimesForm::Words));
        UPDRAFT_COMPARE(same.from(), friday.toString(Qt::ISODate));
        UPDRAFT_COMPARE(same.next(), f.next());
        REQUIRE(same.schedule());
        UPDRAFT_COMPARE(same.schedule()->rule.text(), s->rule.text());

        // the calendar marks those days and no others, and ends where they do
        int marked = 0, turns = 0;
        const auto count = [&](const QVariant& month)
        {
            const QVariantMap m = month.toMap();
            const QDate first = QLocale().toDate("1 " + m["name"].toString(), "d MMMM yyyy");
            UPDRAFT_COMPARE(m["offset"].toInt(), (first.dayOfWeek() - int(QLocale().firstDayOfWeek()) + 7) % 7);

            for (const QVariant& d : m["days"].toList())
            {
                if (!d.toMap()["on"].toBool())
                {
                    continue;
                }

                ++marked;
                UPDRAFT_COMPARE(friday.daysTo(first.addDays(d.toMap()["day"].toInt() - 1)) % 14, qint64(0));
                REQUIRE(d.toMap()["about"].toString().endsWith(": 22:00"));
            }
        };

        count(f.months()[0]);
        count(f.months()[1]);

        while (f.later() && ++turns < 24)
        {
            f.turn(1);
            count(f.months()[1]);
        }

        REQUIRE((marked >= 6 && marked <= 7)); // 90 days of every other Friday
        f.turn(1);
        f.setRule("every day at noon");
        f.setDate(today.addDays(3).toString(Qt::ISODate));
        REQUIRE(!f.earlier()); // there is nothing to turn back from
    }

    void itIsApprovedAndArrives()
    {
        World w;
        w.install("2.0.0", World::only(kLab));
        w.desk.next();
        UPDRAFT_COMPARE(w.desk.step(), int(SendDesk::Review)); // whom it is for was known
        w.desk.key()->use(w.file("not.key", "hello"));
        REQUIRE(!w.desk.key()->problem().isEmpty());
        REQUIRE(!w.desk.whyNot().isEmpty());
        w.desk.key()->use(w.key(w.alex));
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
        bool done = false;
        connect(&w.desk, &SendDesk::finished, &w.desk,
                [&]
                {
                    done = true;
                });
        w.desk.next();
        REQUIRE(done);
        UPDRAFT_TRY_COMPARE(w.sent(), 1, 10000);
        w.desk.next(); // a second click is not a second command
        UPDRAFT_COMPARE(w.sent(), 1);
        w.client.refresh();
        UPDRAFT_TRY_COMPARE(int(w.client.commands().size()), 1, 10000);
        UPDRAFT_COMPARE(w.client.commands()[0][u"version"].toString(), QString("2.0.0"));
    }

    void whatIsLostHasToBeAgreedTo()
    {
        World w;
        w.desk.begin({ CommandAction::Restart, {}, {}, std::nullopt, World::only(kLab) });
        w.desk.next();
        w.desk.key()->use(w.key(w.alex));
        REQUIRE(w.desk.whyNot().contains("lost"));
        w.desk.setUnderstood(true);
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
        // removing: agreed to for these names, asked again for others
        fleet::Packages p;
        p.op = fleet::Packages::Op::Remove;

        p.packages =
        {
            {
                "htop",
                ""
            }
        };

        w.desk.close();
        w.desk.begin({ CommandAction::Packages, {}, {}, p, World::only(kLab) });
        w.desk.next();
        w.desk.setUnderstood(true);
        w.desk.formOf<PackagesForm>()->names()->add("nginx");
        REQUIRE(!w.desk.understood());
        w.desk.setAction("check-now");
        REQUIRE(w.desk.losses().isEmpty());
    }

    void aProductIsRemovedOnlyWhenThatIsAgreedTo()
    {
        World w;
        w.report(kLobby, "macos-arm64", "Lobby", "", "{}"); // it knows the product, and has it no more
        w.client.refresh();
        UPDRAFT_TRY(w.nothingInstalled(kLobby), 10000);
        w.desk.begin(
        {
            CommandAction::Uninstall,
            "acme-app",
            {},
            std::nullopt,
            { false, {}, { kLab.toStdString(), kLobby.toStdString() } }
        });
        UPDRAFT_COMPARE(w.desk.sentence(), QString("Remove acme-app"));
        REQUIRE((w.desk.formOf<ActionForm>()->takesProduct() && !w.desk.formOf<ActionForm>()->takesVersion()));
        const QVariantList not_ = w.desk.refusals();
        REQUIRE(not_.size() == 1);
        UPDRAFT_COMPARE(not_[0].toMap()["machine"].toString() + ": " + not_[0].toMap()["why"].toString(),
                        QString("Lobby: Not installed"));
        w.desk.next();
        w.desk.key()->use(w.key(w.alex));
        REQUIRE((w.desk.losses().size() == 1 && w.desk.losses()[0].contains("acme-app") &&
                 w.desk.whyNot().contains("lost")));
        w.desk.setUnderstood(true);
        w.desk.formOf<ActionForm>()->setProduct("other"); // agreed to for the other one
        REQUIRE(!w.desk.understood());
        w.desk.formOf<ActionForm>()->setProduct("acme-app");
        w.desk.setUnderstood(true);
        w.desk.next();
        UPDRAFT_TRY(w.client.commands().size() == 1, 10000);
        UPDRAFT_COMPARE(w.client.commands()[0].toObject().value("action").toString(), QString("uninstall"));
    }

    void aWideReachIsCounted()
    {
        World w(22);
        w.install("3.0.0", { true, {}, {} });
        w.desk.next();
        w.desk.key()->use(w.key(w.alex));
        UPDRAFT_COMPARE(w.desk.mustCount(), 22);
        w.desk.setCounted("21");
        REQUIRE(!w.desk.whyNot().isEmpty());
        w.desk.setCounted(" 22 ");
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
        w.desk.target()->choose(World::only(kLab));
        UPDRAFT_COMPARE(w.desk.mustCount(), 0);
    }

    void twoSignaturesCanNotBeLeftOut()
    {
        World w(2, { "install" });
        w.install("3.0.0", World::only(kLab));
        w.desk.next();
        w.desk.setSecond(false);
        REQUIRE(w.desk.second());
        UPDRAFT_COMPARE(w.desk.verb(), QString("Approve first"));
        w.desk.key()->use(w.key(w.alex));
        w.desk.next();
        UPDRAFT_TRY_COMPARE(w.count("/admin/pending", "pending"), 1, 10000);
        UPDRAFT_COMPARE(w.sent(), 0);
        // a key that may not sign this is refused here, and the sheet stays
        w.desk.begin(
        {
            CommandAction::Packages,
            {},
            {},
            fleet::Packages
            {
                fleet::Packages::Op::Refresh,
                {},
                {}
            },
            World::only(kLab)
        });
        w.desk.next();
        w.desk.key()->use(w.key(w.sam));
        w.desk.next();
        REQUIRE(!w.desk.problem().isEmpty());
        UPDRAFT_COMPARE(w.sent(), 0);
    }

    void theChoiceNeverGrowsByItself()
    {
        World w;
        TargetModel* t = w.desk.target();
        w.install("3.0.0", { false, {}, { kLab.toStdString(), "00000000000000ff" } });
        UPDRAFT_COMPARE(t->ticked(), 1); // one that is gone is left out
        t->setSearch("lobby");
        t->tickShown();
        UPDRAFT_COMPARE(t->ticked(), 2);
        REQUIRE(t->allShown());
        t->tickShown();
        UPDRAFT_COMPARE(t->ticked(), 1);
        t->setSearch({});
        t->setOnlyTicked(true);
        UPDRAFT_COMPARE(t->machines()->count(), 1);
        w.desk.close();
        w.install("3.0.0", { false, { "gone" }, {} });
        REQUIRE(t->target().isEmpty());
        w.desk.close();
        w.install("3.0.0", { false, {}, { "00000000000000ff" } }); // all of them are gone: nobody, never everyone
        REQUIRE(t->target().isEmpty());
        REQUIRE(!t->target().all);
    }

    void namesAreCheckedAsTheyAreTyped()
    {
        World w;
        w.desk.begin({ CommandAction::Collect, {}, {}, std::nullopt, {} });
        auto* collect = w.desk.formOf<CollectForm>();
        UPDRAFT_TRY_COMPARE(collect->lists()->rows()->count(), 1, 10000); // offered, from what the lab host reported
        REQUIRE(!collect->lists()->problem("../etc").isEmpty());
        REQUIRE(!collect->lists()->add("nginx ../etc")); // one bad name takes none of them along
        UPDRAFT_COMPARE(collect->lists()->count(), 0);
        REQUIRE(collect->lists()->add("nginx"));
        w.desk.target()->setKind(TargetModel::Everyone);
        UPDRAFT_COMPARE(w.desk.refusals().size(), 0); // Lobby doesn't say which lists it has
        REQUIRE(collect->lists()->add("mail"));
        UPDRAFT_COMPARE(w.desk.refusals().size(), 1);
        UPDRAFT_COMPARE(w.desk.refusals()[0].toMap()["why"].toString(), QString("Has no list “mail”"));

        w.desk.setAction("packages");
        auto* packages = w.desk.formOf<PackagesForm>();
        REQUIRE(!packages->names()->problem("-y").isEmpty());
        REQUIRE(packages->names()->add("htop=3.3.0-4"));
        UPDRAFT_COMPARE(packages->problem(), QString());
        packages->setOp(4); // hold back Windows updates
        UPDRAFT_COMPARE(packages->names()->count(), 0);
        REQUIRE(packages->names()->add("kb5034441"));
        UPDRAFT_COMPARE(packages->names()->chosen(), QStringList{ "KB5034441" });
        packages->setDay("2020-01-01");
        REQUIRE(!packages->dayProblem().isEmpty());
        packages->setDay(QDate::currentDate().addDays(3).toString(Qt::ISODate));
        UPDRAFT_COMPARE(packages->problem(), QString());
        UPDRAFT_COMPARE(w.desk.refusals().size(), 1);
        UPDRAFT_COMPARE(w.desk.refusals()[0].toMap()["machine"].toString(), QString("Lobby")); // not a Windows machine
        REQUIRE(packages->cautions().join(' ').contains("Security fixes wait too"));
        const auto built = packages->build({ w.desk.target()->target(), QDateTime::currentDateTimeUtc(), 1, 60 });
        REQUIRE_MESSAGE(built.command, built.error);
        UPDRAFT_COMPARE(QString::fromStdString(built.command->packages.until),
                        QDate::currentDate().addDays(3).toString(Qt::ISODate));
        packages->setOp(5); // release them: no day
        UPDRAFT_COMPARE(packages->dayProblem(), QString());
        packages->setOp(3); // or install one now
        REQUIRE(packages->about().contains("even while they are held back"));
    }

    void aDownloadIsKnownByItsLocalCopy()
    {
        World w;
        w.desk.begin({ CommandAction::Fetch, {}, {}, std::nullopt, {} });
        auto* f = w.desk.formOf<FetchForm>();
        f->setAddress("http://mirror.example.com/a.iso");
        REQUIRE(!f->addressProblem().isEmpty());
        f->setAddress("https://mirror.example.com/a%20b.iso");
        REQUIRE(!f->nameProblem().isEmpty());
        f->setName("ab.iso");
        f->setSha("12");
        REQUIRE(!f->shaProblem().isEmpty());
        f->setSize("0");
        REQUIRE(!f->sizeProblem().isEmpty());
        const QByteArray content(9 << 20, 'x');
        f->readCopy(w.file("copy.iso", content));
        REQUIRE(f->reading());
        REQUIRE(!w.desk.whyNot().isEmpty());
        UPDRAFT_TRY(!f->reading(), 10000);
        UPDRAFT_COMPARE(f->sha(), QString::fromStdString(base::Crypto::sha256Hex(content.toStdString())));
        UPDRAFT_COMPARE(f->size(), QString::number(content.size()));
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
        f->setSha({});
        f->readCopy(w.file("copy.iso", content));
        f->stopReading();
        UPDRAFT_TRY(!f->reading(), 10000);
        UPDRAFT_COMPARE(f->sha(), QString()); // stopped: nothing of it is taken
    }
};

UPDRAFT_CASE(TstSend, accountsAreChosenNotTyped)
UPDRAFT_CASE(TstSend, eachStepSaysWhatItNeeds)
UPDRAFT_CASE(TstSend, aMessageIsCheckedAndArrives)
UPDRAFT_CASE(TstSend, timesAreCheckedAsTheyAreTyped)
UPDRAFT_CASE(TstSend, daysInWordsAreShownAsTheyAreTyped)
UPDRAFT_CASE(TstSend, itIsApprovedAndArrives)
UPDRAFT_CASE(TstSend, whatIsLostHasToBeAgreedTo)
UPDRAFT_CASE(TstSend, aProductIsRemovedOnlyWhenThatIsAgreedTo)
UPDRAFT_CASE(TstSend, aWideReachIsCounted)
UPDRAFT_CASE(TstSend, twoSignaturesCanNotBeLeftOut)
UPDRAFT_CASE(TstSend, theChoiceNeverGrowsByItself)
UPDRAFT_CASE(TstSend, namesAreCheckedAsTheyAreTyped)
UPDRAFT_CASE(TstSend, aDownloadIsKnownByItsLocalCopy)
