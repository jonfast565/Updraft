// The fields that offer what is known instead of asking for typing: files, names, values and checks (offscreen).
#include "../support/Snap.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/PushDialog.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/fleet_ui/Recent.h"
#include "updraft/fleet_ui/RuleEditorDialog.h"

#include <QAbstractButton>
#include <QApplication>
#include <QLabel>
#include <QStandardItemModel>
#include <QTemporaryDir>
#include "Test.h"
#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;

namespace {

using Op = fleet::Packages::Op;

// Two Windows machines and a Linux one, as the server lists them.
QJsonArray machines()
{
    const auto product = [](const char *installed) { return QJsonArray{QJsonObject{{"product", "acme"}, {"installed", installed}}}; };
    return {QJsonObject{{"id", "m1"}, {"products", product("1.10.0")}, {"facts", QJsonObject{{"os.updates_waiting", "KB5030001,KB5030002"}, {"collect.lists", "app logs"}, {"disk.free_gb", 41.5}}}},
            QJsonObject{{"id", "m2"}, {"products", product("1.9.0")}, {"facts", QJsonObject{{"os.updates_held", "KB5030002,KB5030009"}, {"os.updates_waiting", "none"}}}},
            QJsonObject{{"id", "m3"}, {"facts", QJsonObject{{"package.openssl.version", "3.0"}, {"package.htop.state", "absent"}, {"collect.lists", "logs"}, {"security.firewall", "on"}}}}};
}

void choose(QComboBox *box, Op op) { box->setCurrentIndex(box->findData(int(op))); }

} // namespace

class TstChoices {
public:
    void whatMachinesReportIsOffered()
    {
        const QJsonArray ms = machines();
        UPDRAFT_COMPARE(PushPlanner::versions(ms, "acme"), QStringList({"1.10.0", "1.9.0"}));
        UPDRAFT_COMPARE(PushPlanner::versions(ms, "other"), QStringList());
        UPDRAFT_COMPARE(PushPlanner::packageChoices(ms, Op::Install), QStringList({"htop", "openssl"}));
        UPDRAFT_COMPARE(PushPlanner::packageChoices(ms, Op::ReleaseUpdates), QStringList({"KB5030002", "KB5030009"}));
        UPDRAFT_COMPARE(PushPlanner::packageChoices(ms, Op::HoldUpdates), QStringList({"KB5030002", "KB5030009", "KB5030001"}));
        UPDRAFT_COMPARE(PushPlanner::factWords(ms, "collect.lists"), QStringList({"app", "logs"}));
    }

    void namesAreTickedOrAdded()
    {
        PickList l("Things");
        int changes = 0;
        QObject::connect(&l, &PickList::changed, [&] { ++changes; });
        l.offer({"one", "two"});
        UPDRAFT_COMPARE(l.text(), QString());
        l.list()->item(1)->setCheckState(Qt::Checked);
        UPDRAFT_COMPARE(l.text(), QString("two"));
        l.addEdit()->setText("three");                        // counts before it is added
        UPDRAFT_COMPARE(l.text(), QString("two three"));
        emit l.addEdit()->returnPressed();
        UPDRAFT_COMPARE(l.text(), QString("two three"));
        REQUIRE((l.addEdit()->text().isEmpty() && l.list()->count() == 3));
        l.offer({"four"});                                    // what is chosen stays
        UPDRAFT_COMPARE(l.text(), QString("two three"));
        l.setText("four");
        UPDRAFT_COMPARE(l.text(), QString("four"));
        REQUIRE(changes >= 4);
    }

    void checksAreRows()
    {
        ChecksEdit c;
        const QString lines = "ok exit-code 0\nsaid output-contains \"two words\"\nup program /bin/test -d /";
        c.setPlainText(lines + "\n\n");
        UPDRAFT_COMPARE(c.count(), 3);
        UPDRAFT_COMPARE(c.toPlainText(), lines);
        c.addButton()->click();
        UPDRAFT_COMPARE(c.toPlainText(), lines + "\ncheck-4 exit-code 0");
        QString why;
        const auto checks = PushPlanner::parseChecks(c.toPlainText(), &why);
        REQUIRE((checks && checks->size() == 4));
        c.setPlainText("odd bogus-kind 1");                   // kept as written, and refused
        UPDRAFT_COMPARE(c.toPlainText(), QString("odd bogus-kind 1"));
        REQUIRE(!PushPlanner::parseChecks(c.toPlainText(), &why));
        c.setPlainText({});
        UPDRAFT_COMPARE(c.toPlainText(), QString());
    }

    void filesArePickedAndRemembered()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("s.ini"), QSettings::IniFormat);
        Recent::setSettings(&settings);
        QStringList files;
        for (int i = 0; i < 7; ++i) {
            files << dir.filePath(QString("k%1").arg(i));
            QFile f(files.last());
            REQUIRE(f.open(QIODevice::WriteOnly));
            Recent::add("signing-key", files.last());
        }
        UPDRAFT_COMPARE(Recent::files("signing-key"), QStringList({files[6], files[5], files[4], files[3], files[2]}));
        QFile::remove(files[6]);                              // one that is gone is not offered
        UPDRAFT_COMPARE(Recent::files("signing-key").first(), files[5]);
        UPDRAFT_COMPARE(Recent::files("script"), QStringList());
        Recent::setSettings(nullptr);
        QWidget w;
        auto *e = new QLineEdit;
        (new QVBoxLayout(&w))->addWidget(FileField::signingKey(e));
        REQUIRE((e->isReadOnly() && !e->accessibleName().isEmpty()));
    }

    void windowsUpdatesAreHeldForcedAndReleased()
    {
        PushDialog d(machines(), 3);
        d.preset(fleet::CommandAction::Packages, {});
        d.show();
        REQUIRE(!d.untilEdit()->isVisible());
        choose(d.packagesOpBox(), Op::HoldUpdates);
        REQUIRE((d.untilEdit()->isVisible() && d.packagesEdit()->list()->count() == 3));
        REQUIRE(d.button(QWizard::NextButton)->isEnabled());  // none chosen: everything
        d.packagesEdit()->list()->item(0)->setCheckState(Qt::Checked);
        d.packagesEdit()->addEdit()->setText("kb5031111");
        d.untilEdit()->setDate(QDate::currentDate().addDays(10));
        snapBoth(&d, "choices-hold-updates");
        const auto p = d.packages(nullptr);
        REQUIRE(p);
        UPDRAFT_COMPARE(PushPlanner::packageNames(*p), QString("KB5030002 KB5031111"));
        UPDRAFT_COMPARE(QString::fromStdString(p->until), QDate::currentDate().addDays(10).toString(Qt::ISODate));
        d.next();
        d.next();
        REQUIRE(d.review()->text().contains("Security fixes wait too"));
        d.back();
        d.back();
        d.packagesEdit()->setText("notakb");
        REQUIRE(!d.button(QWizard::NextButton)->isEnabled());
        d.packagesEdit()->setText({});
        choose(d.packagesOpBox(), Op::ReleaseUpdates);
        REQUIRE((!d.untilEdit()->isVisible() && d.packages(nullptr) && d.packages(nullptr)->until.empty()));
        choose(d.packagesOpBox(), Op::SystemUpdate);
        d.packagesEdit()->setText("KB5030002");
        REQUIRE(d.packages(nullptr));
        d.next();
        d.next();
        REQUIRE(d.review()->text().contains("held back or not"));
    }

    void aRuleIsChosenFromWhatThereIs()
    {
        RuleEditorDialog d({});
        d.setMachines(machines());
        d.show();
        d.titleEdit()->setText("x");
        emit d.titleEdit()->textEdited("At least 10 GB free!");
        UPDRAFT_COMPARE(d.idEdit()->text(), QString("at-least-10-gb-free"));
        const auto facts = qobject_cast<QComboBox *>(d.factEdit()->parentWidget());
        REQUIRE((facts->findText("disk.free_gb") >= 0 && facts->findText("product.acme.installed") >= 0 && facts->findText("package.openssl.version") >= 0));
        d.factEdit()->setText("disk.free_gb");
        const auto values = qobject_cast<QComboBox *>(d.valueEdit()->parentWidget());
        REQUIRE(values->findText("41.5") >= 0);
        const auto *ops = qobject_cast<QStandardItemModel *>(d.opBox()->model());
        const int version = d.opBox()->findText("is version ≥"), least = d.opBox()->findText("is at least");
        REQUIRE((!ops->item(version)->isEnabled() && ops->item(least)->isEnabled()));
        snapBoth(&d, "choices-rule");
    }

private:
    static void snapBoth(QWidget *w, const char *name)
    {
        updraft::test::snap(w, name);
        const QPalette light = qApp->palette();
        qApp->setPalette(dark());
        updraft::test::snap(w, (QByteArray(name) + "-dark").constData());
        qApp->setPalette(light);
    }
    static QPalette dark()
    {
        QPalette p;
        for (auto r : {QPalette::Window, QPalette::Base, QPalette::AlternateBase, QPalette::Button}) p.setColor(r, QColor(0x1e, 0x1e, 0x1e));
        for (auto r : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) p.setColor(r, QColor(0xef, 0xef, 0xef));
        p.setColor(QPalette::PlaceholderText, QColor(0x99, 0x99, 0x99));
        return p;
    }
};

UPDRAFT_CASE(TstChoices, whatMachinesReportIsOffered)
UPDRAFT_CASE(TstChoices, namesAreTickedOrAdded)
UPDRAFT_CASE(TstChoices, checksAreRows)
UPDRAFT_CASE(TstChoices, filesArePickedAndRemembered)
UPDRAFT_CASE(TstChoices, windowsUpdatesAreHeldForcedAndReleased)
UPDRAFT_CASE(TstChoices, aRuleIsChosenFromWhatThereIs)
