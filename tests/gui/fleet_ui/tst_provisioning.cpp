// Network boot and virtual machines in the console, without the window: each field's check, the files that are exchanged
// with updraftctl, what has to be agreed to, and the command that arrives at a real in-process fleet server.
#include "../support/FleetServerTest.h"
#include "../support/Me.h"
#include "FleetServer.h"
#include "Fetch.h"
#include "Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_ui/BootProfilesForm.h"
#include "updraft/fleet_ui/SendDesk.h"
#include "updraft/fleet_ui/VmListForm.h"
#include "updraft/secret_store/SecretStore.h"

#include <QFile>
#include <QTemporaryDir>
#include "QtTestUtil.h"

using namespace updraft;
using namespace updraft::fleet_ui;
using fleet::CommandAction;
using keys::KeyRing;

namespace
{

const QString kHost = "0123456789abcdef", kOther = "fedcba9876543210", kSha(64, u'a');

struct World
{
    QTemporaryDir dir;
    test::Me alex
    {
        "Alex"
    };
    FleetServer server
    {
        [this]
        {
            FleetServer::Options o;
            o.adminToken = "admin";
            alex.serve(dir.path().toStdString(), &o);
            return o;
        }()
    };
    QtFleetClient client;
    ConsoleCore core{ &client };
    SendDesk desk{ &core };

    World()
    {
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        QString err;
        REQUIRE_MESSAGE(FleetServerTest::start(server, &err), qPrintable(err));
        report(
            kHost, "Lab host",
            R"({"vms.count":2,"vm.lab01":"started","vm.lab02":"stopped","vmsnaps.lab01":"1","vmsnaps.lab02":"unsupported","vms.networks":"lab","vms.on.fusion":"lab01 lab02","vms.others.fusion":"Windows 11/Z","vms.others.fusion.2":"last one","vmsnap.lab01.clean":"2026-12-01T10:00:00Z 100 without"})");
        report(kOther, "Lobby", "{}");
        REQUIRE(client.setServer(QUrl(base()), "admin").isEmpty());
        refresh(2);
    }

    void refresh(int machines)
    {
        client.refresh();
        UPDRAFT_TRY_COMPARE(int(client.machines().size()), machines, 10000);
    }

    QString base() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.port()); }

    void report(const QString& id, const std::string& name, const std::string& facts) const
    {
        const std::string body = R"({"reports":[{"type":"telemetry","machine":")" + id.toStdString() +
                                 R"(","platform":"linux-x64","agent":"1.2.0","label":")" + name + R"(","facts":)" +
                                 facts + "}]}";
        UPDRAFT_COMPARE(test::Fetch::run("POST", base().toStdString() + "/v1/report", "", body).status, 200);
    }

    QString file(const QString& name, const QByteArray& text) const
    {
        QFile f(dir.filePath(name));
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(text);
        return f.fileName();
    }

    static std::string content(const QString& path)
    {
        QFile f(path);
        REQUIRE(f.open(QIODevice::ReadOnly));
        return f.readAll().toStdString();
    }

    BootProfilesForm* netboot()
    {
        desk.begin({ CommandAction::Netboot, {}, {}, std::nullopt, {} });
        return desk.formOf<BootProfilesForm>();
    }

    VmListForm* vms()
    {
        desk.begin({ CommandAction::Vm, {}, {}, std::nullopt, {} });
        auto* f = desk.formOf<VmListForm>();
        f->set("op", "start");
        UPDRAFT_TRY(!f->offers().value("name").toStringList().isEmpty(),
                    10000); // what the machines report comes a moment later
        f->set("op", "create");
        return f;
    }

    // Signs and sends what is filled in, and gives back the command as the machine would read it.
    fleet::Command sent()
    {
        desk.target()->choose({ false, {}, { kHost.toStdString() } });
        desk.goTo(SendDesk::Review);
        UPDRAFT_COMPARE(desk.step(), int(SendDesk::Review));
        desk.key()->use(file("alex.key", QByteArray::fromStdString(base::Crypto::toBase64(alex.who.pair.secretKey))));
        UPDRAFT_COMPARE(desk.whyNot(), QString());
        desk.next();
        UPDRAFT_COMPARE(desk.problem(), QString());
        base::Json reply;
        const std::string poll = R"({"reports":[],"machine":")" + kHost.toStdString() + R"(","after":{}})";
        const auto arrived = [&]
        {
            reply = *base::Json::parse(test::Fetch::run("POST", base().toStdString() + "/v1/report", "", poll).body);
            return reply["commands"].isArray() && !reply["commands"].array().empty();
        };

        UPDRAFT_TRY(arrived(), 10000);
        const base::Json& envelope = reply["commands"].array().back();
        const auto v =
            fleet::CommandVerifier::verify(envelope.isString() ? envelope.asString() : envelope.dump(),
                                           alex.fleet.trust(), { kHost.toStdString(), {}, base::Time::now(), {} });
        REQUIRE(v.command);
        return *v.command;
    }
};

void fillDebian(BootProfilesForm* f, const QString& host, const QString& mac)
{
    f->set("hostname", host);
    f->set("mac", mac);
    f->set("kind", "debian");

    for (const char* file : { "kernel", "initrd" })
    {
        f->set(QString(file) + ".name", QString("debian-") + file);
        f->set(QString(file) + ".sha256", kSha);
    }

    f->set("config", "wget {{done_url}}\n");
}

QStringList fileKeys(BootProfilesForm* f)
{
    QStringList out;

    for (const auto& r : f->files()->rows())
    {
        out << r.value("key").toString();
    }

    return out;
}

} // namespace

class TstProvisioning : public QObject
{
public:
    void everyFieldOfAProfileIsChecked()
    {
        World w;
        auto* f = w.netboot();
        UPDRAFT_COMPARE(w.desk.action(), QString("netboot"));
        UPDRAFT_COMPARE(f->records()->count(), 1);
        REQUIRE(f->problems().isEmpty());                 // empty is no mistake yet
        REQUIRE(w.desk.whyNot().contains("MAC address")); // but asked for
        f->set("mac", "52-54-00-AA-BB");
        REQUIRE(f->problems().contains("mac"));
        REQUIRE(f->records()->rows()[0].value("line").toString().startsWith("MAC address: "));
        f->set("mac", "53-54-00-AA-BB-01");
        REQUIRE(f->problems().contains("mac")); // for many machines, not for one
        f->set("mac", "52-54-00-AA-BB-01");
        UPDRAFT_COMPARE(f->values().value("mac").toString(), QString("52:54:00:aa:bb:01"));
        REQUIRE(!f->problems().contains("mac"));
        f->set("hostname", "Web 01");
        REQUIRE(f->problems().contains("hostname"));
        f->set("hostname", "Web01");
        UPDRAFT_COMPARE(f->values().value("hostname").toString(), QString("web01"));
        f->set("kernel.name", "../vmlinuz");
        f->set("kernel.sha256", "12");
        UPDRAFT_COMPARE(f->files()->rows()[0].value("shaProblem").toString(), QString("64 digits, this has 2."));
        REQUIRE(!f->files()->rows()[0].value("nameProblem").toString().isEmpty());
        f->set("cmdline", "quiet; reboot");
        REQUIRE(f->problems().contains("cmdline"));
        f->set("cmdline", "quiet");
        fillDebian(f, "web01", "52:54:00:aa:bb:01");
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());

        f->duplicate();
        UPDRAFT_COMPARE(f->values().value("hostname").toString(), QString("web02"));
        UPDRAFT_COMPARE(f->values().value("mac").toString(), QString());
        f->set("mac", "52:54:00:aa:bb:01");
        REQUIRE(f->problems().value("mac").toString().contains("twice"));
        f->set("mac", "52:54:00:aa:bb:02");
        f->set("hostname", "web01");
        REQUIRE(f->problems().contains("hostname"));
        f->set("hostname", "web02");
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
        const QString long1(20 * 1024, u'x');
        f->set("config", long1);
        f->choose(f->records()->rows()[0].value("key").toString());
        f->set("config", long1);
        REQUIRE(f->problems().value("config").toString().contains("32 KiB"));
    }

    void eachSystemAsksForItsOwnFiles()
    {
        World w;
        auto* f = w.netboot();

        const std::pair<const char*, QStringList> kinds[] =
        {
            {
                "debian",
                { "kernel", "initrd", "agent" }
            },
            {
                "rhel",
                { "kernel", "initrd", "agent" }
            },
            {
                "ubuntu",
                { "kernel", "initrd", "iso", "agent" }
            },
            {
                "proxmox",
                { "kernel", "initrd", "iso", "agent" }
            },
            {
                "windows",
                { "bcd", "boot_sdi", "boot_wim", "tools", "agent" }
            }
        };

        UPDRAFT_COMPARE(f->choices().value("kind").toList().size(),
                        std::size(kinds)); // a new system shows up here by itself

        for (const auto& [kind, files] : kinds)
        {
            f->set("kind", kind);
            UPDRAFT_COMPARE(fileKeys(f), files);
            UPDRAFT_COMPARE(f->values().contains("cmdline"), QString(kind) != "windows");
        }

        REQUIRE(!f->values().contains("guest_tools"));
        f->set("hypervisor", "qemu");
        REQUIRE(f->values().value("guest_tools").toBool());
        f->example();
        UPDRAFT_COMPARE(fileKeys(f).size(), 10); // the five drivers of a virtio card
        f->removeDriver("drivers.1");
        UPDRAFT_COMPARE(f->files()->rows()[6].value("name").toString(), QString("netkvm.cat"));
        f->addDriver();
        f->set("drivers.4.name", "readme.txt");
        REQUIRE(!f->files()->rows().last().value("nameProblem").toString().isEmpty());
        f->set("drivers.4.name", "NETKVM.inf");
        REQUIRE(f->files()->rows().last().value("nameProblem").toString().contains("twice"));
        f->set("agent.name", "agent.deb");
        REQUIRE(!f->files()->rows()[4].value("nameProblem").toString().isEmpty());
        f->set("kind", "proxmox");
        UPDRAFT_COMPARE(f->files()->rows()[3].value("nameProblem").toString(), QString());
    }

    void theAnswerFileSaysWhatNothingFillsIn()
    {
        World w;
        auto* f = w.netboot();

        for (const QVariant& system : f->choices().value("kind").toList())
        {
            f->set("kind", system.toMap().value("value"));
            UPDRAFT_COMPARE(f->whyNoExample(), QString()); // another system's example gives way
            f->example();
            UPDRAFT_COMPARE(f->answerNote(), QString());
            REQUIRE(!f->placeholders().isEmpty());
        }

        f->set("kind", "debian");
        f->set("config", "{{hostnme}} {{done_url}}");
        UPDRAFT_COMPARE(f->unknownWords(), QStringList{ "{{hostnme}}" });
        REQUIRE(f->answerNote().contains("{{hostnme}}"));
        REQUIRE(!f->whyNoExample().isEmpty());
        f->example();
        UPDRAFT_COMPARE(f->values().value("config").toString(), QString("{{hostnme}} {{done_url}}"));
        f->set("config", "{{hostname}}");
        REQUIRE(f->answerNote().contains("{{done_url}}"));
        REQUIRE(f->cautions().size() > 2);
    }

    void aFileIsKnownByItsLocalCopy()
    {
        World w;
        auto* f = w.netboot();
        const QByteArray content(9 << 20, 'x');
        const QString path = w.file("linux", content);
        f->setCopyPick(
            [path]
            {
                return path;
            });
        f->chooseCopy("kernel");
        UPDRAFT_COMPARE(f->reading(), QString("Kernel"));
        REQUIRE(!w.desk.whyNot().isEmpty());
        f->add(); // it goes to the machine it was read for
        UPDRAFT_TRY(f->reading().isEmpty(), 10000);
        UPDRAFT_COMPARE(f->files()->rows()[0].value("sha").toString(), QString());
        f->choose(f->records()->rows()[0].value("key").toString());
        UPDRAFT_COMPARE(f->files()->rows()[0].value("sha").toString(),
                        QString::fromStdString(base::Crypto::sha256Hex(content.toStdString())));
        UPDRAFT_COMPARE(f->files()->rows()[0].value("name").toString(), QString("linux"));
        f->readCopy("initrd", path);
        f->stopReading();
        UPDRAFT_TRY(f->reading().isEmpty(), 10000);
        UPDRAFT_COMPARE(f->files()->rows()[1].value("sha").toString(), QString());
        f->readCopy("initrd", w.dir.filePath("absent"));
        UPDRAFT_TRY(f->noteBad(), 10000);
        // the same file for the next machine: its hash comes along
        f->add();
        REQUIRE(f->files()->rows()[0].value("known").toStringList().contains("linux"));
        f->take("kernel", "linux");
        UPDRAFT_COMPARE(f->files()->rows()[0].value("shaProblem").toString(), QString());
        REQUIRE(!f->files()->rows()[0].value("sha").toString().isEmpty());
    }

    void profilesArriveAsFilledIn()
    {
        World w;
        auto* f = w.netboot();
        fillDebian(f, "web01", "52:54:00:aa:bb:01");
        f->set("kind", "windows");
        f->addDriver();
        f->set("kind", "debian"); // what Windows would have taken is not sent
        f->add();
        fillDebian(f, "web02", "52:54:00:aa:bb:02");
        UPDRAFT_COMPARE(w.desk.sentence(), QString("Install web01 (Debian), web02 (Debian) over the network"));
        UPDRAFT_COMPARE(w.desk.losses().size(), 0);
        UPDRAFT_COMPARE(w.desk.periods()[w.desk.period()], QString("24 hours"));
        w.desk.target()->setKind(TargetModel::Everyone);
        UPDRAFT_COMPARE(w.desk.refusals().size(), 0); // nobody says whether it is a boot server
        const fleet::Command c = w.sent();
        REQUIRE(c.action == CommandAction::Netboot);
        UPDRAFT_COMPARE(c.netboot.profiles.size(), std::size_t(2));
        UPDRAFT_COMPARE(c.netboot.profiles[1].hostname, std::string("web02"));
        UPDRAFT_COMPARE(c.netboot.profiles[0].config, std::string("wget {{done_url}}\n"));
        REQUIRE(c.netboot.profiles[0].drivers.empty());
    }

    void manyMachinesAreSummedUp()
    {
        World w;
        auto* f = w.netboot();
        fillDebian(f, "web08", "52:54:00:aa:bb:01");

        for (int i = 0; i < 4; ++i)
        {
            f->duplicate();
        }

        UPDRAFT_COMPARE(f->values().value("hostname").toString(), QString("web12"));
        UPDRAFT_COMPARE(f->sentence(), QString("Install 5 machines over the network: web08, web09, web10 and 2 more"));

        while (f->whyNotAdd().isEmpty())
        {
            f->add();
        }

        UPDRAFT_COMPARE(f->records()->count(), 64);
        f->duplicate();
        UPDRAFT_COMPARE(f->records()->count(), 64);
    }

    void clearingIsAChoiceOfItsOwn()
    {
        World w;
        auto* f = w.netboot();
        f->remove();
        UPDRAFT_COMPARE(f->records()->count(), 0);
        REQUIRE(!w.desk.whyNot().isEmpty()); // an empty list clears nothing
        REQUIRE(f->undoable());
        f->undo();
        UPDRAFT_COMPARE(f->records()->count(), 1);
        f->openFile(w.file("none.json", R"({"profiles":[]})"));
        REQUIRE(f->noteBad());
        UPDRAFT_COMPARE(f->records()->count(), 1);
        f->setClearing(true);
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
        UPDRAFT_COMPARE(w.desk.losses().size(), 1);
        w.desk.target()->choose({ false, {}, { kHost.toStdString() } });
        w.desk.goTo(SendDesk::Review);
        REQUIRE(w.desk.whyNot().contains("lost"));
        w.desk.setUnderstood(true);
        const fleet::Command c = w.sent();
        REQUIRE(c.action == CommandAction::Netboot);
        REQUIRE(c.netboot.profiles.empty());
    }

    void profileFilesGoBackAndForth()
    {
        World w;
        auto* f = w.netboot();
        const auto e = fleet::ProfilesFile::example("ubuntu");
        w.file(QString::fromStdString(e.configName), QByteArray::fromStdString(e.config));
        const QString path = w.file("profiles.json", QByteArray::fromStdString(e.profiles)),
                      saved = w.dir.filePath("saved.json");
        f->setPicks(
            [path]
            {
                return path;
            },
            [saved]
            {
                return saved;
            });
        f->open();
        UPDRAFT_COMPARE(f->values().value("config").toString(), QString::fromStdString(e.config));
        REQUIRE(w.desk.whyNot().contains("Kernel")); // the starter's hashes are no hashes
        f->save();
        REQUIRE(!QFile::exists(saved)); // nothing that would be refused is written

        for (const char* file : { "kernel", "initrd", "iso" })
        {
            f->set(QString(file) + ".sha256", kSha);
        }

        f->save();
        fleet::Netboot n;
        std::string why;
        REQUIRE_MESSAGE(fleet::ProfilesFile::read(saved.toStdString(), &n, &why), why);
        UPDRAFT_COMPARE(n.profiles[0].iso.sha256, kSha.toStdString());
#ifndef _WIN32 // there it is an access list, which Qt does not show (tst_base_fstime)
        UPDRAFT_COMPARE(QFile::permissions(saved) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
#endif
        const QVariantMap before = f->values();
        f->openFile(
            w.file("bad.json", QByteArray::fromStdString(World::content(saved)).replace("\"lab01\"", "\"lab 01\"")));
        REQUIRE(f->noteBad());
        REQUIRE(f->note().contains("hostname"));
        UPDRAFT_COMPARE(f->values(), before);
        f->openFile(saved);
        REQUIRE(!f->noteBad());
        UPDRAFT_COMPARE(f->values(), before);
        f->undo();
        f->saveFile(saved);
        REQUIRE(!f->noteBad());
    }

    void onlyTheOperationsFieldsShow()
    {
        World w;
        auto* f = w.vms();
        UPDRAFT_COMPARE(f->choices().value("op").toList().size(), 9);
        UPDRAFT_COMPARE(f->choices().value("hypervisor").toList().size(), qsizetype(fleet::Vms::hypervisors().size()));

        for (const char* op : { "start", "stop", "suspend", "resume", "delete" })
        {
            f->set("op", op);
            UPDRAFT_COMPARE(f->values().keys(), (QStringList{ "name", "op" }));
        }

        for (const char* op : { "snapshot", "revert", "delete-snapshot" })
        {
            f->set("op", op);
            UPDRAFT_COMPARE(f->values().keys(), (QStringList{ "name", "op", "snapshot" }));
        }

        UPDRAFT_COMPARE(f->offers().value("name").toStringList(), (QStringList{ "lab01", "lab02" }));
        f->set("name", "lab01");
        UPDRAFT_COMPARE(f->offers().value("snapshot").toStringList(), QStringList{ "clean" });
        f->set("snapshot", "-x");
        REQUIRE(f->problems().contains("snapshot"));
        f->set("snapshot", "Clean");
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
    }

    void everyFieldOfAVirtualMachineIsChecked()
    {
        World w;
        auto* f = w.vms();
        REQUIRE(f->problems().isEmpty());
        f->set("name", "1lab");
        REQUIRE(f->problems().contains("name"));
        f->set("name", "Lab07");
        UPDRAFT_COMPARE(f->values().value("name").toString(), QString("lab07"));
        f->set("hypervisor", "fusion");
        f->set("mac", "52-54-00-00-00-01");
        REQUIRE(f->problems().value("mac").toString().contains("00:50:56"));
        f->set("hypervisor", "proxmox");
        REQUIRE(!f->problems().contains("mac"));
        UPDRAFT_COMPARE(f->values().value("boot").toString(), QString("disk")); // all there is on Proxmox
        UPDRAFT_COMPARE(f->choices().value("boot").toList().size(), 1);
        f->set("network", "Lab Net");
        REQUIRE(f->problems().contains("network"));
        f->set("network", "lab");
        REQUIRE(w.desk.whyNot().contains("Architecture"));
        f->set("spec.arch", "arm64");

        const std::tuple<const char*, const char*, const char*> numbers[] =
        {
            {
                "spec.cpus",
                "17",
                "16"
            },
            {
                "spec.memory_mib",
                "511",
                "65536"
            },
            {
                "spec.disk_gib",
                "4.5",
                "2048"
            }
        };

        for (const auto& [field, bad, good] : numbers)
        {
            f->set(field, bad);
            REQUIRE_MESSAGE(f->problems().contains(field), field);
            f->set(field, good);
            REQUIRE_MESSAGE(!f->problems().contains(field), field);
        }

        f->set("spec.memory_mib", "1024");
        f->set("spec.guest", "windows");
        UPDRAFT_COMPARE(f->values().value("spec.memory_mib").toString(), QString("4096"));
        REQUIRE(f->problems().contains("spec.arch"));
        f->set("spec.arch", "amd64");
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
        f->set("hypervisor", "tart"); // nothing installs an empty VM there
        UPDRAFT_COMPARE(f->values().value("from").toString(), QString("template"));
        UPDRAFT_COMPARE(f->choices().value("from").toList().size(), 3); // or a copy
        f->duplicate();
        UPDRAFT_COMPARE(f->values().value("name").toString(), QString("lab08"));
        f->set("name", "lab07");
        REQUIRE(f->problems().value("name").toString().contains("twice"));
    }

    void virtualMachinesArriveAsFilledIn()
    {
        World w;
        auto* f = w.vms();

        for (const auto& [field, value] :
        {
            std::pair{ "name", "lab07" },
            { "hypervisor", "proxmox" },
            { "mac", "bc:24:11:00:00:07" },
            { "network", "lab" },
            { "spec.arch", "amd64" }
        })
        {
            f->set(field, value);
        }

        f->set("start", false);
        f->add();
        UPDRAFT_COMPARE(f->values().value("network").toString(), QString("lab")); // the next is made in the same place
        f->set("op", "stop");
        f->set("name", "lab02");
        UPDRAFT_COMPARE(w.desk.sentence(), QString("Create: lab07 on Proxmox VE; Stop: lab02"));
        const fleet::Command c = w.sent();
        REQUIRE(c.action == CommandAction::Vm);
        UPDRAFT_COMPARE(c.vms.vms.size(), std::size_t(2));
        const fleet::VmEntry& e = c.vms.vms[0];
        UPDRAFT_COMPARE(e.hypervisor, std::string("proxmox"));
        UPDRAFT_COMPARE(e.boot, std::string("disk"));
        UPDRAFT_COMPARE(e.spec->memoryMib, 2048);
        REQUIRE(!e.start);
        REQUIRE(c.vms.vms[1].op == fleet::VmEntry::Op::Stop);
    }

    // From a VM that is there: the names are offered, and it starts from its own disk.
    void aCopyIsFilledIn()
    {
        World w;
        auto* f = w.vms();

        for (const auto& [field, value] :
        {
            std::pair{ "name", "lab07" },
            { "hypervisor", "fusion" },
            { "mac", "00:50:56:00:00:07" },
            { "from", "copy_of" }
        })
        {
            f->set(field, value);
        }

        UPDRAFT_COMPARE(f->values().value("boot").toString(), QString("disk"));
        REQUIRE((!f->values().contains("spec.cpus") && !f->values().contains("template")));
        UPDRAFT_COMPARE(f->offers().value("copy_of").toStringList(), (QStringList{ "lab01", "lab02" }));
        UPDRAFT_COMPARE(f->offers().value("network").toStringList(), QStringList{ "lab" });
        f->set("network", "lab");
        f->set("copy_of", "lab09");
        w.desk.target()->setKind(TargetModel::Everyone);
        UPDRAFT_COMPARE(w.desk.refusals()[0].toMap()["why"].toString(), QString("Has no VM “lab09”"));
        f->set("copy_of", "lab07");
        REQUIRE(f->problems().contains("copy_of")); // of itself
        f->set("copy_of", "lab02");
        const QString saved = w.dir.filePath("copy.json");
        f->saveFile(saved);
        f->openFile(saved);
        UPDRAFT_COMPARE(f->values().value("copy_of").toString(), QString("lab02"));
        const fleet::Command c = w.sent();
        UPDRAFT_COMPARE(c.vms.vms[0].copyOf, std::string("lab02"));
        REQUIRE((!c.vms.vms[0].spec && c.vms.vms[0].templateName.empty()));
    }

    void anImageIsFilledIn()
    {
        World w;
        auto* f = w.vms();

        for (const auto& [field, value] :
        {
            std::pair{ "name", "lab07" },
            { "hypervisor", "fusion" },
            { "mac", "00:50:56:00:00:07" },
            { "network", "lab" },
            { "from", "image" },
            { "spec.arch", "arm64" }
        })
        {
            f->set(field, value);
        }

        REQUIRE((f->values().contains("spec.cpus") && !f->values().contains("template") &&
                 f->values().value("boot") == "disk"));
        w.desk.target()->setKind(TargetModel::Everyone);
        REQUIRE_MESSAGE(w.desk.whyNot().contains("Disk image"),
                        w.desk.whyNot().toStdString()); // never sent as an empty disk
        f->set("image", "Debian 13");
        REQUIRE(f->problems().contains("image"));
        f->set("image", "debian-13");
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
        const QString saved = w.dir.filePath("image.json");
        f->saveFile(saved);
        f->openFile(saved);
        UPDRAFT_COMPARE(f->values().value("from").toString(), QString("image"));
        const fleet::Command c = w.sent();
        REQUIRE((c.vms.vms[0].image == "debian-13" && c.vms.vms[0].spec));
        f->set("from", "spec");
        REQUIRE(!f->values().contains("image"));
        f->set("from", "from_vm");
        REQUIRE_MESSAGE(f->problem().contains("Virtual machine"), f->problem().toStdString());
        REQUIRE(!f->values().contains("spec.cpus"));
        UPDRAFT_COMPARE(f->offers().value("from_vm").toStringList(), (QStringList{ "last one", "Windows 11", "Z" }));
        f->set("hypervisor", "utm");
        UPDRAFT_COMPARE(f->offers().value("from_vm").toStringList(), QStringList());
        f->set("hypervisor", "fusion");
        f->set("from_vm", "Windows 11");
        World other; // one command per world: the server hands out the first again until it is reported
        const QString any = w.dir.filePath("any.json");
        f->saveFile(any);
        other.vms()->openFile(any);
        UPDRAFT_COMPARE(other.sent().vms.vms[0].fromVm, std::string("Windows 11"));
    }

    void whatAVmLosesIsAgreedToForAnHour()
    {
        World w;
        auto* f = w.vms();
        f->set("op", "revert");
        f->set("name", "lab01");
        f->set("snapshot", "clean");
        UPDRAFT_COMPARE(w.desk.periods()[w.desk.period()], QString("1 hour"));
        UPDRAFT_COMPARE(w.desk.losses().size(), 1);
        w.desk.target()->choose({ false, {}, { kHost.toStdString() } });
        w.desk.goTo(SendDesk::Review);
        REQUIRE(w.desk.whyNot().contains("lost"));
        w.desk.setUnderstood(true);
        f->set("snapshot", "older"); // agreed to for the other one
        REQUIRE(!w.desk.understood());
        w.desk.setPeriod(2);
        UPDRAFT_COMPARE(w.desk.period(), 2); // a person may choose otherwise
        f->set("op", "stop");
        UPDRAFT_COMPARE(w.desk.periods()[w.desk.period()], QString("24 hours"));
        f->set("op", "delete");
        REQUIRE(f->loss().contains("lab01"));
        w.desk.setPeriod(0);
        w.desk.setUnderstood(true);
        const fleet::Command c = w.sent();
        REQUIRE(c.vms.vms[0].op == fleet::VmEntry::Op::Delete);
        REQUIRE(c.expires - base::Time::now() <= std::chrono::minutes(60));
    }

    void manyLossesAreSummedUpByName()
    {
        World w;
        auto* f = w.vms();
        f->set("op", "delete");

        for (const char* name : { "a1", "a2", "a3", "a4", "a5" })
        {
            if (QString(name) != "a1")
            {
                f->add();
            }

            f->set("name", name);
        }

        UPDRAFT_COMPARE(f->losses().size(), 1);
        REQUIRE(f->losses()[0].contains("a1, a2, a3, a4, a5"));
        UPDRAFT_COMPARE(f->sentence(), QString("5 virtual machines. Delete: 5"));
        f->set("op", "start");
        UPDRAFT_COMPARE(f->sentence(), QString("5 virtual machines. Start: 1; Delete: 4"));
    }

    void onlyWhatIsKnownIsRefused()
    {
        World w;
        auto* f = w.vms();
        w.desk.target()->setKind(TargetModel::Everyone);
        const auto why = [&]
        {
            return w.desk.refusals().isEmpty() ? QString() : w.desk.refusals()[0].toMap()["why"].toString();
        };

        f->set("op", "stop");
        f->set("name", "lab01");
        UPDRAFT_COMPARE(why(), QString()); // Lobby says nothing about VMs: unknown is not refused
        f->set("name", "lab09");
        UPDRAFT_COMPARE(why(), QString("Has no VM “lab09”"));
        UPDRAFT_COMPARE(w.desk.refusals().size(), 1);
        f->set("op", "create");
        UPDRAFT_COMPARE(why(), QString());
        f->set("name", "lab02");
        UPDRAFT_COMPARE(why(), QString("Already has a VM “lab02”"));
        f->set("op", "snapshot");
        UPDRAFT_COMPARE(why(), QString("Takes no snapshots of “lab02”"));

        const QJsonObject more
        {
            {
                "facts",
                QJsonObject
                {
                    { "vms.count", 40 },
                    { "vm.lab01", "started" }
                }
            }
        }; // it could not list them all

        f->set("name", "lab33");
        UPDRAFT_COMPARE(f->refusal(more), QString());
    }

    void vmFilesGoBackAndForth()
    {
        World w;
        auto* f = w.vms();
        const QByteArray list =
            R"([{"op":"create","name":"lab07","hypervisor":"utm","template":"base","mac":"52:54:00:00:00:07","network":"lab","boot":"disk","start":false},
            {"op":"create","name":"lab08","hypervisor":"libvirt","spec":{"arch":"amd64","cpus":4,"memory_mib":4096,"disk_gib":64,"guest":"windows"},"mac":"52:54:00:00:00:08","network":"lab"},
            {"op":"revert","name":"lab01","snapshot":"clean"}])";
        f->openFile(w.file("vms.json", R"({"vms":)" + list + "}"));
        UPDRAFT_COMPARE(f->records()->count(), 3);
        UPDRAFT_COMPARE(w.desk.whyNot(), QString());
        const QString saved = w.dir.filePath("saved.json");
        f->saveFile(saved);
        fleet::Vms was, is;
        std::string why;
        REQUIRE(fleet::VmsFile::parse(list.toStdString(), &was, &why));
        REQUIRE_MESSAGE(fleet::VmsFile::read(saved.toStdString(), &is, &why), why);
        UPDRAFT_COMPARE(fleet::VmsFile::text(is), fleet::VmsFile::text(was));

        for (const char* bad : { "{", R"({"vms":[]})", R"({"vms":[{"op":"reboot","name":"a"}]})" })
        {
            f->openFile(w.file("bad.json", bad));
            REQUIRE_MESSAGE(f->noteBad(), bad);
            UPDRAFT_COMPARE(f->records()->count(), 3);
        }
    }

    // A file a machine was told to download is there to choose; its hash is not taken from the server, which nobody has to trust.
    void filesFetchedBeforeAreOffered()
    {
        World w;
        auto* f = w.netboot();
        f->setCommands(QJsonArray
        {
            QJsonObject{ { "action", "fetch" }, { "file", "linux" } },
            QJsonObject{ { "action", "fetch" }, { "file", "agent_1.0.deb" } },
            QJsonObject{ { "action", "fetch" }, { "file", "../x" } }
        });
        UPDRAFT_COMPARE(f->files()->rows()[0].value("known").toStringList(), (QStringList{ "agent_1.0.deb", "linux" }));
        UPDRAFT_COMPARE(f->files()->rows()[2].value("known").toStringList(), QStringList{ "agent_1.0.deb" });
        f->take("kernel", "linux");
        UPDRAFT_COMPARE(f->files()->rows()[0].value("name").toString(), QString("linux"));
        UPDRAFT_COMPARE(f->files()->rows()[0].value("sha").toString(), QString());
    }
};

UPDRAFT_CASE(TstProvisioning, everyFieldOfAProfileIsChecked)
UPDRAFT_CASE(TstProvisioning, eachSystemAsksForItsOwnFiles)
UPDRAFT_CASE(TstProvisioning, theAnswerFileSaysWhatNothingFillsIn)
UPDRAFT_CASE(TstProvisioning, aFileIsKnownByItsLocalCopy)
UPDRAFT_CASE(TstProvisioning, profilesArriveAsFilledIn)
UPDRAFT_CASE(TstProvisioning, manyMachinesAreSummedUp)
UPDRAFT_CASE(TstProvisioning, clearingIsAChoiceOfItsOwn)
UPDRAFT_CASE(TstProvisioning, profileFilesGoBackAndForth)
UPDRAFT_CASE(TstProvisioning, onlyTheOperationsFieldsShow)
UPDRAFT_CASE(TstProvisioning, everyFieldOfAVirtualMachineIsChecked)
UPDRAFT_CASE(TstProvisioning, virtualMachinesArriveAsFilledIn)
UPDRAFT_CASE(TstProvisioning, aCopyIsFilledIn)
UPDRAFT_CASE(TstProvisioning, anImageIsFilledIn)
UPDRAFT_CASE(TstProvisioning, whatAVmLosesIsAgreedToForAnHour)
UPDRAFT_CASE(TstProvisioning, manyLossesAreSummedUpByName)
UPDRAFT_CASE(TstProvisioning, onlyWhatIsKnownIsRefused)
UPDRAFT_CASE(TstProvisioning, vmFilesGoBackAndForth)
UPDRAFT_CASE(TstProvisioning, filesFetchedBeforeAreOffered)
