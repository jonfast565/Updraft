// The console without a window, against a real in-process fleet server: what is signed on the click and what is asked
// about first, with which key, what two people sign, who can read a script, and what is told. A stand-in answers for the
// person, and nothing is signed when nobody can be asked. The key store is in memory, and says it lasts.
#include "../support/FleetServerTest.h"
#include "Fetch.h"
#include "FleetServer.h"
#include "Operators.h"
#include "SealedScripts.h"
#include "Test.h"
#include "TestHttpServer.h"
#include "ThisComputer.h"
#include "LyingServer.h"
#include "Vouching.h"
#include "updraft/base/Text.h"
#include "updraft/base/Fs.h"
#include "updraft/db/Database.h"
#include "updraft/fleet_ui/VmCopy.h"
#include "updraft/fleet_ui/ActivityDesk.h"
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/PrivateScripts.h"
#include "updraft/fleet_ui/Recent.h"
#include "updraft/fleet_ui/ReviewDesk.h"
#include "updraft/fleet_ui/RuleForm.h"
#include "updraft/fleet_ui/ServerReason.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/packager_ui/KeyModel.h"

#include <QDir>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include "QtTestUtil.h"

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

struct Store final : secret_store::MemoryStore
{
    bool refuse = false;
    int reads = 0;

    Answer read(const std::string& name) override
    {
        ++reads;
        return refuse ? Answer{ std::nullopt, true } : MemoryStore::read(name);
    }

    bool persistent() const override { return true; }

    std::string describe() const override { return "the test store"; }
};

// A key ring of its own for one test; the one in memory afterwards.
struct Ring
{
    QTemporaryDir dir;
    std::shared_ptr<Store> store = std::make_shared<Store>();
    test::Operator alex = test::Operator::everything("Alex");
    test::Operator sam
    {
        "Sam",
        { "run-script", "job" }
    };
    test::TestFleet fleet = test::Operators::fleet({ &alex, &sam });
    test::ThisComputer here{ fleet };
    std::string key = alex.pair.secretKey, why;

    Ring()
    {
        fleet.account(alex.id()).may.emplace_back(Right::kEnrol);
        test::ThisComputer::know(fleet);
        reopen();
    }

    ~Ring() { KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string())); }

    void reopen() { KeyRing::use(std::make_unique<KeyRing>(store, dir.filePath("keys.json").toStdString())); }

    void save() { REQUIRE_MESSAGE(KeyRing::shared().add(key, &why), why); }

    // From now on two people sign these.
    void needsTwo(const std::vector<std::string>& actions)
    {
        fleet.file.twoPersonActions = actions;
        ++fleet.file.serial;
        REQUIRE(keys::KnownFleet::shared().take(fleet.json(), fleet.sig(), &why) == Trust::Taken::Changed);
    }

    QString file(const char* name, const std::string& k) const
    {
        REQUIRE(base::Fs::writeFileAtomic(dir.filePath(name).toStdString(), Crypto::toBase64(k)));
        return dir.filePath(name);
    }
};

const QString kId = "0123456789abcdef", kOther = "fedcba9876543210";

struct World
{
    QTemporaryDir dir;
    std::unique_ptr<FleetServer> server;
    QtFleetClient client;
    ConsoleCore core{ &client };
    QStringList asked, said;
    QString warned;
    KeyRef answer; // what the person signs with; none: they said no
    QList<notify::Notification> told;
    qint64 serial = 0; // each command after the one before, as the console counts them

    qint64 next() { return serial = std::max<qint64>(serial, QDateTime::currentSecsSinceEpoch()) + 1; }

    explicit World(const test::TestFleet* fleet = nullptr)
    {
        FleetServer::Options o;
        o.http.port = 0;
        o.adminToken = "admin";
        o.dataFile = file();
        o.rootFile =
            dir.filePath("root.pem").toStdString(); // asked to check nothing before a test gives it a trust file
        o.updates.folder = dir.filePath("updates").toStdString();
        o.retention.auditDays = 365;
        QDir().mkpath(dir.filePath("updates"));
        const test::TestFleet own;
        REQUIRE(base::Fs::writeFileAtomic(o.rootFile, (fleet ? *fleet : own).root.front().pem()));

        if (fleet)
        {
            publish(*fleet);
        }

        server = std::make_unique<FleetServer>(o);
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(*server, &err), qPrintable(err));
        machine(kId, "Lab host", R"({"vm.lab01":"suspended","vm.lab02":"started"})");
        QObject::connect(&core, &ConsoleCore::notice, &core,
                         [this](const QString& text)
                         {
                             said << text;
                         });
        QObject::connect(&core, &ConsoleCore::notificationRaised, &core,
                         [this](const notify::Notification& n)
                         {
                             told << n;
                         });
        core.setAskToApprove(
            [this](const ApprovalQuestion& q, ApprovalQuestion::Answer yes)
            {
                asked << q.summary;
                warned = q.warning;

                if (!answer.none())
                {
                    yes({ answer, {} });
                }
            });
        REQUIRE(client.setServer(QUrl(QString::fromStdString(base())), "admin").isEmpty());
        refresh(1);
    }

    void publish(const test::TestFleet& f) const
    {
        const std::string at = dir.filePath("updates/trust.json").toStdString();
        REQUIRE((base::Fs::writeFileAtomic(at, f.json()) && base::Fs::writeFileAtomic(at + ".sig", f.sig())));
    }

    // Alex says that this is the lab host: before that its name is the server's word, and nothing goes on a click.
    void vouched(const Ring& r)
    {
        test::Vouching::by(r.fleet, r.alex, *server, kId.toStdString(), "Lab host");
        core.joinDesk()->load();
        UPDRAFT_TRY_COMPARE(core.joinDesk()->doubt(kId), QString(), 10000);
    }

    void refresh(int machines)
    {
        client.refresh();
        UPDRAFT_TRY_COMPARE(int(client.machines().size()), machines, 10000);
    }

    std::string file() const { return dir.filePath("fleet.sqlite").toStdString(); }

    void lastSeenAMonthAgo(const std::string& id) const // behind the server's back
    {
        std::string err;
        const auto db = db::Database::open("sqlite://" + file(), &err);
        REQUIRE_MESSAGE(db, err);
        REQUIRE(db->execute("UPDATE machine_telemetry SET received = ? WHERE machine = ?",
                            { base::Time::toIso(base::Time::now() - std::chrono::days(30)), id }));
    }

    std::string base() const { return "http://127.0.0.1:" + std::to_string(server->port()); }

    test::Fetch::Answer call(const std::string& method, const std::string& path, const std::string& body = {}) const
    {
        return test::Fetch::run(method, base() + path, "admin", body);
    }

    void report(const std::string& entry) const
    {
        const auto a = test::Fetch::run("POST", base() + "/v1/report", "", R"({"reports":[)" + entry + "]}");
        REQUIRE_MESSAGE((a.status == 200 && (*Json::parse(a.body))["accepted"].asInt() == 1), a.body);
    }

    void machine(const QString& id, const std::string& label, const std::string& facts = "{}") const
    {
        report(R"({"type":"telemetry","machine":")" + id.toStdString() +
               R"(","platform":"macos-arm64","agent":"1.2.0","label":")" + label + R"(","facts":)" + facts + "}");
    }

    Json commands() const { return (*Json::parse(call("GET", "/admin/commands").body))["commands"]; }

    int sent() const { return int(commands().array().size()); }

    bool heard(const QString& part) const
    {
        return std::any_of(said.begin(), said.end(),
                           [&](const QString& t)
                           {
                               return t.contains(part);
                           });
    }

    void vm(VmOp op, const QString& name, const QString& snapshot = {})
    {
        fleet::VmEntry e;
        e.op = op;
        e.name = name.toStdString();
        e.snapshot = snapshot.toStdString();
        core.requestControl(ConsoleCore::vmCommand(op, { name }, kId, next(), snapshot),
                            ConsoleCore::vmSummary(e, "Lab host"), QString::fromStdString(fleet::Vms::warning(e)));
    }
};

EnrolledMachine joined(const std::string& id, Standing s, const std::string& name = {},
                       const std::string& key = Crypto::generateKeyPair().publicKey)
{
    EnrolledMachine m;
    m.machine = id;
    m.key = key;
    m.access = "open";
    m.standing = s;
    m.name = name;

    if (m.believed())
    {
        m.keys = { key };
    }

    return m;
}

} // namespace

class TstConsoleCore : public QObject
{
public:
    // ---- what is asked, and what goes on the click ----

    void harmlessWorkGoesOnTheClick()
    {
        Ring ring;
        ring.save();
        World d;
        d.vouched(ring);
        int n = 0;
        const auto goes = [&](const std::function<void()>& f)
        {
            d.said.clear();
            f();
            UPDRAFT_TRY(!d.said.isEmpty(), 10000);
            REQUIRE_MESSAGE(d.heard("Sent"), qPrintable(d.said.join('|')));
            UPDRAFT_COMPARE(d.sent(), ++n);
            REQUIRE_MESSAGE(d.asked.isEmpty(), qPrintable(d.asked.join('|')));
        };

        goes(
            [&]
            {
                d.vm(VmOp::Resume, "lab01");
            });
        goes(
            [&]
            {
                d.vm(VmOp::Start, "lab01");
            });
        goes(
            [&]
            {
                d.vm(VmOp::Suspend, "lab02");
            });
        goes(
            [&]
            {
                d.vm(VmOp::Snapshot, "lab02", "before-3");
            });

        for (const auto op : { JobOp::Pause, JobOp::Resume })
        {
            goes(
                [&]
                {
                    d.core.requestControl(ConsoleCore::jobCommand(op, "cmd-1a2b3c4d5e6f7a8b", { kId }, d.next()),
                                          "Pause it.");
                });
        }

        goes(
            [&]
            {
                d.core.requestPicture(kId, "lab02");
            });                                // last: it counts its own serial
        UPDRAFT_COMPARE(ring.store->reads, 0); // held since it was saved
    }

    void theRestIsStillAskedAbout()
    {
        Ring ring;
        ring.save();
        World d;
        d.vm(VmOp::Stop, "lab02");
        d.vm(VmOp::Delete, "lab02");
        d.vm(VmOp::Revert, "lab02", "x1");
        d.vm(VmOp::DeleteSnapshot, "lab02", "x1");
        d.core.requestControl(ConsoleCore::jobCommand(JobOp::Stop, "cmd-1a2b3c4d5e6f7a8b", { kId }, 0), "Stop it.");
        UPDRAFT_COMPARE(int(d.asked.size()), 5);
        d.core.requestControl(ConsoleCore::vmCommand(VmOp::Start, { "lab01" }, kId, 0), "Start it.",
                              "Something to know."); // a warning
        UPDRAFT_COMPARE(int(d.asked.size()), 6);

        // more than one machine, everyone, and a script are never harmless
        fleet::Command c = *ConsoleCore::vmCommand(VmOp::Start, { "lab01" }, kId, 0).command;
        REQUIRE(ConsoleCore::harmless(c));
        auto two = c;
        two.machines.push_back(kOther.toStdString());
        auto group = c;
        group.hostGroups = { "lab" };
        auto all = c;
        all.allMachines = true;
        auto script = c;
        script.action = CommandAction::RunScript;

        for (const auto& x : { two, group, all, script })
        {
            REQUIRE(!ConsoleCore::harmless(x));
        }

        // two signatures needed: a person has to see that
        ring.needsTwo({ "vm" });
        d.core.fleetTrust()->refresh();
        d.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(d.asked.size()), 7);
        REQUIRE(d.asked.last().contains("two approvals"));
        test::Wait::wait(200);
        UPDRAFT_COMPARE(d.sent(), 0);
    }

    // No window that could ask: then nothing is signed, whatever it was.
    void nothingIsApprovedWhenNobodyCanBeAsked()
    {
        Ring ring;
        ring.save();
        World d;
        d.core.setAskToApprove({});
        d.vm(VmOp::Stop, "lab02");
        d.core.controlJobs(JobOp::Stop,
        {
            QJsonObject{ { "command", "cmd-1" }, { "machine", kId } },
            QJsonObject{ { "command", "cmd-2" }, { "machine", kId } }
        });
        d.core.openPush(CommandAction::CheckNow, {}, { kId });
        d.core.openTerminal(kId, "Lab host");
        d.core.openDesktop(kId, "Lab host");
        d.core.session()->askToSignIn();
        d.core.session()->showAccount();
        d.core.scriptDesk()->offer(
            { test::Operators::script(1, kId.toStdString()).script, { false, {}, { kId.toStdString() } }, 60, {} });
        test::Wait::wait(200);
        UPDRAFT_COMPARE(d.sent(), 0);
        REQUIRE(QGuiApplication::topLevelWindows().isEmpty());
    }

    // The name on the button is what the server says. It could be another machine's.
    void aNameNobodyVouchedForIsAskedAbout()
    {
        Ring ring;
        ring.save();
        World d;
        d.core.joinDesk()->load();
        UPDRAFT_TRY(d.core.joinDesk()->known(), 10000);
        d.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(d.asked.size()), 1);
        REQUIRE_MESSAGE((d.warned.contains("Nobody has vouched") && d.warned.contains("Lab host")),
                        qPrintable(d.warned));
        UPDRAFT_COMPARE(d.sent(), 0);
        d.vouched(ring);
        d.vm(VmOp::Start, "lab01");
        UPDRAFT_TRY(d.sent() == 1, 10000);
        UPDRAFT_COMPARE(int(d.asked.size()), 1);
        // the server gives it another name: the person vouched for "Lab host"
        d.machine(kId, "Payroll", R"({"vm.lab01":"suspended"})");
        d.refresh(1);
        d.core.joinDesk()->load();
        UPDRAFT_TRY(!d.core.joinDesk()->doubt(kId).isEmpty(), 10000);
        d.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(d.asked.size()), 2);
        REQUIRE_MESSAGE(d.warned.contains("Payroll"), qPrintable(d.warned));
        UPDRAFT_COMPARE(d.sent(), 1);
    }

    void withoutAKeyOrWhenItIsRefusedItIsAsked()
    {
        Ring ring;
        World d;
        d.vouched(ring);
        d.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(d.asked.size()), 1); // none saved
        ring.save();
        ring.reopen();
        ring.store->refuse = true;
        ring.store->reads = 0;
        d.vm(VmOp::Start, "lab01");
        d.vm(VmOp::Start, "lab01");
        UPDRAFT_COMPARE(int(d.asked.size()), 3);
        UPDRAFT_COMPARE(ring.store->reads, 1); // the system asked the person once
        UPDRAFT_COMPARE(d.sent(), 0);

        packager_ui::KeyModel k;
        k.begin();
        REQUIRE_MESSAGE(k.note().contains("refused by the test store"), qPrintable(k.note()));
        REQUIRE((k.key().none() && !k.ready() && !k.mayRemember()));
        ring.store->refuse = false;
        k.switchOver(); // "Use the saved key": asks again
        REQUIRE((k.key().isSaved() && k.ready() && k.note().isEmpty()));
    }

    // The saved key is nobody's business until it does not do.
    void aSavedKeyIsUsedWithoutAQuestion()
    {
        packager_ui::KeyModel none;
        REQUIRE((none.asks() && !none.ready()));
        Ring ring;
        ring.save();
        packager_ui::KeyModel k;
        REQUIRE((!k.asks() && k.key().isSaved()));
        k.offerOther();
        REQUIRE((k.asks() && k.key().isSaved()));
        k.begin();
        REQUIRE(!k.asks());
        UPDRAFT_COMPARE(ServerReason::text(404, "not found"), QString("This server is too old for that."));
        UPDRAFT_COMPARE(ServerReason::text(404, "there is no such machine"), QString("There is no such machine."));
    }

    void aPickedKeyIsRememberedOnlyWhenAccepted()
    {
        Ring ring;
        const QString file = ring.file("me.key", ring.key);
        packager_ui::KeyModel k;
        k.begin();
        k.use(file);
        REQUIRE((k.mayRemember() && k.remember() && k.other().isEmpty()));
        REQUIRE(KeyRing::shared().all().empty()); // nobody said yes
        k.setRemember(false);
        UPDRAFT_COMPARE(k.accepted(), QString());
        REQUIRE(KeyRing::shared().all().empty());
        k.begin();
        k.use(file);
        k.setRemember(true);
        UPDRAFT_COMPARE(k.accepted(), QString());
        UPDRAFT_COMPARE(KeyRing::shared().approvalKey().key, ring.key);
        REQUIRE(QFile::exists(file));

        k.begin();
        REQUIRE((k.key().isSaved() && k.ready() && !k.other().isEmpty()));
        k.switchOver(); // another key, for this once: never saved in passing
        REQUIRE((k.key().none() && !k.ready() && !k.mayRemember()));
        k.use(ring.file("other.key", Crypto::generateKeyPair().secretKey));
        UPDRAFT_COMPARE(k.key().path(), ring.dir.filePath("other.key").toStdString());
        UPDRAFT_COMPARE(k.accepted(), QString());
        UPDRAFT_COMPARE(KeyRing::shared().approvalKey().key, ring.key);
    }

    void aSecondClickIsNotASecondCommand()
    {
        Ring ring;
        ring.save();
        World d;
        d.vouched(ring);
        d.core.vmOp(kId, VmOp::Resume, { "lab01" }, {});
        d.core.vmOp(kId, VmOp::Resume, { "lab01" }, {});
        d.core.vmOp(kId, VmOp::Suspend, { "lab02" },
                    {}); // something else goes, with a higher serial than the one still on its way
        UPDRAFT_TRY(d.sent() == 2, 10000);
        test::Wait::wait(200);
        UPDRAFT_COMPARE(d.sent(), 2);
    }

    // Each account counts its commands apart: somebody's high number doesn't push the others'.
    void anotherAccountsNumbersDoNotCount()
    {
        Ring ring;
        ring.save();
        World d;
        d.vouched(ring);
        const test::Operator other = test::Operator::everything("Somebody");
        fleet::Command c = *ConsoleCore::vmCommand(VmOp::Start, { "lab02" }, kId, 0).command;
        c.serial = fleet::CommandVerifier::highestAllowedSerial(base::Time::now()) - 1000;
        UPDRAFT_COMPARE(d.call("POST", "/admin/commands", test::Operators::sign(c, other)).status, 200);
        d.client.refresh();
        UPDRAFT_TRY(PushPlanner::highestSerial(d.client.commands(), other.id()) == c.serial, 10000);
        UPDRAFT_COMPARE(PushPlanner::highestSerial(d.client.commands(), ring.alex.id()), qint64(0));
        d.core.requestControl(ConsoleCore::vmCommand(VmOp::Start, { "lab01" }, kId, 0), "Start it.");
        UPDRAFT_TRY(d.sent() == 2, 10000);

        for (const Json& one : d.commands().array())
        {
            if (one["account"].asString() == ring.alex.id())
            {
                REQUIRE(one["serial"].asInt() < c.serial);
            }
        }
    }

    // ---- several at once ----

    void aServerThatIgnoresTheConditionIsNotBelieved()
    {
        test::TestHttpServer old(
            [](const auto& c, const test::TestHttpServer::Request&)
            {
                // every machine, whatever was asked
                const std::string body = R"({"machines":[{"id":"0123456789abcdef"},{"id":"fedcba9876543210"}]})";
                c->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                         std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                c->close();
            });
        REQUIRE(old.start());
        QtFleetClient client;
        ConsoleCore core(&client);
        UPDRAFT_COMPARE(client.setServer(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(old.port())), "any"),
                        QString());
        QString problem;
        QStringList found{ "none yet" };
        core.findMachines("disk.free < 10 GB",
                          [&](const QString& why, const QStringList& ids, int)
                          {
                              problem = why;
                              found = ids;
                          });
        UPDRAFT_TRY(!problem.isEmpty(), 10000);
        REQUIRE_MESSAGE(problem.contains("too old"), qPrintable(problem));
        REQUIRE(found.isEmpty());
    }

    // The list of machines that joined is asked for at each connection and each new trust file: nobody pressed anything.
    void whatIsAskedInTheBackgroundRaisesNoNotice()
    {
        test::TestHttpServer old(
            [](const auto& c, const test::TestHttpServer::Request&)
            {
                const std::string body = R"({"ok":false,"message":"not found"})";
                c->write("HTTP/1.1 404 Not Found\r\nContent-Type: application/json\r\nContent-Length: " +
                         std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                c->close();
            });
        REQUIRE(old.start());
        QtFleetClient client;
        ConsoleCore core(&client);
        UPDRAFT_COMPARE(client.setServer(QUrl(QStringLiteral("http://127.0.0.1:%1").arg(old.port())), "any"),
                        QString());
        QSignalSpy said(core.joinDesk(), &JoinDesk::said), notices(&core, &ConsoleCore::notice);
        core.joinDesk()->load();
        UPDRAFT_TRY(!core.joinDesk()->problem().isEmpty(), 10000);
        UPDRAFT_COMPARE(core.joinDesk()->problem(), QString("This server is too old for that.")); // the page says it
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
        { // the last has no room for its number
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
        World d;
        d.answer = KeyRef::saved();
        d.core.vmCopies(kId, made);
        UPDRAFT_COMPARE(d.asked, QStringList{ "Copy the VM “lab01” on Lab host to “web1”, “web2” and start them." });
        UPDRAFT_TRY(d.sent() == 1, 10000);
    }

    void severalVmsAndJobsAreOneQuestion()
    {
        Ring ring;
        ring.save();
        World d;
        d.vouched(ring);
        d.core.vmOp(kId, VmOp::Stop, { "lab02" }, {});
        UPDRAFT_COMPARE(d.asked, QStringList{ "Stop the VM “lab02” on Lab host." });
        d.core.vmOp(kId, VmOp::Stop, { "lab01", "lab02" }, {});
        REQUIRE_MESSAGE(d.asked.last().contains("the VMs “lab01”, “lab02” on Lab host"), qPrintable(d.asked.last()));
        UPDRAFT_COMPARE(d.sent(), 0);

        d.asked.clear();
        const auto job = [](const char* command)
        {
            return QJsonObject
            {
                { "command", command },
                { "machine", kId },
                { "kind", "script" },
                { "interpreter", "bash" }
            };
        };

        d.core.controlJobs(JobOp::Pause, { job("cmd-1") }); // one, with a saved key: at once
        UPDRAFT_TRY(d.sent() == 1, 10000);
        UPDRAFT_TRY(d.heard("24 hours"), 5000);
        d.answer = KeyRef::saved();
        d.core.controlJobs(JobOp::Stop, { job("cmd-1"), job("cmd-2") });
        UPDRAFT_TRY(d.sent() == 3, 10000);
        UPDRAFT_COMPARE(d.asked.size(), 1);

        for (const char* part : { "Stop 2 jobs", "cmd-1", "cmd-2", "Lab host" })
        {
            REQUIRE_MESSAGE(d.asked[0].contains(part), qPrintable(d.asked[0]));
        }
    }

    void oneMachineIsWokenAtOnceAndTwoAreAskedAbout()
    {
        Ring ring;
        ring.save();
        World d;
        const QStringList sleepers{ kOther, "1234123412341234" };
        const auto wakes = [&](const QString& id, const char* network, const char* macs, const char* send)
        {
            d.report(R"({"type":"machine_wake","machine":")" + id.toStdString() + R"(","network":")" + network +
                     R"(","macs":)" + macs + R"(,"send":)" + send + "}");
        };

        d.machine(sleepers[0], "Lobby");
        d.machine(sleepers[1], "Den");

        for (const QString& id : sleepers)
        {
            d.lastSeenAMonthAgo(id.toStdString());
        }

        d.refresh(3);
        d.core.askHowToWake({ sleepers[0] });
        UPDRAFT_TRY(d.heard("Lobby has not reported how to wake it (report.wake)."), 10000);
        wakes(kId, "office", "[]", "true");
        wakes(sleepers[0], "office", R"(["a4:83:e7:01:02:03"])", "false");
        wakes(sleepers[1], "office", R"(["a4:83:e7:01:02:04"])", "false");
        d.core.askHowToWake(sleepers);
        UPDRAFT_TRY(d.asked.size() == 1, 10000);
        test::Wait::wait(200);
        UPDRAFT_COMPARE(d.sent(), 0);
        d.asked.clear();
        d.core.askHowToWake({ sleepers[0] });
        UPDRAFT_TRY(d.sent() == 1, 10000);
        REQUIRE(d.asked.isEmpty());
        UPDRAFT_TRY(d.heard("Waiting for Lobby to report."), 5000);

        // on two networks: one question, one command for each
        const QString den = "00000000000000d1", friendly = "00000000000000d2";
        d.machine(den, "Attic");
        d.machine(friendly, "Kitchen");
        wakes(den, "home", R"(["a4:83:e7:01:02:05"])", "false");
        wakes(friendly, "home", "[]", "true");
        d.lastSeenAMonthAgo(den.toStdString());
        d.refresh(5);
        d.answer = KeyRef::saved();
        d.core.askHowToWake({ sleepers[0], den });
        UPDRAFT_TRY(d.sent() == 3, 10000);
        UPDRAFT_COMPARE(d.asked.size(), 1);
        REQUIRE_MESSAGE(
            (d.asked[0].contains("Wake Lobby through Lab host.") && d.asked[0].contains("Wake Attic through Kitchen.")),
            qPrintable(d.asked[0]));
    }

    // ---- once more ----

    // The same command again, or only where it failed: from the signed bytes, asked about, and signed anew.
    void aCommandGoesOutAgain()
    {
        Ring ring;
        World d;
        d.machine(kOther, "Front desk");
        d.refresh(2);
        const auto send = [&](const test::Operator& by)
        {
            const PushTarget t
            {
                false,
                {},
                {
                    kId.toStdString(),
                    kOther.toStdString()
                }
            };

            const auto built = PushPlanner::build(CommandAction::Install, "acme-app", "2.1.0", t, false,
                                                  QDateTime::currentDateTimeUtc(), d.next());
            REQUIRE_MESSAGE(built.command, built.error);
            UPDRAFT_COMPARE(d.call("POST", "/admin/commands", test::Operators::sign(*built.command, by)).status, 200);
            return *built.command;
        };

        const auto first = send(ring.alex);
        d.report(R"({"type":"command_result","machine":")" + kId.toStdString() + R"(","command":")" + first.id +
                 R"(","outcome":"failed","code":"download","final":true})");
        d.client.refresh();
        UPDRAFT_TRY(d.client.commands().size() == 1, 10000);
        d.core.pushAgain()->again(QString::fromStdString(first.id)); // and the person says no
        UPDRAFT_TRY(d.asked.size() == 1, 10000);

        for (const char* part : { "acme-app 2.1.0", "Lab host", "Front desk" })
        {
            REQUIRE_MESSAGE(d.asked[0].contains(part), qPrintable(d.asked[0]));
        }

        UPDRAFT_COMPARE(d.sent(), 1);
        d.answer = KeyRef::file(ring.file("signing.key", ring.key).toStdString());
        d.core.pushAgain()->retryFailed(QString::fromStdString(first.id));
        UPDRAFT_TRY(d.sent() == 2, 10000);
        REQUIRE_MESSAGE((d.asked[1].contains("Lab host") && !d.asked[1].contains("Front desk")),
                        qPrintable(d.asked[1]));
        const Json newest = d.commands()[0];
        UPDRAFT_COMPARE(newest["targets"]["machines"].size(), std::size_t(1));
        REQUIRE((newest["id"].asString() != first.id && newest["serial"].asInt() > first.serial));

        // signed by nobody this computer knows: not offered for signing
        d.serial = newest["serial"].asInt();
        const auto strange = send(test::Operator::everything("Somebody"));
        d.core.pushAgain()->again(QString::fromStdString(strange.id));
        UPDRAFT_TRY(d.heard("isn't approved by anybody in the trust file"), 10000);
        UPDRAFT_COMPARE(d.sent(), 3);
        UPDRAFT_COMPARE(d.asked.size(), 2);
    }

    // The server changes its answers under the console's hands: what goes out is what was approved, or nothing.
    void aServerThatLies()
    {
        Ring ring;
        World d;
        d.machine(kOther, "Front desk");
        d.refresh(2);
        d.vouched(ring);
        d.answer = KeyRef::file(ring.file("signing.key", ring.key).toStdString());
        test::LyingServer liar(d.base());
        REQUIRE(d.client.setServer(QUrl(QString::fromStdString(liar.base())), "admin").isEmpty());
        UPDRAFT_TRY(d.client.connected(), 10000);

        // Another key under a machine's name: whoever vouched did not vouch for that one
        d.core.joinDesk()->load();
        UPDRAFT_TRY(d.core.joinDesk()->known(), 10000);
        UPDRAFT_TRY_COMPARE(d.core.joinDesk()->doubt(kId), QString(), 10000);
        liar.about("/admin/enrolment",
                   [](Json& j)
                   {
                       Json all = Json::Array{};

                       for (const Json& m : j["machines"].array())
                       {
                           all.push(Json(m).set("key", Crypto::toBase64(Crypto::generateKeyPair().publicKey)));
                       }

                       j.set("machines", std::move(all));
                   });
        d.core.joinDesk()->load();
        UPDRAFT_TRY(d.core.joinDesk()->doubt(kId).contains("Nobody has vouched"), 10000);

        // It failed on one machine, and the server names another that the command was never for
        const auto built = PushPlanner::build(CommandAction::Install, "acme-app", "2.1.0",
                                              PushTarget{ false, {}, { kId.toStdString() } }, false,
                                              QDateTime::currentDateTimeUtc(), d.next());
        REQUIRE_MESSAGE(built.command, built.error);
        const std::string id = built.command->id;
        UPDRAFT_COMPARE(d.call("POST", "/admin/commands", test::Operators::sign(*built.command, ring.alex)).status,
                        200);
        d.report(R"({"type":"command_result","machine":")" + kId.toStdString() + R"(","command":")" + id +
                 R"(","outcome":"failed","code":"download","final":true})");
        d.client.refresh();
        UPDRAFT_TRY(d.client.commands().size() == 1, 10000);
        const std::string where = "/admin/commands/" + id + "/machines";
        liar.rewrite(where,
                     [](std::string& body)
                     {
                         body = base::Text::replaceAll(body, kId.toStdString(), kOther.toStdString());
                     });
        d.core.pushAgain()->retryFailed(QString::fromStdString(id));
        UPDRAFT_TRY(liar.asked(where) == 1 && !d.said.isEmpty(), 10000);
        UPDRAFT_COMPARE(d.sent(), 1);
        liar.rewrite(where, {});
        d.asked.clear();
        d.core.pushAgain()->retryFailed(QString::fromStdString(id));
        UPDRAFT_TRY(d.sent() == 2, 10000);
        REQUIRE_MESSAGE(d.asked[0].contains("Lab host"), qPrintable(d.asked[0]));

        // The signed bytes of another command in the place of the one that was asked for
        const auto other =
            PushPlanner::build(CommandAction::Restart, {}, {}, PushTarget{ false, {}, { kId.toStdString() } }, false,
                               QDateTime::currentDateTimeUtc(), d.next());
        REQUIRE_MESSAGE(other.command, other.error);
        const Json envelope = *Json::parse(test::Operators::sign(*other.command, ring.alex));
        liar.about("/admin/commands/" + id + "/envelope",
                   [&](Json& j)
                   {
                       j.set("envelope", envelope);
                   });
        d.said.clear();
        d.asked.clear();
        d.core.pushAgain()->again(QString::fromStdString(id));
        UPDRAFT_TRY(d.heard("Not sent again"), 10000);
        REQUIRE(d.asked.isEmpty());

        // A draft that says something else than when it was read
        const std::string wanted = Json()
                                       .set("reason", "why")
                                       .set("command", Json()
                                                           .set("action", "install")
                                                           .set("product", "acme-app")
                                                           .set("version", "2.1.0")
                                                           .set("machines", Json(Json::Array{ kId.toStdString() })))
                                       .dump();
        const auto left = d.call("POST", "/admin/drafts", wanted);
        REQUIRE_MESSAGE(left.status == 200, left.body);
        const QString draft = QString::fromStdString((*Json::parse(left.body))["id"].asString());
        d.core.drafts()->refresh();
        UPDRAFT_TRY(d.core.drafts()->find(draft) && d.core.drafts()->find(draft)->command, 10000);
        liar.rewrite("/admin/drafts",
                     [](std::string& body)
                     {
                         body = base::Text::replaceAll(body, "2.1.0", "1.0.0");
                     });
        d.core.drafts()->refresh();
        UPDRAFT_TRY(!d.core.drafts()->find(draft)->command, 10000);
        REQUIRE(d.core.drafts()->find(draft)->problem.contains("changed"));
    }

    // A script sent again goes through the scripts' own confirmation, with its typed count.
    void aScriptGoesOutAgainThroughItsOwnQuestion()
    {
        Ring ring;
        ring.save();
        World d;
        const auto built =
            PushPlanner::buildScript(test::Operators::script(1, "x", "echo again\n").script,
                                     { false, {}, { kId.toStdString() } }, QDateTime::currentDateTimeUtc(), d.next());
        REQUIRE(built.command);
        UPDRAFT_COMPARE(d.call("POST", "/admin/commands", test::SealedScripts::sign(*built.command, ring.alex)).status,
                        200);
        QString seen;
        d.core.scriptDesk()->setAskRun(
            [&](const ScriptDesk::Question& q, auto answer)
            {
                seen = QString::fromStdString(q.request.script.body);
                answer({});
            });
        d.core.pushAgain()->again(QString::fromStdString(built.command->id));
        UPDRAFT_TRY_COMPARE(seen, QString("echo again\n"), 10000);
        UPDRAFT_COMPARE(d.sent(), 1);
        REQUIRE(d.asked.isEmpty());
    }

    // ---- two people, and who signed ----

    void controlsWaitTooWhenTheyNeedTwo()
    {
        Ring ring;
        ring.needsTwo({ "job" });
        World d(&ring.fleet);
        d.core.fleetTrust()->refresh();
        d.answer = KeyRef::file(ring.file("signing.key", ring.key).toStdString());
        int offered = 0;
        QObject::connect(&d.core, &ConsoleCore::answersExpected, &d.core,
                         [&]
                         {
                             ++offered;
                         });
        d.core.requestControl(ConsoleCore::jobCommand(JobOp::Stop, "cmd-1", { kId }, 0), "Stop it.");
        REQUIRE(d.asked.last().contains("Needs two approvals"));
        UPDRAFT_TRY(d.heard("Approved first"), 10000);
        UPDRAFT_TRY_COMPARE(int(d.core.pending()->waiting().size()), 1, 10000);
        UPDRAFT_COMPARE(ApproverText::describe(d.core.pending()->waiting()[0].command()),
                        QString("Job control: stop cmd-1"));
        UPDRAFT_COMPARE(offered, 0);
        UPDRAFT_COMPARE(d.sent(), 0);
        // decided by nobody while no window can show it
        d.core.pending()->setAsk({});
        d.core.pending()->review(QString::fromStdString(d.core.pending()->waiting()[0].command().id));
        test::Wait::wait(200);
        UPDRAFT_COMPARE(int(d.core.pending()->waiting().size()), 1);
        UPDRAFT_COMPARE(d.sent(), 0);
    }

    // Whose key it is only the trust file says, and without a root there is none; a stranger's first signature the server keeps out.
    void whoApprovesHasToBeKnown()
    {
        Ring ring;
        ring.needsTwo({ "run-script" });
        test::ThisComputer::forget();
        World d(&ring.fleet);
        d.core.fleetTrust()->refresh();
        fleet::Command c = test::Operators::script(d.next(), kId.toStdString());
        c.needsTwo = true;
        d.core.sendCommand(c, KeyRef::file(ring.file("signing.key", ring.key).toStdString()));
        REQUIRE_MESSAGE(d.heard("Choose the root certificate"), qPrintable(d.said.join('|')));

        test::ThisComputer::know(ring.fleet);
        d.core.fleetTrust()->refresh();
        d.said.clear();
        const test::Operator stranger("", { "run-script" });
        QString why;
        d.core.sendCommand(c, KeyRef::file(ring.file("stranger.key", stranger.pair.secretKey).toStdString()),
                           [&](bool ok, const QString& message)
                           {
                               if (!ok)
                               {
                                   why = message;
                               }
                           });
        UPDRAFT_TRY_MESSAGE(why.contains("belongs to no account"), qPrintable(why), 5000);
        c.account = stranger.id();
        const auto letter = test::SealedScripts::of(c, { { kId.toStdString(), Crypto::generateKeyPair().publicKey } },
                                                    stranger.pair.secretKey, { ring.alex.pair.publicKey });
        const Json first =
            Json().set("envelope", *Json::parse(fleet::CommandSigner::approveFirst(letter, stranger.pair.secretKey)));
        REQUIRE(d.call("POST", "/admin/pending", first.dump()).status != 200);
        UPDRAFT_COMPARE(d.sent(), 0);
    }

    // The second person sees all of it, and signs only with a key of their own.
    void theReviewShowsAllOfItAndApprovesOnlyWithAnotherKey()
    {
        Ring ring;
        World d;
        auto c = test::Operators::script(100, kId.toStdString(), "#!/bin/sh\nrm -rf \"$d\"\necho done \u202e\n");
        c.script.args = { "--force" };
        c.hostGroups = { "lab" };
        const Trust trust = test::Operators::trust({ &ring.alex, &ring.sam });
        const auto opened = [&](const test::Operator& by)
        {
            return *fleet::CommandReview::open(test::Operators::envelope(c, { &by }), trust, base::Time::now(),
                                               nullptr);
        };

        ReviewDesk r(&d.core);
        r.ask(opened(ring.alex), { "cmd-50" });
        UPDRAFT_COMPARE(r.first(), QString("Approved first by Alex. The approval is genuine."));
        REQUIRE(r.note().contains("Approve the oldest first"));
        QStringList seen;

        for (const QVariantMap& row : r.facts()->rows())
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

        UPDRAFT_COMPARE(r.texts().size(), qsizetype(1));
        const QString body = r.texts().first().toMap().value("text").toString();
        REQUIRE((body.contains("rm -rf \"$d\"") && body.contains("<U+202E>")));
        bool done = false;
        QObject::connect(&r, &ReviewDesk::finished, &r,
                         [&]
                         {
                             done = true;
                         });
        r.approve();
        REQUIRE((!done && !r.whyNot().isEmpty())); // no key yet
        r.key()->use(ring.file("alex.key", ring.key));
        r.approve();
        REQUIRE_MESSAGE((!done && r.problem().contains("approved it first")), qPrintable(r.problem()));
        r.key()->use(ring.file("sam.key", ring.sam.pair.secretKey));
        UPDRAFT_COMPARE(r.problem(), QString());
        r.approve();
        REQUIRE(done);

        done = false;
        r.ask(opened(test::Operator("", { "run-script" })), {}); // nobody the trust file knows
        r.key()->use(ring.file("sam.key", ring.sam.pair.secretKey));
        r.approve();
        REQUIRE((!r.genuine() && !done));
        UPDRAFT_COMPARE(r.whyNot(), QString("Nobody should approve this one."));
    }

    // Names come from the trust file, by the fingerprints the machine reported; without it, the fingerprint.
    void resultsSayWhoApproved()
    {
        const test::Operator alex("Alex from IT", { "run-script" }), sam("Sam", { "run-script" }),
            stranger("", { "run-script" });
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

    // ---- who can read a script ----

    void aScriptIsSealedOnlyToWhomSomebodyVouchedFor()
    {
        Ring ring;
        World d;
        d.machine(kOther, "Front desk");
        d.refresh(2);
        PrivateScripts scripts(&d.client);
        const std::string a = kId.toStdString(), b = kOther.toStdString();
        const auto a1 = Crypto::generateKeyPair();
        const PushTarget one{ false, {}, { a } }, both{ true, {}, {} };
        REQUIRE(scripts.offer(one, false).problem.contains("Not in the fleet")); // the list is not here yet

        for (const char* name : { "", "Somebody's Mac" })
        { // the key alone is not enough: people choose machines by their name
            scripts.setMachines({ joined(a, Standing::Vouched, name, a1.publicKey) });
            REQUIRE(scripts.offer(one, false).problem.contains("Nobody has vouched for the name of: Lab host"));
        }

        scripts.setMachines({ joined(a, Standing::Vouched, "Lab host", a1.publicKey), joined(b, Standing::Open) });
        auto o = scripts.offer(one, false);
        REQUIRE_MESSAGE((o.problem.isEmpty() && o.ready == 1 && o.left == 0),
                        qPrintable(QStringLiteral("%1 %2 %3").arg(o.problem).arg(o.ready).arg(o.left)));
        UPDRAFT_COMPARE(o.readers(), QString("Only the machine and whoever approves can read it."));
        o = scripts.offer(both, false);
        REQUIRE_MESSAGE((o.problem.contains("Nobody has vouched for") && o.left == 1), qPrintable(o.problem));
        REQUIRE(scripts.offer(both, true).problem.isEmpty());
        scripts.setMachines(
        {
            joined(a, Standing::Vouched, "Lab host", a1.publicKey), joined(b, Standing::Vouched, "Front desk")
        }); // somebody just did
        o = scripts.offer(both, false);
        REQUIRE((o.problem.isEmpty() && o.left == 0));
        UPDRAFT_COMPARE(o.readers(), QString("Only these machines and whoever approves can read it."));
        scripts.setMachines({ joined(a, Standing::Broken), joined(b, Standing::Open) });
        REQUIRE((!scripts.offer(one, false).problem.isEmpty() &&
                 !scripts.offer(one, true).problem.isEmpty())); // leaving it out would leave nobody

        // what is sealed is sealed to the vouched key, and to a second person who may sign it
        const KeyRef mine = KeyRef::file(ring.file("signing.key", ring.key).toStdString());
        fleet::Command command =
            *PushPlanner::buildScript(test::Operators::script(1, a).script, both, QDateTime::currentDateTimeUtc(), 0)
                 .command;
        command.account = ring.alex.id(); // PushController::stamp does that before anything is sealed
        const std::vector<std::string> ids{ a };
        REQUIRE(!scripts.seal(command, mine, { true, ids }).command);
        scripts.setMachines({ joined(a, Standing::Vouched, "Lab host", a1.publicKey), joined(b, Standing::Open) });
        REQUIRE(!scripts.seal(command, mine, { false, ids }).command);
        auto sealed = scripts.seal(command, mine, { true, ids });
        REQUIRE_MESSAGE(sealed.command, sealed.error);
        REQUIRE((sealed.command->machines == std::vector<std::string>{ a } && !sealed.command->allMachines));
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
            joined(a, Standing::Vouched, "Lab host", a1.publicKey),
            joined(b, Standing::Vouched, "Front desk", b1.publicKey)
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

        UPDRAFT_COMPARE(scripts.offer(both, false).ids, (std::vector<std::string>{ a, b }));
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

        const PushTarget all{ true, {}, {} }, odd{ false, { "odd" }, {} },
            two{ false, {}, { id(0).toStdString(), id(4).toStdString() } };
        const ScriptReach r = ScriptReach::of(fleet, all, "bash");
        UPDRAFT_COMPARE(r.run.size(), qsizetype(7));
        UPDRAFT_COMPARE(r.offline, QStringList{ "web03" });
        UPDRAFT_COMPARE(r.cannot, (QStringList{ "web04", "web09" }));
        UPDRAFT_COMPARE(
            r.text("Bash"),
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
        ScriptRunRequest r
        {
            test::Operators::script(1, "x").script,
            { false, {}, { kId.toStdString() } },
            60,
            {}
        };

        ScriptRuns runs;
        REQUIRE(!runs.mayRunAgain(r));
        runs.sent("cmd-1", r);
        REQUIRE(!runs.mayRunAgain(r)); // sent is not run
        runs.results("cmd-1", { QJsonObject{ { "machine", kId }, { "outcome", "applied" }, { "code", "started" } } });
        REQUIRE(runs.mayRunAgain(r));
        auto text = r, args = r, longer = r, more = r, elsewhere = r;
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

    // ---- what is told ----

    void onlyWhatChangesAfterTheFirstLookIsNews()
    {
        World d;
        test::Wait::wait(200);
        UPDRAFT_COMPARE(d.told.size(), 0); // how the fleet already was is not news
        d.core.saveRules(QJsonArray{ RuleForm::compose("disk", "10 GB free", "disk.free_gb", "ge", "10", "") });
        UPDRAFT_TRY(d.heard("Rules saved."), 5000);
        d.machine(kId, "Lab host", R"({"disk.free_gb":3})");
        d.client.refresh();
        UPDRAFT_TRY(d.told.size() == 1, 10000);
        UPDRAFT_COMPARE(d.told[0].category, QString("compliance"));
        REQUIRE(d.told[0].title.contains("Lab host"));
    }

    void aFinishedCommandIsAnnouncedOnce()
    {
        Ring ring;
        World d;
        d.machine(kOther, "Front desk");
        d.refresh(2);
        const auto send = [&](const std::vector<std::string>& machines)
        {
            const auto built = PushPlanner::build(CommandAction::CheckNow, "", "", { false, {}, machines }, false,
                                                  QDateTime::currentDateTimeUtc(), d.next());
            UPDRAFT_COMPARE(d.call("POST", "/admin/commands", test::Operators::sign(*built.command, ring.alex)).status,
                            200);
            return built.command->id;
        };

        const auto finish = [&](const std::string& command, const QString& id, const char* outcome)
        {
            d.report(R"({"type":"command_result","machine":")" + id.toStdString() + R"(","command":")" + command +
                     R"(","outcome":")" + outcome + R"(","code":"health","final":true})");
        };

        const auto look = [&]
        {
            d.client.refresh();
            test::Wait::wait(30);
        };

        const auto news = [&]
        {
            int n = 0;

            for (const auto& x : d.told)
            {
                n += x.category == FleetEvents::kResults;
            }

            return n;
        };

        const std::string two = send({ kId.toStdString(), kOther.toStdString() }), single = send({ kId.toStdString() });
        UPDRAFT_TRY((look(), d.client.commands().size() == 2), 20000);
        finish(two, kId, "applied");
        finish(single, kId, "applied");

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

        for (const auto& n : d.told)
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
        REQUIRE(client.setServer(QUrl(QString::fromStdString(d.base())), "admin").isEmpty());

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
        World d(&ring.fleet);
        const auto send = [&](const test::Operator& by)
        {
            const auto built =
                PushPlanner::build(CommandAction::Install, "acme", "1.2.3", { false, {}, { kId.toStdString() } }, false,
                                   QDateTime::currentDateTimeUtc(), d.next());
            return d.call("POST", "/admin/commands", test::Operators::sign(*built.command, by)).status;
        };

        UPDRAFT_COMPARE(send(ring.alex), 200);
        REQUIRE(send(test::Operator::everything("Somebody")) != 200);
        UPDRAFT_COMPARE(
            d.call("PUT", "/admin/rules",
                   R"({"rules":[{"id":"disk-space","title":"Free space","fact":"disk.free_gb","op":"gt","value":10}]})")
                .status,
            200);
        ActivityDesk a(&d.core);
        a.setView(ActivityDesk::Record);
        a.setShown(true);
        UPDRAFT_TRY(a.rows()->count() >= 3, 10000);
        const auto cell = [&](int row, const char* what)
        {
            return a.rows()->rows()[row].value(what).toString();
        };

        UPDRAFT_COMPARE(cell(0, "details"), QString("added disk-space; 1 rule now, by shared admin token"));
        UPDRAFT_COMPARE(cell(1, "result"), QString("Refused")); // in words, not by colour alone
        REQUIRE_MESSAGE(cell(1, "details").contains("does not trust"), qPrintable(cell(1, "details")));
        REQUIRE_MESSAGE(cell(2, "details").startsWith("install acme 1.2.3 to 1 machine"),
                        qPrintable(cell(2, "details")));
        REQUIRE(cell(2, "details").contains(QString::fromStdString(ring.alex.id())));
        REQUIRE_MESSAGE(a.note().contains("removed after"), qPrintable(a.note()));
    }

    // ---- files, and machines that are gone ----

    void aTableIsSavedForItsOwnerOnly()
    {
        World d;
        const QString path = d.dir.filePath("machines.csv");
        d.core.saveCsv(path, "a,b\r\n");
        REQUIRE(d.heard("readable only by you"));
#ifndef _WIN32 // there it is an access list, which Qt does not show (tst_base_fstime)
        UPDRAFT_COMPARE(QFile::permissions(path) & (QFileDevice::ReadGroup | QFileDevice::ReadOther),
                        QFileDevice::Permissions());
#endif
        d.core.saveCsv(d.dir.filePath("no/such/folder/x.csv"), "a");
        REQUIRE(d.heard("Couldn't save it"));
    }

    void theSharedTokenForgetsNoMachine()
    {
        World d;
        d.lastSeenAMonthAgo(kId.toStdString());
        d.core.forget({ kId });
        REQUIRE(d.heard("Sign in as an admin"));
        d.refresh(1);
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
UPDRAFT_CASE(TstConsoleCore, theSharedTokenForgetsNoMachine)
UPDRAFT_CASE(TstConsoleCore, filesAreRememberedWhileTheyAreThere)
UPDRAFT_CASE(TstConsoleCore, nothingIsApprovedWhenNobodyCanBeAsked)
UPDRAFT_CASE(TstConsoleCore, controlsWaitTooWhenTheyNeedTwo)
