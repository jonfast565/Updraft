// Network boot and virtual machines in the console, without the window: each field's check, the files that are
// exchanged with updraftctl, what has to be agreed to, and the command that arrives at a real in-process fleet server.
#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "ProvisioningWorld.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet_forms/BootProfilesForm.h"
#include "updraft/fleet_ui/SendDesk.h"

#include <QFile>
#include <QTemporaryDir>

using namespace updraft;
using namespace updraft::fleet_ui;
using fleet::CommandAction;

namespace
{

const QString kSha(64, u'a');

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

}

class TstProvisioning : public QObject
{
public:
    void everyFieldOfAProfileIsChecked()
    {
        ProvisioningWorld world;
        auto* netboot = world.netboot();

        UPDRAFT_COMPARE(world.desk.action(), QString("netboot"));
        UPDRAFT_COMPARE(netboot->records()->count(), 1);
        REQUIRE(netboot->problems().isEmpty());               // empty is no mistake yet
        REQUIRE(world.desk.whyNot().contains("MAC address")); // but asked for
        netboot->set("mac", "52-54-00-AA-BB");
        REQUIRE(netboot->problems().contains("mac"));
        REQUIRE(netboot->records()->rows()[0].value("line").toString().startsWith("MAC address: "));
        netboot->set("mac", "53-54-00-AA-BB-01");
        REQUIRE(netboot->problems().contains("mac")); // for many machines, not for one
        netboot->set("mac", "52-54-00-AA-BB-01");
        UPDRAFT_COMPARE(netboot->values().value("mac").toString(), QString("52:54:00:aa:bb:01"));
        REQUIRE(!netboot->problems().contains("mac"));
        netboot->set("hostname", "Web 01");
        REQUIRE(netboot->problems().contains("hostname"));
        netboot->set("hostname", "Web01");
        UPDRAFT_COMPARE(netboot->values().value("hostname").toString(), QString("web01"));
        netboot->set("kernel.name", "../vmlinuz");
        netboot->set("kernel.sha256", "12");
        UPDRAFT_COMPARE(netboot->files()->rows()[0].value("shaProblem").toString(), QString("64 digits, this has 2."));
        REQUIRE(!netboot->files()->rows()[0].value("nameProblem").toString().isEmpty());
        netboot->set("cmdline", "quiet; reboot");
        REQUIRE(netboot->problems().contains("cmdline"));
        netboot->set("cmdline", "quiet");
        fillDebian(netboot, "web01", "52:54:00:aa:bb:01");
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());

        netboot->duplicate();
        UPDRAFT_COMPARE(netboot->values().value("hostname").toString(), QString("web02"));
        UPDRAFT_COMPARE(netboot->values().value("mac").toString(), QString());
        netboot->set("mac", "52:54:00:aa:bb:01");
        REQUIRE(netboot->problems().value("mac").toString().contains("twice"));
        netboot->set("mac", "52:54:00:aa:bb:02");
        netboot->set("hostname", "web01");
        REQUIRE(netboot->problems().contains("hostname"));
        netboot->set("hostname", "web02");
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());

        const QString long1(20 * 1024, u'x');

        netboot->set("config", long1);
        netboot->choose(netboot->records()->rows()[0].value("key").toString());
        netboot->set("config", long1);
        REQUIRE(netboot->problems().value("config").toString().contains("32 KiB"));
    }

    void eachSystemAsksForItsOwnFiles()
    {
        ProvisioningWorld world;
        auto* netboot = world.netboot();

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

        UPDRAFT_COMPARE(netboot->choices().value("kind").toList().size(),
                        std::size(kinds)); // a new system shows up here by itself

        for (const auto& [kind, files] : kinds)
        {
            netboot->set("kind", kind);
            UPDRAFT_COMPARE(fileKeys(netboot), files);
            UPDRAFT_COMPARE(netboot->values().contains("cmdline"), QString(kind) != "windows");
        }

        REQUIRE(!netboot->values().contains("guest_tools"));
        netboot->set("hypervisor", "qemu");
        REQUIRE(netboot->values().value("guest_tools").toBool());
        netboot->example();
        UPDRAFT_COMPARE(fileKeys(netboot).size(), 10); // the five drivers of a virtio card
        netboot->removeDriver("drivers.1");
        UPDRAFT_COMPARE(netboot->files()->rows()[6].value("name").toString(), QString("netkvm.cat"));
        netboot->addDriver();
        netboot->set("drivers.4.name", "readme.txt");
        REQUIRE(!netboot->files()->rows().last().value("nameProblem").toString().isEmpty());
        netboot->set("drivers.4.name", "NETKVM.inf");
        REQUIRE(netboot->files()->rows().last().value("nameProblem").toString().contains("twice"));
        netboot->set("agent.name", "agent.deb");
        REQUIRE(!netboot->files()->rows()[4].value("nameProblem").toString().isEmpty());
        netboot->set("kind", "proxmox");
        UPDRAFT_COMPARE(netboot->files()->rows()[3].value("nameProblem").toString(), QString());
    }

    void theAnswerFileSaysWhatNothingFillsIn()
    {
        ProvisioningWorld world;
        auto* netboot = world.netboot();

        for (const QVariant& system : netboot->choices().value("kind").toList())
        {
            netboot->set("kind", system.toMap().value("value"));
            UPDRAFT_COMPARE(netboot->whyNoExample(), QString()); // another system's example gives way
            netboot->example();
            UPDRAFT_COMPARE(netboot->answerNote(), QString());
            REQUIRE(!netboot->placeholders().isEmpty());
        }

        netboot->set("kind", "debian");
        netboot->set("config", "{{hostnme}} {{done_url}}");
        UPDRAFT_COMPARE(netboot->unknownWords(), QStringList{ "{{hostnme}}" });
        REQUIRE(netboot->answerNote().contains("{{hostnme}}"));
        REQUIRE(!netboot->whyNoExample().isEmpty());
        netboot->example();
        UPDRAFT_COMPARE(netboot->values().value("config").toString(), QString("{{hostnme}} {{done_url}}"));
        netboot->set("config", "{{hostname}}");
        REQUIRE(netboot->answerNote().contains("{{done_url}}"));
        REQUIRE(netboot->cautions().size() > 2);
    }

    void aFileIsKnownByItsLocalCopy()
    {
        ProvisioningWorld world;
        auto* netboot = world.netboot();
        const QByteArray content(9 << 20, 'x');
        const QString path = world.file("linux", content);

        auto pick = [path]
        {
            return path;
        };

        netboot->setCopyPick(std::move(pick));
        netboot->chooseCopy("kernel");
        UPDRAFT_COMPARE(netboot->reading(), QString("Kernel"));
        REQUIRE(!world.desk.whyNot().isEmpty());
        netboot->add(); // it goes to the machine it was read for
        UPDRAFT_TRY(netboot->reading().isEmpty(), 10000);
        UPDRAFT_COMPARE(netboot->files()->rows()[0].value("sha").toString(), QString());
        netboot->choose(netboot->records()->rows()[0].value("key").toString());
        UPDRAFT_COMPARE(netboot->files()->rows()[0].value("sha").toString(),
                        QString::fromStdString(base::Crypto::sha256Hex(content.toStdString())));
        UPDRAFT_COMPARE(netboot->files()->rows()[0].value("name").toString(), QString("linux"));
        netboot->readCopy("initrd", path);
        netboot->stopReading();
        UPDRAFT_TRY(netboot->reading().isEmpty(), 10000);
        UPDRAFT_COMPARE(netboot->files()->rows()[1].value("sha").toString(), QString());
        netboot->readCopy("initrd", world.dir.filePath("absent"));
        UPDRAFT_TRY(netboot->noteBad(), 10000);

        // the same file for the next machine: its hash comes along
        netboot->add();
        REQUIRE(netboot->files()->rows()[0].value("known").toStringList().contains("linux"));
        netboot->take("kernel", "linux");
        UPDRAFT_COMPARE(netboot->files()->rows()[0].value("shaProblem").toString(), QString());
        REQUIRE(!netboot->files()->rows()[0].value("sha").toString().isEmpty());

        // a file nobody has a hash for doesn't get the one of the file it takes the place of
        netboot->choose(netboot->records()->rows()[0].value("key").toString());
        REQUIRE(!netboot->files()->rows()[0].value("sha").toString().isEmpty());
        netboot->take("kernel", "another");
        UPDRAFT_COMPARE(netboot->files()->rows()[0].value("name").toString(), QString("another"));
        UPDRAFT_COMPARE(netboot->files()->rows()[0].value("sha").toString(), QString());
    }

    void profilesArriveAsFilledIn()
    {
        ProvisioningWorld world;
        auto* netboot = world.netboot();

        fillDebian(netboot, "web01", "52:54:00:aa:bb:01");
        netboot->set("kind", "windows");
        netboot->addDriver();
        netboot->set("kind", "debian"); // what Windows would have taken is not sent
        netboot->add();
        fillDebian(netboot, "web02", "52:54:00:aa:bb:02");
        UPDRAFT_COMPARE(world.desk.sentence(), QString("Install web01 (Debian), web02 (Debian) over the network"));
        UPDRAFT_COMPARE(world.desk.losses().size(), 0);
        UPDRAFT_COMPARE(world.desk.periods()[world.desk.period()], QString("24 hours"));
        world.desk.target()->setKind(TargetModel::Everyone);
        UPDRAFT_COMPARE(world.desk.refusals().size(), 0); // nobody says whether it is a boot server

        const fleet::Command command = world.sent();

        REQUIRE(command.action == CommandAction::Netboot);
        UPDRAFT_COMPARE(command.netboot.profiles.size(), std::size_t(2));
        UPDRAFT_COMPARE(command.netboot.profiles[1].hostname, std::string("web02"));
        UPDRAFT_COMPARE(command.netboot.profiles[0].config, std::string("wget {{done_url}}\n"));
        REQUIRE(command.netboot.profiles[0].drivers.empty());
    }

    void manyMachinesAreSummedUp()
    {
        ProvisioningWorld world;
        auto* netboot = world.netboot();

        fillDebian(netboot, "web08", "52:54:00:aa:bb:01");

        for (int i = 0; i < 4; ++i)
        {
            netboot->duplicate();
        }

        UPDRAFT_COMPARE(netboot->values().value("hostname").toString(), QString("web12"));
        UPDRAFT_COMPARE(netboot->sentence(),
                        QString("Install 5 machines over the network: web08, web09, web10 and 2 more"));

        while (netboot->whyNotAdd().isEmpty())
        {
            netboot->add();
        }

        UPDRAFT_COMPARE(netboot->records()->count(), 64);
        netboot->duplicate();
        UPDRAFT_COMPARE(netboot->records()->count(), 64);
    }

    void clearingIsAChoiceOfItsOwn()
    {
        ProvisioningWorld world;
        auto* netboot = world.netboot();

        netboot->remove();
        UPDRAFT_COMPARE(netboot->records()->count(), 0);
        REQUIRE(!world.desk.whyNot().isEmpty()); // an empty list clears nothing
        REQUIRE(netboot->undoable());
        netboot->undo();
        UPDRAFT_COMPARE(netboot->records()->count(), 1);
        netboot->openFile(world.file("none.json", R"({"profiles":[]})"));
        REQUIRE(netboot->noteBad());
        UPDRAFT_COMPARE(netboot->records()->count(), 1);
        netboot->setClearing(true);
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());
        UPDRAFT_COMPARE(world.desk.losses().size(), 1);
        world.desk.target()->choose({ false, {}, { ProvisioningWorld::kHost.toStdString() } });
        world.desk.goTo(SendDesk::Review);
        REQUIRE(world.desk.whyNot().contains("lost"));
        world.desk.setUnderstood(true);

        const fleet::Command command = world.sent();

        REQUIRE(command.action == CommandAction::Netboot);
        REQUIRE(command.netboot.profiles.empty());
    }

    void profileFilesGoBackAndForth()
    {
        ProvisioningWorld world;
        auto* netboot = world.netboot();
        const auto example = fleet::ProfilesFile::example("ubuntu");

        world.file(QString::fromStdString(example.configName), QByteArray::fromStdString(example.config));

        const QString path = world.file("profiles.json", QByteArray::fromStdString(example.profiles));
        const QString saved = world.dir.filePath("saved.json");

        auto open = [path]
        {
            return path;
        };

        auto save = [saved]
        {
            return saved;
        };

        netboot->setPicks(std::move(open), std::move(save));
        netboot->open();
        UPDRAFT_COMPARE(netboot->values().value("config").toString(), QString::fromStdString(example.config));
        REQUIRE(world.desk.whyNot().contains("Kernel")); // the starter's hashes are no hashes
        netboot->save();
        REQUIRE(!QFile::exists(saved)); // nothing that would be refused is written

        for (const char* file : { "kernel", "initrd", "iso" })
        {
            netboot->set(QString(file) + ".sha256", kSha);
        }

        netboot->save();

        fleet::Netboot otherNetboot;
        std::string why;

        REQUIRE_MESSAGE(fleet::ProfilesFile::read(saved.toStdString(), &otherNetboot, &why), why);
        UPDRAFT_COMPARE(otherNetboot.profiles[0].iso.sha256, kSha.toStdString());
#ifndef _WIN32 // there it is an access list, which Qt does not show (tst_base_fstime)
        UPDRAFT_COMPARE(QFile::permissions(saved) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
#endif

        const QVariantMap before = netboot->values();

        netboot->openFile(world.file(
            "bad.json",
            QByteArray::fromStdString(ProvisioningWorld::content(saved)).replace("\"lab01\"", "\"lab 01\"")));
        REQUIRE(netboot->noteBad());
        REQUIRE(netboot->note().contains("hostname"));
        UPDRAFT_COMPARE(netboot->values(), before);
        netboot->openFile(saved);
        REQUIRE(!netboot->noteBad());
        UPDRAFT_COMPARE(netboot->values(), before);
        netboot->undo();
        netboot->saveFile(saved);
        REQUIRE(!netboot->noteBad());
    }

    void onlyTheOperationsFieldsShow()
    {
        ProvisioningWorld world;
        auto* vms = world.vms();

        UPDRAFT_COMPARE(vms->choices().value("op").toList().size(), 14);
        UPDRAFT_COMPARE(vms->choices().value("hypervisor").toList().size(),
                        qsizetype(fleet::Vms::hypervisors().size()));

        for (const char* op : { "start", "stop", "shutdown", "reset", "suspend", "resume", "delete" })
        {
            vms->set("op", op);
            UPDRAFT_COMPARE(vms->values().keys(), (QStringList{ "name", "op" }));
        }

        for (const char* op : { "snapshot", "revert", "delete-snapshot" })
        {
            vms->set("op", op);
            UPDRAFT_COMPARE(vms->values().keys(), (QStringList{ "name", "op", "snapshot" }));
        }

        UPDRAFT_COMPARE(vms->offers().value("name").toStringList(), (QStringList{ "lab01", "lab02" }));
        vms->set("name", "lab01");
        UPDRAFT_COMPARE(vms->offers().value("snapshot").toStringList(), QStringList{ "clean" });
        vms->set("snapshot", "-x");
        REQUIRE(vms->problems().contains("snapshot"));
        vms->set("snapshot", "Clean");
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());
    }

    void everyFieldOfAVirtualMachineIsChecked()
    {
        ProvisioningWorld world;
        auto* vms = world.vms();

        REQUIRE(vms->problems().isEmpty());
        vms->set("name", "1lab");
        REQUIRE(vms->problems().contains("name"));
        vms->set("name", "Lab07");
        UPDRAFT_COMPARE(vms->values().value("name").toString(), QString("lab07"));
        vms->set("hypervisor", "fusion");
        vms->set("mac", "52-54-00-00-00-01");
        REQUIRE(vms->problems().value("mac").toString().contains("00:50:56"));
        vms->set("hypervisor", "proxmox");
        REQUIRE(!vms->problems().contains("mac"));
        UPDRAFT_COMPARE(vms->values().value("boot").toString(), QString("disk")); // all there is on Proxmox
        UPDRAFT_COMPARE(vms->choices().value("boot").toList().size(), 1);
        vms->set("network", "Lab Net");
        REQUIRE(vms->problems().contains("network"));
        vms->set("network", "lab");
        REQUIRE(world.desk.whyNot().contains("Architecture"));
        vms->set("spec.arch", "arm64");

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
            vms->set(field, bad);
            REQUIRE_MESSAGE(vms->problems().contains(field), field);
            vms->set(field, good);
            REQUIRE_MESSAGE(!vms->problems().contains(field), field);
        }

        vms->set("spec.memory_mib", "1024");
        vms->set("spec.guest", "windows");
        UPDRAFT_COMPARE(vms->values().value("spec.memory_mib").toString(), QString("4096"));
        REQUIRE(vms->problems().contains("spec.arch"));
        vms->set("spec.arch", "amd64");
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());
        vms->set("hypervisor", "tart"); // nothing installs an empty VM there
        UPDRAFT_COMPARE(vms->values().value("from").toString(), QString("template"));
        UPDRAFT_COMPARE(vms->choices().value("from").toList().size(), 3); // or a copy
        vms->duplicate();
        UPDRAFT_COMPARE(vms->values().value("name").toString(), QString("lab08"));
        vms->set("name", "lab07");
        REQUIRE(vms->problems().value("name").toString().contains("twice"));
    }

    void virtualMachinesArriveAsFilledIn()
    {
        ProvisioningWorld world;
        auto* vms = world.vms();

        for (const auto& [field, value] :
        {
            std::pair{ "name", "lab07" },
            { "hypervisor", "proxmox" },
            { "mac", "bc:24:11:00:00:07" },
            { "network", "lab" },
            { "spec.arch", "amd64" }
        })
        {
            vms->set(field, value);
        }

        vms->set("start", false);
        vms->add();
        UPDRAFT_COMPARE(vms->values().value("network").toString(),
                        QString("lab")); // the next is made in the same place
        vms->set("op", "stop");
        vms->set("name", "lab02");
        UPDRAFT_COMPARE(world.desk.sentence(), QString("Create: lab07 on Proxmox VE; Power off: lab02"));

        const fleet::Command command = world.sent();

        REQUIRE(command.action == CommandAction::Vm);
        UPDRAFT_COMPARE(command.vms.vms.size(), std::size_t(2));

        const fleet::VmEntry& entry = command.vms.vms[0];

        UPDRAFT_COMPARE(entry.hypervisor, std::string("proxmox"));
        UPDRAFT_COMPARE(entry.boot, std::string("disk"));
        UPDRAFT_COMPARE(entry.spec->memoryMib, 2048);
        REQUIRE(!entry.start);
        REQUIRE(command.vms.vms[1].op == fleet::VmEntry::Op::Stop);
    }

    // From a VM that is there: the names are offered, and it starts from its own disk.
    void aCopyIsFilledIn()
    {
        ProvisioningWorld world;
        auto* vms = world.vms();

        for (const auto& [field, value] :
        {
            std::pair{ "name", "lab07" },
            { "hypervisor", "fusion" },
            { "mac", "00:50:56:00:00:07" },
            { "from", "copy_of" }
        })
        {
            vms->set(field, value);
        }

        UPDRAFT_COMPARE(vms->values().value("boot").toString(), QString("disk"));
        REQUIRE((!vms->values().contains("spec.cpus") && !vms->values().contains("template")));
        UPDRAFT_COMPARE(vms->offers().value("copy_of").toStringList(), (QStringList{ "lab01", "lab02" }));
        UPDRAFT_COMPARE(vms->offers().value("network").toStringList(), QStringList{ "lab" });
        vms->set("network", "lab");
        vms->set("copy_of", "lab09");
        world.desk.target()->setKind(TargetModel::Everyone);
        UPDRAFT_COMPARE(world.desk.refusals()[0].toMap()["why"].toString(), QString("Has no VM “lab09”"));
        vms->set("copy_of", "lab07");
        REQUIRE(vms->problems().contains("copy_of")); // of itself
        vms->set("copy_of", "lab02");

        const QString saved = world.dir.filePath("copy.json");

        vms->saveFile(saved);
        vms->openFile(saved);
        UPDRAFT_COMPARE(vms->values().value("copy_of").toString(), QString("lab02"));

        const fleet::Command command = world.sent();

        UPDRAFT_COMPARE(command.vms.vms[0].copyOf, std::string("lab02"));
        REQUIRE((!command.vms.vms[0].spec && command.vms.vms[0].templateName.empty()));
    }

    void anImageIsFilledIn()
    {
        ProvisioningWorld world;
        auto* vms = world.vms();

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
            vms->set(field, value);
        }

        REQUIRE((vms->values().contains("spec.cpus") && !vms->values().contains("template") &&
                 vms->values().value("boot") == "disk"));
        world.desk.target()->setKind(TargetModel::Everyone);
        REQUIRE_MESSAGE(world.desk.whyNot().contains("Disk image"),
                        world.desk.whyNot().toStdString()); // never sent as an empty disk
        vms->set("image", "Debian 13");
        REQUIRE(vms->problems().contains("image"));
        vms->set("image", "debian-13");
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());

        const QString saved = world.dir.filePath("image.json");

        vms->saveFile(saved);
        vms->openFile(saved);
        UPDRAFT_COMPARE(vms->values().value("from").toString(), QString("image"));

        const fleet::Command command = world.sent();

        REQUIRE((command.vms.vms[0].image == "debian-13" && command.vms.vms[0].spec));
        vms->set("from", "spec");
        REQUIRE(!vms->values().contains("image"));
        vms->set("from", "from_vm");
        REQUIRE_MESSAGE(vms->problem().contains("Virtual machine"), vms->problem().toStdString());
        REQUIRE(!vms->values().contains("spec.cpus"));
        UPDRAFT_COMPARE(vms->offers().value("from_vm").toStringList(), (QStringList{ "last one", "Windows 11", "Z" }));
        vms->set("hypervisor", "utm");
        UPDRAFT_COMPARE(vms->offers().value("from_vm").toStringList(), QStringList());
        vms->set("hypervisor", "fusion");
        vms->set("from_vm", "Windows 11");

        ProvisioningWorld other; // one command per world: the server hands out the first again until it is reported
        const QString any = world.dir.filePath("any.json");

        vms->saveFile(any);
        other.vms()->openFile(any);
        UPDRAFT_COMPARE(other.sent().vms.vms[0].fromVm, std::string("Windows 11"));
    }

    void whatAVmLosesIsAgreedToForAnHour()
    {
        ProvisioningWorld world;
        auto* vms = world.vms();

        vms->set("op", "revert");
        vms->set("name", "lab01");
        vms->set("snapshot", "clean");
        UPDRAFT_COMPARE(world.desk.periods()[world.desk.period()], QString("1 hour"));
        UPDRAFT_COMPARE(world.desk.losses().size(), 1);
        world.desk.target()->choose({ false, {}, { ProvisioningWorld::kHost.toStdString() } });
        world.desk.goTo(SendDesk::Review);
        REQUIRE(world.desk.whyNot().contains("lost"));
        world.desk.setUnderstood(true);
        vms->set("snapshot", "older"); // agreed to for the other one
        REQUIRE(!world.desk.understood());
        world.desk.setPeriod(2);
        UPDRAFT_COMPARE(world.desk.period(), 2); // a person may choose otherwise
        vms->set("op", "stop");
        UPDRAFT_COMPARE(world.desk.periods()[world.desk.period()], QString("24 hours"));
        vms->set("op", "delete");
        REQUIRE(vms->loss().contains("lab01"));
        world.desk.setPeriod(0);
        world.desk.setUnderstood(true);

        const fleet::Command command = world.sent();

        REQUIRE(command.vms.vms[0].op == fleet::VmEntry::Op::Delete);
        REQUIRE(command.expires - base::Time::now() <= std::chrono::minutes(60));
    }

    void manyLossesAreSummedUpByName()
    {
        ProvisioningWorld world;
        auto* vms = world.vms();

        vms->set("op", "delete");

        for (const char* name : { "a1", "a2", "a3", "a4", "a5" })
        {
            if (QString(name) != "a1")
            {
                vms->add();
            }

            vms->set("name", name);
        }

        UPDRAFT_COMPARE(vms->losses().size(), 1);
        REQUIRE(vms->losses()[0].contains("a1, a2, a3, a4, a5"));
        UPDRAFT_COMPARE(vms->sentence(), QString("5 virtual machines. Delete: 5"));
        vms->set("op", "start");
        UPDRAFT_COMPARE(vms->sentence(), QString("5 virtual machines. Start: 1; Delete: 4"));
    }

    void onlyWhatIsKnownIsRefused()
    {
        ProvisioningWorld world;
        auto* vms = world.vms();

        world.desk.target()->setKind(TargetModel::Everyone);

        const auto why = [&]
        {
            return world.desk.refusals().isEmpty() ? QString() : world.desk.refusals()[0].toMap()["why"].toString();
        };

        vms->set("op", "stop");
        vms->set("name", "lab01");
        UPDRAFT_COMPARE(why(), QString()); // Lobby says nothing about VMs: unknown is not refused
        vms->set("name", "lab09");
        UPDRAFT_COMPARE(why(), QString("Has no VM “lab09”"));
        UPDRAFT_COMPARE(world.desk.refusals().size(), 1);
        vms->set("op", "create");
        UPDRAFT_COMPARE(why(), QString());
        vms->set("name", "lab02");
        UPDRAFT_COMPARE(why(), QString("Already has a VM “lab02”"));
        vms->set("op", "snapshot");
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

        vms->set("name", "lab33");
        UPDRAFT_COMPARE(vms->refusal(more), QString());
    }

    void vmFilesGoBackAndForth()
    {
        ProvisioningWorld world;
        auto* vms = world.vms();
        const QByteArray list =
            R"([{"op":"create","name":"lab07","hypervisor":"utm","template":"base","mac":"52:54:00:00:00:07","network":"lab","boot":"disk","start":false},
            {"op":"create","name":"lab08","hypervisor":"libvirt","spec":{"arch":"amd64","cpus":4,"memory_mib":4096,"disk_gib":64,"guest":"windows"},"mac":"52:54:00:00:00:08","network":"lab"},
            {"op":"revert","name":"lab01","snapshot":"clean"}])";

        vms->openFile(world.file("vms.json", R"({"vms":)" + list + "}"));
        UPDRAFT_COMPARE(vms->records()->count(), 3);
        UPDRAFT_COMPARE(world.desk.whyNot(), QString());

        const QString saved = world.dir.filePath("saved.json");

        vms->saveFile(saved);

        fleet::Vms was;
        fleet::Vms is;
        std::string why;

        REQUIRE(fleet::VmsFile::parse(list.toStdString(), &was, &why));
        REQUIRE_MESSAGE(fleet::VmsFile::read(saved.toStdString(), &is, &why), why);
        UPDRAFT_COMPARE(fleet::VmsFile::text(is), fleet::VmsFile::text(was));

        for (const char* bad : { "{", R"({"vms":[]})", R"({"vms":[{"op":"reboot","name":"a"}]})" })
        {
            vms->openFile(world.file("bad.json", bad));
            REQUIRE_MESSAGE(vms->noteBad(), bad);
            UPDRAFT_COMPARE(vms->records()->count(), 3);
        }
    }

    // A file a machine was told to download is there to choose; its hash is not taken from the server, which nobody has
    // to trust.
    void filesFetchedBeforeAreOffered()
    {
        ProvisioningWorld world;
        auto* netboot = world.netboot();

        netboot->setCommands(QJsonArray
        {
            QJsonObject{ { "action", "fetch" }, { "file", "linux" } },
            QJsonObject{ { "action", "fetch" }, { "file", "agent_1.0.deb" } },
            QJsonObject{ { "action", "fetch" }, { "file", "../x" } }
        });
        UPDRAFT_COMPARE(netboot->files()->rows()[0].value("known").toStringList(),
                        (QStringList{ "agent_1.0.deb", "linux" }));
        UPDRAFT_COMPARE(netboot->files()->rows()[2].value("known").toStringList(), QStringList{ "agent_1.0.deb" });
        netboot->take("kernel", "linux");
        UPDRAFT_COMPARE(netboot->files()->rows()[0].value("name").toString(), QString("linux"));
        UPDRAFT_COMPARE(netboot->files()->rows()[0].value("sha").toString(), QString());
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
