// The Compliance page of the Qt Quick console, against a real in-process fleet server: the rules and who fails them,
// the rule editor as form, text and fix, exceptions, history, import and export.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "ComplianceQuickWorld.h"
#include "Form.h"
#include "updraft/db/Database.h"
#include "updraft/fleet_forms/PackagesForm.h"

#include <QClipboard>
#include <QFontInfo>
#include <QGuiApplication>
#include <QJsonDocument>

using namespace updraft;
using namespace updraft::fleet_ui;
using test::QuickLook;

namespace
{

const char* const kDisk = R"({"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10})";

QJsonObject json(const char* text)
{
    return QJsonDocument::fromJson(text).object();
}

}

class TstComplianceQuick : public QObject
{
public:
    void anEmptyPageOffersTheFirstRule()
    {
        ComplianceQuickWorld world;

        world.go("alice");
        REQUIRE(QuickLook::item(world.w(), "noRules"));
        world.look("compliance-0-empty");
        world.openEditor("emptyAction");
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "why"), QString("Give it a name."));
        world.type("ruleTitle", "At least 10 GB free");
        UPDRAFT_COMPARE(world.form()->id(), QString("at-least-10-gb-free")); // the id follows the name
        world.type("factField", "free");
        world.look("compliance-1-fact");
        QTest::keyClick(world.w(), Qt::Key_Return); // the fact that was offered
        QuickLook::settle();
        UPDRAFT_COMPARE(world.form()->fact(), QString("disk.free_gb"));
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "unit"), QString("GB"));
        world.form()->setOp(int(world.form()->ops().indexOf("is at least")));
        world.type("valueField", "ten");
        REQUIRE(world.form()->valueProblem().contains("number"));
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.look("compliance-2-problem");
        world.type("valueField", "10");
        world.click("yes");
        UPDRAFT_TRY_COMPARE(world.compliance()->failing()->count(), 2, 10000);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "ruleTitle"), 5000);
        UPDRAFT_COMPARE(world.saved().value("value").toDouble(), 10.0);
        UPDRAFT_COMPARE(world.compliance()->name(), QString("At least 10 GB free"));
    }

    void whoFailsAndHowFarAButtonReaches()
    {
        ComplianceQuickWorld world;

        world.go(
            "oscar",
            std::string(kDisk) +
                R"(,{"id":"kernel","title":"A kernel","fact":"os.kernel","op":"present","fix":{"interpreter":"sh","script":"echo hi\n"}})");

        ComplianceDesk* desk = world.compliance();

        UPDRAFT_COMPARE(desk->counts(), QString("1 pass (25%), 2 failing, 1 unknown"));
        UPDRAFT_COMPARE(desk->condition(), QString("rule disk \"Enough disk\": disk.free >= 10 GB"));
        REQUIRE(desk->failing()->rows()[0].value("line").toString().contains("disk.free_gb"));
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "sendToFailing"), QString("Send to 2 failing…"));
        REQUIRE(!QuickLook::item(world.w(), "runFix"));    // it has none
        REQUIRE(!QuickLook::enabled(world.w(), "except")); // for nobody in particular
        world.look("compliance-3-failing");
        world.click("machine-" + ComplianceQuickWorld::kLow);
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "sendToFailing"), QString("Send to 1 selected…"));
        world.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(desk->sendText(), QString("Send to 1 selected…")); // a refresh keeps what is ticked
        world.click("sendToFailing");
        UPDRAFT_TRY(QuickLook::item(world.w(), "action"), 5000);
        UPDRAFT_COMPARE(world.desk()->sending()->target()->target().machines,
                        std::vector<std::string>{ ComplianceQuickWorld::kLow.toStdString() });
        world.click("no");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "action"), 5000);
        world.click("machine-" + ComplianceQuickWorld::kLow); // none ticked: all that fail
        world.click("sendToFailing");
        UPDRAFT_TRY(QuickLook::item(world.w(), "action"), 5000);
        UPDRAFT_COMPARE(int(world.desk()->sending()->target()->target().machines.size()), 2);
        world.click("no");
        UPDRAFT_TRY(!QuickLook::item(world.w(), "action"), 5000);

        // to one of its machines and back, by its title
        world.click("open-" + ComplianceQuickWorld::kLow);
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Machines));

        MachineDetail* one = world.desk()->machines()->detail();

        UPDRAFT_COMPARE(one->machine(), ComplianceQuickWorld::kLow);
        one->setTab(MachineDetail::Compliance);
        UPDRAFT_TRY(one->findings()->count() > 0, 10000);
        UPDRAFT_COMPARE(one->findings()->rows()[0].value("rule").toString(), QString("Enough disk"));
        world.look("compliance-9-findings");
        world.compliance()->setSearch("kern");
        world.click("rule-disk");
        UPDRAFT_COMPARE(world.desk()->place(), int(ConsoleDesk::Compliance));
        UPDRAFT_COMPARE(desk->chosen(), QString("disk")); // whatever was searched for before

        world.type("ruleSearch", "kern");
        UPDRAFT_COMPARE(desk->chosen(), QString("kernel"));
        REQUIRE(QuickLook::item(world.w(), "runFix"));
        world.type("ruleSearch", "zzz");
        UPDRAFT_COMPARE(desk->state(), int(ComplianceDesk::NoMatch));
        world.click("emptyAction");
        UPDRAFT_COMPARE(desk->list()->count(), 2);
    }

    // For the failing machines only: a script opens the script editor, an operation on packages the send flow.
    void aFixOpensForTheMachinesThatFail()
    {
        ComplianceQuickWorld world;

        world.go(
            "oscar",
            R"({"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10,"fix":{"packages":{"op":"upgrade","packages":[{"name":"openssl"}]}}})");
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "runFix"), QString("Run fix on 2 failing…"));
        world.click("runFix");
        UPDRAFT_TRY(QuickLook::item(world.w(), "action"), 5000);

        const auto* form = qobject_cast<PackagesForm*>(world.desk()->sending()->form());

        REQUIRE(form);
        UPDRAFT_COMPARE(const_cast<PackagesForm*>(form)->names()->chosen(), QStringList{ "openssl" });
        UPDRAFT_COMPARE(int(world.desk()->sending()->target()->target().machines.size()), 2);
        world.click("no");

        QJsonObject script = world.saved();

        script["fix"] = QJsonObject
        {
            {
                "interpreter",
                "sh"
            },
            {
                "script",
                "rm -rf /tmp/old-builds\n"
            }
        };

        world.core.saveRules({ script });
        UPDRAFT_TRY(world.saved().value("fix").toObject().contains("script"), 10000);
        world.compliance()->tick(ComplianceQuickWorld::kFull);
        world.click("runFix");
        REQUIRE(world.made->editor()->made());
        REQUIRE(QFontInfo(QFont(quick_style::Theme::mono())).fixedPitch()); // what scripts and output are shown in

        ScriptEditorDesk* editor = world.made->editor()->desk();

        UPDRAFT_COMPARE(editor->source()->body(), QByteArray("rm -rf /tmp/old-builds\n"));

        QString why;
        const auto request = editor->request(&why);

        REQUIRE_MESSAGE(request, qPrintable(why));
        UPDRAFT_COMPARE(request->target.machines,
                        std::vector<std::string>{ ComplianceQuickWorld::kFull.toStdString() });
        world.made->editor()->window()->hide();
    }

    void aFailingMachineIsExceptedForAWhile()
    {
        ComplianceQuickWorld world;

        world.go("oscar", kDisk);
        world.click("machine-" + ComplianceQuickWorld::kLow);
        world.click("except");
        UPDRAFT_TRY(QuickLook::item(world.w(), "exceptionReason"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "why"), QString("Say why."));
        world.type("exceptionUntil", "2020-01-01");
        REQUIRE(world.compliance()->exception()->untilProblem().contains("past"));
        world.look("compliance-4-exception");
        world.type("exceptionUntil", QDateTime::currentDateTimeUtc().date().addDays(30).toString(Qt::ISODate));
        world.type("exceptionReason", "New disk ordered, ticket 4711");
        world.click("yes");

        ComplianceDesk* desk = world.compliance();

        UPDRAFT_TRY_COMPARE(desk->excepted()->count(), 1, 10000);
        UPDRAFT_COMPARE(desk->failing()->count(), 1);
        UPDRAFT_COMPARE(desk->list()->rows()[0].value("rate").toString(),
                        QString("25%"));                         // not failing, and not compliant either
        UPDRAFT_COMPARE(desk->exceptText(), QString("Except…")); // who is gone from the list is not ticked any more
        UPDRAFT_TRY(!QuickLook::item(world.w(), "exceptionReason"), 5000);
        world.click("choice1");
        REQUIRE(desk->excepted()->rows()[0].value("line").toString().contains("ticket 4711"));
        REQUIRE(desk->excepted()->rows()[0].value("line").toString().contains("oscar"));
        REQUIRE(!QuickLook::enabled(world.w(), "endException"));
        world.click("machine-" + ComplianceQuickWorld::kLow);
        world.client.refresh();
        test::Wait::wait(300);
        world.look("compliance-5-excepted");
        world.click("endException");

        QQuickItem* sure = nullptr;

        UPDRAFT_TRY((sure = world.w()->activeFocusItem()) && sure->objectName() == "no",
                    5000); // it asks, and Cancel has the keyboard
        UPDRAFT_COMPARE(desk->excepted()->count(), 1);
        world.click("yes");
        UPDRAFT_TRY_COMPARE(desk->failing()->count(), 2, 10000);
        UPDRAFT_COMPARE(desk->excepted()->count(), 0);
    }

    void aRuleIsDeletedAfterAsking()
    {
        ComplianceQuickWorld world;

        world.go("oscar", kDisk);
        world.click("deleteRule");
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "yes"), QString("Delete rule"));
        world.look("compliance-6-delete");
        world.click("no");
        UPDRAFT_COMPARE(int(world.core.rules().size()), 1);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "yes"), 5000);
        world.click("deleteRule");
        world.click("yes");
        UPDRAFT_TRY_COMPARE(world.compliance()->state(), int(ComplianceDesk::Empty), 10000);
    }

    void howItWentByDay()
    {
        ComplianceQuickWorld world;
        std::string err;
        const auto db = db::Database::open("sqlite://" + world.dir.filePath("fleet.sqlite").toStdString(), &err);

        REQUIRE_MESSAGE(db, err);

        const QDate today = QDateTime::currentDateTimeUtc().date();
        for (int ago = 40; ago > 0; --ago)
        {
            if (ago < 12 || ago > 18) // a week the server was off
            {
                REQUIRE(db->execute(
                    "INSERT INTO compliance_days(rule, day, passed, failed, unknown, excepted) VALUES (?,?,?,?,?,?)",
                    {
                        "disk", today.addDays(-ago).toString(Qt::ISODate).toStdString(), std::int64_t(100 - ago),
                        std::int64_t(ago), std::int64_t(ago % 5), std::int64_t(0)
                    }));
            }
        }

        world.go("vera", kDisk);
        world.click("choice2");
        UPDRAFT_TRY(world.compliance()->points().size() >= 33, 10000);
        REQUIRE(QuickLook::item(world.w(), "ruleHistory"));
        REQUIRE(world.compliance()->days()->rows()[0].value("name").toString() >
                world.compliance()->days()->rows()[1].value("name").toString()); // newest first
        world.look("compliance-7-history");
    }

    void aViewerLooksAndExports()
    {
        ComplianceQuickWorld world;

        world.go(
            "vera",
            R"({"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10,"fix":{"interpreter":"sh","script":"echo hi\n"}})");

        for (const char* off : { "addRule", "editRule", "deleteRule", "runFix", "sendToFailing", "except" })
        {
            CAPTURE(std::string(off));
            REQUIRE(QuickLook::item(world.w(), off));
            REQUIRE(!QuickLook::enabled(world.w(), off));
        }

        REQUIRE(QuickLook::text(world.w(), "ruleWhyNot").contains("operator"));
        REQUIRE(
            world.compliance()->condition().startsWith("rule disk")); // without the fix, whose text is not for viewers
        world.click("moreRules");
        REQUIRE(!QuickLook::enabled(world.w(), "importRules"));
        world.look("compliance-8-viewer");
        world.click("copyRules");
        REQUIRE(QGuiApplication::clipboard()->text().contains("Enough disk"));

        const QString path = world.dir.filePath("out.csv");

        const auto ask = [&](ComplianceDesk::File)
        {
            return path;
        };

        world.compliance()->setAskPath(ask);
        world.compliance()->exportResults();

        QFile file(path);

        REQUIRE(file.open(QIODevice::ReadOnly));
        REQUIRE(file.readAll().contains("Enough disk"));
        world.desk()->signOut();
        UPDRAFT_TRY_COMPARE(world.compliance()->list()->count(), 0, 5000);
        UPDRAFT_COMPARE(world.compliance()->name(), QString());
    }

    void rulesAreImportedAfterAsking()
    {
        ComplianceQuickWorld world;

        world.go(
            "oscar",
            R"({"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10,"fix":{"interpreter":"sh","script":"echo hi\n"}})");

        const QString path = world.dir.filePath("in.rules");

        const auto file = [&](const QByteArray& text)
        {
            QFile currentFile(path);

            REQUIRE(currentFile.open(QIODevice::WriteOnly));
            currentFile.write(text);
        };

        const auto ask = [&](ComplianceDesk::File)
        {
            return path;
        };

        world.compliance()->setAskPath(ask);
        file("rule disk \"Enough disk\": disk.fre >= 20 GB");
        world.compliance()->importRules();
        REQUIRE(world.desk()->message().contains("Line 1")); // nothing of a bad file is taken
        REQUIRE(!QuickLook::item(world.w(), "yes"));
        file("rule disk \"More disk\": disk.free >= 20 GB\nrule os \"An OS\": os.version exists");
        world.compliance()->importRules();
        UPDRAFT_TRY(QuickLook::item(world.w(), "yes"), 5000);
        world.look("compliance-9-import");
        world.click("yes");
        UPDRAFT_TRY_COMPARE(int(world.core.rules().size()), 2, 10000);
        UPDRAFT_COMPARE(world.saved().value("title").toString(), QString("More disk"));
        UPDRAFT_COMPARE(world.saved().value("fix")["script"].toString(),
                        QString("echo hi\n")); // a rule that comes without a fix keeps it

        QString why;

        REQUIRE(!ComplianceDesk::readRules(R"({"rules":[{"id":"a","title":"x"}]})", &why));
        REQUIRE(why.contains("Rule 1"));
        REQUIRE(!ComplianceDesk::readRules("{}", &why));
        REQUIRE(!ComplianceDesk::readRules("", &why));

        const QByteArray twice = QByteArray(R"({"rules":[)") + kDisk + "," + kDisk + "]}";

        REQUIRE(!ComplianceDesk::readRules(twice, &why));
        REQUIRE(why.contains("two rules"));
        world.compliance()->exportRules(); // what is exported comes in again

        QFile currentFile(path);

        REQUIRE(currentFile.open(QIODevice::ReadOnly));

        const auto back = ComplianceDesk::readRules(currentFile.readAll(), &why);

        REQUIRE_MESSAGE(back, qPrintable(why));
        UPDRAFT_COMPARE(int(back->size()), 2);
    }

    void theTextIsColouredCompletedAndChecked()
    {
        ComplianceQuickWorld world;

        world.go("oscar", kDisk);
        world.openEditor("editRule");
        UPDRAFT_TRY(QuickLook::item(world.w(), "ruleId"), 5000);
        REQUIRE(!QuickLook::enabled(world.w(), "ruleId"));
        world.look("rule-1-form");
        world.page(1);
        UPDRAFT_TRY(QuickLook::item(world.w(), "ruleText"), 5000);
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "ruleText"),
                        QString("rule disk \"Enough disk\": disk.free >= 10 GB"));
        world.type("ruleText", "rule disk: dis"); // words come as one types
        UPDRAFT_TRY(QuickLook::item(world.w(), "ruleWords"), 5000);
        world.look("rule-2-completion");
        QTest::keyClick(world.w(), Qt::Key_Escape);
        QuickLook::settle();
        REQUIRE(!QuickLook::item(world.w(), "ruleWords"));
        REQUIRE(QuickLook::item(world.w(), "ruleText")); // the words went, not the sheet
        QTest::keyClick(world.w(), Qt::Key_Space, Qt::ControlModifier);
        QuickLook::settle();
        QTest::keyClick(world.w(), Qt::Key_Return);
        QuickLook::settle();
        REQUIRE(world.form()->text().startsWith("rule disk: disk."));
        REQUIRE(!QuickLook::item(world.w(), "ruleWords"));
        world.type("ruleText", "rule disk: dsk.free >= 10 GB");
        REQUIRE(world.form()->textProblem().startsWith("Line 1, column 12"));
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        world.look("rule-3-problem");
        world.page(0);
        UPDRAFT_COMPARE(world.form()->page(), int(RuleForm::Text)); // it stays, and says why
        REQUIRE(!QuickLook::text(world.w(), "pageProblem").isEmpty());
        world.type("ruleText", "rule disk \"Enough disk\": disk.free >= 20 GB and os.kernel exists");
        REQUIRE(QuickLook::text(world.w(), "pageProblem").contains("several conditions"));
        world.look("rule-4-several");
        world.type("ruleText", "rule disk \"Enough disk\": disk.free >= 20 GB");
        world.page(0);
        UPDRAFT_COMPARE(world.form()->value(), QString("20"));
        world.page(2);
        world.look("rule-5-fix");
        world.type("script", "echo hi");
        world.click("yes");
        UPDRAFT_TRY_COMPARE(world.saved().value("value").toInt(), 20, 10000);
        UPDRAFT_COMPARE(world.saved().value("fix")["script"].toString(), QString("echo hi"));
        UPDRAFT_TRY(!QuickLook::item(world.w(), "script"), 5000);

        world.openEditor("editRule"); // it is there again, and as packages
        world.page(2);
        UPDRAFT_COMPARE(QuickLook::text(world.w(), "script"), QString("echo hi"));
        world.form()->setFix(int(world.form()->fixes().indexOf("Update software")));
        world.look("rule-6-packages");
        world.click("no");
        UPDRAFT_COMPARE(world.saved().value("fix")["script"].toString(), QString("echo hi"));
    }

    void onlyValidRulesAreBuilt()
    {
        Form form;

        UPDRAFT_COMPARE(form.f.groups(), (QStringList{ "Every machine", "lab" }));
        REQUIRE(form.f.facts().contains("product.acme-app.installed"));
        form.type("Enough disk", "disk.free_gb", "is at least", "10");
        UPDRAFT_COMPARE(form.f.values(), QStringList{ "4" }); // seen on a machine
        form.f.setId("Bad Id!");
        REQUIRE(!form.f.idProblem().isEmpty());
        form.f.save();
        REQUIRE(form.saved.isEmpty());
        form.f.setId("disk-space");
        form.f.setTitle("Another name");
        UPDRAFT_COMPARE(form.f.id(), QString("disk-space")); // typed: it follows no more
        form.f.setGroup(1);
        form.f.save();
        UPDRAFT_COMPARE(
            form.saved,
            json(
                R"({"id":"disk-space","title":"Another name","fact":"disk.free_gb","op":"ge","value":10,"host_group":"lab"})"));

        Form otherForm({}, { form.saved });

        otherForm.type("Disk space", "disk.free_gb", "is at least", "10");
        REQUIRE(otherForm.f.idProblem().contains("already"));
        REQUIRE(!otherForm.f.whyNot().isEmpty());
        otherForm.f.setTitle(QString(121, u'x'));
        REQUIRE(!otherForm.f.titleProblem().isEmpty());
    }

    // The field's type says which operators, which answers and what a value looks like.
    void theFormFollowsTheSchema()
    {
        Form form;

        form.f.setFact("security.firewall");
        REQUIRE(form.f.fixedValues());
        UPDRAFT_COMPARE(form.f.values(), (QStringList{ "on", "off" }));
        UPDRAFT_COMPARE(form.f.value(), QString("on"));
        REQUIRE(!form.f.ops().contains("is at least"));
        form.type("Agent", "agent.version", "is version ≥", "latest");
        REQUIRE(form.f.valueProblem().contains("1.2.0"));
        form.f.setValue("1.2.0");
        UPDRAFT_COMPARE(form.f.valueProblem(), QString());
        form.f.setOp(int(form.f.ops().indexOf("is reported")));
        REQUIRE(!form.f.takesValue());
        form.f.save();
        REQUIRE(!form.saved.contains("value"));
        form.f.setFact("bad fact");
        REQUIRE(!form.f.factProblem().isEmpty());
        form.f.setFact("custom.fact"); // one the schema does not know takes them all
        UPDRAFT_COMPARE(int(form.f.ops().size()), 18);
        form.f.setValue("x");
        form.f.setPage(RuleForm::Text);
        UPDRAFT_COMPARE(form.f.page(), int(RuleForm::Fields));
        REQUIRE(form.f.pageProblem().contains("no name in the rule language"));
    }

    void formAndTextStayInStep()
    {
        Form form;

        form.type("Plenty", "disk.free_gb", "is at least", "10");
        form.f.setPage(RuleForm::Text);
        UPDRAFT_COMPARE(form.f.text(), QString("rule plenty \"Plenty\": disk.free >= 10 GB"));
        form.f.setText("rule r \"Plenty\": disk.free >= 20 GB and os.kernel exists");
        form.f.setPage(RuleForm::Fields);
        UPDRAFT_COMPARE(form.f.page(), int(RuleForm::Text));
        form.f.save();
        REQUIRE(form.saved.contains("expr"));
        UPDRAFT_COMPARE(form.saved.value("id").toString(), QString("r"));

        Form tree(json(
            R"({"id":"t","title":"T","expr":{"any":[{"fact":"os.kernel","op":"present"},{"fact":"disk.free_gb","op":"ge","value":1}]}})"));

        UPDRAFT_COMPARE(tree.f.page(), int(RuleForm::Text));
        UPDRAFT_COMPARE(tree.f.text(), QString("rule t \"T\": os.kernel exists or disk.free >= 1 GB"));
        REQUIRE(tree.f.pageProblem().contains("several conditions"));

        Form half; // what is not finished is not lost

        half.f.setTitle("Half");
        half.f.setPage(RuleForm::Text);
        UPDRAFT_COMPARE(half.f.page(), int(RuleForm::Fields));
        REQUIRE(half.f.pageProblem().contains("Choose the fact"));
    }

    void badTextAndRenamingAreRefused()
    {
        Form form;

        form.f.setPage(RuleForm::Text);
        form.f.setText("rule r \"T\": disk.free >= 10"); // a size needs its unit
        form.f.save();
        REQUIRE(form.saved.isEmpty());
        REQUIRE(form.f.textProblem().contains("expected a unit"));
        form.f.setText("rule r: disk.free >= 10 GB\nrule s: disk.free >= 10 GB");
        REQUIRE(form.f.textProblem().contains("found 2"));

        Form old(json(kDisk));

        old.f.setId("other");
        UPDRAFT_COMPARE(old.f.id(), QString("disk"));
        old.f.setPage(RuleForm::Text);
        old.f.setText("rule other \"T\": disk.free >= 1 GB");
        old.f.save();
        REQUIRE(old.saved.isEmpty());
        REQUIRE(old.f.textProblem().contains("can't change"));
    }

    void theFixIsKept()
    {
        QJsonObject rule = json(kDisk);

        const QJsonObject fix
        {
            {
                "interpreter",
                "python3"
            },
            {
                "script",
                "print(1)\r\n"
            }
        };

        rule["fix"] = fix;

        for (const int page : { 0, 1, 2 })
        {
            // saved from any page, with its line ends
            Form form(rule);

            form.f.setPage(page);
            form.f.save();
            UPDRAFT_COMPARE(form.saved.value("fix").toObject(), fix);
        }

        Form text(rule); // the text is what counts after a look at the fix

        text.f.setPage(RuleForm::Text);
        text.f.setText("rule disk \"T\": disk.free >= 7 GB");
        text.f.setPage(RuleForm::Fix);
        text.f.save();
        UPDRAFT_COMPARE(text.saved.value("value").toInt(), 7);
        text.f.setPage(RuleForm::Fields);
        UPDRAFT_COMPARE(text.f.value(), QString("7"));

        QJsonObject stripped = rule; // without its text it is never saved as "no fix"

        stripped["fix"] = QJsonObject
        {
            {
                "interpreter",
                "sh"
            }
        };

        Form form(stripped);

        REQUIRE(form.f.fixKept());
        form.f.save();
        REQUIRE(form.saved.isEmpty());

        stripped["fix"] = QJsonObject
        {
            {
                "packages",
                QJsonObject{ { "op", "install" } }
            }
        };

        Form currentForm(stripped);

        currentForm.f.save();
        REQUIRE(currentForm.saved.isEmpty());
    }

    void aFixIsEditedInTheWindow()
    {
        ComplianceQuickWorld world;

        world.go(
            "oscar",
            R"({"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10,"fix":{"interpreter":"sh","script":"echo hi\r\n"}})");
        world.openEditor("editRule");
        world.page(2);

        QQuickItem* area = QuickLook::item(world.w(), "script");

        world.page(0);
        world.form()->setShown(true);
        world.form()->setAdvice("Empty the bin.");
        QuickLook::settle();
        REQUIRE(QuickLook::item(world.w(), "ruleAdvice")->isVisible());
        QuickLook::snapBoth(world.w(), "rule-advice");
        world.page(2);
        REQUIRE(area);
        UPDRAFT_COMPARE(area->property("text").toString(), QString("echo hi\n"));
        area->setProperty("text", QString(20000, u'x'));
        REQUIRE(world.form()->fixProblem().contains("16 KiB"));
        REQUIRE(!QuickLook::enabled(world.w(), "yes"));
        area->setProperty("text", ""); // empty: no fix
        world.click("yes");
        UPDRAFT_TRY(!world.saved().contains("fix"), 10000);
        UPDRAFT_TRY(!QuickLook::item(world.w(), "rulePages"), 5000);

        QJsonObject python = json(
            R"({"id":"os","title":"OS","fact":"os.version","op":"present","fix":{"interpreter":"python3","script":"print(1)\n"}})");
        QJsonObject sh = world.saved();

        sh["fix"] = QJsonObject
        {
            {
                "interpreter",
                "sh"
            },
            {
                "script",
                "echo hi\n"
            }
        };

        world.core.saveRules({ sh, python, json(R"({"id":"none","title":"None","fact":"os.kernel","op":"present"})") });
        UPDRAFT_TRY_COMPARE(world.compliance()->list()->count(), 3, 10000);

        for (const char* id : { "disk", "os", "none", "os", "disk" })
        {
            // one rule's script never ends up in another's
            world.compliance()->choose(id);

            const QByteArray before = world.compliance()->fixable()
                                          ? world.saved(QString(id) == "os").value("fix")["script"].toString().toUtf8()
                                          : QByteArray();

            world.openEditor("editRule");
            world.page(2);
            UPDRAFT_COMPARE(world.form()->fixScript(), before);
            UPDRAFT_COMPARE(QuickLook::text(world.w(), "script").toUtf8(), before);
            world.click("no");
            UPDRAFT_TRY(!QuickLook::item(world.w(), "rulePages"), 5000);
        }
    }

    void aFixCanBeAnOperationOnPackages()
    {
        QJsonObject rule = json(kDisk);

        const QJsonObject fix
        {
            {
                "packages",
                QJsonObject
                {
                    { "op", "upgrade" },
                    { "packages", QJsonArray{ QJsonObject{ { "name", "openssl" } } } }
                }
            }
        };

        rule["fix"] = fix;

        Form form(rule);

        UPDRAFT_COMPARE(form.f.fixes()[form.f.fix()], QString("Update software"));
        UPDRAFT_COMPARE(form.f.packages()->chosen(), QStringList{ "openssl" });
        REQUIRE(form.f.fixTakesNames());
        REQUIRE(form.f.packages()->problem("-rf").contains("a package name"));
        REQUIRE(!form.f.packages()->add("-rf"));
        form.f.save();
        UPDRAFT_COMPARE(form.saved.value("fix").toObject(), fix);
        UPDRAFT_COMPARE(form.f.fixHint(), QString());
        form.f.packages()->choose({});
        REQUIRE(form.f.fixHint().contains("every update")); // no name is an answer too, and it says which
        form.f.setFix(int(form.f.fixes().indexOf("Install packages")));
        form.f.packages()->choose({}); // installing needs a name
        REQUIRE(!form.f.fixProblem().isEmpty());
        form.f.setFix(0); // back to a script that is empty: no fix
        form.saved = {};

        const auto now = [&](const QJsonObject& r)
        {
            form.saved = r;
            return QString();
        };

        form.f.begin(rule, {}, now);
        form.f.setFix(0);
        form.f.save();
        REQUIRE((!form.saved.isEmpty() && !form.saved.contains("fix")));
    }

    void theAdviceIsKeptAndChecked()
    {
        QJsonObject rule = json(kDisk);
        Form none(rule);

        none.f.save();
        REQUIRE((!none.saved.isEmpty() && !none.saved.contains("notice")));
        rule["notice"] = "Empty the bin.";

        for (const int page : { 0, 1, 2 })
        {
            Form form(rule);

            REQUIRE((form.f.isShown() && form.f.advice() == "Empty the bin."));
            form.f.setPage(page);
            form.f.save();
            UPDRAFT_COMPARE(form.saved.value("notice").toString(), QString("Empty the bin."));
        }

        Form form(rule);

        form.f.setAdvice(QString(201, 'x'));
        REQUIRE((!form.f.adviceProblem().isEmpty() && !form.f.whyNot().isEmpty()));
        form.f.setShown(false);
        REQUIRE(form.f.whyNot().isEmpty());
        form.f.save();
        REQUIRE(!form.saved.contains("notice"));
    }
};

UPDRAFT_CASE(TstComplianceQuick, anEmptyPageOffersTheFirstRule)
UPDRAFT_CASE(TstComplianceQuick, whoFailsAndHowFarAButtonReaches)
UPDRAFT_CASE(TstComplianceQuick, aFixOpensForTheMachinesThatFail)
UPDRAFT_CASE(TstComplianceQuick, aFailingMachineIsExceptedForAWhile)
UPDRAFT_CASE(TstComplianceQuick, aRuleIsDeletedAfterAsking)
UPDRAFT_CASE(TstComplianceQuick, howItWentByDay)
UPDRAFT_CASE(TstComplianceQuick, aViewerLooksAndExports)
UPDRAFT_CASE(TstComplianceQuick, rulesAreImportedAfterAsking)
UPDRAFT_CASE(TstComplianceQuick, theTextIsColouredCompletedAndChecked)
UPDRAFT_CASE(TstComplianceQuick, onlyValidRulesAreBuilt)
UPDRAFT_CASE(TstComplianceQuick, theFormFollowsTheSchema)
UPDRAFT_CASE(TstComplianceQuick, formAndTextStayInStep)
UPDRAFT_CASE(TstComplianceQuick, badTextAndRenamingAreRefused)
UPDRAFT_CASE(TstComplianceQuick, theFixIsKept)
UPDRAFT_CASE(TstComplianceQuick, aFixIsEditedInTheWindow)
UPDRAFT_CASE(TstComplianceQuick, aFixCanBeAnOperationOnPackages)
UPDRAFT_CASE(TstComplianceQuick, theAdviceIsKeptAndChecked)
