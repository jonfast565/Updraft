// The console without a window, against a real in-process fleet server: what is signed on the click and what is asked
// about first, with which key, what two people sign, who can read a script, and what is told. A stand-in answers for
// the person, and nothing is signed when nobody can be asked. The key store is in memory, and says it lasts.
#include "../support/QtTestUtil.h"
#include "ConsoleCoreWorld.h"
#include "Ring.h"
#include "support/AdminSession.h"
#include "support/LyingServer.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/SealedScripts.h"
#include "support/Test.h"
#include "support/TestHttpServer.h"
#include "support/ThisComputer.h"
#include "support/Wait.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/DraftWatcher.h"
#include "updraft/console_core/FleetEvents.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/console_core/MachineOrders.h"
#include "updraft/console_core/PendingWatcher.h"
#include "updraft/console_core/PushAgain.h"
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet_forms/ApproverText.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/Recent.h"
#include "updraft/fleet_forms/RuleForm.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/ActivityDesk.h"
#include "updraft/fleet_ui/ReviewDesk.h"
#include "updraft/fleet_ui/RunRules.h"
#include "updraft/fleet_ui/VmCopy.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/packager_ui/KeyModel.h"

#include <QDir>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;
using base::Crypto;
using base::Json;
using certs::EnrolledMachine;
using fleet::CommandAction;
using keys::KeyRef;
using keys::KeyRing;
using JobOp = fleet::JobControl::Op;
using Standing = EnrolledMachine::Standing;
using VmOp = fleet::VmEntry::Op;

namespace
{

const QString kOther = "fedcba9876543210";

EnrolledMachine joined(const std::string& id, Standing s, const std::string& name = {},
                       const std::string& key = Crypto::generateKeyPair().publicKey)
{
    EnrolledMachine machine;
    machine.machine = id;
    machine.key = key;
    machine.access = "open";
    machine.standing = s;
    machine.name = name;

    if (machine.believed())
    {
        machine.keys = { key };
    }

    return machine;
}

}

class TstConsoleCore : public QObject
{
public:
    void harmlessWorkGoesOnTheClick()
    {
        Ring ring;

        ring.save();

        ConsoleCoreWorld world;

        world.vouched(ring);

        int n = 0;

        const auto goes = [&](const std::function<void()>& f)
        {
            world.said.clear();
            f();
            UPDRAFT_TRY(!world.said.isEmpty(), 10000);
            REQUIRE_MESSAGE(world.heard("Sent"), qPrintable(world.said.join('|')));
            UPDRAFT_COMPARE(world.sent(), ++n);
            REQUIRE_MESSAGE(world.asked.isEmpty(), qPrintable(world.asked.join('|')));
        };

        const auto resumeVm = [&]
        {
            world.vm(VmOp::Resume, "lab01");
        };

        goes(resumeVm);

        const auto startVm = [&]
        {
            world.vm(VmOp::Start, "lab01");
        };

        goes(startVm);

        const auto suspendVm = [&]
        {
            world.vm(VmOp::Suspend, "lab02");
        };

        goes(suspendVm);

        const auto makeSnapshot = [&]
        {
            world.vm(VmOp::Snapshot, "lab02", "before-3");
        };

        goes(makeSnapshot);

        for (const auto op : { JobOp::Pause, JobOp::Resume })
        {
            const auto stopJob = [&]
            {
                world.core.sender()->requestControl(
                    MachineOrders::jobCommand(op, "cmd-1a2b3c4d5e6f7a8b", { ConsoleCoreWorld::kId }, world.next()),
                    "Pause it.");
            };

            goes(stopJob);
        }

        const auto askPicture = [&]
        {
            world.core.orders()->requestPicture(ConsoleCoreWorld::kId, "lab02");
        };

        goes(askPicture);                      // last: it counts its own serial
        UPDRAFT_COMPARE(ring.store->reads, 0); // held since it was saved
    }

    void theRestIsStillAskedAbout()
    {
        Ring ring;

        ring.save();

        ConsoleCoreWorld world;

        world.vm(VmOp::Stop, "lab02");
        world.vm(VmOp::Delete, "lab02");
        world.vm(VmOp::Revert, "lab02", "x1");
        world.vm(VmOp::DeleteSnapshot, "lab02", "x1");
        world.core.sender()->requestControl(
            MachineOrders::jobCommand(JobOp::Stop, "cmd-1a2b3c4d5e6f7a8b", { ConsoleCoreWorld::kId }, 0), "Stop it.");
        UPDRAFT_COMPARE(int(world.asked.size()), 5);
        world.core.sender()->requestControl(
            MachineOrders::vmCommand(VmOp::Start, { "lab01" }, ConsoleCoreWorld::kId, 0), "Start it.",
            "Something to know."); // a warning
        UPDRAFT_COMPARE(int(world.asked.size()), 6);

        // more than one machine, everyone, and a script are never harmless
        fleet::Command command = *MachineOrders::vmCommand(VmOp::Start, { "lab01" }, ConsoleCoreWorld::kId, 0).command;

        REQUIRE(CommandSender::harmless(command));

        auto two = command;

        two.machines.push_back(kOther.toStdString());

        auto group = command;
        group.hostGroups = { "lab" };
        auto all = command;
        all.allMachines = true;
        auto script = command;
        script.action = CommandAction::RunScript;

        for (const auto& x : { two, group, all, script })
        {
            REQUIRE(!CommandSender::harmless(x));
        }

        // two signatures needed: a person has to see that
        ring.needsTwo({ "vm" });
        world.core.fleetTrust()->refresh();
        world.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(world.asked.size()), 7);
        REQUIRE(world.asked.last().contains("two approvals"));
        test::Wait::wait(200);
        UPDRAFT_COMPARE(world.sent(), 0);
    }

    // No window that could ask: then nothing is signed, whatever it was.
    void nothingIsApprovedWhenNobodyCanBeAsked()
    {
        Ring ring;

        ring.save();

        ConsoleCoreWorld world;

        world.core.sender()->setAskToApprove({});
        world.vm(VmOp::Stop, "lab02");
        world.core.orders()->controlJobs(
            JobOp::Stop,
            {
                QJsonObject{ { "command", "cmd-1" }, { "machine", ConsoleCoreWorld::kId } },
                QJsonObject{ { "command", "cmd-2" }, { "machine", ConsoleCoreWorld::kId } }
            });
        world.core.openPush(CommandAction::CheckNow, {}, { ConsoleCoreWorld::kId });
        world.core.openTerminal(ConsoleCoreWorld::kId, "Lab host");
        world.core.openDesktop(ConsoleCoreWorld::kId, "Lab host");
        world.core.session()->askToSignIn();
        world.core.session()->showAccount();
        world.core.scriptDesk()->offer(
        {
            test::Operators::script(1, ConsoleCoreWorld::kId.toStdString()).script,
            { false, {}, { ConsoleCoreWorld::kId.toStdString() } },
            60,
            {}
        });
        test::Wait::wait(200);
        UPDRAFT_COMPARE(world.sent(), 0);
        REQUIRE(QGuiApplication::topLevelWindows().isEmpty());
    }

    // The name on the button is what the server says. It could be another machine's.
    void aNameNobodyVouchedForIsAskedAbout()
    {
        Ring ring;

        ring.save();

        ConsoleCoreWorld world;

        world.core.joinDesk()->load();
        UPDRAFT_TRY(world.core.joinDesk()->known(), 10000);
        world.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(world.asked.size()), 1);
        REQUIRE_MESSAGE((world.warned.contains("Nobody has vouched") && world.warned.contains("Lab host")),
                        qPrintable(world.warned));
        UPDRAFT_COMPARE(world.sent(), 0);
        world.vouched(ring);
        world.vm(VmOp::Start, "lab01");
        UPDRAFT_TRY(world.sent() == 1, 10000);
        UPDRAFT_COMPARE(int(world.asked.size()), 1);

        // the server gives it another name: the person vouched for "Lab host"
        world.machine(ConsoleCoreWorld::kId, "Payroll", R"({"vm.lab01":"suspended"})");
        world.refresh(1);
        world.core.joinDesk()->load();
        UPDRAFT_TRY(!world.core.joinDesk()->doubt(ConsoleCoreWorld::kId).isEmpty(), 10000);
        world.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(world.asked.size()), 2);
        REQUIRE_MESSAGE(world.warned.contains("Payroll"), qPrintable(world.warned));
        UPDRAFT_COMPARE(world.sent(), 1);
    }

    void withoutAKeyOrWhenItIsRefusedItIsAsked()
    {
        Ring ring;
        ConsoleCoreWorld world;

        world.vouched(ring);
        world.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(world.asked.size()), 1); // none saved
        ring.save();
        ring.reopen();
        ring.store->refuse = true;
        ring.store->reads = 0;
        world.vm(VmOp::Start, "lab01");
        world.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(world.asked.size()), 3);
        UPDRAFT_COMPARE(ring.store->reads, 1); // the system asked the person once
        UPDRAFT_COMPARE(world.sent(), 0);

        packager_ui::KeyModel model;

        model.begin();
        REQUIRE_MESSAGE(model.note().contains("refused by the test store"), qPrintable(model.note()));
        REQUIRE((model.key().none() && !model.ready() && !model.mayRemember()));
        ring.store->refuse = false;
        model.switchOver(); // "Use the saved key": asks again
        REQUIRE((model.key().isSaved() && model.ready() && model.note().isEmpty()));
    }

    // The saved key is nobody's business until it does not do.
    void aSavedKeyIsUsedWithoutAQuestion()
    {
        packager_ui::KeyModel none;

        REQUIRE((none.asks() && !none.ready()));

        Ring ring;

        ring.save();

        packager_ui::KeyModel model;

        REQUIRE((!model.asks() && model.key().isSaved()));
        model.offerOther();
        REQUIRE((model.asks() && model.key().isSaved()));
        model.begin();
        REQUIRE(!model.asks());
        UPDRAFT_COMPARE(ServerReason::text(404, "there is no such machine"), QString("There is no such machine."));
    }

    void aPickedKeyIsRememberedOnlyWhenAccepted()
    {
        Ring ring;
        const QString file = ring.file("me.key", ring.key);
        packager_ui::KeyModel model;

        model.begin();
        model.use(file);
        REQUIRE((model.mayRemember() && model.remember() && model.other().isEmpty()));
        REQUIRE(KeyRing::shared().all().empty()); // nobody said yes
        model.setRemember(false);
        UPDRAFT_COMPARE(model.accepted(), QString());
        REQUIRE(KeyRing::shared().all().empty());
        model.begin();
        model.use(file);
        model.setRemember(true);
        UPDRAFT_COMPARE(model.accepted(), QString());
        UPDRAFT_COMPARE(KeyRing::shared().approvalKey().key, ring.key);
        REQUIRE(QFile::exists(file));

        model.begin();
        REQUIRE((model.key().isSaved() && model.ready() && !model.other().isEmpty()));
        model.switchOver(); // another key, for this once: never saved in passing
        REQUIRE((model.key().none() && !model.ready() && !model.mayRemember()));
        model.use(ring.file("other.key", Crypto::generateKeyPair().secretKey));
        UPDRAFT_COMPARE(model.key().path(), ring.dir.filePath("other.key").toStdString());
        UPDRAFT_COMPARE(model.accepted(), QString());
        UPDRAFT_COMPARE(KeyRing::shared().approvalKey().key, ring.key);
    }

    void aSecondClickIsNotASecondCommand()
    {
        Ring ring;

        ring.save();

        ConsoleCoreWorld world;

        world.vouched(ring);
        world.core.orders()->vmOp(ConsoleCoreWorld::kId, VmOp::Resume, { "lab01" }, {});
        world.core.orders()->vmOp(ConsoleCoreWorld::kId, VmOp::Resume, { "lab01" }, {});
        world.core.orders()->vmOp(ConsoleCoreWorld::kId, VmOp::Suspend, { "lab02" },
                                  {}); // something else goes, with a higher serial than the one still on its way
        UPDRAFT_TRY(world.sent() == 2, 10000);
        test::Wait::wait(200);
        UPDRAFT_COMPARE(world.sent(), 2);
    }

    // Each account counts its commands apart: somebody's high number doesn't push the others'.
    void anotherAccountsNumbersDoNotCount()
    {
        Ring ring;

        ring.save();

        ConsoleCoreWorld world;

        world.vouched(ring);

        const test::Operator other = test::Operator::everything("Somebody");
        fleet::Command command = *MachineOrders::vmCommand(VmOp::Start, { "lab02" }, ConsoleCoreWorld::kId, 0).command;
        command.serial = fleet::CommandVerifier::highestAllowedSerial(base::Time::now()) - 1000;

        UPDRAFT_COMPARE(world.call("POST", "/admin/commands", test::Operators::sign(command, other)).status, 200);
        world.client.refresh();
        UPDRAFT_TRY(PushPlanner::highestSerial(world.client.commands(), other.id()) == command.serial, 10000);
        UPDRAFT_COMPARE(PushPlanner::highestSerial(world.client.commands(), ring.alex.id()), qint64(0));
        world.core.sender()->requestControl(
            MachineOrders::vmCommand(VmOp::Start, { "lab01" }, ConsoleCoreWorld::kId, 0), "Start it.");
        UPDRAFT_TRY(world.sent() == 2, 10000);

        for (const Json& one : world.commands().array())
        {
            if (one["account"].asString() == ring.alex.id())
            {
                REQUIRE(one["serial"].asInt() < command.serial);
            }
        }
    }

    void aServerThatIgnoresTheConditionIsNotBelieved()
    {
        const auto handler = [](const auto& c, const test::TestHttpServer::Request&)
        {
            // every machine, whatever was asked
            const std::string body = R"({"machines":[{"id":"0123456789abcdef"},{"id":"fedcba9876543210"}]})";

            c->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                     std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
            c->close();
        };

        test::TestHttpServer old(handler);

        REQUIRE(old.start());

        QtFleetClient client;
        ConsoleCore core(&client);

        UPDRAFT_COMPARE(client.setSession(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(old.port())),
                                          ::updraft::test::AdminSession::get()),
                        QString());

        QString problem;
        QStringList found{ "none yet" };

        const auto done = [&](const QString& why, const QStringList& ids, int)
        {
            problem = why;
            found = ids;
        };

        core.calls()->findMachines("disk.free < 10 GB", done);
        UPDRAFT_TRY(!problem.isEmpty(), 10000);
        REQUIRE_MESSAGE(problem.contains("another condition"), qPrintable(problem));
        REQUIRE(found.isEmpty());
    }

    // The list of machines that joined is asked for at each connection and each new trust file: nobody pressed
    // anything.
    void whatIsAskedInTheBackgroundRaisesNoNotice()
    {
        const auto handler = [](const auto& c, const test::TestHttpServer::Request&)
        {
            const std::string body = R"({"ok":false,"message":"not found"})";

            c->write("HTTP/1.1 404 Not Found\r\nContent-Type: application/json\r\nContent-Length: " +
                     std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
            c->close();
        };

        test::TestHttpServer old(handler);

        REQUIRE(old.start());

        QtFleetClient client;
        ConsoleCore core(&client);

        UPDRAFT_COMPARE(client.setSession(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(old.port())),
                                          ::updraft::test::AdminSession::get()),
                        QString());

        QSignalSpy said(core.joinDesk(), &JoinDesk::said);
        QSignalSpy notices(&core, &ConsoleCore::notice);

        core.joinDesk()->load();
        UPDRAFT_TRY(!core.joinDesk()->problem().isEmpty(), 10000);
        UPDRAFT_COMPARE(core.joinDesk()->problem(), QString("Not found.")); // the page says it
        REQUIRE((said.isEmpty() && notices.isEmpty()));
    }

    void aVmIsCopied()
    {
        const QJsonObject facts
        {
            {
                "vm.lab01",
                "stopped"
            },
            {
                "vm.lab02",
                "started"
            },
            {
                "vms.on.fusion",
                "lab01 lab02"
            },
            {
                "vms.networks",
                "lab"
            }
        };

        REQUIRE(!VmCopy::whyNot(facts, {}).isEmpty());
        REQUIRE(!VmCopy::whyNot({ { "vm.lab01", "stopped" }, { "vms.networks", "lab" } }, "lab01").isEmpty());
        REQUIRE(!VmCopy::whyNot({ { "vm.lab01", "stopped" }, { "vms.on.fusion", "lab01" } }, "lab01").isEmpty());
        UPDRAFT_COMPARE(VmCopy::whyNot(facts, "lab01"), QString());

        QJsonObject later = facts;
        later["vm.lab01"] = "started"; // it may have shut itself down since

        UPDRAFT_COMPARE(VmCopy::whyNot(later, "lab01"), QString());
        later["vm.lab01"] = "suspended";
        REQUIRE(VmCopy::whyNot(later, "lab01").contains("suspended"));

        VmCopy copy;

        copy.begin(facts, "lab01");
        UPDRAFT_COMPARE(copy.name(), QString("lab03"));
        UPDRAFT_COMPARE(copy.network(), QString("lab")); // there is no other
        REQUIRE(copy.ready());
        copy.setCount(99);
        UPDRAFT_COMPARE(copy.count(), VmCopy::kMost);
        copy.setCount(2);
        copy.setName(" Web1 ");
        UPDRAFT_COMPARE(copy.names(), (QStringList{ "web1", "web2" }));
        UPDRAFT_COMPARE(copy.made(), QString("Makes web1, web2."));

        for (const char* bad : { "", "lab02", "-x", "a b", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" })
        {
            // the last has no room for its number
            copy.setName(bad);
            REQUIRE_MESSAGE(!copy.ready(), bad);
            REQUIRE(copy.made().isEmpty());
        }

        copy.setName("web1");

        const fleet::Vms made = copy.vms();

        UPDRAFT_COMPARE(made.vms.size(), std::size_t(2));
        REQUIRE((made.vms[1].copyOf == "lab01" && made.vms[1].hypervisor == "fusion" && made.vms[1].network == "lab"));

        Ring ring;

        ring.save();

        ConsoleCoreWorld world;
        world.answer = KeyRef::saved();

        world.core.orders()->vmCopies(ConsoleCoreWorld::kId, made);
        UPDRAFT_COMPARE(world.asked,
                        QStringList{ "Copy the VM “lab01” on Lab host to “web1”, “web2” and start them." });
        UPDRAFT_TRY(world.sent() == 1, 10000);
    }

    void severalVmsAndJobsAreOneQuestion()
    {
        Ring ring;

        ring.save();

        ConsoleCoreWorld world;

        world.vouched(ring);
        world.core.orders()->vmOp(ConsoleCoreWorld::kId, VmOp::Stop, { "lab02" }, {});
        UPDRAFT_COMPARE(world.asked,
                        QStringList{ "Power off the VM “lab02” on Lab host. What isn't saved in it is lost." });
        world.core.orders()->vmOp(ConsoleCoreWorld::kId, VmOp::Stop, { "lab01", "lab02" }, {});
        REQUIRE_MESSAGE(world.asked.last().contains("the VMs “lab01”, “lab02” on Lab host"),
                        qPrintable(world.asked.last()));
        UPDRAFT_COMPARE(world.sent(), 0);

        world.asked.clear();

        const auto job = [](const char* command)
        {
            return QJsonObject
            {
                { "command", command },
                { "machine", ConsoleCoreWorld::kId },
                { "kind", "script" },
                { "interpreter", "bash" }
            };
        };

        world.core.orders()->controlJobs(JobOp::Pause, { job("cmd-1") }); // one, with a saved key: at once
        UPDRAFT_TRY(world.sent() == 1, 10000);
        UPDRAFT_TRY(world.heard("24 hours"), 5000);
        world.answer = KeyRef::saved();
        world.core.orders()->controlJobs(JobOp::Stop, { job("cmd-1"), job("cmd-2") });
        UPDRAFT_TRY(world.sent() == 3, 10000);
        UPDRAFT_COMPARE(world.asked.size(), 1);

        for (const char* part : { "Stop 2 jobs", "cmd-1", "cmd-2", "Lab host" })
        {
            REQUIRE_MESSAGE(world.asked[0].contains(part), qPrintable(world.asked[0]));
        }
    }

    void oneMachineIsWokenAtOnceAndTwoAreAskedAbout()
    {
        Ring ring;

        ring.save();

        ConsoleCoreWorld world;
        const QStringList sleepers{ kOther, "1234123412341234" };

        const auto wakes = [&](const QString& id, const char* network, const char* macs, const char* send)
        {
            world.report(R"({"type":"machine_wake","machine":")" + id.toStdString() + R"(","network":")" + network +
                         R"(","macs":)" + macs + R"(,"send":)" + send + "}");
        };

        world.machine(sleepers[0], "Lobby");
        world.machine(sleepers[1], "Den");

        for (const QString& id : sleepers)
        {
            world.lastSeenAMonthAgo(id.toStdString());
        }

        world.refresh(3);
        world.core.orders()->askHowToWake({ sleepers[0] });
        UPDRAFT_TRY(world.heard("Lobby has not reported how to wake it (report.wake)."), 10000);
        wakes(ConsoleCoreWorld::kId, "office", "[]", "true");
        wakes(sleepers[0], "office", R"(["a4:83:e7:01:02:03"])", "false");
        wakes(sleepers[1], "office", R"(["a4:83:e7:01:02:04"])", "false");
        world.core.orders()->askHowToWake(sleepers);
        UPDRAFT_TRY(world.asked.size() == 1, 10000);
        test::Wait::wait(200);
        UPDRAFT_COMPARE(world.sent(), 0);
        world.asked.clear();
        world.core.orders()->askHowToWake({ sleepers[0] });
        UPDRAFT_TRY(world.sent() == 1, 10000);
        REQUIRE(world.asked.isEmpty());
        UPDRAFT_TRY(world.heard("Waiting for Lobby to report."), 5000);

        // on two networks: one question, one command for each
        const QString den = "00000000000000d1";
        const QString friendly = "00000000000000d2";

        world.machine(den, "Attic");
        world.machine(friendly, "Kitchen");
        wakes(den, "home", R"(["a4:83:e7:01:02:05"])", "false");
        wakes(friendly, "home", "[]", "true");
        world.lastSeenAMonthAgo(den.toStdString());
        world.refresh(5);
        world.answer = KeyRef::saved();
        world.core.orders()->askHowToWake({ sleepers[0], den });
        UPDRAFT_TRY(world.sent() == 3, 10000);
        UPDRAFT_COMPARE(world.asked.size(), 1);
        REQUIRE_MESSAGE((world.asked[0].contains("Wake Lobby through Lab host.") &&
                         world.asked[0].contains("Wake Attic through Kitchen.")),
                        qPrintable(world.asked[0]));
    }

    // The same command again, or only where it failed: from the signed bytes, asked about, and signed anew.
    void aCommandGoesOutAgain()
    {
        Ring ring;
        ConsoleCoreWorld world;

        world.machine(kOther, "Front desk");
        world.refresh(2);

        const auto send = [&](const test::Operator& by)
        {
            const PushTarget target
            {
                false,
                {},
                {
                    ConsoleCoreWorld::kId.toStdString(),
                    kOther.toStdString()
                }
            };

            const auto built = PushPlanner::build(CommandAction::Install, "acme-app", "2.1.0", target, false,
                                                  QDateTime::currentDateTimeUtc(), world.next());

            REQUIRE_MESSAGE(built.command, built.error);
            UPDRAFT_COMPARE(world.call("POST", "/admin/commands", test::Operators::sign(*built.command, by)).status,
                            200);
            return *built.command;
        };

        const auto first = send(ring.alex);

        world.report(R"({"type":"command_result","machine":")" + ConsoleCoreWorld::kId.toStdString() +
                     R"(","command":")" + first.id + R"(","outcome":"failed","code":"download","final":true})");
        world.client.refresh();
        UPDRAFT_TRY(world.client.commands().size() == 1, 10000);
        world.core.pushAgain()->again(QString::fromStdString(first.id)); // and the person says no
        UPDRAFT_TRY(world.asked.size() == 1, 10000);

        for (const char* part : { "acme-app 2.1.0", "Lab host", "Front desk" })
        {
            REQUIRE_MESSAGE(world.asked[0].contains(part), qPrintable(world.asked[0]));
        }

        UPDRAFT_COMPARE(world.sent(), 1);
        world.answer = KeyRef::file(ring.file("signing.key", ring.key).toStdString());
        world.core.pushAgain()->retryFailed(QString::fromStdString(first.id));
        UPDRAFT_TRY(world.sent() == 2, 10000);
        REQUIRE_MESSAGE((world.asked[1].contains("Lab host") && !world.asked[1].contains("Front desk")),
                        qPrintable(world.asked[1]));

        const Json newest = world.commands()[0];

        UPDRAFT_COMPARE(newest["targets"]["machines"].size(), std::size_t(1));
        REQUIRE((newest["id"].asString() != first.id && newest["serial"].asInt() > first.serial));

        // signed by nobody this computer knows: not offered for signing
        world.serial = newest["serial"].asInt();

        const auto strange = send(test::Operator::everything("Somebody"));

        world.core.pushAgain()->again(QString::fromStdString(strange.id));
        UPDRAFT_TRY(world.heard("isn't approved by anybody in the trust file"), 10000);
        UPDRAFT_COMPARE(world.sent(), 3);
        UPDRAFT_COMPARE(world.asked.size(), 2);
    }

    // The server changes its answers under the console's hands: what goes out is what was approved, or nothing.
    void aServerThatLies()
    {
        Ring ring;
        ConsoleCoreWorld world;

        world.machine(kOther, "Front desk");
        world.refresh(2);
        world.vouched(ring);
        world.answer = KeyRef::file(ring.file("signing.key", ring.key).toStdString());

        test::LyingServer liar(world.base());

        REQUIRE(world.client.setSession(QUrl(QString::fromStdString(liar.base())), ::updraft::test::AdminSession::get())
                    .isEmpty());
        UPDRAFT_TRY(world.client.connected(), 10000);

        // Another key under a machine's name: whoever vouched did not vouch for that one
        world.core.joinDesk()->load();
        UPDRAFT_TRY(world.core.joinDesk()->known(), 10000);
        UPDRAFT_TRY_COMPARE(world.core.joinDesk()->doubt(ConsoleCoreWorld::kId), QString(), 10000);

        const auto info = [](Json& j)
        {
            Json all = Json::Array{};

            for (const Json& m : j["machines"].array())
            {
                all.push(Json(m).set("key", Crypto::toBase64(Crypto::generateKeyPair().publicKey)));
            }

            j.set("machines", std::move(all));
        };

        liar.about("/admin/enrollment", info);
        world.core.joinDesk()->load();
        UPDRAFT_TRY(world.core.joinDesk()->doubt(ConsoleCoreWorld::kId).contains("Nobody has vouched"), 10000);

        // It failed on one machine, and the server names another that the command was never for
        const auto built = PushPlanner::build(CommandAction::Install, "acme-app", "2.1.0",
                                              PushTarget{ false, {}, { ConsoleCoreWorld::kId.toStdString() } }, false,
                                              QDateTime::currentDateTimeUtc(), world.next());

        REQUIRE_MESSAGE(built.command, built.error);

        const std::string id = built.command->id;

        UPDRAFT_COMPARE(world.call("POST", "/admin/commands", test::Operators::sign(*built.command, ring.alex)).status,
                        200);
        world.report(R"({"type":"command_result","machine":")" + ConsoleCoreWorld::kId.toStdString() +
                     R"(","command":")" + id + R"(","outcome":"failed","code":"download","final":true})");
        world.client.refresh();
        UPDRAFT_TRY(world.client.commands().size() == 1, 10000);

        const std::string where = "/admin/commands/" + id + "/machines";

        const auto change = [](std::string& body)
        {
            body = base::Text::replaceAll(body, ConsoleCoreWorld::kId.toStdString(), kOther.toStdString());
        };

        liar.rewrite(where, change);
        world.core.pushAgain()->retryFailed(QString::fromStdString(id));
        UPDRAFT_TRY(liar.asked(where) == 1 && !world.said.isEmpty(), 10000);
        UPDRAFT_COMPARE(world.sent(), 1);
        liar.rewrite(where, {});
        world.asked.clear();
        world.core.pushAgain()->retryFailed(QString::fromStdString(id));
        UPDRAFT_TRY(world.sent() == 2, 10000);
        REQUIRE_MESSAGE(world.asked[0].contains("Lab host"), qPrintable(world.asked[0]));

        // The signed bytes of another command in the place of the one that was asked for
        const auto other = PushPlanner::build(CommandAction::Restart, {}, {},
                                              PushTarget{ false, {}, { ConsoleCoreWorld::kId.toStdString() } }, false,
                                              QDateTime::currentDateTimeUtc(), world.next());

        REQUIRE_MESSAGE(other.command, other.error);

        const Json envelope = *Json::parse(test::Operators::sign(*other.command, ring.alex));

        const auto swapEnvelope = [&](Json& j)
        {
            j.set("envelope", envelope);
        };

        liar.about("/admin/commands/" + id + "/envelope", swapEnvelope);
        world.said.clear();
        world.asked.clear();
        world.core.pushAgain()->again(QString::fromStdString(id));
        UPDRAFT_TRY(world.heard("Not sent again"), 10000);
        REQUIRE(world.asked.isEmpty());

        // A draft that says something else than when it was read
        const std::string wanted =
            Json()
                .set("reason", "why")
                .set("command", Json()
                                    .set("action", "install")
                                    .set("product", "acme-app")
                                    .set("version", "2.1.0")
                                    .set("machines", Json(Json::Array{ ConsoleCoreWorld::kId.toStdString() })))
                .dump();
        const auto left = world.call("POST", "/admin/drafts", wanted);

        REQUIRE_MESSAGE(left.status == 200, left.body);

        const QString draft = QString::fromStdString((*Json::parse(left.body))["id"].asString());

        world.core.drafts()->refresh();
        UPDRAFT_TRY(world.core.drafts()->find(draft) && world.core.drafts()->find(draft)->command, 10000);

        const auto changeVersion = [](std::string& body)
        {
            body = base::Text::replaceAll(body, "2.1.0", "1.0.0");
        };

        liar.rewrite("/admin/drafts", changeVersion);
        world.core.drafts()->refresh();
        UPDRAFT_TRY(!world.core.drafts()->find(draft)->command, 10000);
        REQUIRE(world.core.drafts()->find(draft)->problem.contains("changed"));
    }

    // A script sent again goes through the scripts' own confirmation, with its typed count.
    void aScriptGoesOutAgainThroughItsOwnQuestion()
    {
        Ring ring;

        ring.save();

        ConsoleCoreWorld world;
        const auto built = PushPlanner::buildScript(test::Operators::script(1, "x", "echo again\n").script,
                                                    { false, {}, { ConsoleCoreWorld::kId.toStdString() } },
                                                    QDateTime::currentDateTimeUtc(), world.next());

        REQUIRE(built.command);
        UPDRAFT_COMPARE(
            world.call("POST", "/admin/commands", test::SealedScripts::sign(*built.command, ring.alex)).status, 200);

        QString seen;

        const auto ask = [&](const ScriptDesk::Question& q, auto answer)
        {
            seen = QString::fromStdString(q.request.script.body);
            answer({});
        };

        world.core.scriptDesk()->setAskRun(ask);
        world.core.pushAgain()->again(QString::fromStdString(built.command->id));
        UPDRAFT_TRY_COMPARE(seen, QString("echo again\n"), 10000);
        UPDRAFT_COMPARE(world.sent(), 1);
        REQUIRE(world.asked.isEmpty());
    }

    void controlsWaitTooWhenTheyNeedTwo()
    {
        Ring ring;

        ring.needsTwo({ "job" });

        ConsoleCoreWorld world(&ring.fleet);

        world.core.fleetTrust()->refresh();
        world.answer = KeyRef::file(ring.file("signing.key", ring.key).toStdString());

        int offered = 0;

        const auto onAnswersExpected = [&]
        {
            ++offered;
        };

        QObject::connect(world.core.sender(), &CommandSender::answersExpected, &world.core, onAnswersExpected);
        world.core.sender()->requestControl(
            MachineOrders::jobCommand(JobOp::Stop, "cmd-1", { ConsoleCoreWorld::kId }, 0), "Stop it.");
        REQUIRE(world.asked.last().contains("Needs two approvals"));
        UPDRAFT_TRY(world.heard("Approved first"), 10000);
        UPDRAFT_TRY_COMPARE(int(world.core.pending()->waiting().size()), 1, 10000);
        UPDRAFT_COMPARE(ApproverText::describe(world.core.pending()->waiting()[0].command()),
                        QString("Job control: stop cmd-1"));
        UPDRAFT_COMPARE(offered, 0);
        UPDRAFT_COMPARE(world.sent(), 0);

        // decided by nobody while no window can show it
        world.core.pending()->setAsk({});
        world.core.pending()->review(QString::fromStdString(world.core.pending()->waiting()[0].command().id));
        test::Wait::wait(200);
        UPDRAFT_COMPARE(int(world.core.pending()->waiting().size()), 1);
        UPDRAFT_COMPARE(world.sent(), 0);
    }

    // Whose key it is only the trust file says, and without a root there is none; a stranger's first signature the
    // server keeps out.
    void whoApprovesHasToBeKnown()
    {
        Ring ring;

        ring.needsTwo({ "run-script" });
        test::ThisComputer::forget();

        ConsoleCoreWorld world(&ring.fleet);

        world.core.fleetTrust()->refresh();

        fleet::Command command = test::Operators::script(world.next(), ConsoleCoreWorld::kId.toStdString());
        command.needsTwo = true;

        world.core.sender()->sendCommand(command, KeyRef::file(ring.file("signing.key", ring.key).toStdString()));
        REQUIRE_MESSAGE(world.heard("Choose the root certificate"), qPrintable(world.said.join('|')));

        test::ThisComputer::know(ring.fleet);
        world.core.fleetTrust()->refresh();
        world.said.clear();

        const test::Operator stranger("", { "run-script" });
        QString why;

        const auto done = [&](bool ok, const QString& message)
        {
            if (!ok)
            {
                why = message;
            }
        };

        world.core.sender()->sendCommand(
            command, KeyRef::file(ring.file("stranger.key", stranger.pair.secretKey).toStdString()), done);
        UPDRAFT_TRY_MESSAGE(why.contains("belongs to no account"), qPrintable(why), 5000);
        command.account = stranger.id();

        const auto letter = test::SealedScripts::of(
            command, { { ConsoleCoreWorld::kId.toStdString(), Crypto::generateKeyPair().publicKey } },
            stranger.pair.secretKey, { ring.alex.pair.publicKey });
        const Json first =
            Json().set("envelope", *Json::parse(fleet::CommandSigner::approveFirst(letter, stranger.pair.secretKey)));

        REQUIRE(world.call("POST", "/admin/pending", first.dump()).status != 200);
        UPDRAFT_COMPARE(world.sent(), 0);
    }

    // The second person sees all of it, and signs only with a key of their own.
    void theReviewShowsAllOfItAndApprovesOnlyWithAnotherKey()
    {
        Ring ring;
        ConsoleCoreWorld world;
        auto script = test::Operators::script(100, ConsoleCoreWorld::kId.toStdString(),
                                              "#!/bin/sh\nrm -rf \"$d\"\necho done \u202e\n");
        script.script.args = { "--force" };
        script.hostGroups = { "lab" };
        const Trust trust = test::Operators::trust({ &ring.alex, &ring.sam });

        const auto opened = [&](const test::Operator& by)
        {
            return *fleet::CommandReview::open(test::Operators::envelope(script, { &by }), trust, base::Time::now(),
                                               nullptr);
        };

        ReviewDesk desk(&world.core);

        desk.ask(opened(ring.alex), { "cmd-50" });
        UPDRAFT_COMPARE(desk.first(), QString("Approved first by Alex. The approval is genuine."));
        REQUIRE(desk.note().contains("Approve the oldest first"));

        QStringList seen;

        for (const QVariantMap& row : desk.facts()->rows())
        {
            seen << row.value("name").toString() + "=" + row.value("value").toString();
        }

        const QString all = seen.join('\n');
        for (const char* part :
        {
            "Action=run-script", "Targets=Group lab; Machine 0123456789abcdef", "script.args[0]=--force",
            "script.interpreter=sh", "Valid until="
        })
        {
            REQUIRE_MESSAGE(all.contains(part), qPrintable(all));
        }

        UPDRAFT_COMPARE(desk.texts().size(), qsizetype(1));

        const QString body = desk.texts().first().toMap().value("text").toString();

        REQUIRE((body.contains("rm -rf \"$d\"") && body.contains("<U+202E>")));

        bool done = false;

        const auto onFinished = [&]
        {
            done = true;
        };

        QObject::connect(&desk, &ReviewDesk::finished, &desk, onFinished);
        desk.approve();
        REQUIRE((!done && !desk.whyNot().isEmpty())); // no key yet
        desk.key()->use(ring.file("alex.key", ring.key));
        desk.approve();
        REQUIRE_MESSAGE((!done && desk.problem().contains("approved it first")), qPrintable(desk.problem()));
        desk.key()->use(ring.file("sam.key", ring.sam.pair.secretKey));
        UPDRAFT_COMPARE(desk.problem(), QString());
        desk.approve();
        REQUIRE(done);

        done = false;
        desk.ask(opened(test::Operator("", { "run-script" })), {}); // nobody the trust file knows
        desk.key()->use(ring.file("sam.key", ring.sam.pair.secretKey));
        desk.approve();
        REQUIRE((!desk.genuine() && !done));
        UPDRAFT_COMPARE(desk.whyNot(), QString("Nobody should approve this one."));
    }

    // Names come from the trust file, by the fingerprints the machine reported; without it, the fingerprint.
    void resultsSayWhoApproved()
    {
        const test::Operator alex("Alex from IT", { "run-script" });
        const test::Operator sam("Sam", { "run-script" });
        const test::Operator stranger("", { "run-script" });
        const Trust trust = test::Operators::trust({ &alex, &sam });

        const auto by = [&](const QJsonArray& approvers)
        {
            return ApproverText::of({ { "signers", approvers } }, trust);
        };

        const auto print = [](const test::Operator& o)
        {
            return QString::fromStdString(o.fingerprint());
        };

        UPDRAFT_COMPARE(by({ print(alex), print(sam) }), QString("Alex from IT and Sam"));
        UPDRAFT_COMPARE(by({ print(stranger), "<b>Boss</b>" }),
                        "unknown key " + print(stranger).left(16)); // not a fingerprint: dropped
        UPDRAFT_COMPARE(by({}), QString());
        UPDRAFT_COMPARE(ApproverText::refusal("cosign-missing"), QString("second approval missing"));
        UPDRAFT_COMPARE(ApproverText::refusal("unknown-key"), QString("approved by a key the machine does not trust"));
        UPDRAFT_COMPARE(ApproverText::refusal("disk-full"), QString("disk-full"));
    }

    void aScriptIsSealedOnlyToWhomSomebodyVouchedFor()
    {
        Ring ring;
        ConsoleCoreWorld world;

        world.machine(kOther, "Front desk");
        world.refresh(2);

        PrivateScripts scripts(&world.client);
        const std::string kId = ConsoleCoreWorld::kId.toStdString();
        const std::string text = kOther.toStdString();
        const auto a1 = Crypto::generateKeyPair();

        const PushTarget one
        {
            false,
            {},
            {
                kId
            }
        };

        const PushTarget both
        {
            true,
            {},
            {}
        };

        REQUIRE(scripts.offer(one, false).problem.contains("Not in the fleet")); // the list is not here yet

        for (const char* name : { "", "Somebody's Mac" })
        {
            // the key alone is not enough: people choose machines by their name
            scripts.setMachines({ joined(kId, Standing::Vouched, name, a1.publicKey) });
            REQUIRE(scripts.offer(one, false).problem.contains("Nobody has vouched for the name of: Lab host"));
        }

        scripts.setMachines({ joined(kId, Standing::Vouched, "Lab host", a1.publicKey), joined(text, Standing::Open) });

        auto offer = scripts.offer(one, false);

        REQUIRE_MESSAGE((offer.problem.isEmpty() && offer.ready == 1 && offer.left == 0),
                        qPrintable(QStringLiteral("%1 %2 %3").arg(offer.problem).arg(offer.ready).arg(offer.left)));
        UPDRAFT_COMPARE(offer.readers(), QString("Only the machine and whoever approves can read it."));
        offer = scripts.offer(both, false);
        REQUIRE_MESSAGE((offer.problem.contains("Nobody has vouched for") && offer.left == 1),
                        qPrintable(offer.problem));
        REQUIRE(scripts.offer(both, true).problem.isEmpty());
        scripts.setMachines(
        {
            joined(kId, Standing::Vouched, "Lab host", a1.publicKey), joined(text, Standing::Vouched, "Front desk")
        }); // somebody just did
        offer = scripts.offer(both, false);
        REQUIRE((offer.problem.isEmpty() && offer.left == 0));
        UPDRAFT_COMPARE(offer.readers(), QString("Only these machines and whoever approves can read it."));
        scripts.setMachines({ joined(kId, Standing::Broken), joined(text, Standing::Open) });
        REQUIRE((!scripts.offer(one, false).problem.isEmpty() &&
                 !scripts.offer(one, true).problem.isEmpty())); // leaving it out would leave nobody

        // what is sealed is sealed to the vouched key, and to a second person who may sign it
        const KeyRef mine = KeyRef::file(ring.file("signing.key", ring.key).toStdString());
        fleet::Command command =
            *PushPlanner::buildScript(test::Operators::script(1, kId).script, both, QDateTime::currentDateTimeUtc(), 0)
                 .command;
        command.account = ring.alex.id(); // PushController::stamp does that before anything is sealed
        const std::vector<std::string> ids{ kId };

        REQUIRE(!scripts.seal(command, mine, { true, ids }).command);
        scripts.setMachines({ joined(kId, Standing::Vouched, "Lab host", a1.publicKey), joined(text, Standing::Open) });
        REQUIRE(!scripts.seal(command, mine, { false, ids }).command);

        auto sealed = scripts.seal(command, mine, { true, ids });

        REQUIRE_MESSAGE(sealed.command, sealed.error);
        REQUIRE((sealed.command->machines == std::vector<std::string>{ kId } && !sealed.command->allMachines));
        REQUIRE(sealed_script::ScriptSealer::open(*sealed.command, a1.secretKey, nullptr));
        UPDRAFT_COMPARE(SealedLetter::readers(sealed.command->sealedScript), std::size_t(2));
        scripts.setTrust(test::Operators::trust({ &ring.alex, &ring.sam }, { "run-script" }));
        command.needsTwo = true;
        sealed = scripts.seal(command, mine, { true, ids });
        REQUIRE_MESSAGE(sealed.command, sealed.error);
        REQUIRE(sealed_script::ScriptSealer::open(*sealed.command, ring.sam.pair.secretKey, nullptr));

        // the server says who "everyone" is: another machine than those on the screen, and nothing is sealed
        const auto b1 = Crypto::generateKeyPair();

        scripts.setMachines(
        {
            joined(kId, Standing::Vouched, "Lab host", a1.publicKey),
            joined(text, Standing::Vouched, "Front desk", b1.publicKey)
        });

        for (const auto& to :
             {
                 PrivateScripts::To
                 {
                   false,
                   ids
                 },
                 PrivateScripts::To
                 {
                  true,
                  ids
                 },
                 PrivateScripts::To
                 {
                  false,
                  {}
                 }
             })
        {
            sealed = scripts.seal(command, mine, to);
            REQUIRE_MESSAGE(
                (!sealed.command && sealed.error.find("changed since they were shown") != std::string::npos),
                sealed.error);
        }

        UPDRAFT_COMPARE(scripts.offer(both, false).ids, (std::vector<std::string>{ kId, text }));
        REQUIRE(scripts.seal(command, mine, { false, scripts.offer(both, false).ids }).command);
    }

    void whoARunReaches()
    {
        QJsonArray fleet; // 3 is offline, 4 and 9 run Windows

        const auto id = [](int i)
        {
            return QStringLiteral("00112233aabbcc%1").arg(i, 2, 10, QChar(u'0'));
        };

        for (int i = 0; i < 10; ++i)
        {
            fleet.append(QJsonObject
            {
                { "id", id(i) },
                { "label", QStringLiteral("web%1").arg(i, 2, 10, QChar(u'0')) },
                { "platform", i == 4 || i == 9 ? "windows-x64" : "linux-x64" },
                { "presence", i == 3 ? "Offline" : "Online" },
                { "host_groups", QJsonArray{ i % 2 ? "odd" : "even" } }
            });
        }

        const PushTarget all
        {
            true,
            {},
            {}
        };

        const PushTarget odd
        {
            false,
            {
                "odd"
            },
            {}
        };

        const PushTarget two
        {
            false,
            {},
            {
                id(0).toStdString(),
                id(4).toStdString()
            }
        };

        const ScriptReach reach = ScriptReach::of(fleet, all, "bash");

        UPDRAFT_COMPARE(reach.run.size(), qsizetype(7));
        UPDRAFT_COMPARE(reach.offline, QStringList{ "web03" });
        UPDRAFT_COMPARE(reach.cannot, (QStringList{ "web04", "web09" }));
        UPDRAFT_COMPARE(
            reach.text("Bash"),
            QString("7 machines will run it · 1 offline (only if back in time) · 2 can't run Bash and will refuse"));
        UPDRAFT_COMPARE(ScriptReach::of(fleet, all, "cmd").run.size(), qsizetype(2));
        UPDRAFT_COMPARE(ScriptReach::of(fleet, odd, "node").machines(), 5);
        UPDRAFT_COMPARE(ScriptReach::of(fleet, two, "sh").cannot, QStringList{ "web04" });
        UPDRAFT_COMPARE(ScriptReach::of(fleet, {}, "sh").text("x"), QString("No machines this console knows."));
        REQUIRE((RunRules::needsNumber(all, 1) && !RunRules::needsNumber(two, 20) && RunRules::needsNumber(two, 21)));
    }

    // Once without a question only for exactly what already ran there.
    void theSameAgainAsksOnlyOnce()
    {
        ScriptRunRequest request
        {
            test::Operators::script(1, "x").script,
            { false, {}, { ConsoleCoreWorld::kId.toStdString() } },
            60,
            {}
        };

        ScriptRuns runs;

        REQUIRE(!runs.mayRunAgain(request));
        runs.sent("cmd-1", request);
        REQUIRE(!runs.mayRunAgain(request)); // sent is not run
        runs.results(
            "cmd-1",
            { QJsonObject{ { "machine", ConsoleCoreWorld::kId }, { "outcome", "applied" }, { "code", "started" } } });
        REQUIRE(runs.mayRunAgain(request));

        auto text = request;
        auto args = request;
        auto longer = request;
        auto more = request;
        auto elsewhere = request;
        text.script.body += "#";
        args.script.args = { "x" };
        longer.script.timeoutSec += 60;

        more.target.machines.push_back(kOther.toStdString());
        elsewhere.target.machines = { kOther.toStdString() };

        for (const auto& x : { text, args, longer, more, elsewhere })
        {
            REQUIRE(!runs.mayRunAgain(x));
        }
    }

    void onlyWhatChangesAfterTheFirstLookIsNews()
    {
        ConsoleCoreWorld world;

        test::Wait::wait(200);
        UPDRAFT_COMPARE(world.told.size(), 0); // how the fleet already was is not news
        world.core.saveRules(QJsonArray{ RuleForm::compose("disk", "10 GB free", "disk.free_gb", "ge", "10", "") });
        UPDRAFT_TRY(world.heard("Rules saved."), 5000);
        world.machine(ConsoleCoreWorld::kId, "Lab host", R"({"disk.free_gb":3})");
        world.client.refresh();
        UPDRAFT_TRY(world.told.size() == 1, 10000);
        UPDRAFT_COMPARE(world.told[0].category, QString("compliance"));
        REQUIRE(world.told[0].title.contains("Lab host"));
    }

    void aFinishedCommandIsAnnouncedOnce()
    {
        Ring ring;
        ConsoleCoreWorld world;

        world.machine(kOther, "Front desk");
        world.refresh(2);

        const auto send = [&](const std::vector<std::string>& machines)
        {
            const auto built = PushPlanner::build(CommandAction::CheckNow, "", "", { false, {}, machines }, false,
                                                  QDateTime::currentDateTimeUtc(), world.next());

            UPDRAFT_COMPARE(
                world.call("POST", "/admin/commands", test::Operators::sign(*built.command, ring.alex)).status, 200);
            return built.command->id;
        };

        const auto finish = [&](const std::string& command, const QString& id, const char* outcome)
        {
            world.report(R"({"type":"command_result","machine":")" + id.toStdString() + R"(","command":")" + command +
                         R"(","outcome":")" + outcome + R"(","code":"health","final":true})");
        };

        const auto look = [&]
        {
            world.client.refresh();
            test::Wait::wait(30);
        };

        const auto news = [&]
        {
            int n = 0;

            for (const auto& x : world.told)
            {
                n += x.category == FleetEvents::kResults;
            }

            return n;
        };

        const std::string two = send({ ConsoleCoreWorld::kId.toStdString(), kOther.toStdString() });
        const std::string single = send({ ConsoleCoreWorld::kId.toStdString() });

        UPDRAFT_TRY((look(), world.client.commands().size() == 2), 20000);
        finish(two, ConsoleCoreWorld::kId, "applied");
        finish(single, ConsoleCoreWorld::kId, "applied");

        for (int i = 0; i < 5; ++i)
        {
            look();
        }

        UPDRAFT_COMPARE(news(), 0);
        finish(two, kOther, "failed");
        UPDRAFT_TRY((look(), news() == 1), 20000);

        for (int i = 0; i < 5; ++i)
        {
            look();
        }

        UPDRAFT_COMPARE(news(), 1); // and one machine is not worth a word

        for (const auto& n : world.told)
        {
            if (n.category != FleetEvents::kResults)
            {
                continue;
            }

            REQUIRE_MESSAGE(n.title.contains("finished on 2 machines"), qPrintable(n.title));
            UPDRAFT_COMPARE(n.body, QString("1 succeeded, 1 failed"));
            UPDRAFT_COMPARE(n.action, "results:" + QString::fromStdString(two));
        }

        // a console that starts later has no news about it
        QtFleetClient client;
        ConsoleCore late(&client);
        QSignalSpy spy(&late, &ConsoleCore::notificationRaised);

        REQUIRE(client.setSession(QUrl(QString::fromStdString(world.base())), ::updraft::test::AdminSession::get())
                    .isEmpty());

        for (int i = 0; i < 8; ++i)
        {
            client.refresh();
            test::Wait::wait(50);
        }

        REQUIRE(client.commands().size() == 2);
        UPDRAFT_COMPARE(spy.size(), qsizetype(0));

        // an install that has only been taken is not finished
        REQUIRE(!ResultsDesk::looksComplete({ { "applied", 3 }, { "open", 2 } }, 3));
        REQUIRE(ResultsDesk::looksComplete({ { "applied", 3 }, { "open", 0 } }, 3));
        REQUIRE(!ResultsDesk::looksComplete({ { "applied", 2 } }, 3));
        REQUIRE(ResultsDesk::looksComplete({ { "applied", 0 }, { "expired", true } }, 3));
    }

    // What the server says admins did: its own word, newest first, in words and never markup.
    void theServersRecordIsRead()
    {
        Ring ring;
        ConsoleCoreWorld world(&ring.fleet);

        const auto send = [&](const test::Operator& by)
        {
            const auto built = PushPlanner::build(CommandAction::Install, "acme", "1.2.3",
                                                  { false, {}, { ConsoleCoreWorld::kId.toStdString() } }, false,
                                                  QDateTime::currentDateTimeUtc(), world.next());

            return world.call("POST", "/admin/commands", test::Operators::sign(*built.command, by)).status;
        };

        UPDRAFT_COMPARE(send(ring.alex), 200);
        REQUIRE(send(test::Operator::everything("Somebody")) != 200);
        UPDRAFT_COMPARE(
            world
                .call(
                    "PUT", "/admin/rules",
                    R"({"rules":[{"id":"disk-space","title":"Free space","fact":"disk.free_gb","op":"gt","value":10}]})")
                .status,
            200);

        ActivityDesk desk(&world.core);

        desk.setView(ActivityDesk::Record);
        desk.setShown(true);
        UPDRAFT_TRY(desk.rows()->count() >= 3, 10000);

        const auto cell = [&](int row, const char* what)
        {
            return desk.rows()->rows()[row].value(what).toString();
        };

        UPDRAFT_COMPARE(cell(0, "details"), QString("added disk-space; 1 rule now, by test-admin"));
        UPDRAFT_COMPARE(cell(1, "result"), QString("Refused")); // in words, not by colour alone
        REQUIRE_MESSAGE(cell(1, "details").contains("does not trust"), qPrintable(cell(1, "details")));
        REQUIRE_MESSAGE(cell(2, "details").startsWith("install acme 1.2.3 to 1 machine"),
                        qPrintable(cell(2, "details")));
        REQUIRE(cell(2, "details").contains(QString::fromStdString(ring.alex.id())));
        REQUIRE_MESSAGE(desk.note().contains("removed after"), qPrintable(desk.note()));
    }

    void aTableIsSavedForItsOwnerOnly()
    {
        ConsoleCoreWorld world;
        const QString path = world.dir.filePath("machines.csv");

        world.core.saveCsv(path, "a,b\r\n");
        REQUIRE(world.heard("readable only by you"));
#ifndef _WIN32 // there it is an access list, which Qt does not show (tst_base_fstime)
        UPDRAFT_COMPARE(QFile::permissions(path) & (QFileDevice::ReadGroup | QFileDevice::ReadOther),
                        QFileDevice::Permissions());
#endif
        world.core.saveCsv(world.dir.filePath("no/such/folder/x.csv"), "a");
        REQUIRE(world.heard("Couldn't save it"));
    }

    void whoIsNotKnownForgetsNoMachine()
    {
        ConsoleCoreWorld world;

        world.lastSeenAMonthAgo(ConsoleCoreWorld::kId.toStdString());
        world.core.calls()->forget({ ConsoleCoreWorld::kId });
        REQUIRE(world.heard("Sign in as an admin"));
        world.refresh(1);
    }

    void filesAreRememberedWhileTheyAreThere()
    {
        QTemporaryDir dir;
        QSettings settings(dir.filePath("s.ini"), QSettings::IniFormat);

        Recent::setSettings(&settings);

        QStringList files;

        for (int i = 0; i < 7; ++i)
        {
            files << dir.filePath(QString("k%1").arg(i));
            REQUIRE(base::Fs::writeFileAtomic(files.last().toStdString(), "x"));
            Recent::add("signing-key", files.last());
        }

        UPDRAFT_COMPARE(Recent::files("signing-key"),
                        QStringList({ files[6], files[5], files[4], files[3], files[2] }));
        QFile::remove(files[6]); // one that is gone is not offered
        UPDRAFT_COMPARE(Recent::files("signing-key").first(), files[5]);
        UPDRAFT_COMPARE(Recent::files("script"), QStringList());
        Recent::setSettings(nullptr);
    }
};

UPDRAFT_CASE(TstConsoleCore, harmlessWorkGoesOnTheClick)
UPDRAFT_CASE(TstConsoleCore, theRestIsStillAskedAbout)
UPDRAFT_CASE(TstConsoleCore, aNameNobodyVouchedForIsAskedAbout)
UPDRAFT_CASE(TstConsoleCore, withoutAKeyOrWhenItIsRefusedItIsAsked)
UPDRAFT_CASE(TstConsoleCore, aSavedKeyIsUsedWithoutAQuestion)
UPDRAFT_CASE(TstConsoleCore, aPickedKeyIsRememberedOnlyWhenAccepted)
UPDRAFT_CASE(TstConsoleCore, aSecondClickIsNotASecondCommand)
UPDRAFT_CASE(TstConsoleCore, anotherAccountsNumbersDoNotCount)
UPDRAFT_CASE(TstConsoleCore, aServerThatIgnoresTheConditionIsNotBelieved)
UPDRAFT_CASE(TstConsoleCore, whatIsAskedInTheBackgroundRaisesNoNotice)
UPDRAFT_CASE(TstConsoleCore, aVmIsCopied)
UPDRAFT_CASE(TstConsoleCore, severalVmsAndJobsAreOneQuestion)
UPDRAFT_CASE(TstConsoleCore, oneMachineIsWokenAtOnceAndTwoAreAskedAbout)
UPDRAFT_CASE(TstConsoleCore, aCommandGoesOutAgain)
UPDRAFT_CASE(TstConsoleCore, aServerThatLies)
UPDRAFT_CASE(TstConsoleCore, aScriptGoesOutAgainThroughItsOwnQuestion)
UPDRAFT_CASE(TstConsoleCore, whoApprovesHasToBeKnown)
UPDRAFT_CASE(TstConsoleCore, theReviewShowsAllOfItAndApprovesOnlyWithAnotherKey)
UPDRAFT_CASE(TstConsoleCore, resultsSayWhoApproved)
UPDRAFT_CASE(TstConsoleCore, aScriptIsSealedOnlyToWhomSomebodyVouchedFor)
UPDRAFT_CASE(TstConsoleCore, whoARunReaches)
UPDRAFT_CASE(TstConsoleCore, theSameAgainAsksOnlyOnce)
UPDRAFT_CASE(TstConsoleCore, onlyWhatChangesAfterTheFirstLookIsNews)
UPDRAFT_CASE(TstConsoleCore, aFinishedCommandIsAnnouncedOnce)
UPDRAFT_CASE(TstConsoleCore, theServersRecordIsRead)
UPDRAFT_CASE(TstConsoleCore, aTableIsSavedForItsOwnerOnly)
UPDRAFT_CASE(TstConsoleCore, whoIsNotKnownForgetsNoMachine)
UPDRAFT_CASE(TstConsoleCore, filesAreRememberedWhileTheyAreThere)
UPDRAFT_CASE(TstConsoleCore, nothingIsApprovedWhenNobodyCanBeAsked)
UPDRAFT_CASE(TstConsoleCore, controlsWaitTooWhenTheyNeedTwo)
