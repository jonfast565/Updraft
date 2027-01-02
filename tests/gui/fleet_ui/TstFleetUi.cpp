// What the fleet console is made of, without its window: models, the planner, words, news and the tray.
#include "../../../libs/fleet_server/src/FleetServer.h"
#include "../support/FleetServerTest.h"
#include "../support/Me.h"
#include "../support/QtTestUtil.h"
#include "../support/Snap.h"
#include "support/AdminSession.h"
#include "support/Fetch.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/Wait.h"
#include "updraft/catalog_ui/ProductList.h"
#include "updraft/code_edit/ScriptHighlighter.h"
#include "updraft/console_core/ApprovedScripts.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/FleetEvents.h"
#include "updraft/console_core/FleetHealth.h"
#include "updraft/console_core/MachineOrders.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/console_core/ScriptOrigin.h"
#include "updraft/fleet_forms/AnsiText.h"
#include "updraft/fleet_forms/JobControls.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/RemovedText.h"
#include "updraft/fleet_forms/ResultText.h"
#include "updraft/fleet_forms/RuleForm.h"
#include "updraft/fleet_forms/RuleHighlighter.h"
#include "updraft/fleet_forms/RuleSpan.h"
#include "updraft/fleet_forms/RuleToken.h"
#include "updraft/fleet_forms/SentCommand.h"
#include "updraft/fleet_forms/VmFacts.h"
#include "updraft/fleet_ui/FleetTray.h"
#include "updraft/fleet_ui/MachineFilterModel.h"
#include "updraft/fleet_ui/SecurityFacts.h"
#include "updraft/qt_convert/QtTime.h"
#include "updraft/quick_style/Palette.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/rule_lang/Unit.h"
#include "updraft/ui/TrayController.h"
#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/TrayMenu.h"

#include <QApplication>
#include <QDate>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextBlock>
#include <QTextLayout>
#include <QTime>
#include <QTimeZone>

#include <cmath>

using namespace updraft;
using code_edit::ScriptHighlighter;
using updraft::code_edit::ScriptSpan;
using updraft::code_edit::ScriptToken;
using namespace updraft::fleet_ui;

namespace
{

const QDateTime kNow(QDate(2026, 12, 18), QTime(12, 0), QTimeZone::UTC);

QJsonObject machine(const QString& id, const QString& label, const QString& presence, int pass, int fail, int unknown,
                    const QString& seen = {})
{
    return
    {
        { "id", id },
        { "label", label },
        { "platform", "macos-arm64" },
        { "agent", "0.1.0" },
        { "presence", presence },
        { "last_seen", seen.isEmpty() ? kNow.addSecs(-120).toString(Qt::ISODate) : seen },
        { "host_groups", QJsonArray{ "lab" } },
        { "products", QJsonArray{ QJsonObject{ { "product", "acme-app" }, { "installed", "2.0.0" } } } },
        {
            "compliance",
            QJsonObject
            {
                { "pass", pass },
                { "fail", fail },
                { "unknown", unknown },
                { "rate", pass + fail + unknown ? double(pass) / (pass + fail + unknown) : -1.0 }
            }
        }
    };
}

QPalette darkPalette()
{
    QPalette palette;

    palette.setColor(QPalette::Window, QColor(0x1e, 0x1e, 0x1e));
    palette.setColor(QPalette::WindowText, QColor(0xef, 0xef, 0xef));
    palette.setColor(QPalette::Base, QColor(0x19, 0x19, 0x19));
    palette.setColor(QPalette::AlternateBase, QColor(0x22, 0x22, 0x22));
    palette.setColor(QPalette::Text, QColor(0xef, 0xef, 0xef));
    palette.setColor(QPalette::Button, QColor(0x2a, 0x2a, 0x2a));
    palette.setColor(QPalette::ButtonText, QColor(0xef, 0xef, 0xef));
    palette.setColor(QPalette::Highlight, QColor(0x33, 0x8c, 0xed));
    palette.setColor(QPalette::PlaceholderText, QColor(0x9c, 0x9c, 0x9c));
    return palette;
}

}

class TstFleetUi : public QObject
{
public:
    void modelShowsNamesTonesAndTimes()
    {
        MachinesModel model;

        model.setMachines(
        {
            machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0),
            machine("fedcba9876543210", "", "Stale", 1, 1, 0), machine("aaaaaaaabbbbbbbb", "", "Offline", 0, 0, 2)
        });
        UPDRAFT_COMPARE(model.index(0, MachinesModel::Name).data().toString(), QString("Build Mac"));
        UPDRAFT_COMPARE(model.index(1, MachinesModel::Name).data().toString(),
                        QString("Machine fedcba98")); // no label: short id
        UPDRAFT_COMPARE(model.index(0, MachinesModel::Status).data(MachinesModel::ToneRole).toInt(),
                        int(ui_style::Tone::Success));
        UPDRAFT_COMPARE(model.index(1, MachinesModel::Status).data(MachinesModel::ToneRole).toInt(),
                        int(ui_style::Tone::Warning));
        UPDRAFT_COMPARE(model.index(2, MachinesModel::Status).data(MachinesModel::ToneRole).toInt(),
                        int(ui_style::Tone::Danger));
        UPDRAFT_COMPARE(model.index(0, MachinesModel::Compliance).data().toString(), QString("100%"));
        UPDRAFT_COMPARE(model.index(1, MachinesModel::Compliance).data(MachinesModel::ToneRole).toInt(),
                        int(ui_style::Tone::Danger));
        UPDRAFT_COMPARE(model.index(2, MachinesModel::Compliance).data().toString(),
                        QString("Unknown")); // nothing failed, nothing could be checked
        UPDRAFT_COMPARE(model.index(0, MachinesModel::Software).data().toString(), QString("acme-app 2.0.0"));
        UPDRAFT_COMPARE(model.rowOfId("fedcba9876543210"), 1);
        UPDRAFT_COMPARE(MachinesModel::relativeTime(kNow.addSecs(-10), kNow), QString("Just now"));
        UPDRAFT_COMPARE(MachinesModel::relativeTime(kNow.addSecs(-5 * 60), kNow), QString("5 min ago"));
        UPDRAFT_COMPARE(MachinesModel::relativeTime(kNow.addSecs(-3 * 3600), kNow), QString("3 h ago"));
        UPDRAFT_COMPARE(MachinesModel::relativeTime(kNow.addDays(-3), kNow), QString("3 d ago"));
        UPDRAFT_COMPARE(MachinesModel::relativeTime(QDateTime(), kNow), QString("Never"));
    }

    void filterCombinesSearchStatusAndGroup()
    {
        MachinesModel model;
        QJsonObject other = machine("fedcba9876543210", "Front desk", "Stale", 1, 0, 0);
        other["host_groups"] = QJsonArray{ "office" };

        model.setMachines({ machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0), other });

        MachineFilterModel machineFilterModel;

        machineFilterModel.setSourceModel(&model);
        UPDRAFT_COMPARE(machineFilterModel.rowCount(), 2);
        machineFilterModel.setText("build");
        UPDRAFT_COMPARE(machineFilterModel.rowCount(), 1);
        machineFilterModel.setText("fedcba"); // by id prefix too
        UPDRAFT_COMPARE(machineFilterModel.rowCount(), 1);
        machineFilterModel.setText({});
        machineFilterModel.setPresence("Stale");
        UPDRAFT_COMPARE(machineFilterModel.rowCount(), 1);
        machineFilterModel.setGroup("lab");
        UPDRAFT_COMPARE(machineFilterModel.rowCount(), 0);
        machineFilterModel.setPresence({});
        machineFilterModel.setGroup("office");
        UPDRAFT_COMPARE(machineFilterModel.rowCount(), 1);
    }

    void attentionIsRankedAndCounted()
    {
        const QJsonArray ms
        {
            machine("00000000aaaaaaaa", "ok", "Online", 2, 0, 0),
            machine("00000000bbbbbbbb", "failing", "Online", 1, 1, 0),
            machine("00000000cccccccc", "stale", "Stale", 2, 0, 0, kNow.addDays(-1).toString(Qt::ISODate)),
            machine("00000000dddddddd", "gone", "Offline", 2, 0, 0, kNow.addDays(-9).toString(Qt::ISODate)),
            machine("00000000eeeeeeee", "unknown", "Online", 1, 0, 1)
        };

        const auto rows = FleetHealth::attention(ms, kNow);

        UPDRAFT_COMPARE(rows.size(), 4);
        UPDRAFT_COMPARE(rows[0].name, QString("gone")); // offline first, then stale, failing, unknown
        UPDRAFT_COMPARE(rows[1].name, QString("stale"));
        UPDRAFT_COMPARE(rows[2].name, QString("failing"));
        UPDRAFT_COMPARE(rows[3].name, QString("unknown"));
        REQUIRE(rows[0].reason.contains("9 d ago"));
        UPDRAFT_COMPARE(FleetHealth::attention(ms, kNow, 2).size(), 2);
        UPDRAFT_COMPARE(FleetHealth::compliantMachines(ms),
                        3); // ok, stale and gone pass every rule (presence is separate)
    }

    void plannerCountsWhoGetsWhat()
    {
        QJsonObject offline = machine("aaaaaaaabbbbbbbb", "Old box", "Offline", 1, 0, 0);
        QJsonObject current = machine("fedcba9876543210", "Current", "Online", 1, 0, 0);

        current["products"] = QJsonArray
        {
            QJsonObject{ { "product", "acme-app" }, { "installed", "2.1.0" } }
        };

        QJsonObject other = machine("1111111122222222", "Other app", "Online", 1, 0, 0);

        other["products"] = QJsonArray
        {
            QJsonObject{ { "product", "tool" }, { "installed", "1.0.0" } }
        };

        const QJsonArray ms{ machine("0123456789abcdef", "Build Mac", "Online", 2, 0, 0), current, offline, other };
        PushTarget all;
        all.all = true;
        const auto plan = PushPlanner::plan(ms, fleet::CommandAction::Install, "acme-app", "2.1.0", all);

        UPDRAFT_COMPARE(plan.receive, QStringList{ "0123456789abcdef" });
        UPDRAFT_COMPARE(plan.waiting, QStringList{ "aaaaaaaabbbbbbbb" });
        UPDRAFT_COMPARE(plan.skipped.size(), 2);
        UPDRAFT_COMPARE(plan.skipped[0].reason, QString("Already on 2.1.0"));
        UPDRAFT_COMPARE(plan.skipped[1].reason, QString("Doesn't run acme-app"));
        REQUIRE(PushPlanner::summary(plan).startsWith("1 machine will receive it"));

        PushTarget groups;
        groups.groups = { "nowhere" };

        UPDRAFT_COMPARE(PushPlanner::plan(ms, fleet::CommandAction::CheckNow, {}, {}, groups).matched(), 0);
        UPDRAFT_COMPARE(PushPlanner::plan(ms, fleet::CommandAction::CheckNow, {}, {}, all).receive.size(),
                        3); // no product needed
        UPDRAFT_COMPARE(PushPlanner::groups(ms), QStringList{ "lab" });
        UPDRAFT_COMPARE(PushPlanner::products(ms), (QStringList{ "acme-app", "tool" }));
    }

    // Two Windows machines and a Linux one, as the server lists them.
    void whatMachinesReportIsOffered()
    {
        using Op = fleet::Packages::Op;

        const auto product = [](const char* installed)
        {
            return QJsonArray{ QJsonObject{ { "product", "acme" }, { "installed", installed } } };
        };

        const QJsonArray ms
        {
            QJsonObject
            {
                { "id", "m1" },
                { "products", product("1.10.0") },
                {
                    "facts",
                    QJsonObject
                    {
                        { "os.updates_waiting", "KB5030001,KB5030002" },
                        { "collect.lists", "app logs" },
                        { "disk.free_gb", 41.5 }
                    }
                }
            },
            QJsonObject
            {
                { "id", "m2" },
                { "products", product("1.9.0") },
                {
                    "facts",
                    QJsonObject
                    {
                        { "os.updates_held", "KB5030002,KB5030009" },
                        { "os.updates_waiting", "none" }
                    }
                }
            },
            QJsonObject
            {
                { "id", "m3" },
                {
                    "facts",
                    QJsonObject
                    {
                        { "package.openssl.version", "3.0" },
                        { "package.htop.state", "absent" },
                        { "collect.lists", "logs" },
                        { "security.firewall", "on" }
                    }
                }
            }
        };

        UPDRAFT_COMPARE(PushPlanner::versions(ms, "acme"), QStringList({ "1.10.0", "1.9.0" }));
        UPDRAFT_COMPARE(PushPlanner::versions(ms, "other"), QStringList());
        UPDRAFT_COMPARE(PushPlanner::packageChoices(ms, Op::Install), QStringList({ "htop", "openssl" }));
        UPDRAFT_COMPARE(PushPlanner::packageChoices(ms, Op::ReleaseUpdates), QStringList({ "KB5030002", "KB5030009" }));
        UPDRAFT_COMPARE(PushPlanner::packageChoices(ms, Op::HoldUpdates),
                        QStringList({ "KB5030002", "KB5030009", "KB5030001" }));
        UPDRAFT_COMPARE(PushPlanner::factWords(ms, "collect.lists"), QStringList({ "app", "logs" }));
    }

    void builtCommandsAreSerialisedAndChecked()
    {
        PushTarget all;
        all.all = true;
        const auto built = PushPlanner::build(fleet::CommandAction::Install, "acme-app", "v2.1.0", all, true, kNow, 5);

        REQUIRE_MESSAGE(built.command, built.error.c_str());
        UPDRAFT_COMPARE(QString::fromStdString(built.command->version), QString("2.1.0"));
        UPDRAFT_COMPARE(built.command->serial, kNow.toSecsSinceEpoch()); // clock beats a small last serial
        REQUIRE(
            (built.command->issued < QtTime::toStd(kNow) && built.command->expires == QtTime::toStd(kNow.addDays(1))));
        UPDRAFT_COMPARE(PushPlanner::build(fleet::CommandAction::Install, "acme-app", "2.1.0", all, false, kNow,
                                           kNow.toSecsSinceEpoch() + 50)
                            .command->serial,
                        kNow.toSecsSinceEpoch() + 51);
        REQUIRE(!PushPlanner::build(fleet::CommandAction::Install, "acme-app", "banana", all, false, kNow, 0).command);
        REQUIRE(!PushPlanner::build(fleet::CommandAction::Install, "", "1.0.0", all, false, kNow, 0).command);
        REQUIRE(!PushPlanner::build(fleet::CommandAction::CheckNow, {}, {}, PushTarget{}, false, kNow, 0).command);

        PushTarget many;

        for (int i = 0; i < 900; ++i)
        {
            many.machines.push_back(QStringLiteral("%1").arg(i, 16, 16, QLatin1Char('0')).toStdString());
        }

        const auto big = PushPlanner::build(fleet::CommandAction::CheckNow, {}, {}, many, false, kNow, 0);

        REQUIRE(!big.command);
        REQUIRE(big.error.find("groups") != std::string::npos);
    }

    void softwareAndRolloutHelpers()
    {
        const QJsonArray ms
        {
            machine("0123456789abcdef", "a", "Online", 1, 0, 0), machine("fedcba9876543210", "b", "Online", 1, 0, 0)
        };

        QJsonArray withVersions = ms;
        QJsonObject withVersion = withVersions[1].toObject();

        withVersion["products"] = QJsonArray
        {
            QJsonObject{ { "product", "acme-app" }, { "installed", "1.9.0" } }
        };

        withVersions[1] = withVersion;

        const auto products = ProductList::of(withVersions);

        UPDRAFT_COMPARE(products.size(), 1);
        UPDRAFT_COMPARE(products[0].newest, QString("2.0.0"));
        UPDRAFT_COMPARE(products[0].behind, 1);
        UPDRAFT_COMPARE(products[0].versions.first().version, QString("2.0.0"));
        UPDRAFT_COMPARE(products[0].vendorMachines, 0);

        QJsonObject vb = withVersions[1].toObject();

        vb["products"] =
            QJsonArray
        {
            QJsonObject{ { "product", "acme-app" }, { "installed", "1.9.0" }, { "delivery", "vendor" } }
        };

        withVersions[1] = vb;
        UPDRAFT_COMPARE(ProductList::of(withVersions)[0].vendorMachines, 1);

        const auto has = [](const char* id, const char* version, const char* channel)
        {
            return QJsonObject
            {
                { "id", id },
                {
                    "products",
                    QJsonArray{ QJsonObject{ { "product", "a" }, { "installed", version }, { "channel", channel } } }
                }
            };
        };

        const QJsonArray mixed
        {
            has("new", "2.0.0", "beta"), has("old", "1.0.0", "beta"), has("stable", "1.9.0", "stable"),
            has("none", "", "beta"), has("odd", "x", "beta")
        };

        UPDRAFT_COMPARE(ProductList::of(mixed)[0].late,
                        QStringList{ "old" }); // not who is on another channel, or doesn't have it
        UPDRAFT_COMPARE(ProductList::of(mixed)[0].behind, 1);
        UPDRAFT_COMPARE(ProductList::of(QJsonArray{ has("odd", "x", "beta"), has("none", "", "beta") })[0].behind, 0);

        const auto cmd = [](int ok, int bad, int refused, bool expired = false)
        {
            return QJsonObject{ { "applied", ok }, { "failed", bad }, { "refused", refused }, { "expired", expired } };
        };

        REQUIRE(!SentCommand::tripped(cmd(1, 1, 0))); // only two answers
        REQUIRE(SentCommand::tripped(cmd(5, 2, 0)));  // 2 of 7
        REQUIRE(!SentCommand::tripped(cmd(9, 1, 0)));
        REQUIRE(!SentCommand::tripped(cmd(0, 0, 40))); // refusals alone are not a failing update
    }

    // What a table says instead of showing a value it doesn't know, in the console's own words whatever a server hands
    // on.
    void securityFactsAreShownInWords()
    {
        using O = QJsonObject;

        UPDRAFT_COMPARE(SecurityFacts::describe("security.disk_encryption", O{ { "security.disk_encryption", "off" } }),
                        QString("Off"));
        UPDRAFT_COMPARE(
            SecurityFacts::describe("security.secure_boot", O
            {
                { "security.secure_boot", "unknown" },
                { "security.secure_boot.reason", "unsupported" }
            }),
            QString("Unknown (no way to ask here)"));
        UPDRAFT_COMPARE(SecurityFacts::describe(
                            "security.sip", O{ { "security.sip", "unknown" }, { "security.sip.reason", "custom" } }),
                        QString("Unknown (custom setup)"));
        UPDRAFT_COMPARE(SecurityFacts::describe("security.firewall", O
        {
            { "security.firewall", "unknown" },
            { "security.firewall.reason", "permission" }
        }),
                        QString("Unknown (no permission)"));
        UPDRAFT_COMPARE(SecurityFacts::describe("security.gatekeeper", O{ { "security.firewall", "on" } }),
                        QString("Not reported"));
        UPDRAFT_COMPARE(SecurityFacts::describe("os.updates_pending", O{ { "os.updates_pending", 0 } }),
                        QString("None waiting"));
        UPDRAFT_COMPARE(SecurityFacts::describe("os.updates_pending", O{ { "os.updates_pending", 3 } }),
                        QString("3 waiting"));
        UPDRAFT_COMPARE(SecurityFacts::describe("os.reboot_pending", O{ { "os.reboot_pending", "no" } }),
                        QString("Not needed"));
        UPDRAFT_COMPARE(SecurityFacts::describe("os.reboot_pending", O{ { "os.reboot_pending", "yes" } }),
                        QString("Needed"));
        UPDRAFT_COMPARE(SecurityFacts::describe("os.last_boot", O{ { "os.last_boot", 262800 } }),
                        QString("3 days before report"));
        UPDRAFT_COMPARE(SecurityFacts::describe("os.last_boot", O{ { "os.last_boot", 30 } }),
                        QString("Just before report"));
        UPDRAFT_COMPARE(SecurityFacts::describe("security.firewall", O{ { "security.firewall", "<b>on</b>" } }),
                        QString("Unknown"));
        UPDRAFT_COMPARE(SecurityFacts::describe("os.last_boot", O{ { "os.last_boot", -4 } }), QString("Unknown"));
        UPDRAFT_COMPARE(SecurityFacts::describe("security.firewall", O
        {
            { "security.firewall", "unknown" },
            { "security.firewall.reason", "<i>x</i>" }
        }),
                        QString("Unknown"));
    }

    // The server's copy is never believed over what this console signed.
    void aScriptSaysWhoseTextItIs()
    {
        const QString bash = "echo $CACHE\n";

        const auto answer = [](const char* body)
        {
            return QJsonObject{ { "script", QJsonObject{ { "interpreter", "bash" }, { "body", body } } } };
        };

        const ApprovedScripts::Entry mine
        {
            "bash",
            bash
        };

        UPDRAFT_COMPARE(ScriptOrigin::of(answer("echo $CACHE\n"), mine), ScriptOrigin::Source::Console);
        UPDRAFT_COMPARE(ScriptOrigin::of(answer("rm -rf /\n"), mine), ScriptOrigin::Source::Mismatch);
        UPDRAFT_COMPARE(ScriptOrigin::of(answer("rm -rf /\n"), std::nullopt), ScriptOrigin::Source::Server);
        UPDRAFT_COMPARE(ScriptOrigin::of({}, std::nullopt), ScriptOrigin::Source::None);

        fleet::Script whole =
            ScriptOrigin::script(answer("echo $CACHE\n")["script"].toObject()); // its arguments were signed too
        ApprovedScripts all;

        all.remember("cmd-1", whole);
        UPDRAFT_COMPARE(ScriptOrigin::of(answer("echo $CACHE\n"), all.find("cmd-1")), ScriptOrigin::Source::Console);
        whole.args = { "--force" };
        all.remember("cmd-1", whole);
        UPDRAFT_COMPARE(ScriptOrigin::of(answer("echo $CACHE\n"), all.find("cmd-1")), ScriptOrigin::Source::Mismatch);
        REQUIRE(!all.find("cmd-2"));
        REQUIRE(ScriptDesk::originOf("cmd-1", ScriptOrigin::Source::Server).contains("read them before you run it"));
        REQUIRE(ScriptOrigin::text(ScriptOrigin::Source::Server).contains("cannot verify"));
        REQUIRE(ScriptOrigin::text(ScriptOrigin::Source::Mismatch).contains("differs"));
    }

    void removedDataReadsAsRemoved()
    {
        const auto removed = [](const QJsonObject& why)
        {
            return QJsonObject{ { "removed", why } };
        };

        UPDRAFT_COMPARE(
            RemovedText::note(removed({ { "at", "2026-12-21T12:00:00Z" }, { "reason", "age" }, { "days", 30 } }),
                              "The output"),
            QString("The output was removed after 30 days."));
        UPDRAFT_COMPARE(
            RemovedText::note(
                removed({ { "at", "2026-12-21T12:00:00Z" }, { "reason", "cap" }, { "cap_bytes", 2147483648.0 } }),
                "The output"),
            QString("The output was removed to keep stored output under 2.00 GiB."));
        UPDRAFT_COMPARE(RemovedText::note({}, "The output"), QString());
    }

    // Which controls a job offers follows what its machine last said; the agent has the last word.
    void jobAndVmControlsFollowWhatTheMachineSaid()
    {
        using O = QJsonObject;

        const auto ok = [](const JobControls::Allowed& a, bool stop, bool pause, bool resume)
        {
            return a.stop == stop && a.pause == pause && a.resume == resume;
        };

        REQUIRE(ok(JobControls::of(O{ { "action", "run-script" }, { "code", "started" } }), true, true, false));
        REQUIRE(ok(JobControls::of(O{ { "action", "run-script" }, { "code", "paused" } }), true, false, true));
        REQUIRE(ok(JobControls::of(O{ { "action", "fetch" }, { "code", "queued" } }), true, true, false));
        REQUIRE(ok(JobControls::of(O{ { "action", "install" }, { "code", "" }, { "install", "paused" } }), true, false,
                   true));
        REQUIRE(ok(JobControls::of(O{ { "action", "install" }, { "install", "rolledback" } }), false, false, false));
        REQUIRE(ok(JobControls::of(O{ { "action", "run-script" }, { "final", true } }), false, false, false));
        REQUIRE(ok(JobControls::of(O{ { "action", "run-script" }, { "outcome", "refused" }, { "code", "busy" } }),
                   false, false, false));
        REQUIRE(ok(JobControls::of(O{ { "action", "packages" }, { "code", "queued" } }), true, true, false));
        REQUIRE(ok(JobControls::of(O{ { "action", "packages" }, { "code", "started" } }), false, false, false));
        REQUIRE(
            JobControls::of(O{ { "action", "packages" }, { "code", "started" } }).note.contains("only while it waits"));
        REQUIRE(ok(JobControls::of(O{ { "action", "vm" }, { "code", "started" } }), false, false, false));
        REQUIRE(ok(JobControls::of(O{ { "action", "netboot" } }), false, false, false));
        REQUIRE(ok(JobControls::of({}), false, false, false));

        // a refusal carries only a code: the console says it in words
        const O unsupported
        {
            {
                "action",
                "vm"
            },
            {
                "outcome",
                "refused"
            },
            {
                "code",
                "snapshots-unsupported"
            },
            {
                "final",
                true
            }
        };

        UPDRAFT_COMPARE(ResultText::outcome(unsupported), QString("Refused (snapshots-unsupported)"));
        REQUIRE(
            ResultText::reason(unsupported).startsWith("Snapshots work on VMware Fusion, libvirt and Proxmox VE only"));
        REQUIRE(JobControls::of(unsupported).note.contains("work on VMware Fusion, libvirt and Proxmox VE only"));
        REQUIRE(ResultText::reason(O{ { "outcome", "refused" }, { "code", "busy" } }).isEmpty());

        const auto vm = [](const VmFacts::Allowed& a)
        {
            return QString("%1%2%3%4").arg(a.start).arg(a.stop).arg(a.suspend).arg(a.resume);
        };

        UPDRAFT_COMPARE(vm(VmFacts::allowed("started")), QString("0110"));
        UPDRAFT_COMPARE(vm(VmFacts::allowed("stopped")), QString("1000"));
        UPDRAFT_COMPARE(vm(VmFacts::allowed("suspended")), QString("1001"));
        UPDRAFT_COMPARE(vm(VmFacts::allowed("")), QString("1111")); // not known: the hypervisor answers
        UPDRAFT_COMPARE(
            VmFacts::vmsOf(O{ { "vm.lab01", "suspended" }, { "vms.count", 1 }, { "cpu.percent", 3 } }).size(),
            qsizetype(1));

        const auto kept =
            VmFacts::vmsOf(O{ { "vm.xp", "adopted" }, { "vm.ci", "started" }, { "vms.permanent", "xp" } });

        REQUIRE((!kept[0].permanent && VmFacts::allowed(kept[0]).keep && !VmFacts::allowed(kept[0]).release));
        REQUIRE((kept[1].permanent && !VmFacts::allowed(kept[1]).keep && VmFacts::allowed(kept[1]).release));
        UPDRAFT_COMPARE(ResultText::outcome(O{ { "outcome", "applied" }, { "code", "paused" } }), QString("Paused"));
        UPDRAFT_COMPARE(ResultText::install("paused"), QString("Paused"));

        const auto built = MachineOrders::jobCommand(fleet::JobControl::Op::Pause, "cmd-1", { "0123456789abcdef" }, 5);

        REQUIRE(built.command);
        UPDRAFT_COMPARE(built.command->machines, (std::vector<std::string>{ "0123456789abcdef" }));
        REQUIRE(built.command->serial > 5);
        REQUIRE(!MachineOrders::vmCommand(fleet::VmEntry::Op::Create, { "lab01" }, "0123456789abcdef", 0).command);
    }

    // The snapshot facts as the panel reads them: what is not known is said, and odd values are never shown as facts.
    void snapshotFactsAreReadStrictly()
    {
        using O = QJsonObject;

        const O facts
        {
            {
                "vm.lab01",
                "started"
            },
            {
                "vmsnaps.lab01",
                "3"
            },
            {
                "vmsnap.lab01.old",
                "2026-12-01T10:00:00Z 100 without"
            },
            {
                "vmsnap.lab01.new",
                "2026-12-21T10:00:00Z 2048 with"
            },
            {
                "vmsnap.lab01.odd",
                "yesterday lots maybe"
            },
            {
                "vmsnap.lab01.Bad Name",
                "? ? ?"
            },
            {
                "vmsnap.lab011.x",
                "? ? ?"
            }
        };

        UPDRAFT_COMPARE(VmFacts::vmsOf(facts).size(), qsizetype(1)); // snapshots are no VMs

        const auto list = VmFacts::snapshotsOf(facts, "lab01");

        REQUIRE(list.size() == 3);
        UPDRAFT_COMPARE(list[0].name + list[1].name + list[2].name, QString("newoldodd"));
        UPDRAFT_COMPARE(list[0].bytes, qint64(2048));
        UPDRAFT_COMPARE(list[0].memory, QString("with"));
        REQUIRE((list[2].time.isEmpty() && list[2].bytes == -1 && list[2].memory.isEmpty()));
        REQUIRE(VmFacts::snapshotsOf(facts, "").isEmpty());
        REQUIRE(VmFacts::snapshotNote("unknown", 0).contains("are unknown"));
        REQUIRE(VmFacts::snapshotNote("", 0).contains("are unknown"));
        REQUIRE(VmFacts::snapshotNote("unsupported", 0).contains("VMware Fusion, libvirt and Proxmox VE only"));
        REQUIRE(VmFacts::snapshotNote("off", 0).contains("owner"));
        REQUIRE(VmFacts::snapshotNote("3", 2).contains("1 more are not listed"));
    }

    // The script colouring: one table of rules per language, the soonest match wins, strings and comments hide what is
    // inside them.
    void scriptsAreColouredForTheirInterpreter()
    {
        using T = ScriptToken;

        const auto kinds = [](const QString& interpreter, const QString& text, int line = 0)
        {
            QList<QPair<QString, ScriptToken>> out;

            const QString parts = text.split('\n').at(line);
            const auto all = ScriptHighlighter::classify(interpreter, text);
            for (const ScriptSpan& s : all.at(line))
            {
                out.append({ parts.mid(s.offset, s.length), s.kind });
            }

            return out;
        };

        using Pairs = QList<QPair<QString, ScriptToken>>;

        UPDRAFT_COMPARE(kinds("bash", "if [ -f \"$HOME/x\" ]; then # go"), (Pairs
        {
            { "if", T::Keyword },
            { "[", T::Operator },
            { "\"$HOME/x\"", T::String },
            { "]", T::Operator },
            { ";", T::Operator },
            { "then", T::Keyword },
            { "# go", T::Comment }
        }));
        UPDRAFT_COMPARE(kinds("sh", "echo \"a # b\" # real").size(), 3); // the # inside the string is not a comment
        UPDRAFT_COMPARE(kinds("sh", "echo \"a # b\" # real").at(2),
                        (QPair<QString, ScriptToken>{ "# real", T::Comment }));
        UPDRAFT_COMPARE(kinds("sh", "n=${#list[@]} x=$1").at(0),
                        (QPair<QString, ScriptToken>{ "=", T::Operator })); // ${#...} is a variable, not a comment
        UPDRAFT_COMPARE(kinds("zsh", "#!/bin/zsh").at(0), (QPair<QString, ScriptToken>{ "#!/bin/zsh", T::Comment }));
        UPDRAFT_COMPARE(kinds("powershell", "Get-Item $env:TEMP -Force | Out-Null").mid(0, 3),
                        (Pairs{ { "Get-Item", T::Builtin }, { "$env:TEMP", T::Variable }, { "-Force", T::Name } }));
        UPDRAFT_COMPARE(kinds("pwsh", "if ($x -eq 'a''b') { exit 1 }").at(1),
                        (QPair<QString, ScriptToken>{ "$x", T::Variable }));
        UPDRAFT_COMPARE(kinds("pwsh", "if ($x -eq 'a''b') { exit 1 }").at(2),
                        (QPair<QString, ScriptToken>{ "-eq", T::Operator }));
        UPDRAFT_COMPARE(kinds("pwsh", "if ($x -eq 'a''b') { exit 1 }").at(3),
                        (QPair<QString, ScriptToken>{ "'a''b'", T::String }));
        UPDRAFT_COMPARE(kinds("cmd", "REM nothing here").at(0),
                        (QPair<QString, ScriptToken>{ "REM nothing here", T::Comment }));
        UPDRAFT_COMPARE(kinds("cmd", "if exist %TEMP%\\x goto :done").mid(0, 3),
                        (Pairs{ { "if", T::Keyword }, { "exist", T::Keyword }, { "%TEMP%", T::Variable } }));
        UPDRAFT_COMPARE(kinds("cmd", ":done").at(0), (QPair<QString, ScriptToken>{ ":done", T::Name }));
        UPDRAFT_COMPARE(kinds("python3", "def f(x): return 42  # n").at(0),
                        (QPair<QString, ScriptToken>{ "def", T::Keyword }));
        UPDRAFT_COMPARE(ScriptHighlighter::classify("unknown-shell", "echo hi").at(0).size(), 0); // no rules, no colour
        REQUIRE(fleet::ScriptLexer::forInterpreter("sh") == fleet::ScriptLexer::forInterpreter("zsh"));
        REQUIRE(fleet::ScriptLexer::forInterpreter("powershell") != fleet::ScriptLexer::forInterpreter("cmd"));

        // PowerShell's <# #> block carries over lines
        const auto lines = ScriptHighlighter::classify("powershell", "<# one\nstill a comment #> Write-Host 'x'");

        UPDRAFT_COMPARE(lines.at(0), (QList<ScriptSpan>{ { 0, 6, T::Comment } }));
        UPDRAFT_COMPARE(lines.at(1).at(0), (ScriptSpan
        {
            0,
            18,
            T::Comment
        }));
        UPDRAFT_COMPARE(lines.at(1).at(1).kind, T::Builtin);

        // the highlighter paints it on a real document, in both palettes, and follows the interpreter
        QTextDocument doc("if true; then echo \"hi\"; fi\n");
        ScriptHighlighter highlighter(&doc);

        highlighter.setInterpreter("bash");

        const auto formats = doc.firstBlock().layout()->formats();

        REQUIRE(!formats.isEmpty());
        REQUIRE(formats.first().format.foreground().color() != QColor());
        UPDRAFT_COMPARE(highlighter.interpreter(), QString("bash"));
        highlighter.setInterpreter("nothing");
        REQUIRE(doc.firstBlock().layout()->formats().isEmpty());

        QPalette dark = darkPalette();
        const QPalette light(QColor(0xef, 0xef, 0xef),
                             Qt::white); // not the default one: that is dark when the computer is

        REQUIRE(ScriptHighlighter::formatFor(T::Keyword, dark).foreground().color() !=
                ScriptHighlighter::formatFor(T::Keyword, light).foreground().color());
    }

    void ruleTextIsHighlightedFromTheSchema()
    {
        const auto spans =
            RuleHighlighter::classify("rule r \"T\": disk.free >= 10 GB and product.acme.ready exists # note");
        QList<RuleToken> kinds;

        for (const RuleSpan& sp : spans)
        {
            kinds << sp.kind;
        }

        const QList<RuleToken> want
        {
            RuleToken::Keyword, RuleToken::Plain, RuleToken::String, RuleToken::Punct, RuleToken::Object,
            RuleToken::Punct, RuleToken::Field, RuleToken::Operator, RuleToken::Number, RuleToken::Unit,
            RuleToken::Keyword, RuleToken::Object, RuleToken::Punct, RuleToken::Name, RuleToken::Punct,
            RuleToken::Field, RuleToken::Keyword, RuleToken::Comment
        };

        UPDRAFT_COMPARE(kinds, want);

        QList<RuleToken> posture;

        for (const RuleSpan& sp : RuleHighlighter::classify("security.firewall == \"on\""))
        {
            posture << sp.kind;
        }

        UPDRAFT_COMPARE(posture, (QList<RuleToken>
        {
            RuleToken::Object, RuleToken::Punct, RuleToken::Field, RuleToken::Operator, RuleToken::String
        }));
    }

    void tonesHaveContrast()
    {
        const auto luminance = [](const QColor& c)
        {
            const auto lin = [](double v)
            {
                return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
            };

            return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
        };

        const auto ratio = [&](const QColor& a, const QColor& b)
        {
            const double x = luminance(a);
            const double y = luminance(b);

            return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
        };

        const QPalette light = qApp->palette();
        QPalette dark = darkPalette();
        for (const QPalette& pal : { light, dark })
        {
            const bool isDark = ui_style::isDark(pal);
            QPalette palette = pal;

            if (!isDark)
            {
                palette.setColor(QPalette::Window, QColor(0xef, 0xef, 0xef));
                palette.setColor(QPalette::WindowText, Qt::black);
            }

            for (auto tone : { ui_style::Tone::Success, ui_style::Tone::Warning, ui_style::Tone::Danger })
            {
                const double currentRatio = ratio(ui_style::toneColor(tone, palette), palette.color(QPalette::Window));

                REQUIRE_MESSAGE(currentRatio >= 3.0, qPrintable(QStringLiteral("tone %1 on %2 window: %3:1")
                                                                    .arg(int(tone))
                                                                    .arg(isDark ? "dark" : "light")
                                                                    .arg(currentRatio)));
            }

            REQUIRE(ratio(ui_style::mutedText(palette), palette.color(QPalette::Window)) >= 3.0);
        }
    }

    void fleetMarkIsDistinctFromTheAgentMarkAtEverySize()
    {
        for (int px : { 16, 24, 32, 48, 64, 128, 256 })
        {
            const QImage image = ui_style::brandMark(px).toImage();
            const QImage otherImage = ui_style::fleetMark(px).toImage();

            UPDRAFT_COMPARE(otherImage.size(), QSize(px, px));
            REQUIRE(qAlpha(otherImage.pixel(px / 2, px / 2)) > 0); // painted
            UPDRAFT_COMPARE(qAlpha(otherImage.pixel(0, 0)), 0);    // rounded tile: corners stay clear
            REQUIRE(image != otherImage);
        }

        REQUIRE(!ui_style::fleetIcon().availableSizes().isEmpty());
    }

    void eventsComeOnlyFromChangesBetweenPolls()
    {
        const auto snap = [](const QJsonArray& ms, const QJsonObject& compliance = {}, const QJsonArray& commands = {})
        {
            return FleetEvents::snapshot(ms, compliance, commands);
        };

        const QJsonArray up
        {
            machine("0123456789abcdef", "Build Mac", "Online", 1, 0, 0),
            machine("fedcba9876543210", "Front desk", "Online", 1, 0, 0)
        };

        UPDRAFT_COMPARE(FleetEvents::diff(snap(up), snap(up)).size(), 0);

        QJsonArray oneDown = up; // one machine stops reporting
        oneDown[1] = machine("fedcba9876543210", "Front desk", "Offline", 1, 0, 0);
        auto ev = FleetEvents::diff(snap(up), snap(oneDown));

        UPDRAFT_COMPARE(ev.size(), 1);
        UPDRAFT_COMPARE(ev[0].title, QString("Front desk stopped reporting"));
        UPDRAFT_COMPARE(ev[0].category, QString("presence"));
        UPDRAFT_COMPARE(ev[0].action, QString("page:machines"));
        ev = FleetEvents::diff(snap(oneDown), snap(up)); // ...and comes back
        UPDRAFT_COMPARE(ev.size(), 1);
        UPDRAFT_COMPARE(ev[0].title, QString("Front desk is back online"));
        UPDRAFT_COMPARE(FleetEvents::diff(snap(oneDown), snap(oneDown)).size(), 0); // staying down is not news

        QJsonArray many; // a server outage should not become 12 banners
        QJsonArray manyDown;

        for (int i = 0; i < 12; ++i)
        {
            const QString id = QStringLiteral("%1000000000000000").arg(i, 2, 16, QLatin1Char('0'));

            many.append(machine(id, QStringLiteral("M%1").arg(i), "Online", 1, 0, 0));
            manyDown.append(machine(id, QStringLiteral("M%1").arg(i), "Stale", 1, 0, 0));
        }

        ev = FleetEvents::diff(snap(many), snap(manyDown));
        UPDRAFT_COMPARE(ev.size(), 1);
        UPDRAFT_COMPARE(ev[0].title, QString("12 machines stopped reporting"));
        REQUIRE(ev[0].body.contains("and 9 more"));

        QJsonArray extra = up; // a machine seen for the first time raises nothing

        extra.append(machine("1111111122222222", "New one", "Offline", 0, 0, 0));
        UPDRAFT_COMPARE(FleetEvents::diff(snap(up), snap(extra)).size(), 0);

        const auto failing = [](const QStringList& ids)
        {
            QJsonArray object;

            for (const QString& id : ids)
            {
                object.append(QJsonObject{ { "machine", id }, { "evidence", "disk.free_gb = 3" } });
            }

            return QJsonObject
            {
                {
                    "rules",
                    QJsonArray{ QJsonObject{ { "id", "disk" }, { "title", "10 GB free" }, { "failing", object } } }
                }
            };
        };

        ev = FleetEvents::diff(snap(up, failing({})), snap(up, failing({ "fedcba9876543210" })));
        UPDRAFT_COMPARE(ev.size(), 1);
        UPDRAFT_COMPARE(ev[0].title, QString("Front desk fails “10 GB free”"));
        UPDRAFT_COMPARE(
            FleetEvents::diff(snap(up, failing({ "fedcba9876543210" })), snap(up, failing({ "fedcba9876543210" })))
                .size(),
            0); // still failing: not news
        UPDRAFT_COMPARE(FleetEvents::diff(snap(up, failing({ "fedcba9876543210" })), snap(up, failing({}))).size(), 0);

        const auto cmd = [](int ok, int bad)
        {
            return QJsonArray
            {
                QJsonObject
                {
                    { "id", "c1" },
                    { "action", "install" },
                    { "product", "acme-app" },
                    { "version", "2.1.0" },
                    { "applied", ok },
                    { "failed", bad },
                    { "refused", 0 }
                }
            };
        };

        ev = FleetEvents::diff(snap(up, {}, cmd(5, 1)), snap(up, {}, cmd(5, 3)));
        UPDRAFT_COMPARE(ev.size(), 1);
        UPDRAFT_COMPARE(ev[0].title, QString("Install acme-app 2.1.0 is failing"));
        UPDRAFT_COMPARE(ev[0].severity, notify::Severity::Critical);
        UPDRAFT_COMPARE(FleetEvents::diff(snap(up, {}, cmd(5, 3)), snap(up, {}, cmd(5, 4))).size(), 0); // once only
    }

    void trayStatesAndTheirWords()
    {
        using S = FleetTray::State;

        UPDRAFT_COMPARE(FleetTray::stateFor(false, false, 0), S::NotConnected);
        UPDRAFT_COMPARE(FleetTray::stateFor(true, false, 3),
                        S::Disconnected); // can't tell: don't claim anything about machines
        UPDRAFT_COMPARE(FleetTray::stateFor(true, true, 0), S::Healthy);
        UPDRAFT_COMPARE(FleetTray::stateFor(true, true, 2), S::Attention);
        REQUIRE(FleetTray::tooltipFor(S::Attention, 2).contains("2 machine"));
        REQUIRE(FleetTray::tooltipFor(S::Disconnected, 0).contains("can't reach"));

        for (S st : { S::NotConnected, S::Disconnected, S::Healthy, S::Attention })
        {
            for (bool mono : { false, true })
            {
                REQUIRE(!FleetTray::iconFor(st, mono).isNull());
            }
        }

        // Side by side in a menu bar, where only the shape shows: no state of one looks like any state of the other.
        for (S st : { S::NotConnected, S::Disconnected, S::Healthy, S::Attention })
        {
            const QImage console = FleetTray::iconFor(st, true).pixmap(64).toImage();

            UPDRAFT_COMPARE(qAlpha(console.pixel(22, 54)), 0); // between two machines
            REQUIRE(qAlpha(console.pixel(12, 54)) > 0);
            UPDRAFT_COMPARE(qAlpha(console.pixel(32, 23)), 0); // the state's glyph is cut out of the tile
        }

        using A = client::TrayState;

        for (A st : { A::Idle, A::UpdateAvailable, A::Working, A::Checking, A::Paused, A::Error, A::Offline })
        {
            REQUIRE(qAlpha(ui::iconFor(st, true).pixmap(64).toImage().pixel(22, 54)) > 0);
        }

        FleetTray tray;

        tray.setStatus(true, true, 2);
        REQUIRE(tray.attentionAction()->isEnabled());
        REQUIRE(tray.attentionAction()->text().contains("2 machine"));
        tray.setStatus(true, true, 0);
        REQUIRE(!tray.attentionAction()->isEnabled());

        for (QAction* a : tray.menu()->actions())
        {
            if (!a->isSeparator())
            {
                REQUIRE(!a->text().isEmpty());
            }
        }

        REQUIRE((tray.sendAction()->isEnabled() && !tray.signInAction()->isVisible()));

        QSignalSpy pages(&tray, &FleetTray::pageRequested);

        for (QAction* a : tray.menu()->actions())
        {
            if (a->text() == u"Machines")
            {
                a->trigger();
            }
        }

        UPDRAFT_COMPARE(pages.size(), 1);
        UPDRAFT_COMPARE(pages.at(0).at(0).toString(), QString("page:machines"));
        ::updraft::test::snap(tray.menu(), "fleet-tray-menu");
        tray.setStatus(false, false, 0);
        REQUIRE((!tray.sendAction()->isEnabled() && tray.signInAction()->isVisible() &&
                 !tray.attentionAction()->isVisible()));
    }

    // A click opens the menu, not the window as well: on a Mac that got in the way of the menu.
    void aClickOnTheTrayOpensItsMenu()
    {
        using ui_style::TrayMenu;
        using A = TrayMenu::Answer;

        for (const auto r : { QSystemTrayIcon::Trigger, QSystemTrayIcon::DoubleClick, QSystemTrayIcon::Context })
        {
            UPDRAFT_COMPARE(int(TrayMenu::answer(r, "cocoa")), int(A::Nothing)); // it does it by itself
        }

        for (const char* system : { "windows", "xcb" })
        {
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

    void agentTrayHasItsOwnCategoriesAndPreferencesThatStick()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("prefs.ini"), QSettings::IniFormat);
        ui::QtAgentClient agent(QStringList{ "updraft-test-no-such-socket" });
        ui::TrayController tray(&agent, &settings);
        QStringList ids;

        for (const auto& c : tray.notifier()->categories())
        {
            ids << c.id;
        }

        UPDRAFT_COMPARE(ids,
                        (QStringList{ "updates", "problems", "agent", "desktop", "rights", "messages", "restart" }));
        tray.notifier()->setEnabled("problems", false);
        tray.notifier()->setMuted(true);
        REQUIRE((!tray.notifier()->enabled("problems") && tray.notifier()->muted()));
        settings.sync();

        QSettings again(dir.filePath("prefs.ini"), QSettings::IniFormat);

        REQUIRE(again.value("notifications/muted").toBool());
        REQUIRE(!again.value("notifications/problems", true).toBool());
        REQUIRE(!tray.menu().actions().isEmpty());

        for (QAction* a : tray.menu().actions())
        {
            if (!a->isSeparator() && a->isVisible())
            {
                REQUIRE(!a->text().isEmpty()); // the elapsed-time line is hidden until a job runs
            }
        }
    }

    // The rule the console wrote, as updraftctl sees it; and what it signs is in the same list.
    void theCliSeesTheSameFleet()
    {
        FleetServer::Options options;
        options.http.port = 0;
        FleetServer server(options);
        QString err;

        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));

        const QUrl base(QStringLiteral("http://127.0.0.1:%1").arg(server.port()));

        for (const char* m :
             {
                 R"("0123456789abcdef","label":"Build Mac","host_groups":["lab"],"facts":{"disk.free_gb":40})",
                 R"("fedcba9876543210","label":"Front desk","host_groups":["office"],"facts":{"disk.free_gb":3})"
             })
        {
            UPDRAFT_COMPARE(
                test::Fetch::run(
                    "POST", base.toString().toStdString() + "/v1/report", "",
                    R"({"reports":[{"type":"telemetry","platform":"macos-arm64","agent":"1.2.0","machine":)" +
                        std::string(m) + "}]}")
                    .status,
                200);
        }

        QtFleetClient client;
        ConsoleCore core(&client);

        REQUIRE(client.setSession(base, ::updraft::test::AdminSession::get()).isEmpty());
        client.refresh();
        UPDRAFT_TRY(client.connected(), 10000);

        QStringList said;

        const auto onNotice = [&](const QString& t)
        {
            said << t;
        };

        QObject::connect(&core, &ConsoleCore::notice, &core, onNotice);
        core.saveRules(QJsonArray{ RuleForm::compose("disk", "At least 10 GB free", "disk.free_gb", "ge", "10", "") });
        UPDRAFT_TRY(said.contains("Rules saved."), 10000);
        core.saveRules(QJsonArray{ QJsonObject{ { "id", "BAD ID" } } }); // refused, and the list is unchanged
        UPDRAFT_TRY(said.last().contains("refused"), 10000);

        // run without blocking the in-process server
        const ::updraft::test::Me keys;
        const QTemporaryDir known;
        base::Environment told;

        keys.fleet.tell(known.path().toStdString(), &told);

        const auto ctl = [&](const QStringList& args, QString* stdoutText = nullptr)
        {
            QProcess process;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();

            for (const char* name : { "UPDRAFT_ROOT", "UPDRAFT_TRUST" })
            {
                env.insert(name, QString::fromStdString(told.value(name)));
            }

            process.setProcessEnvironment(env);
            process.setProgram(UPDRAFTCTL_EXE);
            process.setArguments(QStringList{ "fleet" } + args + QStringList{ "--server", base.toString() });

            QEventLoop loop;

            QObject::connect(&process, &QProcess::finished, &loop, &QEventLoop::quit);
            process.start();
            loop.exec();

            if (stdoutText)
            {
                *stdoutText = QString::fromUtf8(process.readAllStandardOutput());
            }

            return process.exitCode();
        };

        QString text;

        UPDRAFT_COMPARE(ctl({ "machines" }, &text), 0);
        REQUIRE((text.contains("Build Mac") && text.contains("Front desk")));
        UPDRAFT_COMPARE(ctl({ "compliance" }, &text), 0);
        REQUIRE(text.contains("disk: pass 1, fail 1"));
        UPDRAFT_COMPARE(ctl({ "compliance", "--fail-on-noncompliant" }), 1);

        QTemporaryFile keyFile;

        REQUIRE(keyFile.open());
        keyFile.write(keys.secretKey.toBase64());
        keyFile.flush();
        UPDRAFT_COMPARE(ctl(
        {
            "push", "--action", "install", "--product", "acme-app", "--version", "2.1.0", "--all", "--key",
            keyFile.fileName()
        }),
                        0);
        UPDRAFT_COMPARE(ctl(
        {
            "push", "--action", "install", "--product", "acme-app", "--version", "banana", "--all", "--key",
            keyFile.fileName()
        }),
                        2);
        UPDRAFT_COMPARE(ctl({ "push", "--action", "check-now", "--key", keyFile.fileName() }), 2); // no target
        UPDRAFT_COMPARE(
            ctl({ "push", "--action", "check-now", "--all", "--group", "lab", "--key", keyFile.fileName() }),
            2); // two targets
        UPDRAFT_COMPARE(ctl({ "push", "--action", "check-now", "--group", "lab", "--key", "/nonexistent" }), 2);
        client.refresh();
        UPDRAFT_TRY_COMPARE(int(client.commands().size()), 1, 10000);
        UPDRAFT_COMPARE(SentCommand::describe(client.commands().first().toObject()), QString("Install acme-app 2.1.0"));
        UPDRAFT_COMPARE(
            ctl({ "push", "--action", "check-now", "--group", "lab", "--key", keyFile.fileName(), "--dry-run" }, &text),
            0);
        REQUIRE(text.contains("payload"));
        client.refresh();
        test::Wait::wait(300);
        UPDRAFT_COMPARE(int(client.commands().size()), 1); // a dry run sends nothing
    }

    void whatWasPrintedForATerminal()
    {
        using Run = AnsiText::Run;

        const auto read = [](const QString& s)
        {
            return AnsiText().take(s);
        };

        UPDRAFT_COMPARE(read("\x1b[34m==>\x1b[0m \x1b[1mPouring z3\x1b[0m\n"),
                        (QList<Run>{ { "==>", 4 }, { " " }, { "Pouring z3", -1, true }, { "\n" } }));
        UPDRAFT_COMPARE(read("\x1b[1;91mE\x1b[22;39mF\x1b[38;5;2mG\x1b[38;2;1;2;3mH\x1b[mI"),
                        (QList<Run>{ { "E", 1, true }, { "F" }, { "G", 2 }, { "HI" } }));

        // a line written again, and an ordinary end of a line
        UPDRAFT_COMPARE(read("10%\r20%\r\nend"), (QList<Run>{ { "10%" }, { "20%\nend", -1, false, true } }));

        // titles, links, moves, bells and marks that turn text around are left out; a string does not swallow the next
        // line
        UPDRAFT_COMPARE(read(QString::fromUtf8("a\x1b]0;title\x07"
                                               "b\x1b]8;;http://x\x1b\\c\x1b[2Kd\x1b(Be\x07\x08"
                                               "f\u202Eg\u009B31mh")),
                        (QList<Run>{ { "abcdefg" }, { "h", 1 } }));
        UPDRAFT_COMPARE(read("\x1b]0;never ends\nnext"), (QList<Run>{ { "\nnext" } }));

        AnsiText cut; // a sequence in two pieces, and the colour goes on

        UPDRAFT_COMPARE(cut.take("x\x1b[3"), (QList<Run>{ { "x" } }));
        UPDRAFT_COMPARE(cut.take("2my"), (QList<Run>{ { "y", 2 } }));
        UPDRAFT_COMPARE(cut.take("z"), (QList<Run>{ { "z", 2 } }));

        for (const bool dark : { false, true })
        {
            quick_style::Theme::instance()->force(dark);

            for (const QColor& c : quick_style::Theme::instance()->terminal())
            {
                REQUIRE(quick_style::Palette::contrast(c, quick_style::Theme::instance()->ground()) >= 4.5);
            }
        }

        quick_style::Theme::instance()->force(std::nullopt);
    }
};

UPDRAFT_CASE(TstFleetUi, modelShowsNamesTonesAndTimes)
UPDRAFT_CASE(TstFleetUi, filterCombinesSearchStatusAndGroup)
UPDRAFT_CASE(TstFleetUi, attentionIsRankedAndCounted)
UPDRAFT_CASE(TstFleetUi, plannerCountsWhoGetsWhat)
UPDRAFT_CASE(TstFleetUi, whatMachinesReportIsOffered)
UPDRAFT_CASE(TstFleetUi, builtCommandsAreSerialisedAndChecked)
UPDRAFT_CASE(TstFleetUi, softwareAndRolloutHelpers)
UPDRAFT_CASE(TstFleetUi, securityFactsAreShownInWords)
UPDRAFT_CASE(TstFleetUi, aScriptSaysWhoseTextItIs)
UPDRAFT_CASE(TstFleetUi, removedDataReadsAsRemoved)
UPDRAFT_CASE(TstFleetUi, jobAndVmControlsFollowWhatTheMachineSaid)
UPDRAFT_CASE(TstFleetUi, snapshotFactsAreReadStrictly)
UPDRAFT_CASE(TstFleetUi, scriptsAreColouredForTheirInterpreter)
UPDRAFT_CASE(TstFleetUi, ruleTextIsHighlightedFromTheSchema)
UPDRAFT_CASE(TstFleetUi, tonesHaveContrast)
UPDRAFT_CASE(TstFleetUi, fleetMarkIsDistinctFromTheAgentMarkAtEverySize)
UPDRAFT_CASE(TstFleetUi, eventsComeOnlyFromChangesBetweenPolls)
UPDRAFT_CASE(TstFleetUi, trayStatesAndTheirWords)
UPDRAFT_CASE(TstFleetUi, aClickOnTheTrayOpensItsMenu)
UPDRAFT_CASE(TstFleetUi, agentTrayHasItsOwnCategoriesAndPreferencesThatStick)
UPDRAFT_CASE(TstFleetUi, theCliSeesTheSameFleet)
UPDRAFT_CASE(TstFleetUi, whatWasPrintedForATerminal)
