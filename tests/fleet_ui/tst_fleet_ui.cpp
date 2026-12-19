// The fleet console (offscreen): models and pure helpers, then the real window against a real in-process fleet server.
// UPDRAFT_SCREENSHOTS=<dir> also saves the pages in light and dark mode.
#include "../support/Snap.h"
#include "updraft/base/Time.h"
#include "updraft/core/QtTime.h"
#include "updraft/core/QtText.h"
#include "FleetServer.h"
#include "../support/FleetServerTest.h"
#include "updraft/core/Crypto.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/fleet_ui/RuleTextEdit.h"
#include "updraft/ui/DockPolicy.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui_style/NotificationPrefs.h"
#include "updraft/ui_style/Icons.h"
#include "updraft/fleet_ui/PushController.h"
#include "updraft/fleet_ui/PushDialog.h"
#include "updraft/fleet_ui/RuleEditorDialog.h"

#include <QAbstractButton>
#include <QHeaderView>
#include <cmath>
#include <QApplication>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QToolButton>
#include <QProcess>
#include <QJsonDocument>
#include <QPushButton>
#include <QTemporaryFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTest>

using namespace updraft;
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
    Q_OBJECT
private slots:
    void modelShowsNamesTonesAndTimes()
    {
        MachinesModel m;
        m.setMachines({machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0), machine("fedcba9876543210", "", "Stale", 1, 1, 0),
                       machine("aaaaaaaabbbbbbbb", "", "Offline", 0, 0, 2)});
        QCOMPARE(m.index(0, MachinesModel::Name).data().toString(), QString("Build Mac"));
        QCOMPARE(m.index(1, MachinesModel::Name).data().toString(), QString("Machine fedcba98"));   // no label: short id
        QCOMPARE(m.index(0, MachinesModel::Status).data(MachinesModel::ToneRole).toInt(), int(ui_style::Tone::Success));
        QCOMPARE(m.index(1, MachinesModel::Status).data(MachinesModel::ToneRole).toInt(), int(ui_style::Tone::Warning));
        QCOMPARE(m.index(2, MachinesModel::Status).data(MachinesModel::ToneRole).toInt(), int(ui_style::Tone::Danger));
        QCOMPARE(m.index(0, MachinesModel::Compliance).data().toString(), QString("100%"));
        QCOMPARE(m.index(1, MachinesModel::Compliance).data(MachinesModel::ToneRole).toInt(), int(ui_style::Tone::Danger));
        QCOMPARE(m.index(2, MachinesModel::Compliance).data().toString(), QString("Unknown"));   // nothing failed, nothing could be checked
        QCOMPARE(m.index(0, MachinesModel::Software).data().toString(), QString("acme-app 2.0.0"));
        QCOMPARE(m.rowOfId("fedcba9876543210"), 1);
        QCOMPARE(MachinesModel::relativeTime(kNow.addSecs(-10), kNow), QString("Just now"));
        QCOMPARE(MachinesModel::relativeTime(kNow.addSecs(-5 * 60), kNow), QString("5 min ago"));
        QCOMPARE(MachinesModel::relativeTime(kNow.addSecs(-3 * 3600), kNow), QString("3 h ago"));
        QCOMPARE(MachinesModel::relativeTime(kNow.addDays(-3), kNow), QString("3 d ago"));
        QCOMPARE(MachinesModel::relativeTime(QDateTime(), kNow), QString("Never"));
    }

    void filterCombinesSearchStatusAndGroup()
    {
        MachinesModel m;
        QJsonObject other = machine("fedcba9876543210", "Front desk", "Stale", 1, 0, 0);
        other["host_groups"] = QJsonArray{"office"};
        m.setMachines({machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0), other});
        MachineFilterModel f;
        f.setSourceModel(&m);
        QCOMPARE(f.rowCount(), 2);
        f.setText("build");
        QCOMPARE(f.rowCount(), 1);
        f.setText("fedcba");   // by id prefix too
        QCOMPARE(f.rowCount(), 1);
        f.setText({});
        f.setPresence("Stale");
        QCOMPARE(f.rowCount(), 1);
        f.setGroup("lab");
        QCOMPARE(f.rowCount(), 0);
        QCOMPARE(f.activeFilters(), (QStringList{"Status: Stale", "Group: lab"}));
        f.setPresence({});
        f.setGroup("office");
        QCOMPARE(f.rowCount(), 1);
    }

    void attentionIsRankedAndCounted()
    {
        const QJsonArray ms{machine("00000000aaaaaaaa", "ok", "Online", 2, 0, 0), machine("00000000bbbbbbbb", "failing", "Online", 1, 1, 0),
                            machine("00000000cccccccc", "stale", "Stale", 2, 0, 0, kNow.addDays(-1).toString(Qt::ISODate)),
                            machine("00000000dddddddd", "gone", "Offline", 2, 0, 0, kNow.addDays(-9).toString(Qt::ISODate)),
                            machine("00000000eeeeeeee", "unknown", "Online", 1, 0, 1)};
        const auto rows = OverviewPage::attention(ms, kNow);
        QCOMPARE(rows.size(), 4);
        QCOMPARE(rows[0].name, QString("gone"));      // offline first, then stale, failing, unknown
        QCOMPARE(rows[1].name, QString("stale"));
        QCOMPARE(rows[2].name, QString("failing"));
        QCOMPARE(rows[3].name, QString("unknown"));
        QVERIFY(rows[0].reason.contains("9 d ago"));
        QCOMPARE(OverviewPage::attention(ms, kNow, 2).size(), 2);
        QCOMPARE(OverviewPage::compliantMachines(ms), 3);   // ok, stale and gone pass every rule (presence is separate)
    }

    void versionBarGeometry()
    {
        const auto rects = VersionBar::layout({214, 171, 53}, QRectF(0, 0, 440, 14), 2);
        QCOMPARE(rects.size(), 3);
        QVERIFY(qFuzzyCompare(rects[1].left() - rects[0].right(), 2.0));
        QVERIFY(qAbs(rects.last().right() - 440) < 0.01);
        QVERIFY(rects[0].width() > rects[1].width() && rects[1].width() > rects[2].width());
        QVERIFY(VersionBar::layout({1000, 1}, QRectF(0, 0, 100, 14), 2)[1].width() >= 3);   // a sliver stays visible
        QVERIFY(VersionBar::layout({}, QRectF(0, 0, 100, 14)).isEmpty());
        VersionBar bar;
        bar.setSegments({{"1.9.0", 53}, {"2.1.0", 214}, {"(none)", 4}, {"2.0.1", 171}, {"9.9.9", 0}});
        QCOMPARE(bar.segments().first().version, QString("2.1.0"));   // newest first, unparseable last, empty dropped
        QCOMPARE(bar.segments().last().version, QString("(none)"));
        QCOMPARE(bar.segments().size(), 4);
        QVERIFY(bar.summary().startsWith("2.1.0 on 214"));
    }

    void notConnectedShowsAnEmptyStateAndTheSettings()
    {
        fleet_client::FleetClient client;
        ConsoleWindow w(&client);
        QCOMPARE(w.currentPage(), ConsoleWindow::SettingsIdx);
        QCOMPARE(w.pill()->text(), QString("Not connected"));
        QVERIFY(w.bannerFrame()->isHidden());
        w.showPage(ConsoleWindow::OverviewIdx);
        w.show();
        QVERIFY(w.findChild<EmptyState *>() != nullptr);
        updraft::test::snap(&w, "fleet-0-not-connected");
        // plain http to another host is refused before anything is sent
        w.settings()->urlEdit()->setText("http://example.com");
        w.settings()->tokenEdit()->setText("secret");
        w.settings()->connectButton()->click();
        QVERIFY(!client.configured());
    }

    void consoleShowsTheFleetFromARealServer()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        QVERIFY2(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        QVERIFY(post(nam, base.resolved(QUrl("/admin/rules")), R"({"rules":[{"id":"disk","title":"10 GB free","fact":"disk.free_gb","op":"ge","value":10},
            {"id":"agent","title":"Agent 1.0+","fact":"agent.version","op":"version_ge","value":"1.0.0"}]})", "PUT"));
        const auto telemetry = [&](const QString &id, const QString &label, double disk, const QString &groups) {
            return QStringLiteral(R"({"reports":[{"type":"telemetry","machine":"%1","platform":"macos-arm64","agent":"1.2.0","label":"%2","host_groups":[%3],"facts":{"disk.free_gb":%4}}]})")
                .arg(id, label, groups).arg(disk).toUtf8();
        };
        QVERIFY(post(nam, base.resolved(QUrl("/v1/report")), telemetry("0123456789abcdef", "Build Mac", 40, "\"lab\"")));
        QVERIFY(post(nam, base.resolved(QUrl("/v1/report")), telemetry("fedcba9876543210", "Front desk", 3, "\"office\"")));
        QVERIFY(post(nam, base.resolved(QUrl("/v1/report")), R"({"reports":[{"type":"state","machine":"0123456789abcdef","products":[{"product":"acme-app","installed":"2.1.0","channel":"stable","install_mode":"auto"}]},
            {"type":"state","machine":"fedcba9876543210","products":[{"product":"acme-app","installed":"2.0.1","channel":"stable","install_mode":"auto"}]}]})"));

        fleet_client::FleetClient client;
        ConsoleWindow w(&client);
        w.show();
        QVERIFY(client.setServer(base, "admin").isEmpty());
        client.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(w.machines()->model()->rowCount(), 2, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(w.overview()->versionBars().size() == 1 && client.connected(), 10000);
        QCOMPARE(w.pill()->text(), QString("Connected"));
        QCOMPARE(w.overview()->tiles()[0]->value(), QString("2"));
        QCOMPARE(w.overview()->tiles()[1]->value(), QString("1"));   // Front desk fails the disk rule
        QCOMPARE(w.overview()->tiles()[2]->value(), QString("50%"));
        QCOMPARE(w.overview()->versionBars()[0]->segments().size(), 2);
        QCOMPARE(w.overview()->attentionRows(), 1);
        w.showPage(ConsoleWindow::OverviewIdx);
        updraft::test::snap(&w, "fleet-1-overview-light");

        // View -> the machine is selected and its findings load into the inspector
        w.overview()->machineRequested("fedcba9876543210");
        QCOMPARE(w.currentPage(), ConsoleWindow::MachinesIdx);
        QTRY_COMPARE_WITH_TIMEOUT(w.machines()->findings()->rowCount(), 2, 10000);
        QCOMPARE(w.machines()->inspectorTitle()->text(), QString("Front desk"));
        QVERIFY(w.machines()->findings()->item(0, 2)->text().contains("disk.free_gb"));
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
        QCOMPARE(w.machines()->proxy()->rowCount(), 1);
    }

    void aRefusedTokenShowsABannerAndKeepsTheLastData()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        QVERIFY2(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        fleet_client::FleetClient client;
        ConsoleWindow w(&client);
        w.show();
        QVERIFY(client.setServer(base, "wrong").isEmpty());
        client.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(w.bannerFrame()->isVisible(), 10000);
        QVERIFY(w.banner()->text().contains("refused"));
        QCOMPARE(w.pill()->text(), QString("Offline"));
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
        QCOMPARE(p.receive, QStringList{"0123456789abcdef"});
        QCOMPARE(p.waiting, QStringList{"aaaaaaaabbbbbbbb"});
        QCOMPARE(p.skipped.size(), 2);
        QCOMPARE(p.skipped[0].reason, QString("Already on 2.1.0"));
        QCOMPARE(p.skipped[1].reason, QString("Doesn't run acme-app"));
        QVERIFY(PushPlanner::summary(p).startsWith("1 machine will receive it"));
        PushTarget groups; groups.groups = {"nowhere"};
        QCOMPARE(PushPlanner::plan(ms, fleet::CommandAction::CheckNow, {}, {}, groups).matched(), 0);
        QCOMPARE(PushPlanner::plan(ms, fleet::CommandAction::CheckNow, {}, {}, all).receive.size(), 3);   // no product needed
        QCOMPARE(PushPlanner::groups(ms), QStringList{"lab"});
        QCOMPARE(PushPlanner::products(ms), (QStringList{"acme-app", "tool"}));
    }

    void builtCommandsAreSerialisedAndChecked()
    {
        PushTarget all; all.all = true;
        const auto built = PushPlanner::build(fleet::CommandAction::Install, "acme-app", "v2.1.0", all, true, kNow, 5);
        QVERIFY2(built.command, built.error.c_str());
        QCOMPARE(QString::fromStdString(built.command->version), QString("2.1.0"));
        QCOMPARE(built.command->serial, kNow.toSecsSinceEpoch());   // clock beats a small last serial
        QVERIFY(built.command->issued < QtTime::toStd(kNow) && built.command->expires == QtTime::toStd(kNow.addDays(1)));
        QCOMPARE(PushPlanner::build(fleet::CommandAction::Install, "acme-app", "2.1.0", all, false, kNow, kNow.toSecsSinceEpoch() + 50).command->serial, kNow.toSecsSinceEpoch() + 51);
        QVERIFY(!PushPlanner::build(fleet::CommandAction::Install, "acme-app", "banana", all, false, kNow, 0).command);
        QVERIFY(!PushPlanner::build(fleet::CommandAction::Install, "", "1.0.0", all, false, kNow, 0).command);
        QVERIFY(!PushPlanner::build(fleet::CommandAction::CheckNow, {}, {}, PushTarget{}, false, kNow, 0).command);
        PushTarget many;
        for (int i = 0; i < 900; ++i) many.machines.push_back(QStringLiteral("%1").arg(i, 16, 16, QLatin1Char('0')).toStdString());
        const auto big = PushPlanner::build(fleet::CommandAction::CheckNow, {}, {}, many, false, kNow, 0);
        QVERIFY(!big.command);
        QVERIFY(big.error.find("groups") != std::string::npos);
    }

    void softwareAndRolloutHelpers()
    {
        const QJsonArray ms{machine("0123456789abcdef", "a", "Online", 1, 0, 0), machine("fedcba9876543210", "b", "Online", 1, 0, 0)};
        QJsonArray withVersions = ms;
        QJsonObject b = withVersions[1].toObject();
        b["products"] = QJsonArray{QJsonObject{{"product", "acme-app"}, {"installed", "1.9.0"}}};
        withVersions[1] = b;
        const auto products = SoftwarePage::summarize(withVersions);
        QCOMPARE(products.size(), 1);
        QCOMPARE(products[0].newest, QString("2.0.0"));
        QCOMPARE(products[0].behind, 1);
        QCOMPARE(products[0].versions.first().version, QString("2.0.0"));
        QCOMPARE(products[0].vendorMachines, 0);
        QJsonObject vb = withVersions[1].toObject();
        vb["products"] = QJsonArray{QJsonObject{{"product", "acme-app"}, {"installed", "1.9.0"}, {"delivery", "vendor"}}};
        withVersions[1] = vb;
        QCOMPARE(SoftwarePage::summarize(withVersions)[0].vendorMachines, 1);

        const auto cmd = [](int ok, int bad, int refused, bool expired = false) {
            return QJsonObject{{"applied", ok}, {"failed", bad}, {"refused", refused}, {"expired", expired}};
        };
        QVERIFY(!RolloutsPage::tripped(cmd(1, 1, 0)));          // only two answers
        QVERIFY(RolloutsPage::tripped(cmd(5, 2, 0)));           // 2 of 7
        QVERIFY(!RolloutsPage::tripped(cmd(9, 1, 0)));
        QVERIFY(!RolloutsPage::tripped(cmd(0, 0, 40)));         // refusals alone are not a failing update
        QCOMPARE(RolloutsPage::statusText(cmd(1, 0, 0, true)), QString("Expired"));
        QCOMPARE(RolloutsPage::statusText(cmd(5, 2, 0)), QString("High failure rate"));
    }

    void wizardGathersAChecksAndSigns()
    {
        QJsonObject other = machine("fedcba9876543210", "Front desk", "Online", 1, 0, 0);
        other["host_groups"] = QJsonArray{"office"};
        const QJsonArray ms{machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0), other};
        const auto keys = crypto::generateKeyPair();
        QTemporaryFile keyFile;
        QVERIFY(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();

        PushDialog dlg(ms, 7);
        dlg.preset(fleet::CommandAction::Install, "acme-app", "2.1.0");
        dlg.show();
        QVERIFY(dlg.button(QWizard::NextButton)->isEnabled());
        dlg.next();
        QVERIFY(dlg.preview()->text().startsWith("2 machines will receive it"));
        dlg.groupsRadio()->setChecked(true);
        QVERIFY(!dlg.button(QWizard::NextButton)->isEnabled());   // groups chosen: none yet
        dlg.groupList()->item(0)->setCheckState(Qt::Checked);
        QVERIFY(dlg.button(QWizard::NextButton)->isEnabled());
        QVERIFY2(dlg.preview()->text().startsWith("1 machine will receive it"), qPrintable(dlg.preview()->text()));
        dlg.next();
        QVERIFY(dlg.review()->text().contains("Install acme-app 2.1.0"));
        updraft::test::snap(&dlg, "fleet-4-push-review");
        dlg.button(QWizard::FinishButton)->click();                // no key yet
        QVERIFY(!dlg.problem()->text().isEmpty());
        QVERIFY(!dlg.command());
        dlg.keyEdit()->setText(keyFile.fileName());
        dlg.button(QWizard::FinishButton)->click();
        QVERIFY2(dlg.command(), qPrintable(dlg.problem()->text()));
        QCOMPARE(QtText::fromStd(dlg.command()->hostGroups), QStringList{"lab"});
        QVERIFY(dlg.command()->serial > 7);
        QVERIFY(dlg.command()->overrideWindow == dlg.overrideBox()->isChecked());
    }

    void aPushIsSignedRelayedAndShownAsARollout()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        QVERIFY2(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        const QString machineId = "0123456789abcdef";
        QVERIFY(post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[{"type":"state","machine":"%1","host_groups":["lab"],"products":[{"product":"acme-app","installed":"2.0.0","channel":"stable","install_mode":"auto"}]}]})").arg(machineId).toUtf8()));

        const auto keys = crypto::generateKeyPair();
        QTemporaryFile keyFile;
        QVERIFY(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();

        fleet_client::FleetClient client;
        ConsoleWindow w(&client);
        w.show();
        QVERIFY(client.setServer(base, "admin").isEmpty());
        client.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected() && w.software()->cards() == 1, 10000);

        PushTarget lab; lab.groups = {"lab"};
        const auto built = PushPlanner::build(fleet::CommandAction::Install, "acme-app", "2.1.0", lab, false, QDateTime::currentDateTimeUtc(), 0);
        QVERIFY(built.command);
        w.sendCommand(*built.command, QStringLiteral("/nonexistent/key"));
        QTRY_VERIFY_WITH_TIMEOUT(w.bannerFrame()->isVisible() && w.banner()->text().contains("Can't read"), 5000);   // refused locally, nothing sent
        QCOMPARE(w.rollouts()->table()->rowCount(), 0);

        w.sendCommand(*built.command, keyFile.fileName());
        QTRY_VERIFY_WITH_TIMEOUT(w.banner()->text().startsWith("Sent"), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(w.rollouts()->table()->rowCount(), 1, 10000);
        QVERIFY(w.rollouts()->table()->item(0, 0)->text().size() > 0);
        QCOMPARE(w.rollouts()->table()->item(0, 1)->text(), QString("Install acme-app 2.1.0"));
        QCOMPARE(w.rollouts()->table()->item(0, 2)->text(), QString("Groups: lab"));

        // what the machine would receive verifies against the publisher's public key, and only against it
        QNetworkRequest r(base.resolved(QUrl("/v1/report")));
        r.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray("application/json"));
        QNetworkReply *rep = nam.post(r, QStringLiteral(R"({"reports":[],"machine":"%1","host_groups":["lab"],"after":0})").arg(machineId).toUtf8());
        QEventLoop loop;
        QObject::connect(rep, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const QJsonArray delivered = QJsonDocument::fromJson(rep->readAll()).object().value("commands").toArray();
        rep->deleteLater();
        QCOMPARE(delivered.size(), 1);
        const QByteArray envelope = QJsonDocument(delivered[0].toObject()).toJson(QJsonDocument::Compact);
        const auto ctx = fleet::CommandContext{machineId.toStdString(), {"lab"}, base::Time::now(), 0};
        QVERIFY(fleet::CommandVerifier::verify(QtBytes::view(envelope), QtBytes::view(keys.publicKey.toBase64()), ctx).command.has_value());
        QVERIFY(!fleet::CommandVerifier::verify(QtBytes::view(envelope), QtBytes::view(crypto::generateKeyPair().publicKey.toBase64()), ctx).command.has_value());

        w.showPage(ConsoleWindow::SoftwareIdx);
        updraft::test::snap(&w, "fleet-5-software");
        w.showPage(ConsoleWindow::RolloutsIdx);
        updraft::test::snap(&w, "fleet-6-rollouts");
    }
    void ruleEditorBuildsOnlyValidRules()
    {
        const auto n = RuleEditorDialog::compose("disk", "10 GB free", "disk.free_gb", "ge", "10", "");
        QCOMPARE(n.value("value").toDouble(), 10.0);
        QVERIFY(!n.contains("host_group"));
        QCOMPARE(RuleEditorDialog::compose("a", "t", "agent.version", "version_ge", "1.0", "lab").value("value").toString(), QString("1.0"));   // stays text
        QCOMPARE(RuleEditorDialog::compose("a", "t", "os.encrypted", "eq", "true", "").value("value").toBool(), true);
        QVERIFY(!RuleEditorDialog::compose("a", "t", "agent.version", "present", "ignored", "").contains("value"));

        RuleEditorDialog dlg({"lab", "office"});
        dlg.show();
        QCOMPARE(dlg.groupBox()->count(), 3);
        dlg.idEdit()->setText("Bad Id!");
        dlg.titleEdit()->setText("x");
        dlg.factEdit()->setText("disk.free_gb");
        dlg.valueEdit()->setText("10");
        dlg.accept();
        QVERIFY(dlg.isVisible());                   // refused: the id is not valid
        QVERIFY(!dlg.problem()->text().isEmpty());
        dlg.idEdit()->setText("disk-space");
        dlg.accept();
        QVERIFY(!dlg.isVisible());
        QCOMPARE(dlg.rule().value("id").toString(), QString("disk-space"));

        QString why;
        QJsonArray rules = CompliancePage::withRule({}, dlg.rule(), false, &why);
        QCOMPARE(rules.size(), 1);
        QVERIFY(CompliancePage::withRule(rules, dlg.rule(), false, &why).isEmpty());   // duplicate id
        QVERIFY(why.contains("already"));
        QVERIFY(CompliancePage::withRule(rules, QJsonObject{{"id", "gone"}}, true, &why).isEmpty());
        QCOMPARE(CompliancePage::withoutRule(rules, "disk-space").size(), 0);
        QCOMPARE(CompliancePage::rateText(QJsonObject{{"pass", 3}, {"fail", 1}, {"unknown", 0}}), QString("75%"));
        QCOMPARE(CompliancePage::rateText(QJsonObject{}), QString("No data"));
    }

    void complianceRulesRoundTripThroughTheConsoleAndTheCli()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        QVERIFY2(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        QVERIFY(post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[{"type":"telemetry","machine":"0123456789abcdef","platform":"macos-arm64","agent":"1.2.0","label":"Build Mac","host_groups":["lab"],"facts":{"disk.free_gb":40}}]})").toUtf8()));
        QVERIFY(post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[{"type":"telemetry","machine":"fedcba9876543210","platform":"macos-arm64","agent":"1.2.0","label":"Front desk","host_groups":["office"],"facts":{"disk.free_gb":3}}]})").toUtf8()));

        fleet_client::FleetClient client;
        ConsoleWindow w(&client);
        w.show();
        QVERIFY(client.setServer(base, "admin").isEmpty());
        client.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected(), 10000);
        w.showPage(ConsoleWindow::ComplianceIdx);
        QTRY_VERIFY_WITH_TIMEOUT(w.compliance()->showingEmptyState(), 5000);
        updraft::test::snap(&w, "fleet-7-compliance-empty");

        w.saveRules(QJsonArray{RuleEditorDialog::compose("disk", "At least 10 GB free", "disk.free_gb", "ge", "10", "")});
        QTRY_VERIFY_WITH_TIMEOUT(w.banner()->text() == "Rules saved." && w.compliance()->rulesTable()->rowCount() == 1, 10000);
        QCOMPARE(w.rules().size(), 1);
        w.compliance()->rulesTable()->selectRow(0);
        QCOMPARE(w.compliance()->failingTable()->rowCount(), 1);
        QCOMPARE(w.compliance()->failingTable()->item(0, 0)->text(), QString("Front desk"));
        QVERIFY(w.compliance()->failingTable()->item(0, 1)->text().contains("disk.free_gb = 3"));
        QVERIFY(w.compliance()->fixButton()->isEnabled());
        updraft::test::snap(&w, "fleet-8-compliance");

        // a rule the server refuses is reported, and the list is unchanged
        w.saveRules(QJsonArray{QJsonObject{{"id", "BAD ID"}}});
        QTRY_VERIFY_WITH_TIMEOUT(w.banner()->text().contains("refused"), 10000);
        QCOMPARE(w.rules().size(), 1);

        // the CLI sees the same fleet; run it without blocking the in-process server
        const auto ctl = [&](const QStringList &args, QString *stdoutText = nullptr) {
            QProcess p;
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
        QCOMPARE(ctl({"machines"}, &text), 0);
        QVERIFY(text.contains("Build Mac") && text.contains("Front desk"));
        QCOMPARE(ctl({"compliance"}, &text), 0);
        QVERIFY(text.contains("disk: pass 1, fail 1"));
        QCOMPARE(ctl({"compliance", "--fail-on-noncompliant"}), 1);

        const auto keys = crypto::generateKeyPair();
        QTemporaryFile keyFile;
        QVERIFY(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        QCOMPARE(ctl({"push", "--action", "install", "--product", "acme-app", "--version", "2.1.0", "--all", "--key", keyFile.fileName()}), 0);
        QCOMPARE(ctl({"push", "--action", "install", "--product", "acme-app", "--version", "banana", "--all", "--key", keyFile.fileName()}), 2);
        QCOMPARE(ctl({"push", "--action", "check-now", "--key", keyFile.fileName()}), 2);                 // no target
        QCOMPARE(ctl({"push", "--action", "check-now", "--all", "--group", "lab", "--key", keyFile.fileName()}), 2);   // two targets
        QCOMPARE(ctl({"push", "--action", "check-now", "--group", "lab", "--key", "/nonexistent"}), 2);
        client.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(w.rollouts()->table()->rowCount(), 1, 10000);
        QCOMPARE(w.rollouts()->table()->item(0, 1)->text(), QString("Install acme-app 2.1.0"));
        QCOMPARE(w.rollouts()->table()->item(0, 2)->text(), QString("Everyone"));
        QCOMPARE(ctl({"push", "--action", "check-now", "--group", "lab", "--key", keyFile.fileName(), "--dry-run"}, &text), 0);
        QVERIFY(text.contains("payload"));
        client.refresh();
        QTest::qWait(300);
        QCOMPARE(w.rollouts()->table()->rowCount(), 1);   // a dry run sends nothing
    }
    void keyboardJumpsBetweenSectionsAndTheActivityLogRecords()
    {
        fleet_client::FleetClient client;
        ConsoleWindow w(&client);
        w.show();
        QCOMPARE(w.activity()->count(), 0);
        const auto press = [&](const QString &seq) {   // offscreen windows are never "active", so fire the action the shortcut is bound to
            for (QAction *a : w.actions()) if (a->shortcut() == QKeySequence(seq)) { a->trigger(); return true; }
            return false;
        };
        QVERIFY(press("Ctrl+2"));
        QCOMPARE(w.currentPage(), ConsoleWindow::MachinesIdx);
        QVERIFY(press("Ctrl+5"));
        QCOMPARE(w.currentPage(), ConsoleWindow::ComplianceIdx);
        QVERIFY(press("Ctrl+7"));
        QCOMPARE(w.currentPage(), ConsoleWindow::SettingsIdx);
        QVERIFY(press(QKeySequence(QKeySequence::Find).toString()));
        QCOMPARE(w.currentPage(), ConsoleWindow::MachinesIdx);
        QVERIFY(press(QKeySequence(QKeySequence::Refresh).toString()));
        w.showNotice("Rules saved.", ui_style::Tone::Success);
        w.showNotice("The server refused it.", ui_style::Tone::Danger);
        QCOMPARE(w.activity()->count(), 2);
        QVERIFY(w.activity()->list()->item(0)->text().contains("Problem · The server refused it."));   // newest first; never colour alone
        QVERIFY(w.activity()->list()->item(1)->text().contains("Done · Rules saved."));
    }

    void everyControlHasAnAccessibleNameAndTonesHaveContrast()
    {
        fleet_client::FleetClient client;
        ConsoleWindow w(&client);
        w.show();
        for (int i = 0; i < ConsoleWindow::PageCount; ++i) {
            w.showPage(ConsoleWindow::Page(i));
            for (auto *b : w.findChildren<QAbstractButton *>()) {
                if (!b->isVisibleTo(&w)) continue;
                const QString name = b->accessibleName().isEmpty() ? b->text() : b->accessibleName();
                QVERIFY2(!name.trimmed().isEmpty(), qPrintable(QStringLiteral("unnamed button on page %1: %2").arg(i).arg(b->metaObject()->className())));
            }
        }
        for (auto *t : w.findChildren<QAbstractItemView *>()) if (!qobject_cast<QHeaderView *>(t) && qstrcmp(t->metaObject()->className(), "QComboBoxListView") != 0) QVERIFY2(!t->accessibleName().isEmpty(), qPrintable(t->metaObject()->className()));

        for (auto *c : w.findChildren<QComboBox *>()) QVERIFY2(!c->accessibleName().isEmpty(), qPrintable(QStringLiteral("combo box %1 has no name").arg(c->currentText())));
        for (auto *e : w.findChildren<QLineEdit *>()) if (!e->placeholderText().isEmpty() || !e->accessibleName().isEmpty() || e->isVisibleTo(&w)) QVERIFY2(!e->accessibleName().isEmpty() || !e->placeholderText().isEmpty(), "unnamed text field");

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
                QVERIFY2(r >= 3.0, qPrintable(QStringLiteral("tone %1 on %2 window: %3:1").arg(int(tone)).arg(isDark ? "dark" : "light").arg(r)));
            }
            QVERIFY(ratio(ui_style::mutedText(p), p.color(QPalette::Window)) >= 3.0);
        }
    }
    void fleetMarkIsDistinctFromTheAgentMarkAtEverySize()
    {
        for (int px : {16, 24, 32, 48, 64, 128, 256}) {
            const QImage a = ui_style::brandMark(px).toImage(), f = ui_style::fleetMark(px).toImage();
            QCOMPARE(f.size(), QSize(px, px));
            QVERIFY(qAlpha(f.pixel(px / 2, px / 2)) > 0);          // painted
            QCOMPARE(qAlpha(f.pixel(0, 0)), 0);                    // rounded tile: corners stay clear
            QVERIFY(a != f);
        }
        QVERIFY(!ui_style::fleetIcon().availableSizes().isEmpty());
        ui::DockPolicy::windowVisible(true);                        // must not touch the Dock under the offscreen platform
        ui::DockPolicy::windowVisible(false);
    }
    void eventsComeOnlyFromChangesBetweenPolls()
    {
        const auto snap = [](const QJsonArray &ms, const QJsonObject &compliance = {}, const QJsonArray &commands = {}) { return FleetEvents::snapshot(ms, compliance, commands); };
        const QJsonArray up{machine("0123456789abcdef", "Build Mac", "Online", 1, 0, 0), machine("fedcba9876543210", "Front desk", "Online", 1, 0, 0)};
        QCOMPARE(FleetEvents::diff(snap(up), snap(up)).size(), 0);

        QJsonArray oneDown = up;                                   // one machine stops reporting
        oneDown[1] = machine("fedcba9876543210", "Front desk", "Offline", 1, 0, 0);
        auto ev = FleetEvents::diff(snap(up), snap(oneDown));
        QCOMPARE(ev.size(), 1);
        QCOMPARE(ev[0].title, QString("Front desk stopped reporting"));
        QCOMPARE(ev[0].category, QString("presence"));
        QCOMPARE(ev[0].action, QString("page:machines"));
        ev = FleetEvents::diff(snap(oneDown), snap(up));           // ...and comes back
        QCOMPARE(ev.size(), 1);
        QCOMPARE(ev[0].title, QString("Front desk is back online"));
        QCOMPARE(FleetEvents::diff(snap(oneDown), snap(oneDown)).size(), 0);   // staying down is not news

        QJsonArray many;                                           // a server outage should not become 12 banners
        QJsonArray manyDown;
        for (int i = 0; i < 12; ++i) {
            const QString id = QStringLiteral("%1000000000000000").arg(i, 2, 16, QLatin1Char('0'));
            many.append(machine(id, QStringLiteral("M%1").arg(i), "Online", 1, 0, 0));
            manyDown.append(machine(id, QStringLiteral("M%1").arg(i), "Stale", 1, 0, 0));
        }
        ev = FleetEvents::diff(snap(many), snap(manyDown));
        QCOMPARE(ev.size(), 1);
        QCOMPARE(ev[0].title, QString("12 machines stopped reporting"));
        QVERIFY(ev[0].body.contains("and 9 more"));

        QJsonArray extra = up;                                     // a machine seen for the first time raises nothing
        extra.append(machine("1111111122222222", "New one", "Offline", 0, 0, 0));
        QCOMPARE(FleetEvents::diff(snap(up), snap(extra)).size(), 0);

        const auto failing = [](const QStringList &ids) {
            QJsonArray f;
            for (const QString &id : ids) f.append(QJsonObject{{"machine", id}, {"evidence", "disk.free_gb = 3"}});
            return QJsonObject{{"rules", QJsonArray{QJsonObject{{"id", "disk"}, {"title", "10 GB free"}, {"failing", f}}}}};
        };
        ev = FleetEvents::diff(snap(up, failing({})), snap(up, failing({"fedcba9876543210"})));
        QCOMPARE(ev.size(), 1);
        QCOMPARE(ev[0].title, QString("Front desk fails “10 GB free”"));
        QCOMPARE(FleetEvents::diff(snap(up, failing({"fedcba9876543210"})), snap(up, failing({"fedcba9876543210"}))).size(), 0);   // still failing: not news
        QCOMPARE(FleetEvents::diff(snap(up, failing({"fedcba9876543210"})), snap(up, failing({}))).size(), 0);

        const auto cmd = [](int ok, int bad) { return QJsonArray{QJsonObject{{"id", "c1"}, {"action", "install"}, {"product", "acme-app"}, {"version", "2.1.0"}, {"applied", ok}, {"failed", bad}, {"refused", 0}}}; };
        ev = FleetEvents::diff(snap(up, {}, cmd(5, 1)), snap(up, {}, cmd(5, 3)));
        QCOMPARE(ev.size(), 1);
        QCOMPARE(ev[0].title, QString("Install acme-app 2.1.0 is failing"));
        QCOMPARE(ev[0].severity, notify::Severity::Critical);
        QCOMPARE(FleetEvents::diff(snap(up, {}, cmd(5, 3)), snap(up, {}, cmd(5, 4))).size(), 0);   // once only
    }

    void trayStatesAndTheirWords()
    {
        using S = FleetTray::State;
        QCOMPARE(FleetTray::stateFor(false, false, 0), S::NotConnected);
        QCOMPARE(FleetTray::stateFor(true, false, 3), S::Disconnected);   // can't tell: don't claim anything about machines
        QCOMPARE(FleetTray::stateFor(true, true, 0), S::Healthy);
        QCOMPARE(FleetTray::stateFor(true, true, 2), S::Attention);
        QVERIFY(FleetTray::tooltipFor(S::Attention, 2).contains("2 machine"));
        QVERIFY(FleetTray::tooltipFor(S::Disconnected, 0).contains("can't reach"));
        for (S st : {S::NotConnected, S::Disconnected, S::Healthy, S::Attention})
            for (bool mono : {false, true}) QVERIFY(!FleetTray::iconFor(st, mono).isNull());
        FleetTray tray;
        tray.setStatus(true, true, 2);
        QVERIFY(tray.attentionAction()->isEnabled());
        QVERIFY(tray.attentionAction()->text().contains("2 machine"));
        tray.setStatus(true, true, 0);
        QVERIFY(!tray.attentionAction()->isEnabled());
        for (QAction *a : tray.menu()->actions()) if (!a->isSeparator()) QVERIFY(!a->text().isEmpty());
    }

    void theWindowAnnouncesOnlyWhatChangesAfterTheBaseline()
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        FleetServer server(o);
        QString err;
        QVERIFY2(FleetServerTest::start(server, &err), qPrintable(err));
        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));
        QNetworkAccessManager nam;
        QVERIFY(post(nam, base.resolved(QUrl("/v1/report")), QStringLiteral(R"({"reports":[{"type":"telemetry","machine":"fedcba9876543210","platform":"macos-arm64","agent":"1.2.0","label":"Front desk","host_groups":["office"],"facts":{"disk.free_gb":3}}]})").toUtf8()));

        fleet_client::FleetClient client;
        ConsoleWindow w(&client);
        QSignalSpy raised(&w, &ConsoleWindow::notificationRaised);
        QSignalSpy status(&w, &ConsoleWindow::statusChanged);
        QVERIFY(client.setServer(base, "admin").isEmpty());
        client.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(client.connected() && w.machines()->model()->rowCount() == 1, 10000);
        QTest::qWait(200);
        QCOMPARE(raised.size(), 0);                    // how the fleet already was is not news
        QVERIFY(status.size() > 0);
        QCOMPARE(status.last()[1].toBool(), true);

        w.saveRules(QJsonArray{RuleEditorDialog::compose("disk", "10 GB free", "disk.free_gb", "ge", "10", "")});   // Front desk now fails a rule
        QTRY_VERIFY_WITH_TIMEOUT(raised.size() == 1, 10000);
        const auto n = raised.first().first().value<notify::Notification>();
        QCOMPARE(n.category, QString("compliance"));
        QVERIFY(n.title.contains("Front desk"));

        w.handleAction("page:rollouts");
        QCOMPARE(w.currentPage(), ConsoleWindow::RolloutsIdx);
        w.handleAction("page:nonsense");               // unknown actions are ignored
        QCOMPARE(w.currentPage(), ConsoleWindow::RolloutsIdx);
    }
    void agentTrayHasItsOwnCategoriesAndPreferencesThatStick()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("prefs.ini"), QSettings::IniFormat);
        client::AgentClient agent(QStringList{"updraft-test-no-such-socket"});
        ui::TrayController tray(&agent, &settings);
        QStringList ids;
        for (const auto &c : tray.notifier()->categories()) ids << c.id;
        QCOMPARE(ids, (QStringList{"updates", "problems", "agent"}));
        ui_style::NotificationPrefs prefs(tray.notifier());
        QVERIFY(prefs.categoryBox("problems")->isChecked());
        prefs.categoryBox("problems")->setChecked(false);
        QVERIFY(!tray.notifier()->enabled("problems"));
        prefs.muteBox()->setChecked(true);
        QVERIFY(tray.notifier()->muted());
        QVERIFY(!prefs.categoryBox("updates")->isEnabled());      // muted: the per-category switches are inert
        settings.sync();
        QSettings again(dir.filePath("prefs.ini"), QSettings::IniFormat);
        QVERIFY(again.value("notifications/muted").toBool());
        QVERIFY(!again.value("notifications/problems", true).toBool());
        QVERIFY(!tray.menu().actions().isEmpty());
        for (QAction *a : tray.menu().actions()) if (!a->isSeparator() && a->isVisible()) QVERIFY(!a->text().isEmpty());   // the elapsed-time line is hidden until a job runs
    }
    void ruleTextIsHighlightedFromTheSchemaAndErrorsAreMarked()
    {
        const auto spans = RuleHighlighter::classify("rule r \"T\": disk.free >= 10 GB and product.acme.ready exists # note");
        QList<RuleToken> kinds;
        for (const RuleSpan &sp : spans) kinds << sp.kind;
        const QList<RuleToken> want{RuleToken::Keyword, RuleToken::Plain, RuleToken::String, RuleToken::Punct,
                                    RuleToken::Object, RuleToken::Punct, RuleToken::Field, RuleToken::Operator, RuleToken::Number, RuleToken::Unit,
                                    RuleToken::Keyword, RuleToken::Object, RuleToken::Punct, RuleToken::Name, RuleToken::Punct, RuleToken::Field, RuleToken::Keyword, RuleToken::Comment};
        QCOMPARE(kinds, want);

        RuleTextEdit edit;
        edit.setPlainText("rule r: dsk.free >= 10 GB");
        QVERIFY(!edit.highlighter()->diagnostics().empty());
        QVERIFY(edit.problemSummary().startsWith("Line 1, column 9"));
        edit.highlighter()->rehighlight();
        bool underlined = false;
        for (const QTextLayout::FormatRange &f : edit.document()->firstBlock().layout()->formats())
            underlined = underlined || f.format.underlineStyle() == QTextCharFormat::WaveUnderline;
        QVERIFY(underlined);                                        // the rejected part is underlined
        edit.setPlainText("rule r: disk.free >= 10 GB");
        QVERIFY(edit.problemSummary().isEmpty());
        edit.highlighter()->rehighlight();
        for (const QTextLayout::FormatRange &f : edit.document()->firstBlock().layout()->formats())
            QVERIFY(f.format.underlineStyle() != QTextCharFormat::WaveUnderline);

        edit.setPlainText("rule r: disk.free >= 10 ");               // completion offers the units for a size
        QTextCursor c = edit.textCursor();
        c.movePosition(QTextCursor::End);
        edit.setTextCursor(c);
        edit.showCompletions(true);
        QCOMPARE(edit.completer()->completionModel()->rowCount(), 5);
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
        QCOMPARE(dlg.textEdit()->toPlainText(), QString("rule r \"Plenty\": disk.free >= 10 GB"));

        dlg.textEdit()->setPlainText("rule r \"Plenty\": disk.free >= 20 GB");
        dlg.tabs()->setCurrentIndex(0);
        QCOMPARE(dlg.tabs()->currentIndex(), 0);
        QCOMPARE(dlg.valueEdit()->text(), QString("20"));

        dlg.tabs()->setCurrentIndex(1);                              // several conditions cannot go back to the form
        dlg.textEdit()->setPlainText("rule r \"Plenty\": disk.free >= 20 GB and os.kernel exists");
        dlg.tabs()->setCurrentIndex(0);
        QCOMPARE(dlg.tabs()->currentIndex(), 1);
        QVERIFY(dlg.textStatus()->text().contains("several conditions"));

        dlg.accept();                                 // saving from the text tab: one compiled rule
        QVERIFY(dlg.rule().contains("expr"));
        QCOMPARE(dlg.rule().value("id").toString(), QString("r"));
    }

    void ruleEditorRefusesBadTextAndRenamingAnExistingRule()
    {
        RuleEditorDialog dlg({});
        dlg.tabs()->setCurrentIndex(1);
        dlg.textEdit()->setPlainText("rule r \"T\": disk.free >= 10");   // a size needs its unit
        dlg.accept();
        QVERIFY(dlg.rule().isEmpty());
        QVERIFY(dlg.textStatus()->text().contains("expected a unit"));

        RuleEditorDialog existing({});
        existing.setRule({{"id", "keep"}, {"title", "T"}, {"fact", "disk.free_gb"}, {"op", "ge"}, {"value", 1}});
        existing.tabs()->setCurrentIndex(1);
        QCOMPARE(existing.textEdit()->toPlainText(), QString("rule keep \"T\": disk.free >= 1 GB"));
        existing.textEdit()->setPlainText("rule other \"T\": disk.free >= 1 GB");
        existing.accept();
        QVERIFY(existing.rule().isEmpty());
        QVERIFY(existing.textStatus()->text().contains("can't change"));

        RuleEditorDialog tree({});
        tree.setRule({{"id", "t"}, {"title", "T"}, {"expr", QJsonObject{{"any", QJsonArray{QJsonObject{{"fact", "os.kernel"}, {"op", "present"}}, QJsonObject{{"fact", "disk.free_gb"}, {"op", "ge"}, {"value", 1}}}}}}});
        QCOMPARE(tree.tabs()->currentIndex(), 1);
        QVERIFY(!tree.tabs()->isTabEnabled(0));
        QCOMPARE(tree.textEdit()->toPlainText(), QString("rule t \"T\": os.kernel exists or disk.free >= 1 GB"));

        RuleEditorDialog shot({});
        shot.tabs()->setCurrentIndex(1);
        shot.textEdit()->setPlainText("# every lab Mac must be current\nrule agent-current \"Agent is current\" for group \"lab\":\n  agent.version >= 1.2.0 and not os.kernl startswith \"20.\"\nrule disk \"10 GB free\": disk.free >= 10 GB");
        shot.show();
        updraft::test::snap(&shot, "fleet-rule-text");
    }
};

Q_DECLARE_METATYPE(updraft::notify::Notification)
QTEST_MAIN(TstFleetUi)
#include "tst_fleet_ui.moc"
