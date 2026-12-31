// Sending a command from the console, without its window: what each step needs, who is reached, what has to be agreed
// to, and what arrives at a real in-process fleet server.
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "SendWorld.h"
#include "support/Fetch.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet_forms/ActionForm.h"
#include "updraft/fleet_forms/CollectForm.h"
#include "updraft/fleet_forms/FetchForm.h"
#include "updraft/fleet_forms/MessageForm.h"
#include "updraft/fleet_forms/PackagesForm.h"
#include "updraft/fleet_forms/SentCommand.h"
#include "updraft/fleet_forms/TimesForm.h"
#include "updraft/fleet_ui/LocalAccountForm.h"
#include "updraft/fleet_ui/SendDesk.h"

#include <QDir>
#include <QFile>
#include <QLocale>
#include <QTemporaryDir>
#include <QVariant>

using namespace updraft;
using namespace updraft::fleet_ui;
using fleet::CommandAction;

class TstSend : public QObject
{
public:
    // Names machines report are chosen; one is typed only for machines that report none.
    void accountsAreChosenNotTyped()
    {
        SendWorld world;

        const auto accounts = [&](const QString& id, const char* names)
        {
            world.post(R"({"type":"accounts","machine":")" + id.toStdString() + R"(","report":{"accounts":[)" + names +
                       "]}}");
        };

        const QString first = world.client.machines()[0][u"id"].toString();

        accounts(
            first,
            R"({"name":"root","enabled":"yes","admin":"yes","fixed":"system"},{"name":"anna","enabled":"yes","admin":"no"})");
        world.desk.begin({ CommandAction::LocalAccount, {}, {}, std::nullopt, {} });

        auto* form = world.desk.formOf<LocalAccountForm>();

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
        SendWorld world;

        world.desk.begin({});
        UPDRAFT_COMPARE(world.desk.target()->kind(), int(TargetModel::Nobody)); // nobody until one says so

        auto* form = world.desk.formOf<ActionForm>();

        UPDRAFT_COMPARE(form->product(), QString("acme-app")); // the only one there is
        REQUIRE(world.desk.whyNot().contains("version"));
        form->setVersion("two");
        UPDRAFT_COMPARE(world.desk.whyNot(), form->versionProblem());
        world.desk.next();
        UPDRAFT_COMPARE(world.desk.step(), int(SendDesk::What));
        form->setVersion("2.0.0");
        world.desk.next();
        UPDRAFT_COMPARE(world.desk.step(), int(SendDesk::For));
        REQUIRE(!world.desk.whyNot().isEmpty());
        world.desk.goTo(SendDesk::Review);
        UPDRAFT_COMPARE(world.desk.step(), int(SendDesk::For));
        world.desk.target()->setKind(TargetModel::Groups);
        REQUIRE(world.desk.whyNot().contains("group"));
        world.desk.target()->groups()->toggle("lab");
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());
        UPDRAFT_COMPARE(world.desk.reach(), QString("1 machine will receive it; 1 won't do it"));
        UPDRAFT_COMPARE(world.desk.refusals()[0].toMap()["why"].toString(), QString("Already on 2.0.0"));
        world.desk.next();
        UPDRAFT_COMPARE(world.desk.step(), int(SendDesk::Review));
        REQUIRE(world.desk.whyNot().contains("key"));
        world.desk.next();
        UPDRAFT_COMPARE(world.sent(), 0);
    }

    void aMessageIsCheckedAndArrives()
    {
        SendWorld world;

        world.desk.begin({ CommandAction::Message, {}, {}, std::nullopt, SendWorld::only(SendWorld::kLab) });

        auto* form = world.desk.formOf<MessageForm>();

        UPDRAFT_COMPARE(form->titleProblem(), QString()); // nothing is typed yet
        REQUIRE(!world.desk.whyNot().isEmpty());
        form->setTitle(QString(81, 'a'));
        REQUIRE(!form->titleProblem().isEmpty());
        form->setTitle("Printer moved");
        form->setText(QString(501, 'a'));
        REQUIRE(!form->textProblem().isEmpty());
        form->setText("It is on the 2nd floor now.");
        UPDRAFT_COMPARE(form->room(), QString("473 characters left"));
        UPDRAFT_COMPARE(world.desk.sentence(), QString("Message: Printer moved"));
        form->setUrgent(true);
        UPDRAFT_COMPARE(world.desk.sentence(), QString("Urgent message: Printer moved"));
        world.desk.next();
        UPDRAFT_COMPARE(world.desk.step(), int(SendDesk::Review));
        world.desk.key()->use(world.key(world.alex));
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());
        world.desk.next();
        UPDRAFT_TRY_COMPARE(world.sent(), 1, 10000);
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(world.client.commands().size(), 1, 10000);
        UPDRAFT_COMPARE(SentCommand::describe(world.client.commands()[0].toObject()),
                        QString("Message: Printer moved"));

        const auto named = [](const QString& action)
        {
            return SentCommand::describe({ { "action", action } });
        };

        UPDRAFT_COMPARE(named("resume"), QString("Resume"));
        UPDRAFT_COMPARE(named("newer"), QString("Unknown command: newer")); // never taken for another
        world.desk.begin({ CommandAction::Message, {}, {}, std::nullopt, {} });
        UPDRAFT_COMPARE(form->title() + form->text(), QString()); // the next one starts empty
    }

    void timesAreCheckedAsTheyAreTyped()
    {
        using Kind = fleet::TaskSchedule::Kind;
        TimesForm form;

        form.begin("clean.sh");
        REQUIRE((!form.on() && form.problem().isEmpty() && !form.schedule()));
        form.setOn(true);
        UPDRAFT_COMPARE(form.problem(), QString());

        const auto daily = form.schedule();

        REQUIRE((daily && daily->kind == Kind::Daily && daily->atMinute == 180 && daily->windowMinutes == 120 &&
                 daily->days.empty()));
        form.setName(" ");
        REQUIRE((!form.nameProblem().isEmpty() && form.dateProblem().isEmpty()));
        form.setName("Clean up");

        for (const char* bad : { "", "3:00", "24:00", "03:00:00", "soon" })
        {
            form.setTime(bad);
            REQUIRE_MESSAGE(!form.timeProblem().isEmpty(), bad);
        }

        form.setTime("22:30");
        form.toggleDay(0);
        form.toggleDay(4);
        form.toggleDay(4);

        for (const char* bad : { "", "2026-13-01", "2020-01-01", "2099-01-01", "1.2.2027" })
        {
            form.setDate(bad);
            REQUIRE_MESSAGE(!form.dateProblem().isEmpty(), bad);
            REQUIRE(!form.schedule());
        }

        const QDate last = QDate::currentDate().addDays(10);

        form.setDate(last.toString(Qt::ISODate));

        const auto schedule = form.schedule();

        REQUIRE(schedule);
        REQUIRE((schedule->atMinute == 22 * 60 + 30 && schedule->days == std::set<int>{ 1 } &&
                 schedule->name == "Clean up"));

        TimesForm same; // sent again, it starts from the same

        same.begin("other", schedule);
        REQUIRE(same.schedule() == schedule);
        UPDRAFT_COMPARE(same.date(), last.toString(Qt::ISODate));
        form.setKind(TimesForm::Once);
        UPDRAFT_COMPARE(form.date(), QDate::currentDate().addDays(1).toString(Qt::ISODate));
        REQUIRE((form.schedule() && form.schedule()->kind == Kind::Once));
        form.setKind(TimesForm::Every);
        form.setTime("nonsense"); // it has none
        form.setInterval(0);
        REQUIRE((form.schedule() && form.schedule()->everyMinutes == 15));
    }

    void daysInWordsAreShownAsTheyAreTyped()
    {
        TimesForm form;

        form.begin("clean.sh");
        form.setOn(true);
        form.setKind(TimesForm::Words);
        UPDRAFT_COMPARE(form.problem(), QString());
        UPDRAFT_COMPARE(form.next().size(), qsizetype(6));
        UPDRAFT_COMPARE(form.months().size(), qsizetype(2));

        for (const QString& example : form.examples())
        {
            form.setRule(example);
            REQUIRE_MESSAGE((form.problem().isEmpty() && !form.next().isEmpty()),
                            qPrintable(example + ": " + form.problem()));
        }

        for (const char* bad :
             { "", "every weekday", "every Blursday at 03:00", "every day at 9", "every day at 09:00 and 09:05" })
        {
            form.setRule(bad);
            REQUIRE_MESSAGE(!form.ruleProblem().isEmpty(), bad);
            REQUIRE((form.dateProblem().isEmpty() && form.timeProblem().isEmpty() && form.next().isEmpty() &&
                     !form.schedule()));
        }

        form.setRule("every other Friday at 22:00");

        for (const char* bad : { "", "soon", "2026-02-30", "2020-01-01" })
        {
            form.setFrom(bad);
            REQUIRE_MESSAGE(!form.fromProblem().isEmpty(), bad);
            REQUIRE(!form.schedule());
        }

        // a start in the past is kept when it is sent again: the same Fridays
        const QDate today = QDate::currentDate();
        const QDate friday = today.addDays(-21 - (today.dayOfWeek() + 2) % 7);

        UPDRAFT_COMPARE(friday.dayOfWeek(), 5);
        form.setFrom(friday.toString(Qt::ISODate));

        const auto schedule = form.schedule();

        REQUIRE(schedule);

        TimesForm same;

        same.begin("other", schedule);
        UPDRAFT_COMPARE(same.kind(), int(TimesForm::Words));
        UPDRAFT_COMPARE(same.from(), friday.toString(Qt::ISODate));
        UPDRAFT_COMPARE(same.next(), form.next());
        REQUIRE(same.schedule());
        UPDRAFT_COMPARE(same.schedule()->rule.text(), schedule->rule.text());

        // the calendar marks those days and no others, and ends where they do
        int marked = 0;
        int turns = 0;

        const auto count = [&](const QVariant& month)
        {
            const QVariantMap map = month.toMap();
            const QDate first = QLocale().toDate("1 " + map["name"].toString(), "d MMMM yyyy");

            UPDRAFT_COMPARE(map["offset"].toInt(), (first.dayOfWeek() - int(QLocale().firstDayOfWeek()) + 7) % 7);

            for (const QVariant& d : map["days"].toList())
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

        count(form.months()[0]);
        count(form.months()[1]);

        while (form.later() && ++turns < 24)
        {
            form.turn(1);
            count(form.months()[1]);
        }

        REQUIRE((marked >= 6 && marked <= 7)); // 90 days of every other Friday
        form.turn(1);
        form.setRule("every day at noon");
        form.setDate(today.addDays(3).toString(Qt::ISODate));
        REQUIRE(!form.earlier()); // there is nothing to turn back from
    }

    void itIsApprovedAndArrives()
    {
        SendWorld world;

        world.install("2.0.0", SendWorld::only(SendWorld::kLab));
        world.desk.next();
        UPDRAFT_COMPARE(world.desk.step(), int(SendDesk::Review)); // whom it is for was known
        world.desk.key()->use(world.file("not.key", "hello"));
        REQUIRE(!world.desk.key()->problem().isEmpty());
        REQUIRE(!world.desk.whyNot().isEmpty());
        world.desk.key()->use(world.key(world.alex));
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());

        bool done = false;

        const auto onFinished = [&]
        {
            done = true;
        };

        connect(&world.desk, &SendDesk::finished, &world.desk, onFinished);
        world.desk.next();
        REQUIRE(done);
        UPDRAFT_TRY_COMPARE(world.sent(), 1, 10000);
        world.desk.next(); // a second click is not a second command
        UPDRAFT_COMPARE(world.sent(), 1);
        world.client.refresh();
        UPDRAFT_TRY_COMPARE(int(world.client.commands().size()), 1, 10000);
        UPDRAFT_COMPARE(world.client.commands()[0][u"version"].toString(), QString("2.0.0"));
    }

    void whatIsLostHasToBeAgreedTo()
    {
        SendWorld world;

        world.desk.begin({ CommandAction::Restart, {}, {}, std::nullopt, SendWorld::only(SendWorld::kLab) });
        world.desk.next();
        world.desk.key()->use(world.key(world.alex));
        REQUIRE(world.desk.whyNot().contains("lost"));
        world.desk.setUnderstood(true);
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());

        // removing: agreed to for these names, asked again for others
        fleet::Packages packages;
        packages.op = fleet::Packages::Op::Remove;

        packages.packages =
        {
            {
                "htop",
                ""
            }
        };

        world.desk.close();
        world.desk.begin({ CommandAction::Packages, {}, {}, packages, SendWorld::only(SendWorld::kLab) });
        world.desk.next();
        world.desk.setUnderstood(true);
        world.desk.formOf<PackagesForm>()->names()->add("nginx");
        REQUIRE(!world.desk.understood());
        world.desk.setAction("check-now");
        REQUIRE(world.desk.losses().isEmpty());
    }

    void aProductIsRemovedOnlyWhenThatIsAgreedTo()
    {
        SendWorld world;

        world.report(SendWorld::kLobby, "macos-arm64", "Lobby", "", "{}"); // it knows the product, and has it no more
        world.client.refresh();
        UPDRAFT_TRY(world.nothingInstalled(SendWorld::kLobby), 10000);
        world.desk.begin(
        {
            CommandAction::Uninstall,
            "acme-app",
            {},
            std::nullopt,
            { false, {}, { SendWorld::kLab.toStdString(), SendWorld::kLobby.toStdString() } }
        });
        UPDRAFT_COMPARE(world.desk.sentence(), QString("Remove acme-app"));
        REQUIRE((world.desk.formOf<ActionForm>()->takesProduct() && !world.desk.formOf<ActionForm>()->takesVersion()));

        const QVariantList not_ = world.desk.refusals();

        REQUIRE(not_.size() == 1);
        UPDRAFT_COMPARE(not_[0].toMap()["machine"].toString() + ": " + not_[0].toMap()["why"].toString(),
                        QString("Lobby: Not installed"));
        world.desk.next();
        world.desk.key()->use(world.key(world.alex));
        REQUIRE((world.desk.losses().size() == 1 && world.desk.losses()[0].contains("acme-app") &&
                 world.desk.whyNot().contains("lost")));
        world.desk.setUnderstood(true);
        world.desk.formOf<ActionForm>()->setProduct("other"); // agreed to for the other one
        REQUIRE(!world.desk.understood());
        world.desk.formOf<ActionForm>()->setProduct("acme-app");
        world.desk.setUnderstood(true);
        world.desk.next();
        UPDRAFT_TRY(world.client.commands().size() == 1, 10000);
        UPDRAFT_COMPARE(world.client.commands()[0].toObject().value("action").toString(), QString("uninstall"));
    }

    void aWideReachIsCounted()
    {
        SendWorld world(22);

        world.install("3.0.0", { true, {}, {} });
        world.desk.next();
        world.desk.key()->use(world.key(world.alex));
        UPDRAFT_COMPARE(world.desk.mustCount(), 22);
        world.desk.setCounted("21");
        REQUIRE(!world.desk.whyNot().isEmpty());
        world.desk.setCounted(" 22 ");
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());
        world.desk.target()->choose(SendWorld::only(SendWorld::kLab));
        UPDRAFT_COMPARE(world.desk.mustCount(), 0);
    }

    void twoSignaturesCanNotBeLeftOut()
    {
        SendWorld world(2, { "install" });

        world.install("3.0.0", SendWorld::only(SendWorld::kLab));
        world.desk.next();
        world.desk.setSecond(false);
        REQUIRE(world.desk.second());
        UPDRAFT_COMPARE(world.desk.verb(), QString("Approve first"));
        world.desk.key()->use(world.key(world.alex));
        world.desk.next();
        UPDRAFT_TRY_COMPARE(world.count("/admin/pending", "pending"), 1, 10000);
        UPDRAFT_COMPARE(world.sent(), 0);

        // a key that may not sign this is refused here, and the sheet stays
        world.desk.begin(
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
            SendWorld::only(SendWorld::kLab)
        });
        world.desk.next();
        world.desk.key()->use(world.key(world.sam));
        world.desk.next();
        REQUIRE(!world.desk.problem().isEmpty());
        UPDRAFT_COMPARE(world.sent(), 0);
    }

    void theChoiceNeverGrowsByItself()
    {
        SendWorld world;
        TargetModel* model = world.desk.target();

        world.install("3.0.0", { false, {}, { SendWorld::kLab.toStdString(), "00000000000000ff" } });
        UPDRAFT_COMPARE(model->ticked(), 1); // one that is gone is left out
        model->setSearch("lobby");
        model->tickShown();
        UPDRAFT_COMPARE(model->ticked(), 2);
        REQUIRE(model->allShown());
        model->tickShown();
        UPDRAFT_COMPARE(model->ticked(), 1);
        model->setSearch({});
        model->setOnlyTicked(true);
        UPDRAFT_COMPARE(model->machines()->count(), 1);
        world.desk.close();
        world.install("3.0.0", { false, { "gone" }, {} });
        REQUIRE(model->target().isEmpty());
        world.desk.close();
        world.install("3.0.0", { false, {}, { "00000000000000ff" } }); // all of them are gone: nobody, never everyone
        REQUIRE(model->target().isEmpty());
        REQUIRE(!model->target().all);
    }

    void namesAreCheckedAsTheyAreTyped()
    {
        SendWorld world;

        world.desk.begin({ CommandAction::Collect, {}, {}, std::nullopt, {} });

        auto* collect = world.desk.formOf<CollectForm>();

        UPDRAFT_TRY_COMPARE(collect->lists()->rows()->count(), 1, 10000); // offered, from what the lab host reported
        REQUIRE(!collect->lists()->problem("../etc").isEmpty());
        REQUIRE(!collect->lists()->add("nginx ../etc")); // one bad name takes none of them along
        UPDRAFT_COMPARE(collect->lists()->count(), 0);
        REQUIRE(collect->lists()->add("nginx"));
        world.desk.target()->setKind(TargetModel::Everyone);
        UPDRAFT_COMPARE(world.desk.refusals().size(), 0); // Lobby doesn't say which lists it has
        REQUIRE(collect->lists()->add("mail"));
        UPDRAFT_COMPARE(world.desk.refusals().size(), 1);
        UPDRAFT_COMPARE(world.desk.refusals()[0].toMap()["why"].toString(), QString("Has no list “mail”"));

        world.desk.setAction("packages");

        auto* packages = world.desk.formOf<PackagesForm>();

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
        UPDRAFT_COMPARE(world.desk.refusals().size(), 1);
        UPDRAFT_COMPARE(world.desk.refusals()[0].toMap()["machine"].toString(),
                        QString("Lobby")); // not a Windows machine
        REQUIRE(packages->cautions().join(' ').contains("Security fixes wait too"));

        const auto built = packages->build({ world.desk.target()->target(), QDateTime::currentDateTimeUtc(), 1, 60 });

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
        SendWorld world;

        world.desk.begin({ CommandAction::Fetch, {}, {}, std::nullopt, {} });

        auto* form = world.desk.formOf<FetchForm>();

        form->setAddress("http://mirror.example.com/a.iso");
        REQUIRE(!form->addressProblem().isEmpty());
        form->setAddress("https://mirror.example.com/a%20b.iso");
        REQUIRE(!form->nameProblem().isEmpty());
        form->setName("ab.iso");
        form->setSha("12");
        REQUIRE(!form->shaProblem().isEmpty());
        form->setSize("0");
        REQUIRE(!form->sizeProblem().isEmpty());

        const QByteArray content(9 << 20, 'x');

        form->readCopy(world.file("copy.iso", content));
        REQUIRE(form->reading());
        REQUIRE(!world.desk.whyNot().isEmpty());
        UPDRAFT_TRY(!form->reading(), 10000);
        UPDRAFT_COMPARE(form->sha(), QString::fromStdString(base::Crypto::sha256Hex(content.toStdString())));
        UPDRAFT_COMPARE(form->size(), QString::number(content.size()));
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());
        form->setSha({});
        form->readCopy(world.file("copy.iso", content));
        form->stopReading();
        UPDRAFT_TRY(!form->reading(), 10000);
        UPDRAFT_COMPARE(form->sha(), QString()); // stopped: nothing of it is taken
    }

    // What a machine's system can't do is off for it, with the reason beside it, and on for one that can.
    void whatASystemCanNotDoIsOff()
    {
        SendWorld world;
        const QString lab = SendWorld::kLab;

        UPDRAFT_COMPARE(
            test::Fetch::run("POST", world.base().toStdString() + "/v1/report", "",
                             R"({"machine":")" + lab.toStdString() +
                                 R"(","lacks":{"packages":"no-manager","fetch":"old-system"},"reports":[]})")
                .status,
            200);
        world.client.refresh();
        UPDRAFT_TRY(world.client.machine(lab).contains(u"lacks"), 5000);
        world.desk.begin({ CommandAction::Packages, {}, {}, std::nullopt, SendWorld::only(lab) });

        const QVariantList actions = world.desk.actions();

        const auto why = [&](const QString& key)
        {
            const auto matches = [&](const QVariant& a)
            {
                return a.toMap()["key"] == key;
            };

            const auto it = std::ranges::find_if(actions, matches);

            REQUIRE(it != actions.end());
            return world.desk.actionWhys().at(it - actions.begin());
        };

        UPDRAFT_COMPARE(actions.size(), world.desk.actionWhys().size());
        REQUIRE(why("packages").contains("package manager"));
        REQUIRE(why("fetch").contains("too old"));
        UPDRAFT_COMPARE(why("install"), QString());
        UPDRAFT_COMPARE(world.desk.whyNot(), why("packages"));
        world.desk.setAction("fetch");
        UPDRAFT_COMPARE(world.desk.whyNot(), why("fetch"));
        world.desk.close();

        // for two of which one can't: that one is left out, and it says so
        world.desk.begin(
        {
            CommandAction::CheckNow,
            {},
            {},
            std::nullopt,
            { false, {}, { lab.toStdString(), QString(SendWorld::kLobby).toStdString() } }
        });
        UPDRAFT_COMPARE(why("fetch"), QString());
        world.desk.setAction("fetch");
        UPDRAFT_COMPARE(world.desk.refusals().size(), 1);
        REQUIRE(world.desk.refusals()[0].toMap()["why"].toString().contains("too old"));
    }
};

UPDRAFT_CASE(TstSend, whatASystemCanNotDoIsOff)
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
