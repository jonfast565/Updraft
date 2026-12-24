// The fleet console (offscreen): models and pure helpers, then the real window against a real in-process fleet server.
// UPDRAFT_SCREENSHOTS=<dir> also saves the pages in light and dark mode.
#include "Look.h"
#include "../support/Snap.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Time.h"
#include "updraft/qt_convert/QtTime.h"
#include "updraft/qt_convert/QtText.h"
#include "FleetServer.h"
#include "../support/FleetServerTest.h"
#include "../../fleet_server/StoreFixture.h"
#include "Fetch.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/bundle/BundleMaker.h"
#include "updraft/sealed/SealedBox.h"
#include "updraft/fleet_ui/CollectedFiles.h"
#include "updraft/fleet_ui/ComplianceFigures.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/FleetHealth.h"
#include "updraft/fleet_ui/TerminalWindow.h"
#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/fleet_ui/JobControls.h"
#include "updraft/fleet_ui/MachineMetrics.h"
#include "updraft/fleet_ui/ProductList.h"
#include "updraft/ui_style/TrayMenu.h"
#include "updraft/fleet_ui/RemovedText.h"
#include "updraft/fleet_ui/RuleTextEdit.h"
#include "updraft/code_edit/ScriptHighlighter.h"
#include "updraft/fleet_ui/SecurityPanel.h"
#include "updraft/fleet_ui/TelemetryPanel.h"
#include "updraft/ui/DockPolicy.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui_style/NotificationPrefs.h"
#include "updraft/ui_style/Icons.h"
#include "updraft/fleet_ui/PushController.h"
#include "updraft/fleet_ui/PushDialog.h"
#include "updraft/fleet_ui/ResultText.h"
#include "updraft/fleet_ui/RuleEditorDialog.h"
#include "updraft/fleet_ui/RuleForm.h"
#include "updraft/fleet_ui/RuleHighlighter.h"
#include "updraft/fleet_ui/SecurityFacts.h"
#include "updraft/fleet_ui/SentCommand.h"
#include "updraft/fleet_ui/SignedScripts.h"
#include "updraft/fleet_ui/VmFacts.h"
#include "updraft/fleet_ui/WorkControls.h"
#include "updraft/base/Text.h"

#include <QAbstractButton>
#include <QBuffer>
#include <QHeaderView>
#include <cmath>
#include <QApplication>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QToolButton>
#include <QProcess>
#include <QThread>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QPushButton>
#include <QTemporaryFile>
#include <QTextBlock>
#include <QTextLayout>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include "Test.h"
#include <QTest>
#include "QtTestUtil.h"
#include "Me.h"
#include "SealedScripts.h"
#include "Vouching.h"

using namespace updraft;
using updraft::code_edit::ScriptSpan;
using updraft::code_edit::ScriptToken;
using namespace updraft::fleet_ui;

namespace {

const QDateTime kNow(QDate(2026, 12, 18), QTime(12, 0), QTimeZone::UTC);

QJsonObject machine(const QString &id, const QString &label, const QString &presence, int pass, int fail, int unknown, const QString &seen = {})
{
    return {{"id", id}, {"label", label}, {"platform", "macos-arm64"}, {"agent", "0.1.0"}, {"presence", presence},
            {"last_seen", seen.isEmpty() ? kNow.addSecs(-120).toString(Qt::ISODate) : seen},
            {"host_groups", QJsonArray{"lab"}},
            {"products", QJsonArray{QJsonObject{{"product", "acme-app"}, {"installed", "2.0.0"}}}},
            {"compliance", QJsonObject{{"pass", pass}, {"fail", fail}, {"unknown", unknown}, {"rate", pass + fail + unknown ? double(pass) / (pass + fail + unknown) : -1.0}}}};
}

QPalette darkPalette()
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(0x1e, 0x1e, 0x1e));
    p.setColor(QPalette::WindowText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Base, QColor(0x19, 0x19, 0x19));
    p.setColor(QPalette::AlternateBase, QColor(0x22, 0x22, 0x22));
    p.setColor(QPalette::Text, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Button, QColor(0x2a, 0x2a, 0x2a));
    p.setColor(QPalette::ButtonText, QColor(0xef, 0xef, 0xef));
    p.setColor(QPalette::Highlight, QColor(0x33, 0x8c, 0xed));
    p.setColor(QPalette::PlaceholderText, QColor(0x9c, 0x9c, 0x9c));
    return p;
}

bool post(QNetworkAccessManager &nam, const QUrl &url, const QByteArray &body, const QByteArray &method = "POST")
{
    QNetworkRequest r(url);
    r.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray("application/json"));
    r.setRawHeader("Authorization", "Bearer admin");
    if (url.path().startsWith("/v1/")) r.setRawHeader("Authorization", QByteArray::fromStdString(updraft::test::TestMachines::authorization("POST", url.toString().toStdString(), body.toStdString())));
    QNetworkReply *rep = nam.sendCustomRequest(r, method, body);
    QEventLoop loop;
    QObject::connect(rep, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    const bool ok = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200;
    rep->deleteLater();
    return ok;
}

} // namespace

class TstFleetUi : public QObject {
public:
    void modelShowsNamesTonesAndTimes()
    {
        MachinesModel m;
        m.setMachines({machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0), machine("fedcba9876543210", "", "Stale", 1, 1, 0),
                       machine("aaaaaaaabbbbbbbb", "", "Offline", 0, 0, 2)});
        UPDRAFT_COMPARE(m.index(0, MachinesModel::Name).data().toString(), QString("Build Mac"));
        UPDRAFT_COMPARE(m.index(1, MachinesModel::Name).data().toString(), QString("Machine fedcba98"));   // no label: short id
        UPDRAFT_COMPARE(m.index(0, MachinesModel::Status).data(MachinesModel::ToneRole).toInt(), int(ui_style::Tone::Success));
        UPDRAFT_COMPARE(m.index(1, MachinesModel::Status).data(MachinesModel::ToneRole).toInt(), int(ui_style::Tone::Warning));
        UPDRAFT_COMPARE(m.index(2, MachinesModel::Status).data(MachinesModel::ToneRole).toInt(), int(ui_style::Tone::Danger));
        UPDRAFT_COMPARE(m.index(0, MachinesModel::Compliance).data().toString(), QString("100%"));
        UPDRAFT_COMPARE(m.index(1, MachinesModel::Compliance).data(MachinesModel::ToneRole).toInt(), int(ui_style::Tone::Danger));
        UPDRAFT_COMPARE(m.index(2, MachinesModel::Compliance).data().toString(), QString("Unknown"));   // nothing failed, nothing could be checked
        UPDRAFT_COMPARE(m.index(0, MachinesModel::Software).data().toString(), QString("acme-app 2.0.0"));
        UPDRAFT_COMPARE(m.rowOfId("fedcba9876543210"), 1);
        UPDRAFT_COMPARE(MachinesModel::relativeTime(kNow.addSecs(-10), kNow), QString("Just now"));
        UPDRAFT_COMPARE(MachinesModel::relativeTime(kNow.addSecs(-5 * 60), kNow), QString("5 min ago"));
        UPDRAFT_COMPARE(MachinesModel::relativeTime(kNow.addSecs(-3 * 3600), kNow), QString("3 h ago"));
        UPDRAFT_COMPARE(MachinesModel::relativeTime(kNow.addDays(-3), kNow), QString("3 d ago"));
        UPDRAFT_COMPARE(MachinesModel::relativeTime(QDateTime(), kNow), QString("Never"));
    }

    void filterCombinesSearchStatusAndGroup()
    {
        MachinesModel m;
        QJsonObject other = machine("fedcba9876543210", "Front desk", "Stale", 1, 0, 0);
        other["host_groups"] = QJsonArray{"office"};
        m.setMachines({machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0), other});
        MachineFilterModel f;
        f.setSourceModel(&m);
        UPDRAFT_COMPARE(f.rowCount(), 2);
        f.setText("build");
        UPDRAFT_COMPARE(f.rowCount(), 1);
        f.setText("fedcba");   // by id prefix too
        UPDRAFT_COMPARE(f.rowCount(), 1);
        f.setText({});
        f.setPresence("Stale");
        UPDRAFT_COMPARE(f.rowCount(), 1);
        f.setGroup("lab");
        UPDRAFT_COMPARE(f.rowCount(), 0);
        UPDRAFT_COMPARE(f.activeFilters(), (QStringList{"Status: Stale", "Group: lab"}));
        f.setPresence({});
        f.setGroup("office");
        UPDRAFT_COMPARE(f.rowCount(), 1);
    }

    void attentionIsRankedAndCounted()
    {
        const QJsonArray ms{machine("00000000aaaaaaaa", "ok", "Online", 2, 0, 0), machine("00000000bbbbbbbb", "failing", "Online", 1, 1, 0),
                            machine("00000000cccccccc", "stale", "Stale", 2, 0, 0, kNow.addDays(-1).toString(Qt::ISODate)),
                            machine("00000000dddddddd", "gone", "Offline", 2, 0, 0, kNow.addDays(-9).toString(Qt::ISODate)),
                            machine("00000000eeeeeeee", "unknown", "Online", 1, 0, 1)};
        const auto rows = FleetHealth::attention(ms, kNow);
        UPDRAFT_COMPARE(rows.size(), 4);
        UPDRAFT_COMPARE(rows[0].name, QString("gone"));      // offline first, then stale, failing, unknown
        UPDRAFT_COMPARE(rows[1].name, QString("stale"));
        UPDRAFT_COMPARE(rows[2].name, QString("failing"));
        UPDRAFT_COMPARE(rows[3].name, QString("unknown"));
        REQUIRE(rows[0].reason.contains("9 d ago"));
        UPDRAFT_COMPARE(FleetHealth::attention(ms, kNow, 2).size(), 2);
        UPDRAFT_COMPARE(FleetHealth::compliantMachines(ms), 3);   // ok, stale and gone pass every rule (presence is separate)
    }

    void versionBarGeometry()
    {
        const auto rects = VersionBar::layout({214, 171, 53}, QRectF(0, 0, 440, 14), 2);
        UPDRAFT_COMPARE(rects.size(), 3);
        REQUIRE(qFuzzyCompare(rects[1].left() - rects[0].right(), 2.0));
        REQUIRE(qAbs(rects.last().right() - 440) < 0.01);
        REQUIRE((rects[0].width() > rects[1].width() && rects[1].width() > rects[2].width()));
        REQUIRE(VersionBar::layout({1000, 1}, QRectF(0, 0, 100, 14), 2)[1].width() >= 3);   // a sliver stays visible
        REQUIRE(VersionBar::layout({}, QRectF(0, 0, 100, 14)).isEmpty());
        VersionBar bar;
        bar.setSegments({{"1.9.0", 53}, {"2.1.0", 214}, {"(none)", 4}, {"2.0.1", 171}, {"9.9.9", 0}});
        UPDRAFT_COMPARE(bar.segments().first().version, QString("2.1.0"));   // newest first, unparseable last, empty dropped
        UPDRAFT_COMPARE(bar.segments().last().version, QString("(none)"));
        UPDRAFT_COMPARE(bar.segments().size(), 4);
        REQUIRE(bar.summary().startsWith("2.1.0 on 214"));
    }

    void aBubbleExplainsOnHoverOnClickAndToScreenReaders()
    {
        QWidget w;
        const QString words = QStringLiteral("The key is read only to sign & never leaves <this> computer.");
        auto *info = new ui_style::InfoBubble(QStringLiteral("signing"), words);
        w.setLayout(ui_style::InfoBubble::beside(new QLabel(QStringLiteral("Signing key")), info));
        w.show();
        UPDRAFT_COMPARE(info->accessibleName(), QString("More about signing"));
        UPDRAFT_COMPARE(info->accessibleDescription(), words);
        REQUIRE(info->toolTip().contains("sign &amp; never leaves &lt;this&gt;"));   // text, never markup
        info->setFocus();
        QTest::keyClick(info, Qt::Key_Space);
        REQUIRE(info->bubble() != nullptr);
        UPDRAFT_COMPARE(info->bubble()->findChild<QLabel *>()->text(), words);
        updraft::test::snap(info->bubble(), "fleet-60-bubble-light");
        QTest::keyClick(info->bubble(), Qt::Key_Escape);
        REQUIRE(QTest::qWaitFor([&] { return info->bubble() == nullptr; }));
    }
    void notConnectedShowsAnEmptyStateAndTheSettings()
    {
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::SettingsIdx);
        UPDRAFT_COMPARE(w.pill()->text(), QString("Not connected"));
        REQUIRE(w.bannerFrame()->isHidden());
        w.showPage(ConsoleWindow::OverviewIdx);
        w.show();
        REQUIRE((w.findChild<ui_style::EmptyState *>() != nullptr));
        updraft::test::snap(&w, "fleet-0-not-connected");
        // plain http to another host is refused before anything is sent
        w.connectWithToken(QUrl("http://example.com"), "secret");
        REQUIRE(!client.configured());
        // signing in is a window of its own, not a sheet on this one
        for (QPushButton *b : w.findChildren<QPushButton *>()) if (b->isVisible() && b->text() == "Sign in…") { b->click(); break; }
        QPointer<SignInDialog> d = w.session()->dialog();
        REQUIRE((d && d->isVisible() && d->isWindow()));
        UPDRAFT_COMPARE(int(d->windowModality()), int(Qt::ApplicationModal));
        d->useTokenButton()->click();
        REQUIRE((d->step() == SignInDialog::Form && d->problem()->text().contains("address")));
        d->reject();
    }

    void consoleShowsTheFleetFromARealServer()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        REQUIRE(post(nam, base.resolved(QUrl("/admin/rules")), R"({"rules":[{"id":"disk","title":"10 GB free","fact":"disk.free_gb","op":"ge","value":10},
            {"id":"agent","title":"Agent 1.0+","fact":"agent.version","op":"version_ge","value":"1.0.0"}]})", "PUT"));
        const auto telemetry = [&](const QString &id, const QString &label, double disk, const QString &groups) {
            return QStringLiteral(R"({"reports":[{"type":"telemetry","machine":"%1","platform":"macos-arm64","agent":"1.2.0","label":"%2","host_groups":[%3],"facts":{"disk.free_gb":%4}}]})")
                .arg(id, label, groups).arg(disk).toUtf8();
        };
        REQUIRE(post(nam, base.resolved(QUrl("/v1/report")), telemetry("0123456789abcdef", "Build Mac", 40, "\"lab\"")));
        REQUIRE(post(nam, base.resolved(QUrl("/v1/report")), telemetry("fedcba9876543210", "Front desk", 3, "\"office\"")));
        REQUIRE(post(nam, base.resolved(QUrl("/v1/report")), R"({"reports":[{"type":"state","machine":"0123456789abcdef","products":[{"product":"acme-app","installed":"2.1.0","channel":"stable","install_mode":"auto"}]}]})"));
        REQUIRE(post(nam, base.resolved(QUrl("/v1/report")), R"({"reports":[{"type":"state","machine":"fedcba9876543210","products":[{"product":"acme-app","installed":"2.0.1","channel":"stable","install_mode":"auto"}]}]})"));

        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.show();
        REQUIRE(client.setServer(base, "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY_COMPARE(w.machines()->model()->rowCount(), 2, 10000);
        UPDRAFT_TRY(w.overview()->versionBars().size() == 1 && client.connected(), 10000);
        UPDRAFT_COMPARE(w.pill()->text(), QString("Connected"));
        UPDRAFT_COMPARE(w.overview()->tiles()[0]->value(), QString("2"));
        UPDRAFT_COMPARE(w.overview()->tiles()[1]->value(), QString("1"));   // Front desk fails the disk rule
        UPDRAFT_COMPARE(w.overview()->tiles()[2]->value(), QString("50%"));
        UPDRAFT_COMPARE(w.overview()->versionBars()[0]->segments().size(), 2);
        UPDRAFT_COMPARE(w.overview()->attentionRows(), 1);
        w.showPage(ConsoleWindow::OverviewIdx);
        updraft::test::snap(&w, "fleet-1-overview-light");

        // View -> the machine is selected and its findings load into the inspector
        w.overview()->machineRequested("fedcba9876543210");
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::MachinesIdx);
        UPDRAFT_TRY_COMPARE(w.machines()->findings()->rowCount(), 2, 10000);
        UPDRAFT_COMPARE(w.machines()->inspectorTitle()->text(), QString("Front desk"));
        REQUIRE(w.machines()->findings()->item(0, 2)->text().contains("disk.free_gb"));
        updraft::test::snap(&w, "fleet-2-machines-light");

        const QPalette lightPalette = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-2-machines-dark");
        w.showPage(ConsoleWindow::OverviewIdx);
        updraft::test::snap(&w, "fleet-1-overview-dark");
        qApp->setPalette(lightPalette);

        // narrowing the table from the page
        w.showPage(ConsoleWindow::MachinesIdx);
        w.machines()->search()->setText("build");
        UPDRAFT_COMPARE(w.machines()->proxy()->rowCount(), 1);
    }

    void aRefusedTokenShowsABannerAndKeepsTheLastData()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.show();
        REQUIRE(client.setServer(base, "wrong").isEmpty());
        client.refresh();
        UPDRAFT_TRY(w.bannerFrame()->isVisible(), 10000);
        REQUIRE(w.banner()->text().contains("refused"));
        UPDRAFT_COMPARE(w.pill()->text(), QString("Offline"));
        updraft::test::snap(&w, "fleet-3-token-refused");
    }
    void plannerCountsWhoGetsWhat()
    {
        QJsonObject offline = machine("aaaaaaaabbbbbbbb", "Old box", "Offline", 1, 0, 0);
        QJsonObject current = machine("fedcba9876543210", "Current", "Online", 1, 0, 0);
        current["products"] = QJsonArray{QJsonObject{{"product", "acme-app"}, {"installed", "2.1.0"}}};
        QJsonObject other = machine("1111111122222222", "Other app", "Online", 1, 0, 0);
        other["products"] = QJsonArray{QJsonObject{{"product", "tool"}, {"installed", "1.0.0"}}};
        const QJsonArray ms{machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0), current, offline, other};
        PushTarget all; all.all = true;
        const auto p = PushPlanner::plan(ms, fleet::CommandAction::Install, "acme-app", "2.1.0", all);
        UPDRAFT_COMPARE(p.receive, QStringList{"0123456789abcdef"});
        UPDRAFT_COMPARE(p.waiting, QStringList{"aaaaaaaabbbbbbbb"});
        UPDRAFT_COMPARE(p.skipped.size(), 2);
        UPDRAFT_COMPARE(p.skipped[0].reason, QString("Already on 2.1.0"));
        UPDRAFT_COMPARE(p.skipped[1].reason, QString("Doesn't run acme-app"));
        REQUIRE(PushPlanner::summary(p).startsWith("1 machine will receive it"));
        PushTarget groups; groups.groups = {"nowhere"};
        UPDRAFT_COMPARE(PushPlanner::plan(ms, fleet::CommandAction::CheckNow, {}, {}, groups).matched(), 0);
        UPDRAFT_COMPARE(PushPlanner::plan(ms, fleet::CommandAction::CheckNow, {}, {}, all).receive.size(), 3);   // no product needed
        UPDRAFT_COMPARE(PushPlanner::groups(ms), QStringList{"lab"});
        UPDRAFT_COMPARE(PushPlanner::products(ms), (QStringList{"acme-app", "tool"}));
    }

    void builtCommandsAreSerialisedAndChecked()
    {
        PushTarget all; all.all = true;
        const auto built = PushPlanner::build(fleet::CommandAction::Install, "acme-app", "v2.1.0", all, true, kNow, 5);
        REQUIRE_MESSAGE(built.command, built.error.c_str());
        UPDRAFT_COMPARE(QString::fromStdString(built.command->version), QString("2.1.0"));
        UPDRAFT_COMPARE(built.command->serial, kNow.toSecsSinceEpoch());   // clock beats a small last serial
        REQUIRE((built.command->issued < QtTime::toStd(kNow) && built.command->expires == QtTime::toStd(kNow.addDays(1))));
        UPDRAFT_COMPARE(PushPlanner::build(fleet::CommandAction::Install, "acme-app", "2.1.0", all, false, kNow, kNow.toSecsSinceEpoch() + 50).command->serial, kNow.toSecsSinceEpoch() + 51);
        REQUIRE(!PushPlanner::build(fleet::CommandAction::Install, "acme-app", "banana", all, false, kNow, 0).command);
        REQUIRE(!PushPlanner::build(fleet::CommandAction::Install, "", "1.0.0", all, false, kNow, 0).command);
        REQUIRE(!PushPlanner::build(fleet::CommandAction::CheckNow, {}, {}, PushTarget{}, false, kNow, 0).command);
        PushTarget many;
        for (int i = 0; i < 900; ++i) many.machines.push_back(QStringLiteral("%1").arg(i, 16, 16, QLatin1Char('0')).toStdString());
        const auto big = PushPlanner::build(fleet::CommandAction::CheckNow, {}, {}, many, false, kNow, 0);
        REQUIRE(!big.command);
        REQUIRE(big.error.find("groups") != std::string::npos);
    }

    void softwareAndRolloutHelpers()
    {
        const QJsonArray ms{machine("0123456789abcdef", "a", "Online", 1, 0, 0), machine("fedcba9876543210", "b", "Online", 1, 0, 0)};
        QJsonArray withVersions = ms;
        QJsonObject b = withVersions[1].toObject();
        b["products"] = QJsonArray{QJsonObject{{"product", "acme-app"}, {"installed", "1.9.0"}}};
        withVersions[1] = b;
        const auto products = ProductList::of(withVersions);
        UPDRAFT_COMPARE(products.size(), 1);
        UPDRAFT_COMPARE(products[0].newest, QString("2.0.0"));
        UPDRAFT_COMPARE(products[0].behind, 1);
        UPDRAFT_COMPARE(products[0].versions.first().version, QString("2.0.0"));
        UPDRAFT_COMPARE(products[0].vendorMachines, 0);
        QJsonObject vb = withVersions[1].toObject();
        vb["products"] = QJsonArray{QJsonObject{{"product", "acme-app"}, {"installed", "1.9.0"}, {"delivery", "vendor"}}};
        withVersions[1] = vb;
        UPDRAFT_COMPARE(ProductList::of(withVersions)[0].vendorMachines, 1);

        const auto cmd = [](int ok, int bad, int refused, bool expired = false) {
            return QJsonObject{{"applied", ok}, {"failed", bad}, {"refused", refused}, {"expired", expired}};
        };
        REQUIRE(!SentCommand::tripped(cmd(1, 1, 0)));          // only two answers
        REQUIRE(SentCommand::tripped(cmd(5, 2, 0)));           // 2 of 7
        REQUIRE(!SentCommand::tripped(cmd(9, 1, 0)));
        REQUIRE(!SentCommand::tripped(cmd(0, 0, 40)));         // refusals alone are not a failing update
        UPDRAFT_COMPARE(SentCommand::statusText(cmd(1, 0, 0, true)), QString("Expired"));
        UPDRAFT_COMPARE(SentCommand::statusText(cmd(5, 2, 0)), QString("High failure rate"));
    }

    void wizardGathersAChecksAndSigns()
    {
        QJsonObject other = machine("fedcba9876543210", "Front desk", "Online", 1, 0, 0);
        other["host_groups"] = QJsonArray{"office"};
        const QJsonArray ms{machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0), other};
        const ::updraft::test::Me keys;
        QTemporaryFile keyFile;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();

        PushDialog dlg(ms, 7);
        dlg.preset(fleet::CommandAction::Install, "acme-app", "2.1.0");
        dlg.show();
        REQUIRE(dlg.button(QWizard::NextButton)->isEnabled());
        dlg.next();
        REQUIRE(dlg.preview()->text().startsWith("2 machines will receive it"));
        dlg.groupsRadio()->setChecked(true);
        REQUIRE(!dlg.button(QWizard::NextButton)->isEnabled());   // groups chosen: none yet
        dlg.groupList()->item(0)->setCheckState(Qt::Checked);
        REQUIRE(dlg.button(QWizard::NextButton)->isEnabled());
        REQUIRE_MESSAGE(dlg.preview()->text().startsWith("1 machine will receive it"), qPrintable(dlg.preview()->text()));
        dlg.next();
        REQUIRE(dlg.review()->text().contains("Install acme-app 2.1.0"));
        updraft::test::snap(&dlg, "fleet-4-push-review");
        dlg.button(QWizard::FinishButton)->click();                // no key yet
        REQUIRE(!dlg.problem()->text().isEmpty());
        REQUIRE(!dlg.command());
        dlg.keyEdit()->setText(keyFile.fileName());
        dlg.button(QWizard::FinishButton)->click();
        REQUIRE_MESSAGE(dlg.command(), qPrintable(dlg.problem()->text()));
        UPDRAFT_COMPARE(QtText::fromStd(dlg.command()->hostGroups), QStringList{"lab"});
        REQUIRE(dlg.command()->serial > 7);
        REQUIRE(dlg.command()->overrideWindow == dlg.overrideBox()->isChecked());
    }

    void aPushForWhoeverHadTheLastOne()
    {
        const QJsonArray ms{machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0), machine("fedcba9876543210", "Front desk", "Online", 1, 0, 0)};
        const auto ticked = [](const PushDialog &d) {
            int n = 0;
            for (auto *l : d.findChildren<QListWidget *>()) for (int i = 0; i < l->count(); ++i) n += l->item(i)->checkState() == Qt::Checked;
            return n;
        };
        const auto preset = [&](PushDialog &d, const PushTarget &t) {
            d.preset(fleet::CommandAction::Rollback, "acme-app");
            d.presetTarget(t);
            d.show();
            d.next();
        };
        PushTarget one, group, gone, all;
        one.machines = {"fedcba9876543210"};
        group.groups = {"lab"};
        gone.machines = {"aaaaaaaaaaaaaaaa"};
        all.all = true;
        PushDialog a(ms, 3), b(ms, 3), c(ms, 3), d(ms, 3), e(ms, 3);
        preset(a, one);
        REQUIRE_MESSAGE(a.preview()->text().startsWith("1 machine will receive it"), qPrintable(a.preview()->text()));
        preset(b, group);
        REQUIRE((b.groupsRadio()->isChecked() && b.preview()->text().startsWith("2 machines")));
        for (auto *x : {&c, &d}) {   // a machine that is gone, and a push that is not known: nobody, never everyone
            preset(*x, x == &c ? gone : PushTarget{});
            REQUIRE((!x->everyoneRadio()->isChecked() && ticked(*x) == 0 && !x->button(QWizard::NextButton)->isEnabled()));
        }
        preset(e, all);
        REQUIRE(e.everyoneRadio()->isChecked());
    }

    void theMachinesViewIsKeptAndSaysWhatItHides()
    {
        QTemporaryDir dir;
        QSettings kept(dir.filePath("console.ini"), QSettings::IniFormat);
        QJsonObject other = machine("fedcba9876543210", "Front desk", "Online", 1, 0, 0);
        other["host_groups"] = QJsonArray{"office"};
        const QJsonArray ms{machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0), other};
        {
            MachinesPage p;
            p.setMachines(ms);
            REQUIRE(!p.clearFiltersButton()->isVisibleTo(&p));
            p.groupFilter()->setCurrentText("office");
            p.table()->sortByColumn(MachinesModel::Status, Qt::DescendingOrder);
            p.saveView(kept);
        }
        MachinesPage p;
        p.restoreView(kept);
        p.saveView(kept);   // closed before any machine arrived: still kept
        p.setMachines(ms);
        UPDRAFT_COMPARE(p.groupFilter()->currentText(), QString("office"));
        UPDRAFT_COMPARE(p.table()->horizontalHeader()->sortIndicatorSection(), int(MachinesModel::Status));
        UPDRAFT_COMPARE(kept.value("machines/group").toString(), QString("office"));
        UPDRAFT_COMPARE(p.shown().size(), qsizetype(1));
        REQUIRE(p.clearFiltersButton()->isVisibleTo(&p));
        UPDRAFT_COMPARE(p.clearFiltersButton()->text(), QString("1 hidden · Clear"));
        p.resize(1000, 600);
        p.show();
        updraft::test::snap(&p, "fleet-machines-filtered");
        const QPalette light = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&p, "fleet-machines-filtered-dark");
        qApp->setPalette(light);
        p.clearFiltersButton()->click();
        UPDRAFT_COMPARE(p.shown().size(), qsizetype(2));
        REQUIRE(!p.clearFiltersButton()->isVisibleTo(&p));
        p.search()->setText("nothing like it");
        UPDRAFT_COMPARE(p.shown().size(), qsizetype(0));
        UPDRAFT_COMPARE(p.clearFiltersButton()->text(), QString("2 hidden · Clear"));
    }

    void theWindowOpensWhereItWasLeft()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        QTemporaryDir dir;
        QSettings kept(dir.filePath("console.ini"), QSettings::IniFormat);
        kept.setValue("window/page", int(ConsoleWindow::ComplianceIdx));
        kept.setValue("user", "alice");
        kept.setValue("machines/condition", "disk.free < 10 GB");
        QNetworkAccessManager nam;
        for (const auto &[id, free] : {std::pair{"0123456789abcdef", 4}, std::pair{"fedcba9876543210", 400}})
            REQUIRE(post(nam, QUrl(QStringLiteral("http://127.0.0.1:%1/v1/report").arg(server.port())), QStringLiteral(R"({"reports":[{"type":"telemetry","machine":"%1","platform":"macos-arm64","facts":{"disk.free_gb":%2}}]})").arg(id).arg(free).toUtf8()));
        QtFleetClient client;
        ConsoleWindow w(&client);
        w.restoreView(kept);
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::SettingsIdx);   // no server yet
        w.saveView(kept);
        UPDRAFT_COMPARE(kept.value("window/page").toInt(), int(ConsoleWindow::ComplianceIdx));
        UPDRAFT_COMPARE(w.session()->lastUser(), std::string("alice"));
        w.show();
        const auto connect = [&] {
            w.connectWithToken(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.port())), "admin");
        };
        connect();
        UPDRAFT_TRY(client.connected() && w.currentPage() == ConsoleWindow::ComplianceIdx, 10000);
        UPDRAFT_TRY(w.machines()->model()->rowCount() == 2 && w.machines()->table()->model()->rowCount() == 1, 10000);   // the condition was asked again
        w.showPage(ConsoleWindow::ActivityIdx);
        connect();
        UPDRAFT_TRY(client.connected(), 10000);
        QTest::qWait(200);
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::ActivityIdx);   // connecting again does not move one away
        w.saveView(kept);
        UPDRAFT_COMPARE(kept.value("window/page").toInt(), int(ConsoleWindow::ActivityIdx));
    }

    void aPushIsSignedRelayedAndShownAsARollout()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        const QString machineId = "0123456789abcdef";
        REQUIRE(post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[{"type":"state","machine":"%1","host_groups":["lab"],"products":[{"product":"acme-app","installed":"2.0.0","channel":"stable","install_mode":"auto"}]}]})").arg(machineId).toUtf8()));

        const ::updraft::test::Me keys;
        QTemporaryFile keyFile;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();

        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.show();
        REQUIRE(client.setServer(base, "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY(client.connected() && w.software()->cards() == 1, 10000);

        PushTarget lab; lab.groups = {"lab"};
        const auto built = PushPlanner::build(fleet::CommandAction::Install, "acme-app", "2.1.0", lab, false, QDateTime::currentDateTimeUtc(), 0);
        REQUIRE(built.command);
        w.sendCommand(*built.command, keys::KeyRef::file((QStringLiteral("/nonexistent/key")).toStdString()));
        UPDRAFT_TRY(w.bannerFrame()->isVisible() && w.banner()->text().contains("Can't read"), 5000);   // refused locally, nothing sent
        UPDRAFT_COMPARE(w.rollouts()->table()->rowCount(), 0);

        w.sendCommand(*built.command, keys::KeyRef::file((keyFile.fileName()).toStdString()));
        UPDRAFT_TRY(w.banner()->text().startsWith("Sent"), 10000);
        UPDRAFT_TRY_COMPARE(w.rollouts()->table()->rowCount(), 1, 10000);
        REQUIRE(w.rollouts()->table()->item(0, 0)->text().size() > 0);
        UPDRAFT_COMPARE(w.rollouts()->table()->item(0, 1)->text(), QString("Install acme-app 2.1.0"));
        UPDRAFT_COMPARE(w.rollouts()->table()->item(0, 2)->text(), QString("Groups: lab"));

        // what the machine would receive counts under this fleet's trust file, and only there
        QNetworkRequest r(base.resolved(QUrl("/v1/report")));
        r.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray("application/json"));
        const QByteArray asks = QStringLiteral(R"({"reports":[],"machine":"%1","host_groups":["lab"],"after":0})").arg(machineId).toUtf8();
        r.setRawHeader("Authorization", QByteArray::fromStdString(updraft::test::TestMachines::authorization("POST", r.url().toString().toStdString(), asks.toStdString())));
        QNetworkReply *rep = nam.post(r, asks);
        QEventLoop loop;
        QObject::connect(rep, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const QJsonArray delivered = QJsonDocument::fromJson(rep->readAll()).object().value("commands").toArray();
        rep->deleteLater();
        UPDRAFT_COMPARE(delivered.size(), 1);
        const QByteArray envelope = QJsonDocument(delivered[0].toObject()).toJson(QJsonDocument::Compact);
        const auto ctx = fleet::CommandContext{machineId.toStdString(), {"lab"}, base::Time::now(), {}, {}};
        const test::Operator other = test::Operator::everything();
        REQUIRE(fleet::CommandVerifier::verify(QtBytes::view(envelope), keys.fleet.trust(), ctx).command.has_value());
        REQUIRE(!fleet::CommandVerifier::verify(QtBytes::view(envelope), test::Operators::trust({&other}), ctx).command.has_value());

        w.showPage(ConsoleWindow::SoftwareIdx);
        updraft::test::snap(&w, "fleet-5-software");
        w.showPage(ConsoleWindow::RolloutsIdx);
        updraft::test::snap(&w, "fleet-6-rollouts");

        // rolling it back is for the groups that got it, not for everyone
        w.rollouts()->table()->selectRow(0);
        bool groups = false, back = false;
        QTimer::singleShot(0, &w, [&] {
            auto *push = qobject_cast<PushDialog *>(QApplication::activeModalWidget());
            if (!push) return;
            groups = push->groupsRadio()->isChecked() && push->groupList()->item(0)->checkState() == Qt::Checked;
            back = push->actionBox()->currentData().toInt() == int(fleet::CommandAction::Rollback);
            push->reject();
        });
        w.rollouts()->rollbackButton()->click();
        REQUIRE((groups && back));
    }

    // A run-script push: the agent's chunks show in the Rollouts page while it runs (stderr apart), then its result and checks.
    void aScriptsOutputStreamsIntoTheRolloutsPage()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        const QString machineId = "0123456789abcdef";
        const auto report = [&](const QString &entry) { return post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[%1]})").arg(entry).toUtf8()); };
        REQUIRE(report(QStringLiteral(R"({"type":"telemetry","machine":"%1","host_groups":["vm"],"facts":{"os.name":"Linux"}})").arg(machineId)));

        const ::updraft::test::Me keys;
        ::updraft::test::Vouching::by(keys.fleet, keys.who, server, machineId.toStdString());
        QTemporaryFile keyFile;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.resize(1100, 760);
        w.show();
        REQUIRE(client.setServer(base, "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY(client.connected(), 10000);

        fleet::Script script;
        script.interpreter = "sh";
        script.body = "apt-get install -y nginx\n";
        script.checks = {{"ok", fleet::ScriptCheck::Kind::ExitCode, "0", {}}, {"nginx", fleet::ScriptCheck::Kind::FileExists, "/usr/sbin/nginx", {}}};
        PushTarget vm; vm.groups = {"vm"};
        const auto built = PushPlanner::buildScript(script, vm, QDateTime::currentDateTimeUtc(), 0);
        REQUIRE(built.command);
        UPDRAFT_TRY(w.privateScripts()->offer(vm, false).ready == 1, 10000);   // the vouch is here
        w.sendCommand(*built.command, keys::KeyRef::file((keyFile.fileName()).toStdString()));
        UPDRAFT_TRY(w.banner()->text().startsWith("Sent"), 10000);
        UPDRAFT_TRY_COMPARE(w.rollouts()->table()->rowCount(), 1, 10000);
        UPDRAFT_COMPARE(w.rollouts()->table()->item(0, 1)->text(), QString("Run a script"));
        const QString id = QString::fromStdString(built.command->id);

        // the agent starts it and streams two chunks
        const QString head = QStringLiteral(R"("machine":"%1","command":"%2")").arg(machineId, id);
        REQUIRE(report(QStringLiteral(R"({"type":"command_result",%1,"outcome":"applied","code":"started"})").arg(head)));
        ::updraft::test::SealedScripts::Ran ran{id.toStdString(), machineId.toStdString(), ::updraft::test::TestMachines::secretOf(server, machineId.toStdString()), {keys.who.pair.publicKey}};
        REQUIRE(report(QString::fromStdString(ran.says("out", "Reading package lists...\nSetting up nginx (1.24.0)\n").dump())));
        REQUIRE(report(QString::fromStdString(ran.says("err", "debconf: unable to initialize frontend\n").dump())));
        client.refresh();
        UPDRAFT_TRY(SentCommand::statusText(client.commands().first().toObject()).startsWith("Running"), 10000);
        w.showPage(ConsoleWindow::RolloutsIdx);
        w.rollouts()->table()->selectRow(0);
        ScriptOutputView *view = w.rollouts()->scriptView();
        REQUIRE(view->isVisible());
        UPDRAFT_TRY_COMPARE(view->results()->rowCount(), 1, 10000);
        UPDRAFT_TRY(view->output()->toPlainText().contains("debconf"), 10000);
        REQUIRE(view->output()->toPlainText().startsWith("Reading package lists"));
        UPDRAFT_COMPARE(view->results()->item(0, 1)->text(), QString("Running"));
        REQUIRE(view->note()->text().contains("Running: new output"));

        // more output arrives at the next poll, then the final result with its checks
        REQUIRE(report(QString::fromStdString(ran.says("out", "done\n").dump())));
        REQUIRE(report(QString::fromStdString(ran.ends("failed").dump())));
        REQUIRE(report(QStringLiteral(R"({"type":"command_result",%1,"outcome":"failed","code":"check","final":true,"exit_code":0,"timed_out":false,"bytes":95,"truncated":false,"checks":[{"name":"ok","pass":true},{"name":"nginx","pass":false}]})").arg(head)));
        UPDRAFT_TRY(view->output()->toPlainText().endsWith("done\n"), 10000);
        UPDRAFT_TRY_COMPARE(view->results()->item(0, 1)->text(), QString("Failed (check)"), 10000);
        UPDRAFT_COMPARE(view->results()->item(0, 2)->text(), QString("0"));
        UPDRAFT_COMPARE(view->results()->item(0, 3)->text(), QString("1 of 2 passed: nginx failed"));
        UPDRAFT_TRY_COMPARE(view->note()->text(), QString("Opened with your key."), 10000);
        UPDRAFT_COMPARE(view->output()->toPlainText().count("Reading package lists"), 1);   // each chunk once
        updraft::test::snap(&w, "fleet-7-script-output-light");
        const QPalette lightPalette = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-7-script-output-dark");
        qApp->setPalette(lightPalette);
        UPDRAFT_COMPARE(view->output()->toPlainText().count("Reading package lists"), 1);   // a redraw keeps each chunk once

        // another row hides the view again
        w.rollouts()->table()->clearSelection();
        REQUIRE(!view->isVisible());
    }

    // report.install_logs: a machine's installs list in the inspector, and the newest one's log streams in while it runs.
    void installLogsStreamIntoTheMachineInspector()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        const QString id = "0123456789abcdef";
        const auto report = [&](const QString &entry) { return post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[%1]})").arg(entry).toUtf8()); };
        REQUIRE(report(QStringLiteral(R"({"type":"telemetry","machine":"%1","platform":"linux-x64","agent":"1.2.0","label":"Build VM","host_groups":["vm"],"facts":{}})").arg(id)));
        const auto install = [&](const QString &log, const QString &version, const QString &state) {
            return report(QStringLiteral(R"({"type":"install_log","machine":"%1","log":"%2","product":"acme-app","version":"%3","kind":"update","state":"%4"})").arg(id, log, version, state));
        };
        const auto chunk = [&](const QString &log, int seq, const QString &stream, const QString &data) {
            return report(QStringLiteral(R"({"type":"command_output","machine":"%1","command":"%2","seq":%3,"stream":"%4","data":"%5"})").arg(id, log).arg(seq).arg(stream, QString(data).replace("\n", "\\n")));
        };
        REQUIRE(install("job-00000000000000a1", "2.0.0", "running"));
        REQUIRE(chunk("job-00000000000000a1", 1, "out", "update 1.9.0 -> 2.0.0 (policy)\n"));
        REQUIRE(install("job-00000000000000a1", "2.0.0", "succeeded"));
        QThread::msleep(1100);   // a later start time, so it lists first
        REQUIRE(install("job-00000000000000b2", "2.1.0", "running"));
        REQUIRE(chunk("job-00000000000000b2", 1, "out", "update 2.0.0 -> 2.1.0 (manual)\n[info] downloading acme-app-2.1.0.upkg\n"));
        REQUIRE(chunk("job-00000000000000b2", 2, "err", "[warn] the installer asks for a restart\n"));

        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.resize(1180, 760);
        w.show();
        REQUIRE(client.setServer(base, "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY_COMPARE(w.machines()->model()->rowCount(), 1, 10000);
        w.showPage(ConsoleWindow::MachinesIdx);
        w.machines()->selectMachine(id);
        InstallLogView *view = w.machines()->installLogs();
        UPDRAFT_TRY_COMPARE(view->installs()->rowCount(), 2, 10000);
        UPDRAFT_COMPARE(view->installs()->item(0, 3)->text(), QString("2.1.0"));
        UPDRAFT_COMPARE(view->installs()->item(0, 1)->text(), QString("Installing"));
        UPDRAFT_COMPARE(view->installs()->item(1, 1)->text(), QString("Installed"));
        UPDRAFT_TRY(view->log()->toPlainText().contains("asks for a restart"), 10000);
        REQUIRE(view->note()->text().startsWith("Installing"));

        REQUIRE(chunk("job-00000000000000b2", 3, "out", "[info] update to 2.1.0 succeeded in 12 s\n"));
        REQUIRE(install("job-00000000000000b2", "2.1.0", "succeeded"));
        UPDRAFT_TRY(view->log()->toPlainText().endsWith("succeeded in 12 s\n"), 10000);
        UPDRAFT_TRY_COMPARE(view->installs()->item(0, 1)->text(), QString("Installed"), 10000);
        UPDRAFT_TRY(view->note()->text().isEmpty(), 10000);
        updraft::test::snap(&w, "fleet-9-install-log-light");
        const QPalette lightPalette = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-9-install-log-dark");
        qApp->setPalette(lightPalette);

        // choosing the older install shows its log instead
        view->installs()->selectRow(1);
        UPDRAFT_TRY(view->log()->toPlainText() == "update 1.9.0 -> 2.0.0 (policy)\n", 10000);
    }

    void wizardBuildsARunScriptCommand()
    {
        const QJsonArray ms{machine("0123456789abcdef", "Build VM", "Online", 1, 0, 0)};
        const ::updraft::test::Me keys;
        QTemporaryFile keyFile, scriptFile;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        REQUIRE(scriptFile.open());
        scriptFile.write("#!/bin/sh\necho provisioned\n");
        scriptFile.flush();
        PushDialog dlg(ms, 3);
        dlg.preset(fleet::CommandAction::RunScript, {});
        dlg.show();
        REQUIRE(dlg.scriptFileEdit()->isVisible());
        REQUIRE(!dlg.versionEdit()->isVisible());
        REQUIRE(!dlg.button(QWizard::NextButton)->isEnabled());   // no script yet
        dlg.scriptFileEdit()->setText(scriptFile.fileName());
        dlg.interpreterBox()->setCurrentText("bash");
        dlg.scriptArgsEdit()->setText(R"(--role web "two words")");
        dlg.timeoutBox()->setValue(15);
        dlg.checksEdit()->setPlainText("ok exit-code 0\nsaid output-contains \"provisioned\"\nup program /bin/test -d /\n");
        updraft::test::snap(&dlg, "fleet-8-push-script");
        REQUIRE(dlg.button(QWizard::NextButton)->isEnabled());
        dlg.next();
        dlg.next();
        REQUIRE(dlg.review()->text().contains("with bash"));
        dlg.keyEdit()->setText(keyFile.fileName());
        dlg.checksEdit()->setPlainText("broken");
        dlg.button(QWizard::FinishButton)->click();
        REQUIRE(dlg.problem()->text().contains("Check 1"));
        dlg.checksEdit()->setPlainText("ok exit-code 0\nsaid output-contains \"provisioned\"\nup program /bin/test -d /\n");
        dlg.button(QWizard::FinishButton)->click();
        REQUIRE_MESSAGE(dlg.command(), qPrintable(dlg.problem()->text()));
        const fleet::Command cmd = *dlg.command();   // command() returns a copy
        const fleet::Script &s = cmd.script;
        UPDRAFT_COMPARE(dlg.command()->action, fleet::CommandAction::RunScript);
        UPDRAFT_COMPARE(s.interpreter, std::string("bash"));
        UPDRAFT_COMPARE(s.body, std::string("#!/bin/sh\necho provisioned\n"));
        UPDRAFT_COMPARE(s.args, (std::vector<std::string>{"--role", "web", "two words"}));
        UPDRAFT_COMPARE(s.timeoutSec, 15 * 60);
        UPDRAFT_COMPARE(s.checks.size(), std::size_t(3));
        UPDRAFT_COMPARE(s.checks[1].value, std::string("provisioned"));
        UPDRAFT_COMPARE(s.checks[2].args, (std::vector<std::string>{"-d", "/"}));
    }
    // Download a file: the address, then its identity, typed or taken from a local copy (hashed off the GUI thread).
    void wizardBuildsAFetchCommand()
    {
        const QJsonArray ms{machine("0123456789abcdef", "Build VM", "Online", 1, 0, 0)};
        const ::updraft::test::Me keys;
        QTemporaryFile keyFile, image;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        REQUIRE(image.open());
        const QByteArray bytes(256 * 1024, 'i');
        image.write(bytes);
        image.flush();
        PushDialog dlg(ms, 3);
        dlg.preset(fleet::CommandAction::Fetch, {});
        dlg.show();
        REQUIRE(dlg.fetchUrlEdit()->isVisible());
        REQUIRE(!dlg.scriptFileEdit()->isVisible());
        dlg.fetchUrlEdit()->setText("https://mirror.example.com/releases/24.04/ubuntu-24.04.1-live-server-amd64.iso");
        REQUIRE(!dlg.button(QWizard::NextButton)->isEnabled());   // no hash and size yet
        dlg.hashLocalCopy(image.fileName());
        UPDRAFT_TRY(dlg.fetchSizeEdit()->text() == QString::number(bytes.size()), 10000);
        UPDRAFT_COMPARE(dlg.fetchShaEdit()->text(), QString(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()));
        REQUIRE(dlg.fetchNote()->text().contains("local copy"));
        updraft::test::snap(&dlg, "fleet-10-push-fetch");
        REQUIRE(dlg.button(QWizard::NextButton)->isEnabled());
        dlg.next();
        dlg.next();
        REQUIRE(dlg.review()->text().contains("Download ubuntu-24.04.1-live-server-amd64.iso"));
        REQUIRE(dlg.review()->text().contains("mirror.example.com"));
        dlg.keyEdit()->setText(keyFile.fileName());
        dlg.button(QWizard::FinishButton)->click();
        REQUIRE_MESSAGE(dlg.command(), qPrintable(dlg.problem()->text()));
        const fleet::Command cmd = *dlg.command();
        UPDRAFT_COMPARE(cmd.action, fleet::CommandAction::Fetch);
        UPDRAFT_COMPARE(cmd.fetch.name, std::string("ubuntu-24.04.1-live-server-amd64.iso"));
        UPDRAFT_COMPARE(cmd.fetch.size, std::int64_t(bytes.size()));
        UPDRAFT_COMPARE(SentCommand::describe(QJsonObject{{"action", "fetch"}, {"file", "os.iso"}}), QString("Download os.iso"));
    }

    // Network boot: a profiles file (its answer file read from next to it), checked before the command is signed.
    void wizardBuildsANetbootCommand()
    {
        const QJsonArray ms{machine("0123456789abcdef", "Boot server", "Online", 1, 0, 0)};
        const ::updraft::test::Me keys;
        QTemporaryFile keyFile;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        QTemporaryDir dir;
        const auto e = fleet::ProfilesFile::example("windows", "arm64", "qemu");
        const QString profiles = dir.filePath(QStringLiteral("profiles.json"));
        REQUIRE(base::Fs::writeFileAtomic(profiles.toStdString(), e.profiles));
        REQUIRE(base::Fs::writeFileAtomic(dir.filePath(QString::fromStdString(e.configName)).toStdString(), e.config));
        PushDialog dlg(ms, 3);
        dlg.preset(fleet::CommandAction::Netboot, {});
        dlg.show();
        REQUIRE(dlg.profilesFileEdit()->isVisible());
        REQUIRE(!dlg.fetchUrlEdit()->isVisible());
        REQUIRE(!dlg.button(QWizard::NextButton)->isEnabled());
        dlg.profilesFileEdit()->setText(dir.filePath(QStringLiteral("missing.json")));
        REQUIRE(!dlg.button(QWizard::NextButton)->isEnabled());
        dlg.profilesFileEdit()->setText(profiles);
        REQUIRE(dlg.button(QWizard::NextButton)->isEnabled());
        UPDRAFT_COMPARE(dlg.profilesNote()->text(), QString("1 profile(s): lab01 (windows, arm64)"));
        updraft::test::snap(&dlg, "fleet-11-push-netboot");
        const QPalette lightPalette = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&dlg, "fleet-11-push-netboot-dark");
        qApp->setPalette(lightPalette);
        dlg.next();
        dlg.next();
        REQUIRE(dlg.review()->text().contains("Network boot 1 machine(s): lab01"));
        dlg.keyEdit()->setText(keyFile.fileName());
        dlg.button(QWizard::FinishButton)->click();
        REQUIRE_MESSAGE(dlg.command(), qPrintable(dlg.problem()->text()));
        const fleet::Command cmd = *dlg.command();
        UPDRAFT_COMPARE(cmd.action, fleet::CommandAction::Netboot);
        REQUIRE(cmd.netboot.profiles.size() == 1);
        REQUIRE(cmd.netboot.profiles[0].config.find("{{done_url}}") != std::string::npos);   // read from the file next to it
        UPDRAFT_COMPARE(SentCommand::describe(QJsonObject{{"action", "netboot"}, {"hosts", "web01, web02"}}), QString("Network boot web01, web02"));
        UPDRAFT_COMPARE(SentCommand::describe(QJsonObject{{"action", "netboot"}, {"hosts", ""}}), QString("Clear network boot"));
    }

    // OS packages: the op and the names typed in, checked (no option-like names) before the command is signed.
    void wizardAsksForARestart()
    {
        PushDialog dlg({machine("0123456789abcdef", "Lab VM", "Online", 1, 0, 0)}, 3);
        dlg.preset(fleet::CommandAction::Restart, {});
        dlg.show();
        REQUIRE(!dlg.packagesEdit()->isVisible());
        REQUIRE(dlg.button(QWizard::NextButton)->isEnabled());
        dlg.next();
        dlg.next();
        REQUIRE(dlg.review()->text().contains("Unsaved work there can be lost"));
        updraft::test::snap(&dlg, "fleet-14-push-restart");
        UPDRAFT_COMPARE(fleet_ui::SentCommand::describe({{"action", "restart"}}), QStringLiteral("Restart the machine"));
        const auto can = fleet_ui::JobControls::of({{"action", "restart"}, {"code", "queued"}, {"outcome", "applied"}});
        REQUIRE((can.stop && !can.pause && !can.resume));
    }

    void collectedFilesAreAskedForAndSaved()
    {
        const ::updraft::test::Me keys;
        QTemporaryDir dir;
        const QString keyFile = dir.filePath("pub.key"), target = dir.filePath("files.tar");
        REQUIRE(base::Fs::writeFileAtomic(keyFile.toStdString(), keys.secretKey.toBase64().toStdString()));
        REQUIRE(base::Fs::writeFileAtomic(dir.filePath("a.log").toStdString(), "disk nearly full"));
        PushDialog dlg({machine("0123456789abcdef", "Lab VM", "Online", 1, 0, 0)}, 3);
        dlg.preset(fleet::CommandAction::Collect, {});
        dlg.show();
        REQUIRE(dlg.collectEdit()->isVisible());
        REQUIRE(!dlg.button(QWizard::NextButton)->isEnabled());
        dlg.collectEdit()->setText("/etc/shadow");
        REQUIRE(!dlg.button(QWizard::NextButton)->isEnabled());
        dlg.collectEdit()->setText("app");
        REQUIRE(dlg.button(QWizard::NextButton)->isEnabled());
        updraft::test::snap(&dlg, "fleet-15-push-collect");
        dlg.next();
        dlg.next();
        REQUIRE(dlg.review()->text().contains("Collect: app"));
        dlg.keyEdit()->setText(keyFile);
        dlg.accept();
        REQUIRE_MESSAGE(dlg.command(), dlg.problem()->text().toStdString());
        bundle::BundleMaker::Options o;
        o.entries = {{"app", {QDir(QFileInfo(dir.path()).canonicalFilePath()).filePath("*.log").toStdString()}}};
        o.command = "cmd-1";
        o.machine = "0123456789abcdef";
        o.maxSealed = 100000;
        const auto machineKey = base::Crypto::generateKeyPair();
        o.readers = {keys.publicKey.toStdString()};
        o.sign = [&](std::string_view t) { return Signature::make(DocumentKind::Output, t, machineKey.secretKey)->signature; };
        const auto made = bundle::BundleMaker::make(dlg.command()->collect, o);
        REQUIRE_MESSAGE(made.ok(), made.code);

        ScriptOutputView view;
        view.show();
        view.appendChunks({QJsonObject{{"seq", 1}, {"stream", "out"}, {"data", "app: 1 file, 1 KiB\n"}},
                           QJsonObject{{"seq", 2}, {"stream", "file"}, {"data", QString::fromStdString(base::Crypto::toBase64(made.sealed))}}});
        REQUIRE(!view.saveFilesButton()->isVisible());   // not before all of it is here
        view.setState(false, true, false);
        REQUIRE(view.saveFilesButton()->isVisible());
        UPDRAFT_COMPARE(view.output()->toPlainText(), QStringLiteral("app: 1 file, 1 KiB\n"));
        QSettings settings(dir.filePath("prefs.ini"), QSettings::IniFormat);
        fleet_ui::CollectedFilesDialog save("cmd-1", "0123456789abcdef", view.files(), &settings);
        save.show();
        REQUIRE(!save.saveButton()->isEnabled());
        save.targetEdit()->setText(target);
        save.keyEdit()->setText(dir.filePath("a.log"));
        save.saveButton()->click();
        REQUIRE(save.problem()->isVisible());            // not a key
        save.keyEdit()->setText(keyFile);
        REQUIRE(!save.problem()->isVisible());
        updraft::test::snap(&save, "fleet-16-save-files");
        const QPalette lightPalette = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&save, "fleet-16-save-files-dark");
        qApp->setPalette(lightPalette);
        save.saveButton()->click();
        UPDRAFT_COMPARE(save.result(), int(QDialog::Accepted));
        REQUIRE(QFileInfo::exists(target));
        view.clearOutput();
        REQUIRE(!view.saveFilesButton()->isVisible());
    }

    // The pictures of VMs in it are shown once the signing key is chosen; only what an image format allows.
    void collectedPicturesAreShown()
    {
        QTemporaryDir dir;
        const ::updraft::test::Me keys;
        const QString keyFile = dir.filePath("k.key");
        REQUIRE(base::Fs::writeFileAtomic(keyFile.toStdString(), keys.secretKey.toBase64().toStdString()));
        QImage screen(320, 200, QImage::Format_RGB32);
        screen.fill(Qt::darkBlue);
        QByteArray png;
        QBuffer buffer(&png);
        REQUIRE((buffer.open(QIODevice::WriteOnly) && screen.save(&buffer, "PNG")));
        const auto machine = base::Crypto::generateKeyPair();
        const auto sealed = [&](const std::string &data) {
            bundle::BundleMaker::Options o;
            o.command = "cmd-1";
            o.machine = "0123456789abcdef";
            o.maxSealed = 100000;
            o.readers = {keys.publicKey.toStdString()};
            o.sign = [&](std::string_view t) { return Signature::make(DocumentKind::Output, t, machine.secretKey)->signature; };
            o.whole["vm-screens"]["lab01.png"] = data;
            const auto made = bundle::BundleMaker::make({{"vm-screens"}}, o);
            REQUIRE_MESSAGE(made.ok(), made.code);
            REQUIRE_MESSAGE(made.summary.starts_with("vm-screens:"), made.summary);
            return QByteArray::fromStdString(base::Crypto::toBase64(made.sealed));
        };
        ScriptOutputView view;
        view.appendChunks({QJsonObject{{"seq", 1}, {"stream", "out"}, {"data", "vm-screens: 1 file, 1 KiB\n"}}});
        REQUIRE(view.hasPictures());
        QSettings settings(dir.filePath("prefs.ini"), QSettings::IniFormat);
        fleet_ui::CollectedFilesDialog d("cmd-1", "0123456789abcdef", sealed(png.toStdString()), &settings);
        d.show();
        REQUIRE(!d.showButton()->isVisible());
        d.offerPictures();
        d.keyEdit()->clear();
        REQUIRE((d.showButton()->isVisible() && d.pictures().isEmpty()));
        d.keyEdit()->setText(keyFile);
        const auto pictures = d.pictures();
        UPDRAFT_COMPARE(pictures.size(), qsizetype(1));
        UPDRAFT_COMPARE(pictures[0].first, QString("lab01"));
        UPDRAFT_COMPARE(pictures[0].second.size(), QSize(320, 200));
        updraft::test::snap(&d, "fleet-16-pictures");
        fleet_ui::CollectedFilesDialog bad("cmd-1", "0123456789abcdef", sealed("<svg/>"), &settings);
        bad.keyEdit()->setText(keyFile);
        REQUIRE((bad.pictures().isEmpty() && bad.problem()->text().contains("no picture")));
    }

    void wizardBuildsAPackagesCommand()
    {
        const QJsonArray ms{machine("0123456789abcdef", "Lab VM", "Online", 1, 0, 0)};
        const ::updraft::test::Me keys;
        QTemporaryFile keyFile;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        PushDialog dlg(ms, 3);
        dlg.preset(fleet::CommandAction::Packages, {});
        dlg.show();
        REQUIRE(dlg.packagesEdit()->isVisible());
        REQUIRE(!dlg.profilesFileEdit()->isVisible());
        REQUIRE(!dlg.button(QWizard::NextButton)->isEnabled());
        dlg.packagesOpBox()->setCurrentIndex(dlg.packagesOpBox()->findText("Refresh the package lists"));   // takes no names
        REQUIRE(!dlg.packagesEdit()->isEnabled());
        dlg.packagesOpBox()->setCurrentIndex(dlg.packagesOpBox()->findText("Update the operating system"));
        REQUIRE(dlg.button(QWizard::NextButton)->isEnabled());
        dlg.next();
        dlg.next();
        REQUIRE(dlg.review()->text().contains("Install the operating system's updates"));
        updraft::test::snap(&dlg, "fleet-12-push-upgrade");
        dlg.back();
        dlg.back();
        dlg.packagesOpBox()->setCurrentIndex(dlg.packagesOpBox()->findText("Update software"));   // all, or the named ones
        REQUIRE((dlg.packagesEdit()->isEnabled() && dlg.button(QWizard::NextButton)->isEnabled()));
        UPDRAFT_COMPARE(dlg.packagesEdit()->hint(), QString("All, or a name"));
        dlg.next();
        dlg.next();
        REQUIRE(dlg.review()->text().contains("Install every waiting software update"));
        dlg.back();
        dlg.back();
        dlg.presetPackages({fleet::Packages::Op::Upgrade, {{"openssl", ""}, {"curl", ""}}});
        UPDRAFT_COMPARE(dlg.packagesEdit()->text(), QString("openssl curl"));
        dlg.next();
        dlg.next();
        REQUIRE(dlg.review()->text().contains("Update openssl, curl"));
        dlg.back();
        dlg.back();
        dlg.packagesOpBox()->setCurrentIndex(0);
        dlg.packagesEdit()->setText(QStringLiteral("htop -rf"));
        REQUIRE(!dlg.button(QWizard::NextButton)->isEnabled());
        dlg.packagesEdit()->setText(QStringLiteral("open-vm-tools htop=3.3.0-4"));
        REQUIRE(dlg.button(QWizard::NextButton)->isEnabled());
        updraft::test::snap(&dlg, "fleet-12-push-packages");
        const QPalette lightPalette = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&dlg, "fleet-12-push-packages-dark");
        qApp->setPalette(lightPalette);
        dlg.next();
        dlg.next();
        REQUIRE(dlg.review()->text().contains("Install open-vm-tools, htop 3.3.0-4"));
        dlg.keyEdit()->setText(keyFile.fileName());
        dlg.button(QWizard::FinishButton)->click();
        REQUIRE_MESSAGE(dlg.command(), qPrintable(dlg.problem()->text()));
        const fleet::Command cmd = *dlg.command();
        UPDRAFT_COMPARE(cmd.action, fleet::CommandAction::Packages);
        REQUIRE(cmd.packages.packages.size() == 2);
        UPDRAFT_COMPARE(cmd.packages.packages[1].version, std::string("3.3.0-4"));
        UPDRAFT_COMPARE(SentCommand::describe(QJsonObject{{"action", "packages"}, {"subject", "install htop"}}), QString("OS packages: install htop"));
    }

    // Virtual machines: a VM list file, checked before the command is signed.
    void wizardBuildsAVmCommand()
    {
        const QJsonArray ms{machine("0123456789abcdef", "VM host", "Online", 1, 0, 0)};
        const ::updraft::test::Me keys;
        QTemporaryFile keyFile;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        QTemporaryDir dir;
        const QString list = dir.filePath(QStringLiteral("vms.json"));
        REQUIRE(base::Fs::writeFileAtomic(list.toStdString(), R"({"vms":[{"op":"create","name":"lab01","hypervisor":"fusion","mac":"00:50:56:00:12:34",)"
                                                               R"("network":"lab","spec":{"arch":"arm64"}},{"op":"delete","name":"old01"}]})"));
        PushDialog dlg(ms, 3);
        dlg.preset(fleet::CommandAction::Vm, {});
        dlg.show();
        REQUIRE(dlg.vmsFileEdit()->isVisible());
        REQUIRE(!dlg.packagesEdit()->isVisible());
        REQUIRE(!dlg.button(QWizard::NextButton)->isEnabled());
        dlg.vmsFileEdit()->setText(list);
        REQUIRE(dlg.button(QWizard::NextButton)->isEnabled());
        updraft::test::snap(&dlg, "fleet-13-push-vms");
        const QPalette lightPalette = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&dlg, "fleet-13-push-vms-dark");
        qApp->setPalette(lightPalette);
        dlg.next();
        dlg.next();
        REQUIRE(dlg.review()->text().contains("create lab01 on fusion; delete old01"));
        dlg.keyEdit()->setText(keyFile.fileName());
        dlg.button(QWizard::FinishButton)->click();
        REQUIRE_MESSAGE(dlg.command(), qPrintable(dlg.problem()->text()));
        const fleet::Command cmd = *dlg.command();
        UPDRAFT_COMPARE(cmd.action, fleet::CommandAction::Vm);
        REQUIRE(cmd.vms.vms.size() == 2);
        UPDRAFT_COMPARE(SentCommand::describe(QJsonObject{{"action", "vm"}, {"subject", "create lab01"}}), QString("VMs: create lab01"));
        REQUIRE(!dlg.confirmBox()->isVisibleTo(&dlg));

        // a list that takes a VM back says what is lost and is not signed before the box is ticked
        const QString back = dir.filePath(QStringLiteral("revert.json"));
        REQUIRE(base::Fs::writeFileAtomic(back.toStdString(), R"({"vms":[{"op":"revert","name":"lab01","snapshot":"before-2-1-0"}]})"));
        PushDialog lose(ms, 3);
        lose.preset(fleet::CommandAction::Vm, {});
        lose.show();
        UPDRAFT_COMPARE(lose.validFor()->currentData().toInt(), 24 * 60);
        lose.vmsFileEdit()->setText(back);
        UPDRAFT_COMPARE(lose.validFor()->currentData().toInt(), 60);
        lose.next();
        lose.next();
        REQUIRE(lose.review()->text().contains("revert lab01 to before-2-1-0"));
        REQUIRE(lose.review()->text().contains("is lost for good"));
        REQUIRE(lose.confirmBox()->isVisible());
        updraft::test::snap(&lose, "fleet-20-push-revert-light");
        qApp->setPalette(darkPalette());
        updraft::test::snap(&lose, "fleet-20-push-revert-dark");
        qApp->setPalette(lightPalette);
        lose.keyEdit()->setText(keyFile.fileName());
        lose.button(QWizard::FinishButton)->click();
        REQUIRE(!lose.command());
        REQUIRE(lose.problem()->text().contains("Tick the box"));
        lose.confirmBox()->setChecked(true);
        lose.vmsFileEdit()->setText(list);
        lose.vmsFileEdit()->setText(back);   // another file: the yes was not for this one
        REQUIRE(!lose.confirmBox()->isChecked());
        lose.confirmBox()->setChecked(true);
        lose.button(QWizard::FinishButton)->click();
        REQUIRE_MESSAGE(lose.command(), qPrintable(lose.problem()->text()));
        UPDRAFT_COMPARE(lose.command()->vms.vms[0].snapshot, std::string("before-2-1-0"));
    }

    void ruleEditorBuildsOnlyValidRules()
    {
        const auto n = RuleForm::compose("disk", "10 GB free", "disk.free_gb", "ge", "10", "");
        UPDRAFT_COMPARE(n.value("value").toDouble(), 10.0);
        REQUIRE(!n.contains("host_group"));
        UPDRAFT_COMPARE(RuleForm::compose("a", "t", "agent.version", "version_ge", "1.0", "lab").value("value").toString(), QString("1.0"));   // stays text
        UPDRAFT_COMPARE(RuleForm::compose("a", "t", "os.encrypted", "eq", "true", "").value("value").toBool(), true);
        REQUIRE(!RuleForm::compose("a", "t", "agent.version", "present", "ignored", "").contains("value"));

        RuleEditorDialog dlg({"lab", "office"});
        dlg.show();
        UPDRAFT_COMPARE(dlg.groupBox()->count(), 3);
        dlg.idEdit()->setText("Bad Id!");
        dlg.titleEdit()->setText("x");
        dlg.factEdit()->setText("disk.free_gb");
        dlg.valueEdit()->setText("10");
        dlg.accept();
        REQUIRE(dlg.isVisible());                   // refused: the id is not valid
        REQUIRE(!dlg.problem()->text().isEmpty());
        dlg.idEdit()->setText("disk-space");
        dlg.accept();
        REQUIRE(!dlg.isVisible());
        UPDRAFT_COMPARE(dlg.rule().value("id").toString(), QString("disk-space"));

        QString why;
        QJsonArray rules = RuleList::with({}, dlg.rule(), false, &why);
        UPDRAFT_COMPARE(rules.size(), 1);
        REQUIRE(RuleList::with(rules, dlg.rule(), false, &why).isEmpty());   // duplicate id
        REQUIRE(why.contains("already"));
        REQUIRE(RuleList::with(rules, QJsonObject{{"id", "gone"}}, true, &why).isEmpty());
        UPDRAFT_COMPARE(RuleList::without(rules, "disk-space").size(), 0);
        UPDRAFT_COMPARE(ComplianceFigures::rateText(QJsonObject{{"pass", 3}, {"fail", 1}, {"unknown", 0}}), QString("75%"));
        UPDRAFT_COMPARE(ComplianceFigures::rateText(QJsonObject{}), QString("No data"));
    }

    void complianceRulesRoundTripThroughTheConsoleAndTheCli()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        REQUIRE(post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[{"type":"telemetry","machine":"0123456789abcdef","platform":"macos-arm64","agent":"1.2.0","label":"Build Mac","host_groups":["lab"],"facts":{"disk.free_gb":40}}]})").toUtf8()));
        REQUIRE(post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[{"type":"telemetry","machine":"fedcba9876543210","platform":"macos-arm64","agent":"1.2.0","label":"Front desk","host_groups":["office"],"facts":{"disk.free_gb":3}}]})").toUtf8()));

        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.show();
        REQUIRE(client.setServer(base, "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY(client.connected(), 10000);
        w.showPage(ConsoleWindow::ComplianceIdx);
        UPDRAFT_TRY(w.compliance()->showingEmptyState(), 5000);
        updraft::test::snap(&w, "fleet-7-compliance-empty");

        w.saveRules(QJsonArray{RuleForm::compose("disk", "At least 10 GB free", "disk.free_gb", "ge", "10", "")});
        UPDRAFT_TRY(w.banner()->text() == "Rules saved." && w.compliance()->rulesTable()->rowCount() == 1, 10000);
        UPDRAFT_COMPARE(w.rules().size(), 1);
        w.compliance()->rulesTable()->selectRow(0);
        UPDRAFT_COMPARE(w.compliance()->failingTable()->rowCount(), 1);
        UPDRAFT_COMPARE(w.compliance()->failingTable()->item(0, 0)->text(), QString("Front desk"));
        REQUIRE(w.compliance()->failingTable()->item(0, 1)->text().contains("disk.free_gb = 3"));
        REQUIRE(w.compliance()->fixButton()->isEnabled());
        updraft::test::snap(&w, "fleet-8-compliance");

        // a rule with a fix: one click opens it, for the failing machine only
        REQUIRE(!w.compliance()->runFixButton()->isVisible());
        QJsonObject fixed = RuleForm::compose("disk", "At least 10 GB free", "disk.free_gb", "ge", "10", "");
        fixed["fix"] = QJsonObject{{"interpreter", "sh"}, {"script", "rm -rf /tmp/old-builds\n"}};
        w.saveRules(QJsonArray{fixed});
        UPDRAFT_TRY(w.compliance()->runFixButton()->isVisible() && w.compliance()->runFixButton()->isEnabled(), 10000);
        updraft::test::snap(&w, "fleet-8-compliance-fix");
        {
            const QPalette light = qApp->palette();
            qApp->setPalette(darkPalette());
            updraft::test::snap(&w, "fleet-8-compliance-fix-dark");
            qApp->setPalette(light);
        }
        w.compliance()->runFixButton()->click();
        ScriptEditorWindow *editor = w.scriptDesk()->window();
        REQUIRE(editor->isVisible());
        UPDRAFT_COMPARE(editor->body(), QByteArray("rm -rf /tmp/old-builds\n"));
        UPDRAFT_COMPARE(editor->interpreter(), QString("sh"));
        REQUIRE(editor->origin()->text().contains("the server's copy"));
        QString why;
        const auto request = editor->request(&why);
        REQUIRE_MESSAGE(request, why.toStdString());
        REQUIRE(!request->target.all);
        UPDRAFT_COMPARE(request->target.machines, std::vector<std::string>{"fedcba9876543210"});
        editor->hide();

        // a fix that is an operation on packages opens the push for the same machine, filled in
        fixed["fix"] = QJsonObject{{"packages", QJsonObject{{"op", "upgrade"}, {"packages", QJsonArray{QJsonObject{{"name", "openssl"}}}}}}};
        w.saveRules(QJsonArray{fixed});
        UPDRAFT_TRY(w.rules().at(0).toObject().value("fix").toObject().contains("packages") && w.compliance()->runFixButton()->isEnabled(), 10000);
        QString names;
        int chosen = 0;
        QTimer::singleShot(0, &w, [&] {
            auto *push = qobject_cast<PushDialog *>(QApplication::activeModalWidget());
            if (!push) return;
            names = push->packagesOpBox()->currentText() + ": " + push->packagesEdit()->text();
            for (auto *list : push->findChildren<QListWidget *>()) for (int i = list == push->packagesEdit()->list() ? list->count() : 0; i < list->count(); ++i) chosen += list->item(i)->checkState() == Qt::Checked;
            push->reject();
        });
        w.compliance()->runFixButton()->click();
        UPDRAFT_COMPARE(names, QString("Update software: openssl"));
        UPDRAFT_COMPARE(chosen, 1);

        // a rule the server refuses is reported, and the list is unchanged
        w.saveRules(QJsonArray{QJsonObject{{"id", "BAD ID"}}});
        UPDRAFT_TRY(w.banner()->text().contains("refused"), 10000);
        UPDRAFT_COMPARE(w.rules().size(), 1);

        // the CLI sees the same fleet; run it without blocking the in-process server
        const ::updraft::test::Me keys;
        const QTemporaryDir known;
        base::Environment told;
        keys.fleet.tell(known.path().toStdString(), &told);
        const auto ctl = [&](const QStringList &args, QString *stdoutText = nullptr) {
            QProcess p;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            for (const char *name : {"UPDRAFT_ROOT", "UPDRAFT_TRUST"}) env.insert(name, QString::fromStdString(told.value(name)));
            p.setProcessEnvironment(env);
            p.setProgram(UPDRAFTCTL_EXE);
            p.setArguments(QStringList{"fleet"} + args + QStringList{"--server", base.toString(), "--token", "admin"});
            QEventLoop loop;
            QObject::connect(&p, &QProcess::finished, &loop, &QEventLoop::quit);
            p.start();
            loop.exec();
            if (stdoutText) *stdoutText = QString::fromUtf8(p.readAllStandardOutput());
            return p.exitCode();
        };
        QString text;
        UPDRAFT_COMPARE(ctl({"machines"}, &text), 0);
        REQUIRE((text.contains("Build Mac") && text.contains("Front desk")));
        UPDRAFT_COMPARE(ctl({"compliance"}, &text), 0);
        REQUIRE(text.contains("disk: pass 1, fail 1"));
        UPDRAFT_COMPARE(ctl({"compliance", "--fail-on-noncompliant"}), 1);

        QTemporaryFile keyFile;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        UPDRAFT_COMPARE(ctl({"push", "--action", "install", "--product", "acme-app", "--version", "2.1.0", "--all", "--key", keyFile.fileName()}), 0);
        UPDRAFT_COMPARE(ctl({"push", "--action", "install", "--product", "acme-app", "--version", "banana", "--all", "--key", keyFile.fileName()}), 2);
        UPDRAFT_COMPARE(ctl({"push", "--action", "check-now", "--key", keyFile.fileName()}), 2);                 // no target
        UPDRAFT_COMPARE(ctl({"push", "--action", "check-now", "--all", "--group", "lab", "--key", keyFile.fileName()}), 2);   // two targets
        UPDRAFT_COMPARE(ctl({"push", "--action", "check-now", "--group", "lab", "--key", "/nonexistent"}), 2);
        client.refresh();
        UPDRAFT_TRY_COMPARE(w.rollouts()->table()->rowCount(), 1, 10000);
        UPDRAFT_COMPARE(w.rollouts()->table()->item(0, 1)->text(), QString("Install acme-app 2.1.0"));
        UPDRAFT_COMPARE(w.rollouts()->table()->item(0, 2)->text(), QString("Everyone"));
        UPDRAFT_COMPARE(ctl({"push", "--action", "check-now", "--group", "lab", "--key", keyFile.fileName(), "--dry-run"}, &text), 0);
        REQUIRE(text.contains("payload"));
        client.refresh();
        ::updraft::test::Wait::wait(300);
        UPDRAFT_COMPARE(w.rollouts()->table()->rowCount(), 1);   // a dry run sends nothing
    }
    // The script colouring: one table of rules per language, the soonest match wins, strings and comments hide what is inside them.
    void scriptsAreColouredForTheirInterpreter()
    {
        using T = ScriptToken;
        const auto kinds = [](const QString &interpreter, const QString &text, int line = 0) {
            QList<QPair<QString, ScriptToken>> out;
            const QString l = text.split('\n').at(line);
            const auto all = ScriptHighlighter::classify(interpreter, text);
            for (const ScriptSpan &s : all.at(line)) out.append({l.mid(s.offset, s.length), s.kind});
            return out;
        };
        using Pairs = QList<QPair<QString, ScriptToken>>;
        UPDRAFT_COMPARE(kinds("bash", "if [ -f \"$HOME/x\" ]; then # go"),
                        (Pairs{{"if", T::Keyword}, {"[", T::Operator}, {"\"$HOME/x\"", T::String}, {"]", T::Operator}, {";", T::Operator}, {"then", T::Keyword}, {"# go", T::Comment}}));
        UPDRAFT_COMPARE(kinds("sh", "echo \"a # b\" # real").size(), 3);                      // the # inside the string is not a comment
        UPDRAFT_COMPARE(kinds("sh", "echo \"a # b\" # real").at(2), (QPair<QString, ScriptToken>{"# real", T::Comment}));
        UPDRAFT_COMPARE(kinds("sh", "n=${#list[@]} x=$1").at(0), (QPair<QString, ScriptToken>{"=", T::Operator}));   // ${#...} is a variable, not a comment
        UPDRAFT_COMPARE(kinds("zsh", "#!/bin/zsh").at(0), (QPair<QString, ScriptToken>{"#!/bin/zsh", T::Comment}));
        UPDRAFT_COMPARE(kinds("powershell", "Get-Item $env:TEMP -Force | Out-Null").mid(0, 3),
                        (Pairs{{"Get-Item", T::Builtin}, {"$env:TEMP", T::Variable}, {"-Force", T::Name}}));
        UPDRAFT_COMPARE(kinds("pwsh", "if ($x -eq 'a''b') { exit 1 }").at(1), (QPair<QString, ScriptToken>{"$x", T::Variable}));
        UPDRAFT_COMPARE(kinds("pwsh", "if ($x -eq 'a''b') { exit 1 }").at(2), (QPair<QString, ScriptToken>{"-eq", T::Operator}));
        UPDRAFT_COMPARE(kinds("pwsh", "if ($x -eq 'a''b') { exit 1 }").at(3), (QPair<QString, ScriptToken>{"'a''b'", T::String}));
        UPDRAFT_COMPARE(kinds("cmd", "REM nothing here").at(0), (QPair<QString, ScriptToken>{"REM nothing here", T::Comment}));
        UPDRAFT_COMPARE(kinds("cmd", "if exist %TEMP%\\x goto :done").mid(0, 3), (Pairs{{"if", T::Keyword}, {"exist", T::Keyword}, {"%TEMP%", T::Variable}}));
        UPDRAFT_COMPARE(kinds("cmd", ":done").at(0), (QPair<QString, ScriptToken>{":done", T::Name}));
        UPDRAFT_COMPARE(kinds("python3", "def f(x): return 42  # n").at(0), (QPair<QString, ScriptToken>{"def", T::Keyword}));
        UPDRAFT_COMPARE(ScriptHighlighter::classify("unknown-shell", "echo hi").at(0).size(), 0);   // no rules, no colour
        REQUIRE(fleet::ScriptLexer::forInterpreter("sh") == fleet::ScriptLexer::forInterpreter("zsh"));
        REQUIRE(fleet::ScriptLexer::forInterpreter("powershell") != fleet::ScriptLexer::forInterpreter("cmd"));

        // PowerShell's <# #> block carries over lines
        const auto lines = ScriptHighlighter::classify("powershell", "<# one\nstill a comment #> Write-Host 'x'");
        UPDRAFT_COMPARE(lines.at(0), (QList<ScriptSpan>{{0, 6, T::Comment}}));
        UPDRAFT_COMPARE(lines.at(1).at(0), (ScriptSpan{0, 18, T::Comment}));
        UPDRAFT_COMPARE(lines.at(1).at(1).kind, T::Builtin);

        // the highlighter paints it on a real document, in both palettes, and follows the interpreter
        QTextDocument doc("if true; then echo \"hi\"; fi\n");
        ScriptHighlighter h(&doc);
        h.setInterpreter("bash");
        const auto formats = doc.firstBlock().layout()->formats();
        REQUIRE(!formats.isEmpty());
        REQUIRE(formats.first().format.foreground().color() != QColor());
        UPDRAFT_COMPARE(h.interpreter(), QString("bash"));
        h.setInterpreter("nothing");
        REQUIRE(doc.firstBlock().layout()->formats().isEmpty());
        QPalette dark = darkPalette();
        const QPalette light(QColor(0xef, 0xef, 0xef), Qt::white);   // not the default one: that is dark when the computer is
        REQUIRE(ScriptHighlighter::formatFor(T::Keyword, dark).foreground().color() != ScriptHighlighter::formatFor(T::Keyword, light).foreground().color());
    }

    // Sparklines and the pie draw with the theme and say their values in words for assistive tools.
    void chartsDrawWithTheThemeAndSayTheirValues()
    {
        Sparkline spark("CPU history", "%");
        spark.resize(220, 44);
        spark.setRange(0, 100);
        UPDRAFT_COMPARE(spark.accessibleName(), QString("CPU history"));
        REQUIRE(spark.accessibleDescription().contains("no samples"));
        QVector<Sparkline::Sample> samples;
        const double values[] = {12, 18, 35, 22, 48, 61, 40};
        for (int i = 0; i < 7; ++i) samples.append({kNow.addSecs(i * 3600), values[i]});
        spark.setSamples(samples);
        REQUIRE(spark.accessibleDescription().contains("now 40%"));
        REQUIRE(spark.accessibleDescription().contains("lowest 12%"));
        REQUIRE(spark.accessibleDescription().contains("highest 61%"));
        REQUIRE(spark.accessibleDescription().contains("7 samples"));
        UPDRAFT_COMPARE(spark.nearestIndex(0), 0);
        UPDRAFT_COMPARE(spark.nearestIndex(10000), 6);
        REQUIRE(spark.pointAt(5).y() < spark.pointAt(0).y());   // a higher value is drawn higher
        const auto colourful = [](const QImage &img, const QColor &near) {
            int hits = 0;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x) {
                    const QColor c = img.pixelColor(x, y);
                    hits += std::abs(c.red() - near.red()) + std::abs(c.green() - near.green()) + std::abs(c.blue() - near.blue()) < 60;
                }
            return hits;
        };
        const QColor accent = ui_style::toneColor(ui_style::Tone::Accent, spark.palette());
        REQUIRE(colourful(spark.grab().toImage(), accent) > 40);   // the line is in the accent colour
        Sparkline empty("Memory history", " GB");
        empty.resize(220, 44);
        const QImage blank = empty.grab().toImage();
        UPDRAFT_COMPARE(colourful(blank, accent), 0);

        DiskPie pie;
        pie.resize(84, 84);
        REQUIRE(!pie.known());
        REQUIRE(pie.accessibleDescription().contains("no figures"));
        pie.setUsage(120.5, 250);
        REQUIRE(pie.known());
        UPDRAFT_COMPARE(pie.accessibleDescription(), QString("Disk: 120.5 GB used of 250.0 GB (48%), 129.5 GB free"));
        REQUIRE(colourful(pie.grab().toImage(), accent) > 400);
        pie.setUsage(300, 250);   // nonsense is shown as unknown, not drawn
        REQUIRE(!pie.known());

        TelemetryPanel panel;
        panel.resize(320, 260);
        REQUIRE(!panel.hasData());
        REQUIRE(panel.note()->text().contains("report.telemetry"));
        panel.setFacts({{"cpu.percent", 37.5}, {"memory.used_gb", 9.26}, {"memory.total_gb", 16.0}, {"disk.used_gb", 182.4}, {"disk.total_gb", 250.0}});
        REQUIRE(panel.hasData());
        REQUIRE(panel.cpuLabel()->text().contains("37.5%"));
        REQUIRE(panel.memoryLabel()->text().contains("9.3 GB of 16.0 GB"));
        REQUIRE(panel.diskLabel()->text().contains("182.4 GB used"));
        REQUIRE(panel.diskLabel()->text().contains("67.6 GB free"));
        panel.setHistory(MachineMetrics::kCpu, QJsonArray{QJsonObject{{"ts", "2026-12-20T10:00:00Z"}, {"value", 20.0}}, QJsonObject{{"ts", "2026-12-20T11:00:00Z"}, {"value", 37.5}}});
        UPDRAFT_COMPARE(panel.cpu()->samples().size(), 2);
        REQUIRE(panel.accessibleDescription().contains("CPU history: now 37.5%"));
        REQUIRE(panel.accessibleDescription().contains("Disk: 182.4 GB used of 250.0 GB"));
        panel.setFacts({});   // an agent without telemetry: the panel says so and the charts empty
        REQUIRE(!panel.hasData());
        UPDRAFT_COMPARE(panel.cpu()->samples().size(), 0);
    }

    // Every security fact in words, for a reader who sees no colour or hears the page; made-up machines.
    void securityFactsAreShownInWords()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        const QString mac = "0123456789abcdef", linuxId = "fedcba9876543210", silent = "00112233aabbccdd";
        const auto report = [&](const QString &id, const QString &platform, const QString &label, const QString &facts) {
            return post(nam, base.resolved(QUrl("/v1/report")),
                        QStringLiteral(R"({"reports":[{"type":"telemetry","machine":"%1","platform":"%2","agent":"1.2.0","label":"%3","facts":{%4}}]})").arg(id, platform, label, facts).toUtf8());
        };
        REQUIRE(report(mac, "macos-arm64", "Example Mac", R"("cpu.percent":12,"memory.used_gb":8,"memory.total_gb":16,"disk.used_gb":100,"disk.total_gb":250,)"
                       R"("security.disk_encryption":"off","security.firewall":"on","security.secure_boot":"unknown","security.secure_boot.reason":"unsupported",)"
                       R"("security.sip":"unknown","security.sip.reason":"custom","os.updates_pending":"unknown","os.updates_pending.reason":"unsupported","os.reboot_pending":"unknown","os.reboot_pending.reason":"unsupported","os.last_boot":262800)"));   // Gatekeeper is not sent
        REQUIRE(report(linuxId, "linux-x64", "Example Linux", R"("security.disk_encryption":"on","security.firewall":"unknown","security.firewall.reason":"permission","security.secure_boot":"on","os.updates_pending":3,"os.reboot_pending":"yes","os.last_boot":30)"));
        REQUIRE(report(silent, "windows-x64", "Example PC", R"("disk.free_gb":40)"));
        const QByteArray rules = R"({"rules":[{"id":"firewall-on","title":"Firewall is on","fact":"security.firewall","op":"eq","value":"on"},{"id":"disk-encrypted","title":"Disk is encrypted","fact":"security.disk_encryption","op":"eq","value":"on"}]})";
        QNetworkRequest put(base.resolved(QUrl("/admin/rules")));
        put.setRawHeader("Authorization", "Bearer admin");
        put.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        QNetworkReply *reply = nam.put(put, rules);
        UPDRAFT_TRY(reply->isFinished(), 10000);
        UPDRAFT_COMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        reply->deleteLater();

        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.resize(1240, 860);
        w.show();
        REQUIRE(client.setServer(base, "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY_COMPARE(w.machines()->model()->rowCount(), 3, 10000);
        w.showPage(ConsoleWindow::MachinesIdx);
        SecurityPanel *panel = w.machines()->security();
        const auto select = [&](const QString &id) { w.machines()->table()->selectionModel()->clearSelection(); w.machines()->selectMachine(id); };
        const auto text = [&](const char *fact) { return panel->valueLabel(QLatin1String(fact))->text(); };

        select(mac);
        UPDRAFT_TRY(panel->hasData(), 10000);
        UPDRAFT_COMPARE(text("security.disk_encryption"), QString("Off"));
        UPDRAFT_COMPARE(text("security.firewall"), QString("On"));
        UPDRAFT_COMPARE(text("security.secure_boot"), QString("Unknown (no way to ask here)"));
        UPDRAFT_COMPARE(text("security.gatekeeper"), QString("Not reported"));
        UPDRAFT_COMPARE(text("security.sip"), QString("Unknown (custom setup)"));
        UPDRAFT_COMPARE(text("os.updates_pending"), QString("Unknown (no way to ask here)"));
        UPDRAFT_COMPARE(panel->valueLabel("security.disk_encryption")->accessibleName(), QString("Disk encryption: Off"));
        UPDRAFT_COMPARE(text("os.last_boot"), QString("3 days before report"));
        REQUIRE(panel->accessibleDescription().contains("Firewall: On. Secure Boot: Unknown"));
        for (const QLabel *l : panel->findChildren<QLabel *>()) if (l->isVisibleTo(&w)) REQUIRE(!(l->text().isEmpty() && l->accessibleName().isEmpty()));
        updraft::test::snap(&w, "fleet-18-machine-security-light");
        const QPalette lightPalette = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-18-machine-security-dark");
        qApp->setPalette(lightPalette);

        select(linuxId);
        UPDRAFT_TRY_COMPARE(text("security.firewall"), QString("Unknown (no permission)"), 10000);
        UPDRAFT_COMPARE(text("os.updates_pending"), QString("3 waiting"));
        UPDRAFT_COMPARE(text("os.reboot_pending"), QString("Needed"));
        UPDRAFT_COMPARE(text("os.last_boot"), QString("Just before report"));
        REQUIRE(!panel->valueLabel("security.sip")->isVisibleTo(&w));   // a Mac's setting, not a missing one
        updraft::test::snap(&w, "fleet-18-machine-security-linux");

        select(silent);
        UPDRAFT_TRY(!panel->hasData(), 10000);
        REQUIRE(panel->note()->isVisibleTo(&w));
        REQUIRE(panel->note()->text().startsWith("Not reported"));
        REQUIRE(panel->note()->text().contains("report.posture"));

        UPDRAFT_COMPARE(SecurityFacts::describe("os.updates_pending", {{"os.updates_pending", 0}}), QString("None waiting"));
        UPDRAFT_COMPARE(SecurityFacts::describe("os.reboot_pending", {{"os.reboot_pending", "no"}}), QString("Not needed"));
        // whatever a server hands on, the words stay the panel's own
        UPDRAFT_COMPARE(SecurityFacts::describe("security.firewall", {{"security.firewall", "<b>on</b>"}}), QString("Unknown"));
        UPDRAFT_COMPARE(SecurityFacts::describe("os.last_boot", {{"os.last_boot", -4}}), QString("Unknown"));
        UPDRAFT_COMPARE(SecurityFacts::describe("security.firewall", {{"security.firewall", "unknown"}, {"security.firewall.reason", "<i>x</i>"}}), QString("Unknown"));
    }

    // The Scripts page: every job the signed commands ran with its state, the script text coloured, its output, and whose text it is.
    void scriptHistoryShowsTheScriptTheOutputAndWhoseTextItIs()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        const QString machineId = "0123456789abcdef", otherId = "fedcba9876543210";
        const auto report = [&](const QString &entry) { return post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[%1]})").arg(entry).toUtf8()); };
        const double cpu[] = {12, 18, 35, 22, 48, 61, 40, 33, 27, 44, 52, 38};
        const double mem[] = {8.1, 8.3, 8.2, 9.0, 9.4, 9.1, 10.2, 10.6, 10.1, 10.9, 11.2, 11.0};
        for (int i = 0; i < 12; ++i)
            REQUIRE(report(QStringLiteral(R"({"type":"telemetry","machine":"%1","platform":"macos-arm64","agent":"1.2.0","label":"Build Mac","host_groups":["lab"],"facts":{"disk.free_gb":67.6,"cpu.percent":%2,"memory.used_gb":%3,"memory.total_gb":16,"disk.used_gb":182.4,"disk.total_gb":250}})")
                               .arg(machineId).arg(cpu[i]).arg(mem[i])));
        REQUIRE(report(QStringLiteral(R"({"type":"telemetry","machine":"%1","platform":"windows-x64","agent":"1.2.0","label":"Front desk","host_groups":["office"],"facts":{"disk.free_gb":40}})").arg(otherId)));

        const ::updraft::test::Me keys;
        ::updraft::test::Vouching::by(keys.fleet, keys.who, server, machineId.toStdString(), "Build Mac");
        QTemporaryFile keyFile;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.resize(1240, 860);
        w.show();
        REQUIRE(client.setServer(base, "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY_COMPARE(w.machines()->model()->rowCount(), 2, 10000);

        // load charts in the machine inspector
        w.showPage(ConsoleWindow::MachinesIdx);
        w.machines()->selectMachine(machineId);
        TelemetryPanel *panel = w.machines()->telemetry();
        UPDRAFT_TRY(panel->hasData(), 10000);
        UPDRAFT_TRY_COMPARE(panel->cpu()->samples().size(), 12, 10000);
        UPDRAFT_TRY_COMPARE(panel->memory()->samples().size(), 12, 10000);
        REQUIRE(panel->cpuLabel()->text().contains("38.0%"));
        REQUIRE(panel->diskLabel()->text().contains("182.4 GB used"));
        REQUIRE(panel->cpu()->accessibleDescription().contains("highest 61%"));
        REQUIRE(panel->disk()->accessibleDescription().contains("182.4 GB used of 250.0 GB (73%)"));
        updraft::test::snap(&w, "fleet-14-machine-charts-light");
        const QPalette lightPalette = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-14-machine-charts-dark");
        qApp->setPalette(lightPalette);
        w.machines()->table()->selectionModel()->clearSelection();   // a machine without load facts: no charts, a note
        w.machines()->selectMachine(otherId);
        UPDRAFT_TRY(!panel->hasData(), 10000);
        REQUIRE(panel->note()->isVisibleTo(&w));

        // three scripts: one this console signs, two it does not (they reach the server some other way)
        const auto script = [](const QString &interpreter, const QString &body) {
            fleet::Script s;
            s.interpreter = interpreter.toStdString();
            s.body = body.toStdString();
            s.checks = {{"ok", fleet::ScriptCheck::Kind::ExitCode, "0", {}}};
            return s;
        };
        PushTarget lab;
        lab.machines = {machineId.toStdString()};
        const QString bash = "#!/bin/bash\n# free some space\nset -e\nCACHE=\"$HOME/Library/Caches\"\nif [ -d \"$CACHE\" ]; then\n  echo \"cleaning $CACHE\"\n  rm -rf \"$CACHE\"/*.tmp\nfi\nexit 0\n";
        const QString powershell = "<# restart the spooler #>\nparam([int]$Retries = 3)\n$svc = Get-Service -Name 'Spooler'\nif ($svc.Status -ne 'Running') { Restart-Service $svc -Force }\nWrite-Output \"retries: $Retries\"\nexit 1\n";
        const QString cmd = "@echo off\nREM clear the temp folder\nif exist \"%TEMP%\\updraft\" rmdir /s /q \"%TEMP%\\updraft\"\necho done\n";
        const auto built1 = PushPlanner::buildScript(script("bash", bash), lab, QDateTime::currentDateTimeUtc(), 0);
        REQUIRE(built1.command);
        UPDRAFT_TRY(w.privateScripts()->offer(lab, false).ready == 1, 10000);   // the vouch is here
        w.sendCommand(*built1.command, keys::KeyRef::file((keyFile.fileName()).toStdString()));   // signed by the console: it remembers the text
        UPDRAFT_TRY(w.banner()->text().startsWith("Sent"), 10000);
        QString sentOther;
        const auto sendQuietly = [&](const fleet::Script &s, qint64 serial) {
            const auto built = PushPlanner::buildScript(s, lab, QDateTime::currentDateTimeUtc(), serial);
            REQUIRE(built.command);
            bool done = false;
            fleet::Command c = *built.command;
            c.account = keys.who.id();
            PushController::send(&client, ::updraft::test::SealedScripts::unread(c, keys.secretKey.toStdString()), keys::KeyRef::file(keyFile.fileName().toStdString()), [&](bool ok, const QString &) { REQUIRE(ok); done = true; });
            UPDRAFT_TRY(done, 10000);
            return QString::fromStdString(built.command->id);
        };
        const QString id1 = QString::fromStdString(built1.command->id), id2 = sendQuietly(script("powershell", powershell), built1.command->serial),
                      id3 = sendQuietly(script("cmd", cmd), built1.command->serial + 1);
        REQUIRE(w.signedScripts().find(id1).has_value());
        REQUIRE(!w.signedScripts().find(id2).has_value());
        const auto head = [&](const QString &id) { return QStringLiteral(R"("machine":"%1","command":"%2")").arg(machineId, id); };
        const auto final = [&](const QString &id, const QString &outcome, const QString &code, int exitCode) {
            return report(QStringLiteral(R"({"type":"command_result",%1,"outcome":"%2","code":"%3","final":true,"exit_code":%4,"timed_out":false,"bytes":40,"truncated":false,"checks":[{"name":"ok","pass":%5}]})")
                              .arg(head(id), outcome, code).arg(exitCode).arg(exitCode == 0 ? "true" : "false"));
        };
        REQUIRE(report(QStringLiteral(R"({"type":"command_result",%1,"outcome":"applied","code":"started"})").arg(head(id1))));
        ::updraft::test::SealedScripts::Ran ran1{id1.toStdString(), machineId.toStdString(), ::updraft::test::TestMachines::secretOf(server, machineId.toStdString()), {keys.who.pair.publicKey}};
        REQUIRE(report(QString::fromStdString(ran1.says("out", "cleaning /Users/build/Library/Caches\n").dump())));
        REQUIRE(report(QString::fromStdString(ran1.ends("applied").dump())));
        REQUIRE(final(id1, "applied", "", 0));
        QThread::msleep(1100);   // later timestamps list first
        ::updraft::test::SealedScripts::Ran ran2{id2.toStdString(), machineId.toStdString(), ::updraft::test::TestMachines::secretOf(server, machineId.toStdString()), {keys.who.pair.publicKey}};
        REQUIRE(report(QString::fromStdString(ran2.says("err", "Restart-Service : Cannot find any service\n").dump())));
        REQUIRE(report(QString::fromStdString(ran2.ends("failed").dump())));
        REQUIRE(final(id2, "failed", "exit", 1));
        QThread::msleep(1100);
        REQUIRE(report(QStringLiteral(R"({"type":"command_result",%1,"outcome":"applied","code":"started"})").arg(head(id3))));
        client.refresh();

        w.showPage(ConsoleWindow::ScriptsIdx);
        ScriptsPage *page = w.scripts();
        JobsView *view = page->view();
        UPDRAFT_TRY_COMPARE(view->table()->rowCount(), 3, 10000);
        REQUIRE(!page->empty()->isVisible());
        UPDRAFT_COMPARE(view->table()->item(0, 2)->text(), QString("Script"));   // newest first; the server can't tell its language
        UPDRAFT_COMPARE(view->table()->item(0, 3)->text(), QString("Running"));
        UPDRAFT_COMPARE(view->table()->item(1, 2)->text(), QString("Script"));
        UPDRAFT_COMPARE(view->table()->item(1, 3)->text(), QString("Failed (exit)"));
        UPDRAFT_COMPARE(view->table()->item(1, 4)->text(), QString("1"));
        UPDRAFT_COMPARE(view->table()->item(1, 5)->text(), QString("0 of 1 passed: ok failed"));
        UPDRAFT_COMPARE(view->table()->item(2, 3)->text(), QString("Passed"));
        UPDRAFT_COMPARE(view->table()->item(2, 1)->text(), QString("Build Mac"));
        UPDRAFT_COMPARE(page->machineFilter()->count(), 3);   // all machines + two

        // the newest is selected for you: its text is the server's copy, and the page says so
        UPDRAFT_TRY(view->script()->toPlainText().contains("rmdir"), 10000);
        UPDRAFT_COMPARE(view->source(), ScriptOrigin::Source::Server);
        REQUIRE(view->sourceLabel()->text().contains("cannot verify"));
        REQUIRE(view->meta()->text().contains("cmd"));
        UPDRAFT_COMPARE(view->script()->highlighter()->interpreter(), QString("cmd"));
        REQUIRE(view->script()->isReadOnly());

        view->table()->selectRow(1);
        UPDRAFT_TRY(view->script()->toPlainText().contains("Restart-Service"), 10000);
        UPDRAFT_COMPARE(view->source(), ScriptOrigin::Source::Server);
        UPDRAFT_COMPARE(view->script()->highlighter()->interpreter(), QString("powershell"));
        UPDRAFT_TRY(view->output()->toPlainText().contains("Cannot find any service"), 10000);
        updraft::test::snap(&w, "fleet-15-script-history-powershell-light");

        view->table()->selectRow(2);
        UPDRAFT_TRY(view->script()->toPlainText().contains("CACHE"), 10000);
        UPDRAFT_COMPARE(view->source(), ScriptOrigin::Source::Console);   // this console signed it
        REQUIRE(view->sourceLabel()->text().contains("Signed by this console"));
        UPDRAFT_TRY(view->output()->toPlainText().contains("cleaning"), 10000);
        REQUIRE(view->title()->text().contains("bash"));
        updraft::test::snap(&w, "fleet-15-script-history-bash-light");
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-15-script-history-bash-dark");
        view->table()->selectRow(1);
        UPDRAFT_TRY(view->script()->toPlainText().contains("Restart-Service"), 10000);
        updraft::test::snap(&w, "fleet-15-script-history-powershell-dark");
        qApp->setPalette(lightPalette);

        // the server's copy is never believed over what this console signed
        const QJsonObject tampered{{"script", QJsonObject{{"interpreter", "bash"}, {"body", "rm -rf /\n"}}}};
        UPDRAFT_COMPARE(ScriptOrigin::of(tampered, SignedScripts::Entry{"bash", bash}), ScriptOrigin::Source::Mismatch);
        UPDRAFT_COMPARE(ScriptOrigin::of(tampered, std::nullopt), ScriptOrigin::Source::Server);
        UPDRAFT_COMPARE(ScriptOrigin::of({}, std::nullopt), ScriptOrigin::Source::None);
        view->showScript(tampered, SignedScripts::Entry{"bash", bash});
        REQUIRE(view->sourceLabel()->text().contains("differs"));
        REQUIRE(view->script()->toPlainText().contains("CACHE"));   // the text it signed, not the server's
        REQUIRE(!view->script()->toPlainText().contains("rm -rf /\n"));

        // one machine's history, from the inspector's button
        w.showPage(ConsoleWindow::MachinesIdx);
        w.machines()->table()->selectionModel()->clearSelection();
        w.machines()->selectMachine(otherId);
        UPDRAFT_TRY(w.machines()->scriptsButton()->isEnabled(), 10000);

        // one terminal window for a machine, however often it is asked for
        REQUIRE(w.machines()->terminalButton()->isEnabled());
        const auto terminals = [] {
            const QWidgetList all = QApplication::topLevelWidgets();
            return std::count_if(all.begin(), all.end(), [](QWidget *t) { return t->isVisible() && qobject_cast<fleet_ui::TerminalWindow *>(t); });
        };
        w.machines()->terminalButton()->click();
        w.machines()->terminalButton()->click();
        UPDRAFT_COMPARE(int(terminals()), 1);

        w.machines()->scriptsButton()->click();
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::ScriptsIdx);
        UPDRAFT_COMPARE(page->machine(), otherId);
        UPDRAFT_TRY_COMPARE(view->table()->rowCount(), 0, 10000);   // that machine ran none
        REQUIRE(page->empty()->isVisible());
        page->showMachine({});
        UPDRAFT_TRY_COMPARE(view->table()->rowCount(), 3, 10000);
    }
    // The Activity page's second view: what the server says admins did, marked as the server's word.
    void serverRecordShowsWhatTheServerSaysAdminsDid()
    {
        const test::Me known;
        const test::Operator stranger = test::Operator::everything();
        const QTemporaryDir folder;
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        known.serve(folder.path().toStdString(), &o);
        o.retention.auditDays = 365;
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        const auto send = [&](const fleet::Command &c, const test::Operator &by) { return post(nam, base.resolved(QUrl("/admin/commands")), QByteArray::fromStdString(test::SealedScripts::sign(c, by))); };
        const auto now = base::Time::now();
        REQUIRE(send(test::Store::command("cmd-4be1", 1, fleet::CommandAction::Install, now), known.who));
        REQUIRE(send(test::Store::command("cmd-77a0", 2, fleet::CommandAction::RunScript, now), known.who));
        REQUIRE(!send(test::Store::command("cmd-77a0", 2, fleet::CommandAction::RunScript, now), stranger));   // refused: no account
        REQUIRE(post(nam, base.resolved(QUrl("/admin/rules")), R"({"rules":[{"id":"disk-space","title":"Free space","fact":"disk.free_gb","op":"gt","value":10}]})", "PUT"));
        REQUIRE(post(nam, base.resolved(QUrl("/admin/commands/cmd-77a0/script")), {}, "GET"));

        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.resize(1240, 760);
        w.show();
        ServerRecordView *record = w.activity()->record();
        w.showPage(ConsoleWindow::ActivityIdx);
        UPDRAFT_COMPARE(w.activity()->tabs()->currentIndex(), 0);   // this session first, as before
        REQUIRE(client.setServer(base, "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY(client.connected(), 10000);
        test::Wait::wait(100);
        UPDRAFT_COMPARE(record->table()->rowCount(), 0);            // nothing is asked for until the view is on screen
        w.activity()->tabs()->setCurrentIndex(1);
        UPDRAFT_TRY_COMPARE(record->table()->rowCount(), 5, 10000);
        REQUIRE(record->problem().isEmpty());
        REQUIRE(record->sourceLabel()->text().contains("cannot verify"));
        REQUIRE(record->sourceLabel()->isVisible());
        const auto cell = [&](int row, int col) { return record->table()->item(row, col)->text(); };
        UPDRAFT_COMPARE(cell(0, 1), QString("Script text read"));   // newest first
        UPDRAFT_COMPARE(cell(1, 3), QString("added disk-space; 1 rule now, by shared admin token"));
        UPDRAFT_COMPARE(cell(2, 2), QString("Refused"));            // in words, not by colour alone
        REQUIRE_MESSAGE(cell(2, 3).contains("does not trust"), qPrintable(cell(2, 3)));                  // whose key it was, nobody here can say
        REQUIRE(cell(3, 3).startsWith("run-script to 1 machine, serial 2 for " + QString::fromStdString(known.who.id())));
        REQUIRE_MESSAGE(cell(4, 3).startsWith("install acme 1.2.3 to 1 machine, serial 1 for " + QString::fromStdString(known.who.id()) + ", key " + QString::fromStdString(known.who.fingerprint().substr(0, 16))), qPrintable(cell(4, 3)));
        REQUIRE(!cell(4, 3).contains("not checked"));
        REQUIRE(record->note()->text().contains("removed after 365 days"));
        const QPalette light = qApp->palette();
        updraft::test::snap(&w, "fleet-16-server-record-light");
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-16-server-record-dark");
        qApp->setPalette(light);

        record->showProblem("This server keeps no record", "It is an older updraft-fleet-server.");
        REQUIRE(!record->table()->isVisible());
        fleet::AuditPage hostile;   // text from the server is never markup
        fleet::AuditEntry e;
        e.id = 99;
        e.ts = "2026-12-21T12:00:00Z";
        e.event = "command-refused";
        e.outcome = "refused";
        e.detail = base::Json().set("reason", "<b>bold</b>");
        hostile.entries = {e};
        record->add(hostile);
        UPDRAFT_COMPARE(cell(0, 3), QString("<b>bold</b>"));
        REQUIRE(record->table()->item(0, 3)->toolTip().contains("&lt;b&gt;"));
        for (int i = 0; i < ServerRecordView::kMaxRows + 10; ++i) record->add(hostile);
        UPDRAFT_COMPARE(record->table()->rowCount(), ServerRecordView::kMaxRows);
    }

    // Output, an install log and a command the server has aged out: each says so.
    void removedDataReadsAsRemoved()
    {
        QTemporaryDir dir;
        const std::string path = dir.filePath("fleet.sqlite").toStdString();
        const QString machineId = QString::fromStdString(test::Store::kMachine);
        {
            test::Store s("sqlite://" + path);
            s.now = base::Time::now();
            base::Json telemetry;
            telemetry.set("type", "telemetry").set("machine", test::Store::kMachine).set("label", "Build Mac").set("facts", base::Json().set("disk.free_gb", 5));
            s.report(telemetry, 0);
            s.script("cmd-old", 1, 35);
            s.output("cmd-old", 1, "hello", 35);
            s.result("cmd-old", "applied", "", true, 35);
            s.install("log-old", "succeeded", 35);
            s.output("log-old", 1, "unpacking", 35);
        }
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        o.dataFile = path;
        o.retention.outputDays = 30;
        o.retention.reportsDays = 60;
        o.retention.commandsDays = 60;
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.resize(1240, 760);
        w.show();
        const std::string record = "http://127.0.0.1:" + std::to_string(server.port()) + "/admin/audit";
        UPDRAFT_TRY(base::Text::contains(test::Fetch::run("GET", record, "admin").body, "\"sweep\""), 10000);   // the one at start is done
        REQUIRE(client.setServer(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.port())), "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY_COMPARE(w.machines()->model()->rowCount(), 1, 10000);

        w.showPage(ConsoleWindow::ScriptsIdx);
        JobsView *jobs = w.scripts()->view();
        UPDRAFT_TRY_COMPARE(jobs->table()->rowCount(), 1, 10000);
        UPDRAFT_COMPARE(jobs->table()->item(0, 6)->text(), QString("Removed"));
        UPDRAFT_TRY(jobs->note()->text().contains("The output was removed after 30 days."), 10000);
        REQUIRE(w.scripts()->summary()->text().contains("Finished jobs are removed after 60 days."));
        const QPalette light = qApp->palette();
        updraft::test::snap(&w, "fleet-17-removed-output-light");
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-17-removed-output-dark");
        qApp->setPalette(light);
        jobs->setJobs({});
        REQUIRE(w.scripts()->summary()->text().contains("Finished jobs are removed"));   // an empty list says it too
        const QJsonObject gone{{"removed", QJsonObject{{"at", "2026-12-21T12:00:00Z"}, {"reason", "age"}, {"days", 60}}}, {"script", QJsonValue()}};
        jobs->showScript(gone, std::nullopt);
        UPDRAFT_COMPARE(jobs->script()->placeholderText(), QString("The command was removed after 60 days."));

        w.showPage(ConsoleWindow::RolloutsIdx);
        ScriptOutputView *output = w.rollouts()->scriptView();
        w.rollouts()->table()->selectRow(0);
        UPDRAFT_TRY(output->note()->text().contains("The output was removed after 30 days."), 10000);
        UPDRAFT_COMPARE(output->results()->item(0, 4)->text(), QString("Removed"));
        UPDRAFT_COMPARE(w.rollouts()->kept()->text(), QString("Finished commands are removed after 60 days."));
        updraft::test::snap(&w, "fleet-18-rollouts-removed-light");
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-18-rollouts-removed-dark");
        qApp->setPalette(light);

        w.showPage(ConsoleWindow::MachinesIdx);
        w.machines()->selectMachine(machineId);
        InstallLogView *installs = w.machines()->installLogs();
        UPDRAFT_TRY_COMPARE(installs->installs()->rowCount(), 1, 10000);
        UPDRAFT_COMPARE(installs->installs()->item(0, 5)->text(), QString("Removed"));
        UPDRAFT_TRY(installs->note()->text().contains("The log was removed after 30 days."), 10000);
        const QJsonObject cap{{"removed", QJsonObject{{"at", "2026-12-21T12:00:00Z"}, {"reason", "cap"}, {"cap_bytes", 2147483648.0}}}};
        UPDRAFT_COMPARE(RemovedText::note(cap, "The output"), QString("The output was removed to keep stored output under 2.00 GiB."));
        UPDRAFT_COMPARE(RemovedText::note({}, "The output"), QString());
    }

    // Which controls a job offers follows what its machine last said; the agent has the last word.
    void jobAndVmControlsFollowWhatTheMachineSaid()
    {
        using O = QJsonObject;
        const auto ok = [](const JobControls::Allowed &a, bool stop, bool pause, bool resume) { return a.stop == stop && a.pause == pause && a.resume == resume; };
        REQUIRE(ok(JobControls::of(O{{"action", "run-script"}, {"code", "started"}}), true, true, false));
        REQUIRE(ok(JobControls::of(O{{"action", "run-script"}, {"code", "paused"}}), true, false, true));
        REQUIRE(ok(JobControls::of(O{{"action", "fetch"}, {"code", "queued"}}), true, true, false));
        REQUIRE(ok(JobControls::of(O{{"action", "install"}, {"code", ""}, {"install", "paused"}}), true, false, true));
        REQUIRE(ok(JobControls::of(O{{"action", "install"}, {"install", "rolledback"}}), false, false, false));
        REQUIRE(ok(JobControls::of(O{{"action", "run-script"}, {"final", true}}), false, false, false));
        REQUIRE(ok(JobControls::of(O{{"action", "run-script"}, {"outcome", "refused"}, {"code", "busy"}}), false, false, false));
        REQUIRE(ok(JobControls::of(O{{"action", "packages"}, {"code", "queued"}}), true, true, false));
        REQUIRE(ok(JobControls::of(O{{"action", "packages"}, {"code", "started"}}), false, false, false));
        REQUIRE(JobControls::of(O{{"action", "packages"}, {"code", "started"}}).note.contains("never cut off"));
        REQUIRE(ok(JobControls::of(O{{"action", "vm"}, {"code", "started"}}), false, false, false));
        REQUIRE(ok(JobControls::of(O{{"action", "netboot"}}), false, false, false));
        REQUIRE(ok(JobControls::of({}), false, false, false));
        // a refusal carries only a code: the console says it in words
        const O unsupported{{"action", "vm"}, {"outcome", "refused"}, {"code", "snapshots-unsupported"}, {"final", true}};
        UPDRAFT_COMPARE(ResultText::outcome(unsupported), QString("Refused (snapshots-unsupported)"));
        REQUIRE(ResultText::reason(unsupported).startsWith("Snapshots work on VMware Fusion and libvirt only"));
        REQUIRE(JobControls::of(unsupported).note.contains("work on VMware Fusion and libvirt only"));
        REQUIRE(ResultText::reason(O{{"outcome", "refused"}, {"code", "busy"}}).isEmpty());
        ScriptOutputView view;
        view.setResults(QJsonArray{O{{"machine", "0123456789abcdef"}, {"outcome", "refused"}, {"code", "snapshots-unsupported"}, {"final", true}}});
        view.results()->selectRow(0);
        view.setState(false, true, false);
        REQUIRE(view.note()->text().contains("work on VMware Fusion and libvirt only"));
        const auto vm = [](const VmFacts::Allowed &a) { return QString("%1%2%3%4").arg(a.start).arg(a.stop).arg(a.suspend).arg(a.resume); };
        UPDRAFT_COMPARE(vm(VmFacts::allowed("started")), QString("0110"));
        UPDRAFT_COMPARE(vm(VmFacts::allowed("stopped")), QString("1000"));
        UPDRAFT_COMPARE(vm(VmFacts::allowed("suspended")), QString("1001"));
        UPDRAFT_COMPARE(vm(VmFacts::allowed("")), QString("1111"));   // not known: the hypervisor answers
        UPDRAFT_COMPARE(VmFacts::vmsOf(O{{"vm.lab01", "suspended"}, {"vms.count", 1}, {"cpu.percent", 3}}).size(), qsizetype(1));
        UPDRAFT_COMPARE(ResultText::outcome(O{{"outcome", "applied"}, {"code", "paused"}}), QString("Paused"));
        UPDRAFT_COMPARE(ResultText::install("paused"), QString("Paused"));
        const auto built = ConsoleCore::jobCommand(fleet::JobControl::Op::Pause, "cmd-1", {"0123456789abcdef"}, 5);
        REQUIRE(built.command);
        UPDRAFT_COMPARE(built.command->machines, (std::vector<std::string>{"0123456789abcdef"}));
        REQUIRE(built.command->serial > 5);
        REQUIRE(!ConsoleCore::vmCommand(fleet::VmEntry::Op::Create, {"lab01"}, "0123456789abcdef", 0).command);
    }

    // The snapshot facts as the panel reads them: what is not known is said, and odd values are never shown as facts.
    void snapshotFactsAreReadStrictly()
    {
        using O = QJsonObject;
        const O facts{{"vm.lab01", "started"}, {"vmsnaps.lab01", "3"}, {"vmsnap.lab01.old", "2026-12-01T10:00:00Z 100 without"}, {"vmsnap.lab01.new", "2026-12-21T10:00:00Z 2048 with"},
                      {"vmsnap.lab01.odd", "yesterday lots maybe"}, {"vmsnap.lab01.Bad Name", "? ? ?"}, {"vmsnap.lab011.x", "? ? ?"}};
        UPDRAFT_COMPARE(VmFacts::vmsOf(facts).size(), qsizetype(1));   // snapshots are no VMs
        const auto list = VmFacts::snapshotsOf(facts, "lab01");
        REQUIRE(list.size() == 3);
        UPDRAFT_COMPARE(list[0].name + list[1].name + list[2].name, QString("newoldodd"));
        UPDRAFT_COMPARE(list[0].bytes, qint64(2048));
        UPDRAFT_COMPARE(list[0].memory, QString("with"));
        REQUIRE((list[2].time.isEmpty() && list[2].bytes == -1 && list[2].memory.isEmpty()));
        REQUIRE(VmFacts::snapshotsOf(facts, "").isEmpty());
        REQUIRE(VmFacts::snapshotNote("unknown", 0).contains("not known"));
        REQUIRE(VmFacts::snapshotNote("", 0).contains("not known"));
        REQUIRE(VmFacts::snapshotNote("unsupported", 0).contains("VMware Fusion and libvirt only"));
        REQUIRE(VmFacts::snapshotNote("off", 0).contains("owner"));
        REQUIRE(VmFacts::snapshotNote("3", 2).contains("1 more are not listed"));
    }

    // Snapshot, Revert and Delete snapshot in the inspector: the exact name is signed, and what loses data asks twice.
    void snapshotsAreTakenAndRevertedFromTheConsole()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        const QString id = "0123456789abcdef";
        REQUIRE(post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[{"type":"telemetry","machine":"%1","platform":"macos-arm64","agent":"1.2.0","label":"Lab host",)"
            R"("facts":{"vms.count":2,"vm.lab01":"started","vm.lab02":"started","vmsnaps.lab01":"3","vmsnaps.lab02":"unsupported",)"
            R"("vmsnap.lab01.before-2-1-0":"2026-12-21T10:00:00Z 2254857830 with","vmsnap.lab01.fresh-install":"2026-12-01T09:30:00Z ? without"}}]})").arg(id).toUtf8()));
        const ::updraft::test::Me keys;
        QTemporaryFile keyFile;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.resize(1240, 900);
        w.show();
        QStringList asked;
        w.setKeyPrompt([&](const QString &summary, const QString &) { asked << summary; return keyFile.fileName(); });
        REQUIRE(client.setServer(base, "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY_COMPARE(w.machines()->model()->rowCount(), 1, 10000);
        w.showPage(ConsoleWindow::MachinesIdx);
        w.machines()->selectMachine(id);
        VmPanel *vms = w.machines()->vms();
        UPDRAFT_TRY(vms->isVisibleTo(&w), 10000);
        REQUIRE(!vms->snapshotName()->isVisibleTo(vms));   // no VM chosen
        vms->table()->selectRow(1);
        REQUIRE(vms->snapshotNoteLabel()->text().contains("VMware Fusion and libvirt only"));
        vms->snapshotName()->setText("x1");
        REQUIRE(!vms->snapshotButton()->isEnabled());
        vms->table()->selectRow(0);
        UPDRAFT_COMPARE(vms->snapshotTable()->rowCount(), 2);
        UPDRAFT_COMPARE(vms->snapshotTable()->item(0, 0)->text().section('\n', 0, 0), QString("before-2-1-0"));
        REQUIRE(vms->snapshotTable()->item(0, 0)->text().endsWith("2.1 GB · with memory"));
        REQUIRE(vms->snapshotTable()->item(1, 0)->text().endsWith("size not known · disk only"));
        REQUIRE(!vms->revertButton()->isEnabled());
        vms->snapshotName()->setText("Before 3");
        REQUIRE(!vms->snapshotButton()->isEnabled());
        vms->snapshotName()->setText("fresh-install");   // taken
        REQUIRE(!vms->snapshotButton()->isEnabled());
        vms->snapshotName()->setText("before-3");
        REQUIRE(vms->snapshotButton()->isEnabled());
        vms->snapshotTable()->selectRow(0);
        REQUIRE(vms->revertButton()->isEnabled());
        updraft::test::snap(&w, "fleet-18-vm-snapshots-light");
        const QPalette lightPalette = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-18-vm-snapshots-dark");
        qApp->setPalette(lightPalette);

        vms->snapshotButton()->click();
        UPDRAFT_TRY(w.banner()->text().startsWith("Sent"), 10000);
        REQUIRE(asked.last().startsWith("Take the snapshot “before-3” of the VM “lab01” on Lab host"));
        REQUIRE(!asked.last().contains("lost"));
        const auto subjects = [&] {
            QStringList l;
            for (const QJsonValue &v : client.commands()) l << v.toObject().value(u"subject").toString();
            return l;
        };
        UPDRAFT_TRY(subjects().contains("snapshot lab01 as before-3"), 10000);

        // the real dialog: what is lost is written out, and nothing is signed before the box is ticked
        w.setKeyPrompt({});
        bool seen = false;
        const auto answer = [&](bool agree, const QString &shot) {
            QTimer::singleShot(0, &w, [&, agree, shot] {
                auto *dlg = qobject_cast<SignDialog *>(QApplication::activeModalWidget());
                if (!dlg) return;
                seen = dlg->confirmBox() && !dlg->confirmBox()->text().isEmpty() && !dlg->signButton()->isEnabled();
                dlg->keyEdit()->setText(keyFile.fileName());
                seen = seen && !dlg->signButton()->isEnabled();   // the key alone is not a yes
                if (agree) dlg->confirmBox()->setChecked(true);
                seen = seen && dlg->signButton()->isEnabled() == agree;
                dlg->keyEdit()->setText("publisher.key");   // no temporary path in the picture
                updraft::test::snap(dlg, qPrintable(shot + "-light"));
                qApp->setPalette(darkPalette());
                updraft::test::snap(dlg, qPrintable(shot + "-dark"));
                qApp->setPalette(lightPalette);
                dlg->keyEdit()->setText(keyFile.fileName());
                agree ? dlg->accept() : dlg->reject();
            });
        };
        UPDRAFT_COMPARE(vms->selectedVm() + "/" + vms->selectedSnapshot(), QString("lab01/before-2-1-0"));   // the refresh kept them
        answer(false, "fleet-19-vm-revert");
        vms->revertButton()->click();
        REQUIRE(seen);
        client.refresh();
        updraft::test::Wait::wait(300);
        REQUIRE(subjects().filter("revert").isEmpty());
        UPDRAFT_COMPARE(vms->selectedSnapshot(), QString("before-2-1-0"));
        seen = false;
        answer(true, "fleet-19-vm-revert-agreed");
        vms->revertButton()->click();
        REQUIRE(seen);
        UPDRAFT_TRY(subjects().contains("revert lab01 to before-2-1-0"), 10000);
    }

    // Stop, Pause and Resume on a job, and the VM buttons in the machine inspector, sign a command for that one machine.
    void controlsSignAndSendForOneMachine()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        const QString machineId = "0123456789abcdef";
        const auto report = [&](const QString &entry) { return post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[%1]})").arg(entry).toUtf8()); };
        REQUIRE(report(QStringLiteral(R"({"type":"telemetry","machine":"%1","platform":"macos-arm64","agent":"1.2.0","label":"Lab host","host_groups":["lab"],)"
                                      R"("facts":{"disk.free_gb":120,"vms.count":3,"vm.lab01":"suspended","vm.lab02":"started","vm.win11":"unknown"}})").arg(machineId)));
        const ::updraft::test::Me keys;
        ::updraft::test::Vouching::by(keys.fleet, keys.who, server, machineId.toStdString(), "Lab host");
        QTemporaryFile keyFile;
        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.resize(1240, 860);
        w.show();
        QStringList asked;
        QString answer = keyFile.fileName();
        w.setKeyPrompt([&](const QString &summary, const QString &) { asked << summary; return answer; });
        REQUIRE(client.setServer(base, "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY_COMPARE(w.machines()->model()->rowCount(), 1, 10000);

        fleet::Script s;
        s.interpreter = "bash";
        s.body = "for i in $(seq 1 600); do echo step $i; sleep 1; done\n";
        PushTarget one;
        one.machines = {machineId.toStdString()};
        const auto built = PushPlanner::buildScript(s, one, QDateTime::currentDateTimeUtc(), 0);
        REQUIRE(built.command);
        UPDRAFT_TRY(w.privateScripts()->offer(one, false).ready == 1, 10000);   // the vouch is here
        w.sendCommand(*built.command, keys::KeyRef::file((keyFile.fileName()).toStdString()));
        UPDRAFT_TRY(w.banner()->text().startsWith("Sent"), 10000);
        const QString id = QString::fromStdString(built.command->id);
        const QString head = QStringLiteral(R"("machine":"%1","command":"%2")").arg(machineId, id);
        REQUIRE(report(QStringLiteral(R"({"type":"command_result",%1,"outcome":"applied","code":"started"})").arg(head)));
        ::updraft::test::SealedScripts::Ran ran{id.toStdString(), machineId.toStdString(), ::updraft::test::TestMachines::secretOf(server, machineId.toStdString()), {keys.who.pair.publicKey}};
        REQUIRE(report(QString::fromStdString(ran.says("out", "step 1\nstep 2\nstep 3\n").dump())));

        w.showPage(ConsoleWindow::ScriptsIdx);
        JobsView *view = w.scripts()->view();
        UPDRAFT_TRY_COMPARE(view->table()->rowCount(), 1, 10000);
        view->table()->selectRow(0);
        UPDRAFT_TRY(view->pauseButton()->isEnabled(), 10000);
        REQUIRE(view->stopButton()->isEnabled());
        REQUIRE(!view->resumeButton()->isEnabled());
        const auto sentJobs = [&](const QString &action) {
            int n = 0;
            for (const QJsonValue &v : client.commands()) n += v.toObject().value(u"action").toString() == action;
            return n;
        };
        answer.clear();   // the key prompt cancelled: nothing is signed or sent
        view->pauseButton()->click();
        UPDRAFT_COMPARE(asked.size(), qsizetype(1));
        REQUIRE(asked.first().startsWith("Pause"));
        REQUIRE(asked.first().contains("Lab host"));
        REQUIRE(asked.first().contains("24 hours"));
        answer = keyFile.fileName();
        w.showNotice({}, ui_style::Tone::Neutral);
        view->pauseButton()->click();
        UPDRAFT_TRY(w.banner()->text().startsWith("Sent"), 10000);
        client.refresh();
        UPDRAFT_TRY_COMPARE(sentJobs("job"), 1, 10000);
        REQUIRE(base::Text::contains(QJsonDocument(client.commands()).toJson().toStdString(), "pause " + id.toStdString()));

        // the machine says it is paused: Resume, not Pause
        REQUIRE(report(QStringLiteral(R"({"type":"command_result",%1,"outcome":"applied","code":"paused"})").arg(head)));
        UPDRAFT_TRY(view->table()->item(0, 3)->text() == "Paused", 10000);
        UPDRAFT_TRY(view->resumeButton()->isEnabled(), 10000);
        REQUIRE(!view->pauseButton()->isEnabled());
        UPDRAFT_TRY(view->output()->toPlainText().contains("step 3"), 10000);
        updraft::test::snap(&w, "fleet-16-job-controls-light");
        const QPalette lightPalette = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-16-job-controls-dark");
        qApp->setPalette(lightPalette);

        // ended: nothing to control
        REQUIRE(report(QStringLiteral(R"({"type":"command_result",%1,"outcome":"failed","code":"cancelled","final":true,"exit_code":-1,"timed_out":false,"bytes":21,"truncated":false,"checks":[]})").arg(head)));
        UPDRAFT_TRY(!view->stopButton()->isEnabled(), 10000);
        REQUIRE(!view->resumeButton()->isEnabled());
        UPDRAFT_COMPARE(view->controlNote()->text(), QString("It has ended."));

        // the machine's VMs, with what the agent last did to each
        w.showPage(ConsoleWindow::MachinesIdx);
        w.machines()->selectMachine(machineId);
        VmPanel *vms = w.machines()->vms();
        UPDRAFT_TRY(vms->isVisibleTo(&w), 10000);
        UPDRAFT_COMPARE(vms->table()->rowCount(), 3);
        REQUIRE(!vms->resumeButton()->isEnabled());   // nothing chosen yet
        vms->table()->selectRow(0);
        UPDRAFT_COMPARE(vms->selectedVm(), QString("lab01"));
        UPDRAFT_COMPARE(vms->table()->item(0, 1)->text(), QString("Suspended"));
        REQUIRE(vms->resumeButton()->isEnabled());
        REQUIRE(!vms->suspendButton()->isEnabled());
        for (const QPushButton *b : {vms->startButton(), vms->stopButton(), vms->suspendButton(), vms->resumeButton(), vms->pictureButton()})
            REQUIRE_MESSAGE(b->width() >= b->sizeHint().width(), b->text().toStdString().c_str());   // no label cut off
        updraft::test::snap(&w, "fleet-17-vm-controls-light");
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-17-vm-controls-dark");
        qApp->setPalette(lightPalette);
        w.showNotice({}, ui_style::Tone::Neutral);
        vms->resumeButton()->click();
        UPDRAFT_TRY(w.banner()->text().startsWith("Sent"), 10000);
        REQUIRE(asked.last().startsWith("Resume the VM “lab01” on Lab host"));
        client.refresh();
        UPDRAFT_TRY_COMPARE(sentJobs("vm"), 1, 10000);
        UPDRAFT_TRY_COMPARE(vms->table()->rowCount(), 3, 10000);
        vms->table()->selectRow(1);
        UPDRAFT_COMPARE(vms->selectedVm(), QString("lab02"));
        REQUIRE(vms->suspendButton()->isEnabled());
        REQUIRE(!vms->startButton()->isEnabled());
        w.showNotice({}, ui_style::Tone::Neutral);
        vms->pictureButton()->click();   // a collect command, sealed to the key that signs it
        UPDRAFT_TRY(w.banner()->text().startsWith("Sent"), 10000);
        REQUIRE(asked.last().startsWith("Picture the screen of the VM “lab02”"));
        UPDRAFT_TRY_COMPARE(sentJobs("collect"), 1, 10000);
    }

    void keyboardJumpsBetweenSectionsAndTheActivityLogRecords()
    {
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.show();
        UPDRAFT_COMPARE(w.activity()->count(), 0);
        const auto press = [&](const QString &seq) {   // offscreen windows are never "active", so fire the action the shortcut is bound to
            for (QAction *a : w.actions()) if (a->shortcut() == QKeySequence(seq)) { a->trigger(); return true; }
            return false;
        };
        REQUIRE(press("Ctrl+2"));
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::MachinesIdx);
        REQUIRE(press("Ctrl+5"));
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::ScriptsIdx);
        REQUIRE(press("Ctrl+6"));
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::ComplianceIdx);
        REQUIRE(press("Ctrl+8"));
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::PackagerIdx);
        REQUIRE(press("Ctrl+9"));
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::SettingsIdx);
        REQUIRE(press(QKeySequence(QKeySequence::Find).toString()));
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::MachinesIdx);
        REQUIRE(press(QKeySequence(QKeySequence::Refresh).toString()));
        w.showNotice("Rules saved.", ui_style::Tone::Success);
        w.showNotice("The server refused it.", ui_style::Tone::Danger);
        UPDRAFT_COMPARE(w.activity()->count(), 2);
        REQUIRE(w.activity()->list()->item(0)->text().contains("Problem · The server refused it."));   // newest first; never colour alone
        REQUIRE(w.activity()->list()->item(1)->text().contains("Done · Rules saved."));
    }

    // The packager is a page like the others, and needs no server.
    void thePackagerIsASection()
    {
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.show();
        w.handleAction("page:packager");
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::PackagerIdx);
        UPDRAFT_COMPARE(w.sidebar()->currentItem()->text(), QString("Packager"));
        REQUIRE(w.packager()->dropArea()->isVisible());
        QTemporaryDir dir;
        REQUIRE(updraft::test::writeFile(dir.filePath("Acme Tidy 1.2.sh"), "#!/bin/sh\nexit 0\n"));
        QSignalSpy looked(w.packager(), &packager_ui::PackagerView::looked);
        w.packager()->open(dir.filePath("Acme Tidy 1.2.sh"));
        REQUIRE(looked.wait(20000));
        w.packager()->output()->folderEdit()->setPath(dir.filePath("out"));
        updraft::test::snap(&w, "fleet-60-packager");
        const QPalette light = qApp->palette();
        qApp->setPalette(darkPalette());
        updraft::test::snap(&w, "fleet-60-packager-dark");
        qApp->setPalette(light);
        QSignalSpy made(w.packager(), &packager_ui::PackagerView::made);
        w.packager()->makeButton()->click();
        REQUIRE(made.wait(60000));
        REQUIRE(!QDir(dir.filePath("out")).entryList({"acme-tidy-1.2.0-*.upkg"}).isEmpty());
    }

    // The IDE opens from the packager's page in a window of its own, one of them, and keeps its text while it is closed.
    void theIdeOpensFromThePackagerPage()
    {
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.show();
        w.handleAction("page:packager");
        REQUIRE(w.ideButton()->isVisible());
        w.ideButton()->click();
        ide_ui::IdeWindow *ide = w.openIde();
        REQUIRE(ide->window()->isVisible());
        ide->window()->close();
        REQUIRE(!ide->window()->isVisible());
        w.handleAction("open:ide");
        REQUIRE(ide->window()->isVisible());
        UPDRAFT_COMPARE(w.openIde(), ide);
    }

    void everyControlHasAnAccessibleNameAndTonesHaveContrast()
    {
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.show();
        for (int i = 0; i < ConsoleWindow::PageCount; ++i) {
            w.showPage(ConsoleWindow::Page(i));
            for (auto *b : w.findChildren<QAbstractButton *>()) {
                if (!b->isVisibleTo(&w)) continue;
                const QString name = b->accessibleName().isEmpty() ? b->text() : b->accessibleName();
                REQUIRE_MESSAGE(!name.trimmed().isEmpty(), qPrintable(QStringLiteral("unnamed button on page %1: %2").arg(i).arg(b->metaObject()->className())));
            }
        }
        for (auto *t : w.findChildren<QAbstractItemView *>()) if (!qobject_cast<QHeaderView *>(t) && qstrcmp(t->metaObject()->className(), "QComboBoxListView") != 0) REQUIRE_MESSAGE(!t->accessibleName().isEmpty(), qPrintable(t->metaObject()->className()));

        for (auto *c : w.findChildren<QComboBox *>()) REQUIRE_MESSAGE(!c->accessibleName().isEmpty(), qPrintable(QStringLiteral("combo box %1 has no name").arg(c->currentText())));
        for (auto *e : w.findChildren<QLineEdit *>()) if (!e->placeholderText().isEmpty() || !e->accessibleName().isEmpty() || e->isVisibleTo(&w)) REQUIRE_MESSAGE((!e->accessibleName().isEmpty() || !e->placeholderText().isEmpty()), "unnamed text field");

        const auto luminance = [](const QColor &c) {
            const auto lin = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
        };
        const auto ratio = [&](const QColor &a, const QColor &b) {
            const double x = luminance(a), y = luminance(b);
            return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
        };
        const QPalette light = qApp->palette();
        QPalette dark = darkPalette();
        for (const QPalette &pal : {light, dark}) {
            const bool isDark = ui_style::isDark(pal);
            QPalette p = pal;
            if (!isDark) { p.setColor(QPalette::Window, QColor(0xef, 0xef, 0xef)); p.setColor(QPalette::WindowText, Qt::black); }
            for (auto tone : {ui_style::Tone::Success, ui_style::Tone::Warning, ui_style::Tone::Danger}) {
                const double r = ratio(ui_style::toneColor(tone, p), p.color(QPalette::Window));
                REQUIRE_MESSAGE(r >= 3.0, qPrintable(QStringLiteral("tone %1 on %2 window: %3:1").arg(int(tone)).arg(isDark ? "dark" : "light").arg(r)));
            }
            REQUIRE(ratio(ui_style::mutedText(p), p.color(QPalette::Window)) >= 3.0);
        }
    }
    void bannerTextStaysReadableInEveryToneAndAcrossThemeSwitches()
    {
        FleetServer::Options o;   // connected, as after a push: an unconnected console redraws its banner on every change
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        w.show();
        REQUIRE(client.setServer(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.port())), "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY(client.connected(), 10000);
        const QPalette light = qApp->palette();
        const auto settle = [] { for (int i = 0; i < 3; ++i) QCoreApplication::processEvents(); };
        const auto check = [&](const char *when, ui_style::Tone tone) {
            settle();
            REQUIRE_MESSAGE(w.bannerFrame()->isVisible(), qPrintable(QStringLiteral("tone %1 %2: banner hidden").arg(int(tone)).arg(when)));
            const double r = updraft::test::Contrast::rendered(w.bannerFrame(), w.banner());
            REQUIRE_MESSAGE(r >= 4.5, qPrintable(QStringLiteral("banner tone %1 %2: text %3:1").arg(int(tone)).arg(when).arg(r)));
        };
        const ui_style::Tone tones[] = {ui_style::Tone::Neutral, ui_style::Tone::Accent, ui_style::Tone::Success, ui_style::Tone::Warning, ui_style::Tone::Danger};
        for (auto tone : tones) {
            qApp->setPalette(light);
            w.showNotice(QStringLiteral("Sent. Machines pick it up at their next report."), tone);
            check("in light", tone);
            qApp->setPalette(darkPalette());   // shown in light, then the theme switches
            check("after a switch to dark", tone);
            w.showNotice(QStringLiteral("Sent. Machines pick it up at their next report."), tone);
            check("in dark", tone);
            qApp->setPalette(light);
            check("after a switch back to light", tone);
        }
        qApp->setPalette(light);
    }
    void fleetMarkIsDistinctFromTheAgentMarkAtEverySize()
    {
        for (int px : {16, 24, 32, 48, 64, 128, 256}) {
            const QImage a = ui_style::brandMark(px).toImage(), f = ui_style::fleetMark(px).toImage();
            UPDRAFT_COMPARE(f.size(), QSize(px, px));
            REQUIRE(qAlpha(f.pixel(px / 2, px / 2)) > 0);          // painted
            UPDRAFT_COMPARE(qAlpha(f.pixel(0, 0)), 0);                    // rounded tile: corners stay clear
            REQUIRE(a != f);
        }
        REQUIRE(!ui_style::fleetIcon().availableSizes().isEmpty());
        ui::DockPolicy::windowVisible(true);                        // must not touch the Dock under the offscreen platform
        ui::DockPolicy::windowVisible(false);
    }
    void eventsComeOnlyFromChangesBetweenPolls()
    {
        const auto snap = [](const QJsonArray &ms, const QJsonObject &compliance = {}, const QJsonArray &commands = {}) { return FleetEvents::snapshot(ms, compliance, commands); };
        const QJsonArray up{machine("0123456789abcdef", "Build Mac", "Online", 1, 0, 0), machine("fedcba9876543210", "Front desk", "Online", 1, 0, 0)};
        UPDRAFT_COMPARE(FleetEvents::diff(snap(up), snap(up)).size(), 0);

        QJsonArray oneDown = up;                                   // one machine stops reporting
        oneDown[1] = machine("fedcba9876543210", "Front desk", "Offline", 1, 0, 0);
        auto ev = FleetEvents::diff(snap(up), snap(oneDown));
        UPDRAFT_COMPARE(ev.size(), 1);
        UPDRAFT_COMPARE(ev[0].title, QString("Front desk stopped reporting"));
        UPDRAFT_COMPARE(ev[0].category, QString("presence"));
        UPDRAFT_COMPARE(ev[0].action, QString("page:machines"));
        ev = FleetEvents::diff(snap(oneDown), snap(up));           // ...and comes back
        UPDRAFT_COMPARE(ev.size(), 1);
        UPDRAFT_COMPARE(ev[0].title, QString("Front desk is back online"));
        UPDRAFT_COMPARE(FleetEvents::diff(snap(oneDown), snap(oneDown)).size(), 0);   // staying down is not news

        QJsonArray many;                                           // a server outage should not become 12 banners
        QJsonArray manyDown;
        for (int i = 0; i < 12; ++i) {
            const QString id = QStringLiteral("%1000000000000000").arg(i, 2, 16, QLatin1Char('0'));
            many.append(machine(id, QStringLiteral("M%1").arg(i), "Online", 1, 0, 0));
            manyDown.append(machine(id, QStringLiteral("M%1").arg(i), "Stale", 1, 0, 0));
        }
        ev = FleetEvents::diff(snap(many), snap(manyDown));
        UPDRAFT_COMPARE(ev.size(), 1);
        UPDRAFT_COMPARE(ev[0].title, QString("12 machines stopped reporting"));
        REQUIRE(ev[0].body.contains("and 9 more"));

        QJsonArray extra = up;                                     // a machine seen for the first time raises nothing
        extra.append(machine("1111111122222222", "New one", "Offline", 0, 0, 0));
        UPDRAFT_COMPARE(FleetEvents::diff(snap(up), snap(extra)).size(), 0);

        const auto failing = [](const QStringList &ids) {
            QJsonArray f;
            for (const QString &id : ids) f.append(QJsonObject{{"machine", id}, {"evidence", "disk.free_gb = 3"}});
            return QJsonObject{{"rules", QJsonArray{QJsonObject{{"id", "disk"}, {"title", "10 GB free"}, {"failing", f}}}}};
        };
        ev = FleetEvents::diff(snap(up, failing({})), snap(up, failing({"fedcba9876543210"})));
        UPDRAFT_COMPARE(ev.size(), 1);
        UPDRAFT_COMPARE(ev[0].title, QString("Front desk fails “10 GB free”"));
        UPDRAFT_COMPARE(FleetEvents::diff(snap(up, failing({"fedcba9876543210"})), snap(up, failing({"fedcba9876543210"}))).size(), 0);   // still failing: not news
        UPDRAFT_COMPARE(FleetEvents::diff(snap(up, failing({"fedcba9876543210"})), snap(up, failing({}))).size(), 0);

        const auto cmd = [](int ok, int bad) { return QJsonArray{QJsonObject{{"id", "c1"}, {"action", "install"}, {"product", "acme-app"}, {"version", "2.1.0"}, {"applied", ok}, {"failed", bad}, {"refused", 0}}}; };
        ev = FleetEvents::diff(snap(up, {}, cmd(5, 1)), snap(up, {}, cmd(5, 3)));
        UPDRAFT_COMPARE(ev.size(), 1);
        UPDRAFT_COMPARE(ev[0].title, QString("Install acme-app 2.1.0 is failing"));
        UPDRAFT_COMPARE(ev[0].severity, notify::Severity::Critical);
        UPDRAFT_COMPARE(FleetEvents::diff(snap(up, {}, cmd(5, 3)), snap(up, {}, cmd(5, 4))).size(), 0);   // once only
    }

    void trayStatesAndTheirWords()
    {
        using S = FleetTray::State;
        UPDRAFT_COMPARE(FleetTray::stateFor(false, false, 0), S::NotConnected);
        UPDRAFT_COMPARE(FleetTray::stateFor(true, false, 3), S::Disconnected);   // can't tell: don't claim anything about machines
        UPDRAFT_COMPARE(FleetTray::stateFor(true, true, 0), S::Healthy);
        UPDRAFT_COMPARE(FleetTray::stateFor(true, true, 2), S::Attention);
        REQUIRE(FleetTray::tooltipFor(S::Attention, 2).contains("2 machine"));
        REQUIRE(FleetTray::tooltipFor(S::Disconnected, 0).contains("can't reach"));
        for (S st : {S::NotConnected, S::Disconnected, S::Healthy, S::Attention})
            for (bool mono : {false, true}) REQUIRE(!FleetTray::iconFor(st, mono).isNull());
        FleetTray tray;
        tray.setStatus(true, true, 2);
        REQUIRE(tray.attentionAction()->isEnabled());
        REQUIRE(tray.attentionAction()->text().contains("2 machine"));
        tray.setStatus(true, true, 0);
        REQUIRE(!tray.attentionAction()->isEnabled());
        for (QAction *a : tray.menu()->actions()) if (!a->isSeparator()) REQUIRE(!a->text().isEmpty());
        REQUIRE((tray.sendAction()->isEnabled() && !tray.signInAction()->isVisible()));
        QSignalSpy pages(&tray, &FleetTray::pageRequested);
        for (QAction *a : tray.menu()->actions()) if (a->text() == u"Machines") a->trigger();
        UPDRAFT_COMPARE(pages.size(), 1);
        UPDRAFT_COMPARE(pages.at(0).at(0).toString(), QString("page:machines"));
        ::updraft::test::snap(tray.menu(), "fleet-tray-menu");
        tray.setStatus(false, false, 0);
        REQUIRE((!tray.sendAction()->isEnabled() && tray.signInAction()->isVisible() && !tray.attentionAction()->isVisible()));
    }

    // A click opens the menu, not the window as well: on a Mac that got in the way of the menu.
    void aClickOnTheTrayOpensItsMenu()
    {
        using ui_style::TrayMenu;
        using A = TrayMenu::Answer;
        for (const auto r : {QSystemTrayIcon::Trigger, QSystemTrayIcon::DoubleClick, QSystemTrayIcon::Context}) UPDRAFT_COMPARE(int(TrayMenu::answer(r, "cocoa")), int(A::Nothing));   // it does it by itself
        for (const char *system : {"windows", "xcb"}) {
            UPDRAFT_COMPARE(int(TrayMenu::answer(QSystemTrayIcon::Trigger, system)), int(A::Menu));
            UPDRAFT_COMPARE(int(TrayMenu::answer(QSystemTrayIcon::Context, system)), int(A::Nothing));
        }
        UPDRAFT_COMPARE(int(TrayMenu::answer(QSystemTrayIcon::Trigger, "wayland")), int(A::Window));
        FleetTray tray;
        QSignalSpy opened(&tray, &FleetTray::openRequested);
        emit tray.tray()->activated(QSystemTrayIcon::Trigger);
        UPDRAFT_COMPARE(opened.size(), 0);
        UPDRAFT_COMPARE(tray.menu()->isVisible(), QGuiApplication::platformName() != u"cocoa");
        tray.menu()->close();
    }

    void theWindowAnnouncesOnlyWhatChangesAfterTheBaseline()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        REQUIRE(post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[{"type":"telemetry","machine":"fedcba9876543210","platform":"macos-arm64","agent":"1.2.0","label":"Front desk","host_groups":["office"],"facts":{"disk.free_gb":3}}]})").toUtf8()));

        fleet_ui::QtFleetClient client;
        ConsoleWindow w(&client);
        QSignalSpy raised(&w, &ConsoleWindow::notificationRaised);
        QSignalSpy status(&w, &ConsoleWindow::statusChanged);
        REQUIRE(client.setServer(base, "admin").isEmpty());
        client.refresh();
        UPDRAFT_TRY(client.connected() && w.machines()->model()->rowCount() == 1, 10000);
        ::updraft::test::Wait::wait(200);
        UPDRAFT_COMPARE(raised.size(), 0);                    // how the fleet already was is not news
        REQUIRE(status.size() > 0);
        UPDRAFT_COMPARE(status.last()[1].toBool(), true);

        w.saveRules(QJsonArray{RuleForm::compose("disk", "10 GB free", "disk.free_gb", "ge", "10", "")});   // Front desk now fails a rule
        UPDRAFT_TRY(raised.size() == 1, 10000);
        const auto n = raised.first().first().value<notify::Notification>();
        UPDRAFT_COMPARE(n.category, QString("compliance"));
        REQUIRE(n.title.contains("Front desk"));

        w.handleAction("page:rollouts");
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::RolloutsIdx);
        w.handleAction("page:nonsense");               // unknown actions are ignored
        UPDRAFT_COMPARE(w.currentPage(), ConsoleWindow::RolloutsIdx);
    }
    void agentTrayHasItsOwnCategoriesAndPreferencesThatStick()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("prefs.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent(QStringList{"updraft-test-no-such-socket"});
        ui::TrayController tray(&agent, &settings);
        QStringList ids;
        for (const auto &c : tray.notifier()->categories()) ids << c.id;
        UPDRAFT_COMPARE(ids, (QStringList{"updates", "problems", "agent", "desktop", "restart"}));
        ui_style::NotificationPrefs prefs(tray.notifier());
        REQUIRE(prefs.categoryBox("problems")->isChecked());
        prefs.categoryBox("problems")->setChecked(false);
        REQUIRE(!tray.notifier()->enabled("problems"));
        prefs.muteBox()->setChecked(true);
        REQUIRE(tray.notifier()->muted());
        REQUIRE(!prefs.categoryBox("updates")->isEnabled());      // muted: the per-category switches are inert
        settings.sync();
        QSettings again(dir.filePath("prefs.ini"), QSettings::IniFormat);
        REQUIRE(again.value("notifications/muted").toBool());
        REQUIRE(!again.value("notifications/problems", true).toBool());
        REQUIRE(!tray.menu().actions().isEmpty());
        for (QAction *a : tray.menu().actions()) if (!a->isSeparator() && a->isVisible()) REQUIRE(!a->text().isEmpty());   // the elapsed-time line is hidden until a job runs
    }
    void ruleTextIsHighlightedFromTheSchemaAndErrorsAreMarked()
    {
        const auto spans = RuleHighlighter::classify("rule r \"T\": disk.free >= 10 GB and product.acme.ready exists # note");
        QList<RuleToken> kinds;
        for (const RuleSpan &sp : spans) kinds << sp.kind;
        const QList<RuleToken> want{RuleToken::Keyword, RuleToken::Plain, RuleToken::String, RuleToken::Punct,
                                    RuleToken::Object, RuleToken::Punct, RuleToken::Field, RuleToken::Operator, RuleToken::Number, RuleToken::Unit,
                                    RuleToken::Keyword, RuleToken::Object, RuleToken::Punct, RuleToken::Name, RuleToken::Punct, RuleToken::Field, RuleToken::Keyword, RuleToken::Comment};
        UPDRAFT_COMPARE(kinds, want);
        QList<RuleToken> posture;
        for (const RuleSpan &sp : RuleHighlighter::classify("security.firewall == \"on\"")) posture << sp.kind;
        UPDRAFT_COMPARE(posture, (QList<RuleToken>{RuleToken::Object, RuleToken::Punct, RuleToken::Field, RuleToken::Operator, RuleToken::String}));

        RuleTextEdit edit;
        edit.setPlainText("rule r: dsk.free >= 10 GB");
        REQUIRE(!edit.highlighter()->diagnostics().empty());
        REQUIRE(edit.problemSummary().startsWith("Line 1, column 9"));
        edit.highlighter()->rehighlight();
        bool underlined = false;
        for (const QTextLayout::FormatRange &f : edit.document()->firstBlock().layout()->formats())
            underlined = underlined || f.format.underlineStyle() == QTextCharFormat::WaveUnderline;
        REQUIRE(underlined);                                        // the rejected part is underlined
        edit.setPlainText("rule r: disk.free >= 10 GB");
        REQUIRE(edit.problemSummary().isEmpty());
        edit.highlighter()->rehighlight();
        for (const QTextLayout::FormatRange &f : edit.document()->firstBlock().layout()->formats())
            REQUIRE(f.format.underlineStyle() != QTextCharFormat::WaveUnderline);

        edit.setPlainText("rule r: disk.free >= 10 ");               // completion offers the units for a size
        QTextCursor c = edit.textCursor();
        c.movePosition(QTextCursor::End);
        edit.setTextCursor(c);
        edit.showCompletions(true);
        UPDRAFT_COMPARE(edit.completer()->completionModel()->rowCount(), 5);
    }

    void ruleEditorKeepsFormAndTextInStep()
    {
        RuleEditorDialog dlg({"lab"});
        dlg.idEdit()->setText("r");
        dlg.titleEdit()->setText("Plenty");
        dlg.factEdit()->setText("disk.free_gb");
        dlg.opBox()->setCurrentIndex(dlg.opBox()->findData("ge"));
        dlg.valueEdit()->setText("10");
        dlg.tabs()->setCurrentIndex(1);
        UPDRAFT_COMPARE(dlg.textEdit()->toPlainText(), QString("rule r \"Plenty\": disk.free >= 10 GB"));

        dlg.textEdit()->setPlainText("rule r \"Plenty\": disk.free >= 20 GB");
        dlg.tabs()->setCurrentIndex(0);
        UPDRAFT_COMPARE(dlg.tabs()->currentIndex(), 0);
        UPDRAFT_COMPARE(dlg.valueEdit()->text(), QString("20"));

        dlg.tabs()->setCurrentIndex(1);                              // several conditions cannot go back to the form
        dlg.textEdit()->setPlainText("rule r \"Plenty\": disk.free >= 20 GB and os.kernel exists");
        dlg.tabs()->setCurrentIndex(0);
        UPDRAFT_COMPARE(dlg.tabs()->currentIndex(), 1);
        REQUIRE(dlg.textStatus()->text().contains("several conditions"));

        dlg.accept();                                 // saving from the text tab: one compiled rule
        REQUIRE(dlg.rule().contains("expr"));
        UPDRAFT_COMPARE(dlg.rule().value("id").toString(), QString("r"));
    }

    void ruleEditorKeepsTheFix()
    {
        const QJsonObject fix{{"interpreter", "python3"}, {"script", "print(1)\r\n"}};
        const QJsonObject rule{{"id", "keep"}, {"title", "T"}, {"fact", "disk.free_gb"}, {"op", "ge"}, {"value", 1}, {"fix", fix}};
        for (const int tab : {0, 1, 2}) {                      // saved from any tab, with its line ends
            RuleEditorDialog dlg({});
            dlg.setRule(rule);
            dlg.tabs()->setCurrentIndex(tab);
            dlg.accept();
            UPDRAFT_COMPARE(dlg.rule().value("fix").toObject(), fix);
        }
        RuleEditorDialog dlg({});                              // the text is what counts after a look at the fix
        dlg.setRule(rule);
        dlg.tabs()->setCurrentIndex(1);
        dlg.textEdit()->setPlainText("rule keep \"T\": disk.free >= 7 GB");
        dlg.tabs()->setCurrentIndex(2);
        dlg.show();
        updraft::test::snap(&dlg, "fleet-rule-fix");
        {
            const QPalette light = qApp->palette();
            qApp->setPalette(darkPalette());
            updraft::test::snap(&dlg, "fleet-rule-fix-dark");
            qApp->setPalette(light);
        }
        dlg.tabs()->setCurrentIndex(0);
        UPDRAFT_COMPARE(dlg.valueEdit()->text(), QString("7"));
        dlg.tabs()->setCurrentIndex(2);
        dlg.fixEdit()->setPlainText(QString(20000, u'x'));     // too long: said on its tab, not saved
        dlg.accept();
        REQUIRE(dlg.rule().isEmpty());
        UPDRAFT_COMPARE(dlg.tabs()->currentIndex(), 2);
        REQUIRE(dlg.fixProblem()->text().contains("16 KiB"));
        dlg.fixEdit()->clear();                                // empty = no fix
        dlg.accept();
        REQUIRE(!dlg.rule().contains("fix"));
        UPDRAFT_COMPARE(dlg.rule().value("value").toInt(), 7);

        RuleEditorDialog stripped({});                         // a fix without its text is never saved as "no fix"
        QJsonObject r = rule;
        r["fix"] = QJsonObject{{"interpreter", "sh"}};
        stripped.setRule(r);
        stripped.accept();
        REQUIRE(stripped.rule().isEmpty());
    }

    void ruleEditorEditsAPackagesFix()
    {
        const QJsonObject fix{{"packages", QJsonObject{{"op", "upgrade"}, {"packages", QJsonArray{QJsonObject{{"name", "openssl"}}}}}}};
        const QJsonObject rule{{"id", "keep"}, {"title", "T"}, {"fact", "disk.free_gb"}, {"op", "ge"}, {"value", 1}, {"fix", fix}};
        RuleEditorDialog dlg({});
        dlg.setRule(rule);
        dlg.tabs()->setCurrentIndex(2);
        dlg.show();
        UPDRAFT_COMPARE(dlg.fixLanguage()->currentText(), QString("Update software"));
        UPDRAFT_COMPARE(dlg.fixPackages()->text(), QString("openssl"));
        REQUIRE((dlg.fixPackages()->isVisible() && !dlg.fixEdit()->isVisible()));
        updraft::test::snap(&dlg, "fleet-rule-fix-packages");
        {
            const QPalette light = qApp->palette();
            qApp->setPalette(darkPalette());
            updraft::test::snap(&dlg, "fleet-rule-fix-packages-dark");
            qApp->setPalette(light);
        }
        dlg.fixPackages()->setText("-rf");                     // said on its tab, not saved
        dlg.accept();
        REQUIRE(dlg.rule().isEmpty());
        REQUIRE(dlg.fixProblem()->text().contains("a package name"));
        dlg.fixPackages()->setText("openssl");
        dlg.accept();
        UPDRAFT_COMPARE(dlg.rule().value("fix").toObject(), fix);

        RuleEditorDialog script({});                           // back to a script: the operation is gone
        script.setRule(rule);
        script.fixLanguage()->setCurrentIndex(script.fixLanguage()->findData("sh"));
        script.fixEdit()->setPlainText("echo hi\n");
        script.accept();
        UPDRAFT_COMPARE(script.rule().value("fix").toObject(), (QJsonObject{{"interpreter", "sh"}, {"script", "echo hi\n"}}));

        RuleEditorDialog stripped({});                         // a viewer's copy has no names: never saved as something else
        QJsonObject r = rule;
        r["fix"] = QJsonObject{{"packages", QJsonObject{{"op", "install"}}}};
        stripped.setRule(r);
        stripped.accept();
        REQUIRE(stripped.rule().isEmpty());
    }

    void ruleEditorRefusesBadTextAndRenamingAnExistingRule()
    {
        RuleEditorDialog dlg({});
        dlg.tabs()->setCurrentIndex(1);
        dlg.textEdit()->setPlainText("rule r \"T\": disk.free >= 10");   // a size needs its unit
        dlg.accept();
        REQUIRE(dlg.rule().isEmpty());
        REQUIRE(dlg.textStatus()->text().contains("expected a unit"));

        RuleEditorDialog existing({});
        existing.setRule({{"id", "keep"}, {"title", "T"}, {"fact", "disk.free_gb"}, {"op", "ge"}, {"value", 1}});
        existing.tabs()->setCurrentIndex(1);
        UPDRAFT_COMPARE(existing.textEdit()->toPlainText(), QString("rule keep \"T\": disk.free >= 1 GB"));
        existing.textEdit()->setPlainText("rule other \"T\": disk.free >= 1 GB");
        existing.accept();
        REQUIRE(existing.rule().isEmpty());
        REQUIRE(existing.textStatus()->text().contains("can't change"));

        RuleEditorDialog tree({});
        tree.setRule({{"id", "t"}, {"title", "T"}, {"expr", QJsonObject{{"any", QJsonArray{QJsonObject{{"fact", "os.kernel"}, {"op", "present"}}, QJsonObject{{"fact", "disk.free_gb"}, {"op", "ge"}, {"value", 1}}}}}}});
        UPDRAFT_COMPARE(tree.tabs()->currentIndex(), 1);
        REQUIRE(!tree.tabs()->isTabEnabled(0));
        UPDRAFT_COMPARE(tree.textEdit()->toPlainText(), QString("rule t \"T\": os.kernel exists or disk.free >= 1 GB"));

        RuleEditorDialog shot({});
        shot.tabs()->setCurrentIndex(1);
        shot.textEdit()->setPlainText("# every lab Mac must be current\nrule agent-current \"Agent is current\" for group \"lab\":\n  agent.version >= 1.2.0 and not os.kernl startswith \"20.\"\nrule disk \"10 GB free\": disk.free >= 10 GB");
        shot.show();
        updraft::test::snap(&shot, "fleet-rule-text");
    }
};

Q_DECLARE_METATYPE(updraft::notify::Notification)
UPDRAFT_CASE(TstFleetUi, modelShowsNamesTonesAndTimes)
UPDRAFT_CASE(TstFleetUi, filterCombinesSearchStatusAndGroup)
UPDRAFT_CASE(TstFleetUi, attentionIsRankedAndCounted)
UPDRAFT_CASE(TstFleetUi, versionBarGeometry)
UPDRAFT_CASE(TstFleetUi, aBubbleExplainsOnHoverOnClickAndToScreenReaders)
UPDRAFT_CASE(TstFleetUi, notConnectedShowsAnEmptyStateAndTheSettings)
UPDRAFT_CASE(TstFleetUi, consoleShowsTheFleetFromARealServer)
UPDRAFT_CASE(TstFleetUi, aRefusedTokenShowsABannerAndKeepsTheLastData)
UPDRAFT_CASE(TstFleetUi, plannerCountsWhoGetsWhat)
UPDRAFT_CASE(TstFleetUi, builtCommandsAreSerialisedAndChecked)
UPDRAFT_CASE(TstFleetUi, softwareAndRolloutHelpers)
UPDRAFT_CASE(TstFleetUi, wizardGathersAChecksAndSigns)
UPDRAFT_CASE(TstFleetUi, aPushForWhoeverHadTheLastOne)
UPDRAFT_CASE(TstFleetUi, theMachinesViewIsKeptAndSaysWhatItHides)
UPDRAFT_CASE(TstFleetUi, theWindowOpensWhereItWasLeft)
UPDRAFT_CASE(TstFleetUi, aPushIsSignedRelayedAndShownAsARollout)
UPDRAFT_CASE(TstFleetUi, aScriptsOutputStreamsIntoTheRolloutsPage)
UPDRAFT_CASE(TstFleetUi, wizardBuildsARunScriptCommand)
UPDRAFT_CASE(TstFleetUi, wizardBuildsAFetchCommand)
UPDRAFT_CASE(TstFleetUi, wizardBuildsANetbootCommand)
UPDRAFT_CASE(TstFleetUi, collectedPicturesAreShown)
UPDRAFT_CASE(TstFleetUi, wizardBuildsAPackagesCommand)
UPDRAFT_CASE(TstFleetUi, wizardAsksForARestart)
UPDRAFT_CASE(TstFleetUi, collectedFilesAreAskedForAndSaved)
UPDRAFT_CASE(TstFleetUi, wizardBuildsAVmCommand)
UPDRAFT_CASE(TstFleetUi, installLogsStreamIntoTheMachineInspector)
UPDRAFT_CASE(TstFleetUi, ruleEditorBuildsOnlyValidRules)
UPDRAFT_CASE(TstFleetUi, complianceRulesRoundTripThroughTheConsoleAndTheCli)
UPDRAFT_CASE(TstFleetUi, serverRecordShowsWhatTheServerSaysAdminsDid)
UPDRAFT_CASE(TstFleetUi, removedDataReadsAsRemoved)
UPDRAFT_CASE(TstFleetUi, keyboardJumpsBetweenSectionsAndTheActivityLogRecords)
UPDRAFT_CASE(TstFleetUi, thePackagerIsASection)
UPDRAFT_CASE(TstFleetUi, theIdeOpensFromThePackagerPage)
UPDRAFT_CASE(TstFleetUi, everyControlHasAnAccessibleNameAndTonesHaveContrast)
UPDRAFT_CASE(TstFleetUi, bannerTextStaysReadableInEveryToneAndAcrossThemeSwitches)
UPDRAFT_CASE(TstFleetUi, fleetMarkIsDistinctFromTheAgentMarkAtEverySize)
UPDRAFT_CASE(TstFleetUi, eventsComeOnlyFromChangesBetweenPolls)
UPDRAFT_CASE(TstFleetUi, trayStatesAndTheirWords)
UPDRAFT_CASE(TstFleetUi, aClickOnTheTrayOpensItsMenu)
UPDRAFT_CASE(TstFleetUi, theWindowAnnouncesOnlyWhatChangesAfterTheBaseline)
UPDRAFT_CASE(TstFleetUi, agentTrayHasItsOwnCategoriesAndPreferencesThatStick)
UPDRAFT_CASE(TstFleetUi, ruleTextIsHighlightedFromTheSchemaAndErrorsAreMarked)
UPDRAFT_CASE(TstFleetUi, ruleEditorKeepsFormAndTextInStep)
UPDRAFT_CASE(TstFleetUi, ruleEditorKeepsTheFix)
UPDRAFT_CASE(TstFleetUi, ruleEditorEditsAPackagesFix)
UPDRAFT_CASE(TstFleetUi, ruleEditorRefusesBadTextAndRenamingAnExistingRule)
UPDRAFT_CASE(TstFleetUi, scriptsAreColouredForTheirInterpreter)
UPDRAFT_CASE(TstFleetUi, chartsDrawWithTheThemeAndSayTheirValues)
UPDRAFT_CASE(TstFleetUi, scriptHistoryShowsTheScriptTheOutputAndWhoseTextItIs)
UPDRAFT_CASE(TstFleetUi, jobAndVmControlsFollowWhatTheMachineSaid)
UPDRAFT_CASE(TstFleetUi, snapshotFactsAreReadStrictly)
UPDRAFT_CASE(TstFleetUi, snapshotsAreTakenAndRevertedFromTheConsole)
UPDRAFT_CASE(TstFleetUi, controlsSignAndSendForOneMachine)
UPDRAFT_CASE(TstFleetUi, securityFactsAreShownInWords)
