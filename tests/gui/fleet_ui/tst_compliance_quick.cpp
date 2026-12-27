// The Compliance page of the Qt Quick console, against a real in-process fleet server: the rules and who fails them, the
// rule editor as form, text and fix, exceptions, history, import and export.
// UPDRAFT_SCREENSHOTS=<dir> saves the views in light and dark mode.
#include "../support/FleetPeople.h"
#include "updraft/db/Database.h"
#include "updraft/fleet_ui/SendForms.h"

#include <QClipboard>
#include <QFontInfo>
#include <QGuiApplication>
#include <QJsonDocument>

using namespace updraft;
using namespace updraft::fleet_ui;
using test::FleetPeople;
using test::QuickLook;

namespace
{

const QString kLow = "0123456789abcdef", kRoomy = "fedcba9876543210", kFull = "aaaabbbbccccdddd",
              kSilent = "1234123412341234";
const char* const kDisk = R"({"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10})";

struct World : FleetPeople
{
    World()
    {
        machine(kLow, "Build Mac", R"({"disk.free_gb":4,"os.version":"macOS 27.2"})");
        machine(kFull, "Studio", R"({"disk.free_gb":1})");
        machine(kRoomy, "Front desk", R"({"disk.free_gb":400,"os.version":"macOS 27.1"})");
        machine(kSilent, "Lobby", R"({"cpu.percent":3})");
    }

    ComplianceDesk* compliance() const { return desk()->compliance(); }

    RuleForm* form() const { return compliance()->form(); }

    void machine(const QString& id, const std::string& label, const std::string& facts) const
    {
        report(R"({"type":"telemetry","machine":")" + id.toStdString() +
               R"(","platform":"macos-arm64","agent":"1.2.0","label":")" + label +
               R"(","host_groups":["lab"],"facts":)" + facts + "}");
    }

    void go(const QString& user, const std::string& rules = {})
    {
        if (!rules.empty())
        {
            UPDRAFT_COMPARE(
                s.call("PUT", "/admin/rules", "shared", *base::Json::parse(R"({"rules":[)" + rules + "]}")).status,
                200);
        }

        enter(user);
        desk()->setPlace(ConsoleDesk::Compliance);
        UPDRAFT_TRY(compliance()->state() == (rules.empty() ? ComplianceDesk::Empty : ComplianceDesk::Shown), 10000);
        UPDRAFT_TRY_COMPARE(int(core.rules().size()), rules.empty() ? 0 : compliance()->list()->count(), 10000);
        QuickLook::settle();
    }

    // The sheet of the rule, once it has the keyboard; and its pages, whose names the page behind it uses too.
    void openEditor(const QString& button)
    {
        click(button);
        UPDRAFT_TRY(QuickLook::item(w(), "rulePages"), 5000);
        test::Wait::wait(250);
    }

    void page(int i) const
    {
        auto* all = QuickLook::item(w(), "rulePages");
        QQuickItem* one = nullptr;
        REQUIRE(all);

        for (QQuickItem* row : all->childItems())
        {
            for (QQuickItem* c : row->childItems())
            {
                if (c->objectName() == "choice" + QString::number(i))
                {
                    one = c;
                }
            }
        }

        REQUIRE(one);
        test::Wait::wait(60);
        QTest::mouseClick(w(), Qt::LeftButton, {},
                          one->mapToScene(QPointF(one->width() / 2, one->height() / 2)).toPoint());
        QuickLook::settle();
    }

    QJsonObject saved(int i = 0) const { return core.rules().at(i).toObject(); }
};

QJsonObject json(const char* text)
{
    return QJsonDocument::fromJson(text).object();
}

// The form by itself: what it takes, and what it would save.
struct Form
{
    RuleForm f;
    QJsonObject saved;

    explicit Form(const QJsonObject& rule = {}, const QJsonArray& rules = {})
    {
        f.setMachines(
            QJsonDocument::fromJson(
                R"([{"host_groups":["lab"],"facts":{"disk.free_gb":4,"os.version":"macOS 27.2"},"products":[{"product":"acme-app","installed":"1.0.0"}]}])")
                .array());
        f.begin(rule, rules,
                [this](const QJsonObject& r)
                {
                    saved = r;
                    return QString();
                });
    }

    void type(const QString& title, const QString& fact, const QString& op, const QString& value)
    {
        f.setTitle(title);
        f.setFact(fact);
        f.setOp(int(f.ops().indexOf(op)));
        f.setValue(value);
    }
};

} // namespace

class TstComplianceQuick : public QObject
{
public:
    // ---- the page ----

    void anEmptyPageOffersTheFirstRule()
    {
        World w;
        w.go("alice");
        REQUIRE(QuickLook::item(w.w(), "noRules"));
        w.look("compliance-0-empty");
        w.openEditor("emptyAction");
        REQUIRE(!QuickLook::enabled(w.w(), "yes"));
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "why"), QString("Give it a name."));
        w.type("ruleTitle", "At least 10 GB free");
        UPDRAFT_COMPARE(w.form()->id(), QString("at-least-10-gb-free")); // the id follows the name
        w.type("factField", "free");
        w.look("compliance-1-fact");
        QTest::keyClick(w.w(), Qt::Key_Return); // the fact that was offered
        QuickLook::settle();
        UPDRAFT_COMPARE(w.form()->fact(), QString("disk.free_gb"));
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "unit"), QString("GB"));
        w.form()->setOp(int(w.form()->ops().indexOf("is at least")));
        w.type("valueField", "ten");
        REQUIRE(w.form()->valueProblem().contains("number"));
        REQUIRE(!QuickLook::enabled(w.w(), "yes"));
        w.look("compliance-2-problem");
        w.type("valueField", "10");
        w.click("yes");
        UPDRAFT_TRY_COMPARE(w.compliance()->failing()->count(), 2, 10000);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "ruleTitle"), 5000);
        UPDRAFT_COMPARE(w.saved().value("value").toDouble(), 10.0);
        UPDRAFT_COMPARE(w.compliance()->name(), QString("At least 10 GB free"));
    }

    void whoFailsAndHowFarAButtonReaches()
    {
        World w;
        w.go(
            "oscar",
            std::string(kDisk) +
                R"(,{"id":"kernel","title":"A kernel","fact":"os.kernel","op":"present","fix":{"interpreter":"sh","script":"echo hi\n"}})");
        ComplianceDesk* c = w.compliance();
        UPDRAFT_COMPARE(c->counts(), QString("1 pass (25%), 2 failing, 1 unknown"));
        UPDRAFT_COMPARE(c->condition(), QString("rule disk \"Enough disk\": disk.free >= 10 GB"));
        REQUIRE(c->failing()->rows()[0].value("line").toString().contains("disk.free_gb"));
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "sendToFailing"), QString("Send to 2 failing…"));
        REQUIRE(!QuickLook::item(w.w(), "runFix"));    // it has none
        REQUIRE(!QuickLook::enabled(w.w(), "except")); // for nobody in particular
        w.look("compliance-3-failing");
        w.click("machine-" + kLow);
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "sendToFailing"), QString("Send to 1 selected…"));
        w.client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(c->sendText(), QString("Send to 1 selected…")); // a refresh keeps what is ticked
        w.click("sendToFailing");
        UPDRAFT_TRY(QuickLook::item(w.w(), "action"), 5000);
        UPDRAFT_COMPARE(w.desk()->sending()->target()->target().machines,
                        std::vector<std::string>{ kLow.toStdString() });
        w.click("no");
        UPDRAFT_TRY(!QuickLook::item(w.w(), "action"), 5000);
        w.click("machine-" + kLow); // none ticked: all that fail
        w.click("sendToFailing");
        UPDRAFT_TRY(QuickLook::item(w.w(), "action"), 5000);
        UPDRAFT_COMPARE(int(w.desk()->sending()->target()->target().machines.size()), 2);
        w.click("no");
        UPDRAFT_TRY(!QuickLook::item(w.w(), "action"), 5000);

        // to one of its machines and back, by its title
        w.click("open-" + kLow);
        UPDRAFT_COMPARE(w.desk()->place(), int(ConsoleDesk::Machines));
        MachineDetail* one = w.desk()->machines()->detail();
        UPDRAFT_COMPARE(one->machine(), kLow);
        one->setTab(MachineDetail::Compliance);
        UPDRAFT_TRY(one->findings()->count() > 0, 10000);
        UPDRAFT_COMPARE(one->findings()->rows()[0].value("rule").toString(), QString("Enough disk"));
        w.look("compliance-9-findings");
        w.compliance()->setSearch("kern");
        w.click("rule-disk");
        UPDRAFT_COMPARE(w.desk()->place(), int(ConsoleDesk::Compliance));
        UPDRAFT_COMPARE(c->chosen(), QString("disk")); // whatever was searched for before

        w.type("ruleSearch", "kern");
        UPDRAFT_COMPARE(c->chosen(), QString("kernel"));
        REQUIRE(QuickLook::item(w.w(), "runFix"));
        w.type("ruleSearch", "zzz");
        UPDRAFT_COMPARE(c->state(), int(ComplianceDesk::NoMatch));
        w.click("emptyAction");
        UPDRAFT_COMPARE(c->list()->count(), 2);
    }

    // For the failing machines only: a script opens the script editor, an operation on packages the send flow.
    void aFixOpensForTheMachinesThatFail()
    {
        World w;
        w.go(
            "oscar",
            R"({"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10,"fix":{"packages":{"op":"upgrade","packages":[{"name":"openssl"}]}}})");
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "runFix"), QString("Run fix on 2 failing…"));
        w.click("runFix");
        UPDRAFT_TRY(QuickLook::item(w.w(), "action"), 5000);
        const auto* p = qobject_cast<PackagesForm*>(w.desk()->sending()->form());
        REQUIRE(p);
        UPDRAFT_COMPARE(const_cast<PackagesForm*>(p)->names()->chosen(), QStringList{ "openssl" });
        UPDRAFT_COMPARE(int(w.desk()->sending()->target()->target().machines.size()), 2);
        w.click("no");

        QJsonObject script = w.saved();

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

        w.core.saveRules({ script });
        UPDRAFT_TRY(w.saved().value("fix").toObject().contains("script"), 10000);
        w.compliance()->tick(kFull);
        w.click("runFix");
        REQUIRE(w.made->editor()->made());
        REQUIRE(QFontInfo(QFont(quick_style::Theme::mono())).fixedPitch()); // what scripts and output are shown in
        ScriptEditorDesk* editor = w.made->editor()->desk();
        UPDRAFT_COMPARE(editor->source()->body(), QByteArray("rm -rf /tmp/old-builds\n"));
        QString why;
        const auto request = editor->request(&why);
        REQUIRE_MESSAGE(request, qPrintable(why));
        UPDRAFT_COMPARE(request->target.machines, std::vector<std::string>{ kFull.toStdString() });
        w.made->editor()->window()->hide();
    }

    void aFailingMachineIsExceptedForAWhile()
    {
        World w;
        w.go("oscar", kDisk);
        w.click("machine-" + kLow);
        w.click("except");
        UPDRAFT_TRY(QuickLook::item(w.w(), "exceptionReason"), 5000);
        REQUIRE(!QuickLook::enabled(w.w(), "yes"));
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "why"), QString("Say why."));
        w.type("exceptionUntil", "2020-01-01");
        REQUIRE(w.compliance()->exception()->untilProblem().contains("past"));
        w.look("compliance-4-exception");
        w.type("exceptionUntil", QDateTime::currentDateTimeUtc().date().addDays(30).toString(Qt::ISODate));
        w.type("exceptionReason", "New disk ordered, ticket 4711");
        w.click("yes");
        ComplianceDesk* c = w.compliance();
        UPDRAFT_TRY_COMPARE(c->excepted()->count(), 1, 10000);
        UPDRAFT_COMPARE(c->failing()->count(), 1);
        UPDRAFT_COMPARE(c->list()->rows()[0].value("rate").toString(),
                        QString("25%"));                      // not failing, and not compliant either
        UPDRAFT_COMPARE(c->exceptText(), QString("Except…")); // who is gone from the list is not ticked any more
        UPDRAFT_TRY(!QuickLook::item(w.w(), "exceptionReason"), 5000);
        w.click("choice1");
        REQUIRE(c->excepted()->rows()[0].value("line").toString().contains("ticket 4711"));
        REQUIRE(c->excepted()->rows()[0].value("line").toString().contains("oscar"));
        REQUIRE(!QuickLook::enabled(w.w(), "endException"));
        w.click("machine-" + kLow);
        w.client.refresh();
        test::Wait::wait(300);
        w.look("compliance-5-excepted");
        w.click("endException");
        QQuickItem* sure = nullptr;
        UPDRAFT_TRY((sure = w.w()->activeFocusItem()) && sure->objectName() == "no",
                    5000); // it asks, and Cancel has the keyboard
        UPDRAFT_COMPARE(c->excepted()->count(), 1);
        w.click("yes");
        UPDRAFT_TRY_COMPARE(c->failing()->count(), 2, 10000);
        UPDRAFT_COMPARE(c->excepted()->count(), 0);
    }

    void aRuleIsDeletedAfterAsking()
    {
        World w;
        w.go("oscar", kDisk);
        w.click("deleteRule");
        UPDRAFT_TRY(QuickLook::item(w.w(), "yes"), 5000);
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "yes"), QString("Delete rule"));
        w.look("compliance-6-delete");
        w.click("no");
        UPDRAFT_COMPARE(int(w.core.rules().size()), 1);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "yes"), 5000);
        w.click("deleteRule");
        w.click("yes");
        UPDRAFT_TRY_COMPARE(w.compliance()->state(), int(ComplianceDesk::Empty), 10000);
    }

    void howItWentByDay()
    {
        World w;
        std::string err;
        const auto db = db::Database::open("sqlite://" + w.dir.filePath("fleet.sqlite").toStdString(), &err);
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

        w.go("vera", kDisk);
        w.click("choice2");
        UPDRAFT_TRY(w.compliance()->points().size() >= 33, 10000);
        REQUIRE(QuickLook::item(w.w(), "ruleHistory"));
        REQUIRE(w.compliance()->days()->rows()[0].value("name").toString() >
                w.compliance()->days()->rows()[1].value("name").toString()); // newest first
        w.look("compliance-7-history");
    }

    void aViewerLooksAndExports()
    {
        World w;
        w.go(
            "vera",
            R"({"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10,"fix":{"interpreter":"sh","script":"echo hi\n"}})");

        for (const char* off : { "addRule", "editRule", "deleteRule", "runFix", "sendToFailing", "except" })
        {
            CAPTURE(std::string(off));
            REQUIRE(QuickLook::item(w.w(), off));
            REQUIRE(!QuickLook::enabled(w.w(), off));
        }

        REQUIRE(QuickLook::text(w.w(), "ruleWhyNot").contains("operator"));
        REQUIRE(w.compliance()->condition().startsWith("rule disk")); // without the fix, whose text is not for viewers
        w.click("moreRules");
        REQUIRE(!QuickLook::enabled(w.w(), "importRules"));
        w.look("compliance-8-viewer");
        w.click("copyRules");
        REQUIRE(QGuiApplication::clipboard()->text().contains("Enough disk"));
        const QString path = w.dir.filePath("out.csv");
        w.compliance()->setAskPath(
            [&](ComplianceDesk::File)
            {
                return path;
            });
        w.compliance()->exportResults();
        QFile f(path);
        REQUIRE(f.open(QIODevice::ReadOnly));
        REQUIRE(f.readAll().contains("Enough disk"));
        w.desk()->signOut();
        UPDRAFT_TRY_COMPARE(w.compliance()->list()->count(), 0, 5000);
        UPDRAFT_COMPARE(w.compliance()->name(), QString());
    }

    void rulesAreImportedAfterAsking()
    {
        World w;
        w.go(
            "oscar",
            R"({"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10,"fix":{"interpreter":"sh","script":"echo hi\n"}})");
        const QString path = w.dir.filePath("in.rules");
        const auto file = [&](const QByteArray& text)
        {
            QFile f(path);
            REQUIRE(f.open(QIODevice::WriteOnly));
            f.write(text);
        };

        w.compliance()->setAskPath(
            [&](ComplianceDesk::File)
            {
                return path;
            });
        file("rule disk \"Enough disk\": disk.fre >= 20 GB");
        w.compliance()->importRules();
        REQUIRE(w.desk()->message().contains("Line 1")); // nothing of a bad file is taken
        REQUIRE(!QuickLook::item(w.w(), "yes"));
        file("rule disk \"More disk\": disk.free >= 20 GB\nrule os \"An OS\": os.version exists");
        w.compliance()->importRules();
        UPDRAFT_TRY(QuickLook::item(w.w(), "yes"), 5000);
        w.look("compliance-9-import");
        w.click("yes");
        UPDRAFT_TRY_COMPARE(int(w.core.rules().size()), 2, 10000);
        UPDRAFT_COMPARE(w.saved().value("title").toString(), QString("More disk"));
        UPDRAFT_COMPARE(w.saved().value("fix")["script"].toString(),
                        QString("echo hi\n")); // a rule that comes without a fix keeps it

        QString why;
        REQUIRE(!ComplianceDesk::readRules(R"({"rules":[{"id":"a","title":"x"}]})", &why));
        REQUIRE(why.contains("Rule 1"));
        REQUIRE(!ComplianceDesk::readRules("{}", &why));
        REQUIRE(!ComplianceDesk::readRules("", &why));
        const QByteArray twice = QByteArray(R"({"rules":[)") + kDisk + "," + kDisk + "]}";
        REQUIRE(!ComplianceDesk::readRules(twice, &why));
        REQUIRE(why.contains("two rules"));
        w.compliance()->exportRules(); // what is exported comes in again
        QFile f(path);
        REQUIRE(f.open(QIODevice::ReadOnly));
        const auto back = ComplianceDesk::readRules(f.readAll(), &why);
        REQUIRE_MESSAGE(back, qPrintable(why));
        UPDRAFT_COMPARE(int(back->size()), 2);
    }

    // ---- the editor, used in the window ----

    void theTextIsColouredCompletedAndChecked()
    {
        World w;
        w.go("oscar", kDisk);
        w.openEditor("editRule");
        UPDRAFT_TRY(QuickLook::item(w.w(), "ruleId"), 5000);
        REQUIRE(!QuickLook::enabled(w.w(), "ruleId"));
        w.look("rule-1-form");
        w.page(1);
        UPDRAFT_TRY(QuickLook::item(w.w(), "ruleText"), 5000);
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "ruleText"), QString("rule disk \"Enough disk\": disk.free >= 10 GB"));
        w.type("ruleText", "rule disk: dis"); // words come as one types
        UPDRAFT_TRY(QuickLook::item(w.w(), "ruleWords"), 5000);
        w.look("rule-2-completion");
        QTest::keyClick(w.w(), Qt::Key_Escape);
        QuickLook::settle();
        REQUIRE(!QuickLook::item(w.w(), "ruleWords"));
        REQUIRE(QuickLook::item(w.w(), "ruleText")); // the words went, not the sheet
        QTest::keyClick(w.w(), Qt::Key_Space, Qt::ControlModifier);
        QuickLook::settle();
        QTest::keyClick(w.w(), Qt::Key_Return);
        QuickLook::settle();
        REQUIRE(w.form()->text().startsWith("rule disk: disk."));
        REQUIRE(!QuickLook::item(w.w(), "ruleWords"));
        w.type("ruleText", "rule disk: dsk.free >= 10 GB");
        REQUIRE(w.form()->textProblem().startsWith("Line 1, column 12"));
        REQUIRE(!QuickLook::enabled(w.w(), "yes"));
        w.look("rule-3-problem");
        w.page(0);
        UPDRAFT_COMPARE(w.form()->page(), int(RuleForm::Text)); // it stays, and says why
        REQUIRE(!QuickLook::text(w.w(), "pageProblem").isEmpty());
        w.type("ruleText", "rule disk \"Enough disk\": disk.free >= 20 GB and os.kernel exists");
        REQUIRE(QuickLook::text(w.w(), "pageProblem").contains("several conditions"));
        w.look("rule-4-several");
        w.type("ruleText", "rule disk \"Enough disk\": disk.free >= 20 GB");
        w.page(0);
        UPDRAFT_COMPARE(w.form()->value(), QString("20"));
        w.page(2);
        w.look("rule-5-fix");
        w.type("script", "echo hi");
        w.click("yes");
        UPDRAFT_TRY_COMPARE(w.saved().value("value").toInt(), 20, 10000);
        UPDRAFT_COMPARE(w.saved().value("fix")["script"].toString(), QString("echo hi"));
        UPDRAFT_TRY(!QuickLook::item(w.w(), "script"), 5000);

        w.openEditor("editRule"); // it is there again, and as packages
        w.page(2);
        UPDRAFT_COMPARE(QuickLook::text(w.w(), "script"), QString("echo hi"));
        w.form()->setFix(int(w.form()->fixes().indexOf("Update software")));
        w.look("rule-6-packages");
        w.click("no");
        UPDRAFT_COMPARE(w.saved().value("fix")["script"].toString(), QString("echo hi"));
    }

    // ---- the editor by itself ----

    void onlyValidRulesAreBuilt()
    {
        Form a;
        UPDRAFT_COMPARE(a.f.groups(), (QStringList{ "Every machine", "lab" }));
        REQUIRE(a.f.facts().contains("product.acme-app.installed"));
        a.type("Enough disk", "disk.free_gb", "is at least", "10");
        UPDRAFT_COMPARE(a.f.values(), QStringList{ "4" }); // seen on a machine
        a.f.setId("Bad Id!");
        REQUIRE(!a.f.idProblem().isEmpty());
        a.f.save();
        REQUIRE(a.saved.isEmpty());
        a.f.setId("disk-space");
        a.f.setTitle("Another name");
        UPDRAFT_COMPARE(a.f.id(), QString("disk-space")); // typed: it follows no more
        a.f.setGroup(1);
        a.f.save();
        UPDRAFT_COMPARE(
            a.saved,
            json(
                R"({"id":"disk-space","title":"Another name","fact":"disk.free_gb","op":"ge","value":10,"host_group":"lab"})"));

        Form b({}, { a.saved });
        b.type("Disk space", "disk.free_gb", "is at least", "10");
        REQUIRE(b.f.idProblem().contains("already"));
        REQUIRE(!b.f.whyNot().isEmpty());
        b.f.setTitle(QString(121, u'x'));
        REQUIRE(!b.f.titleProblem().isEmpty());
    }

    // The field's type says which operators, which answers and what a value looks like.
    void theFormFollowsTheSchema()
    {
        Form a;
        a.f.setFact("security.firewall");
        REQUIRE(a.f.fixedValues());
        UPDRAFT_COMPARE(a.f.values(), (QStringList{ "on", "off" }));
        UPDRAFT_COMPARE(a.f.value(), QString("on"));
        REQUIRE(!a.f.ops().contains("is at least"));
        a.type("Agent", "agent.version", "is version ≥", "latest");
        REQUIRE(a.f.valueProblem().contains("1.2.0"));
        a.f.setValue("1.2.0");
        UPDRAFT_COMPARE(a.f.valueProblem(), QString());
        a.f.setOp(int(a.f.ops().indexOf("is reported")));
        REQUIRE(!a.f.takesValue());
        a.f.save();
        REQUIRE(!a.saved.contains("value"));
        a.f.setFact("bad fact");
        REQUIRE(!a.f.factProblem().isEmpty());
        a.f.setFact("custom.fact"); // one the schema does not know takes them all
        UPDRAFT_COMPARE(int(a.f.ops().size()), 18);
        a.f.setValue("x");
        a.f.setPage(RuleForm::Text);
        UPDRAFT_COMPARE(a.f.page(), int(RuleForm::Fields));
        REQUIRE(a.f.pageProblem().contains("no name in the rule language"));
    }

    void formAndTextStayInStep()
    {
        Form a;
        a.type("Plenty", "disk.free_gb", "is at least", "10");
        a.f.setPage(RuleForm::Text);
        UPDRAFT_COMPARE(a.f.text(), QString("rule plenty \"Plenty\": disk.free >= 10 GB"));
        a.f.setText("rule r \"Plenty\": disk.free >= 20 GB and os.kernel exists");
        a.f.setPage(RuleForm::Fields);
        UPDRAFT_COMPARE(a.f.page(), int(RuleForm::Text));
        a.f.save();
        REQUIRE(a.saved.contains("expr"));
        UPDRAFT_COMPARE(a.saved.value("id").toString(), QString("r"));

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
        Form a;
        a.f.setPage(RuleForm::Text);
        a.f.setText("rule r \"T\": disk.free >= 10"); // a size needs its unit
        a.f.save();
        REQUIRE(a.saved.isEmpty());
        REQUIRE(a.f.textProblem().contains("expected a unit"));
        a.f.setText("rule r: disk.free >= 10 GB\nrule s: disk.free >= 10 GB");
        REQUIRE(a.f.textProblem().contains("found 2"));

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
        { // saved from any page, with its line ends
            Form a(rule);
            a.f.setPage(page);
            a.f.save();
            UPDRAFT_COMPARE(a.saved.value("fix").toObject(), fix);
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

        Form b(stripped);
        REQUIRE(b.f.fixKept());
        b.f.save();
        REQUIRE(b.saved.isEmpty());

        stripped["fix"] = QJsonObject
        {
            {
                "packages",
                QJsonObject{ { "op", "install" } }
            }
        };

        Form c(stripped);
        c.f.save();
        REQUIRE(c.saved.isEmpty());
    }

    void aFixIsEditedInTheWindow()
    {
        World w;
        w.go(
            "oscar",
            R"({"id":"disk","title":"Enough disk","fact":"disk.free_gb","op":"ge","value":10,"fix":{"interpreter":"sh","script":"echo hi\r\n"}})");
        w.openEditor("editRule");
        w.page(2);
        QQuickItem* area = QuickLook::item(w.w(), "script");
        w.page(0);
        w.form()->setShown(true);
        w.form()->setAdvice("Empty the bin.");
        QuickLook::settle();
        REQUIRE(QuickLook::item(w.w(), "ruleAdvice")->isVisible());
        QuickLook::snapBoth(w.w(), "rule-advice");
        w.page(2);
        REQUIRE(area);
        UPDRAFT_COMPARE(area->property("text").toString(), QString("echo hi\n"));
        area->setProperty("text", QString(20000, u'x'));
        REQUIRE(w.form()->fixProblem().contains("16 KiB"));
        REQUIRE(!QuickLook::enabled(w.w(), "yes"));
        area->setProperty("text", ""); // empty: no fix
        w.click("yes");
        UPDRAFT_TRY(!w.saved().contains("fix"), 10000);
        UPDRAFT_TRY(!QuickLook::item(w.w(), "rulePages"), 5000);

        QJsonObject
            python = json(
                R"({"id":"os","title":"OS","fact":"os.version","op":"present","fix":{"interpreter":"python3","script":"print(1)\n"}})"),
            sh = w.saved();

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

        w.core.saveRules({ sh, python, json(R"({"id":"none","title":"None","fact":"os.kernel","op":"present"})") });
        UPDRAFT_TRY_COMPARE(w.compliance()->list()->count(), 3, 10000);

        for (const char* id : { "disk", "os", "none", "os", "disk" })
        { // one rule's script never ends up in another's
            w.compliance()->choose(id);
            const QByteArray before = w.compliance()->fixable()
                                          ? w.saved(QString(id) == "os").value("fix")["script"].toString().toUtf8()
                                          : QByteArray();
            w.openEditor("editRule");
            w.page(2);
            UPDRAFT_COMPARE(w.form()->fixScript(), before);
            UPDRAFT_COMPARE(QuickLook::text(w.w(), "script").toUtf8(), before);
            w.click("no");
            UPDRAFT_TRY(!QuickLook::item(w.w(), "rulePages"), 5000);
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
        Form a(rule);
        UPDRAFT_COMPARE(a.f.fixes()[a.f.fix()], QString("Update software"));
        UPDRAFT_COMPARE(a.f.packages()->chosen(), QStringList{ "openssl" });
        REQUIRE(a.f.fixTakesNames());
        REQUIRE(a.f.packages()->problem("-rf").contains("a package name"));
        REQUIRE(!a.f.packages()->add("-rf"));
        a.f.save();
        UPDRAFT_COMPARE(a.saved.value("fix").toObject(), fix);
        UPDRAFT_COMPARE(a.f.fixHint(), QString());
        a.f.packages()->choose({});
        REQUIRE(a.f.fixHint().contains("every update")); // no name is an answer too, and it says which
        a.f.setFix(int(a.f.fixes().indexOf("Install packages")));
        a.f.packages()->choose({}); // installing needs a name
        REQUIRE(!a.f.fixProblem().isEmpty());
        a.f.setFix(0); // back to a script that is empty: no fix
        a.saved = {};
        a.f.begin(rule, {},
                  [&](const QJsonObject& r)
                  {
                      a.saved = r;
                      return QString();
                  });
        a.f.setFix(0);
        a.f.save();
        REQUIRE((!a.saved.isEmpty() && !a.saved.contains("fix")));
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
            Form a(rule);
            REQUIRE((a.f.isShown() && a.f.advice() == "Empty the bin."));
            a.f.setPage(page);
            a.f.save();
            UPDRAFT_COMPARE(a.saved.value("notice").toString(), QString("Empty the bin."));
        }

        Form b(rule);
        b.f.setAdvice(QString(201, 'x'));
        REQUIRE((!b.f.adviceProblem().isEmpty() && !b.f.whyNot().isEmpty()));
        b.f.setShown(false);
        REQUIRE(b.f.whyNot().isEmpty());
        b.f.save();
        REQUIRE(!b.saved.contains("notice"));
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
