// Plain QEMU on a Mac: the command line, the control socket and the files of a VM. A stand-in plays QEMU; with UPDRAFT_QEMU_TESTS=1 one case makes,
// runs, copies and deletes a real VM.
#include "updraft/agent/QemuHost.h"
#include "updraft/agent/VmFolder.h"
#include "updraft/agent/VmRunner.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"

#include "Files.h"
#include "Test.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::agent;
using base::Fs;
using base::Json;
using base::Text;
using State = QmpClient::Answer::State;

namespace
{

// QEMU, its package and its socket: a VM runs from its launch until "quit".
struct Qemu
{
    test::TempDir dir;
    std::vector<std::vector<std::string>> copies;
    std::vector<std::string> launched, asked;
    std::string program, failing, says;
    State off = State::Gone;
    std::vector<bool> stays; // whether it still runs, for each time it is asked after a launch; the last stays
    bool running = false;
    QemuHost host
    {
        dir.path() + "/brew/bin",
        "/q/qemu-img",
        [this](const std::string&, const std::vector<std::string>& a)
        {
            return copy(a);
        },
        [this](const std::string& p, const std::vector<std::string>& a, const std::string& log)
        {
            return launch(p, a, log);
        },
        [this](const std::string&, const std::string& command, const Json&)
        {
            return ask(command);
        },
        [](int) {}
    };

    Qemu()
    {
        for (const char* f :
             {
                 "/brew/bin/qemu-system-aarch64", "/brew/bin/qemu-system-x86_64",
                 "/brew/share/qemu/edk2-aarch64-code.fd", "/brew/share/qemu/edk2-aarch64-vars.fd",
                 "/brew/share/qemu/edk2-x86_64-code.fd"
             })
        {
            REQUIRE(Fs::makeDirs(Fs::utf8(Fs::path(dir.path() + f).parent_path())));
            REQUIRE(Fs::writeFileAtomic(dir.path() + f, "x"));
        }
    }

    VmCreate request(const std::string& name = "lab01") const
    {
        VmCreate c;
        c.entry.name = name;
        c.entry.hypervisor = "qemu";
        c.entry.mac = "52:54:00:12:34:56";
        c.entry.spec = fleet::VmSpec{};
        c.dir = dir.path();
        c.network.qemu = "user";
        return c;
    }

    std::string folder(const std::string& name) const { return VmFolder::path(dir.path(), name); }

    base::Process::Outcome copy(const std::vector<std::string>& a)
    {
        copies.push_back(a);
        base::Process::Outcome o;
        o.started = true;
        o.exitCode = failing == a[0] ? 1 : 0;

        if (failing == a[0])
        {
            o.errorOutput = dir.path() + "/lab01/disk.qcow2: broke\n";
        }
        else
        {
            REQUIRE(Fs::writeFileAtomic(a[0] == "create" ? a[4] : a.back(), "disk"));
        }

        return o;
    }

    std::string launch(const std::string& p, const std::vector<std::string>& a, const std::string& log)
    {
        program = p;
        launched = a;

        if (failing == "launch")
        {
            return "no such file";
        }

        REQUIRE(Fs::writeFileAtomic(log, says));
        running = true;
        return {};
    }

    QmpClient::Answer ask(const std::string& command)
    {
        asked.push_back(command);

        if (running && !stays.empty())
        {
            running = stays.front();

            if (stays.size() > 1)
            {
                stays.erase(stays.begin());
            }
        }

        if (!running)
        {
            return { off, {}, "nobody there" };
        }

        if (command == "quit")
        {
            running = false;
        }

        return { State::Said, Json().set("status", "running"), {} };
    }

    bool launchedWith(const std::string& option) const
    {
        return std::find(launched.begin(), launched.end(), option) != launched.end();
    }
};

} // namespace

class TstQemu
{
public:
    void makesStartsAndDeletes()
    {
        Qemu q;
        VmCreate c = q.request();
        c.bootDisk = q.dir.path() + "/b.img";
        REQUIRE(Fs::writeFileAtomic(c.bootDisk, "fat"));
        const VmCreated made = q.host.create(c);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(made.mac, c.entry.mac);
        UPDRAFT_COMPARE(q.copies.front().back(), std::string("20G"));
        const auto open = std::filesystem::status(Fs::path(q.folder("lab01"))).permissions() &
                          (std::filesystem::perms::group_all | std::filesystem::perms::others_all);
#ifndef _WIN32
        REQUIRE(open == std::filesystem::perms::none); // the disk, a seed and the control socket are in there
#else
        (void)open;
#endif
        UPDRAFT_COMPARE(q.host.create(c).code, std::string("exists"));
        REQUIRE((q.host.power(made.id) == VmPower::Stopped));

        UPDRAFT_COMPARE(q.host.start(made.id), std::string());
        REQUIRE(q.program.ends_with("qemu-system-aarch64"));

        for (const char* option :
        {
            "virt", "virtio-net-pci,netdev=net,romfile=,mac=52:54:00:12:34:56", "user,id=net",
            "virtio-blk-pci,drive=boot,bootindex=2", "none"
        })
        {
            REQUIRE_MESSAGE(q.launchedWith(option), option);
        }

        REQUIRE((q.host.power(made.id) == VmPower::Running));
        q.launched.clear();
        UPDRAFT_COMPARE(q.host.start(made.id), std::string()); // it runs: not a second time on the same disk
        REQUIRE(q.launched.empty());
        REQUIRE((!q.host.suspend(made.id).empty() && q.running));
        UPDRAFT_COMPARE(q.host.picture(made.id, "/tmp/x.png"), std::string());
        UPDRAFT_COMPARE(q.asked.back(), std::string("screendump"));
        UPDRAFT_COMPARE(q.host.stop(made.id), std::string());
        REQUIRE((q.host.power(made.id) == VmPower::Stopped));
        UPDRAFT_COMPARE(q.host.start(made.id), std::string());
        UPDRAFT_COMPARE(q.host.remove(made.id), std::string());
        REQUIRE((!q.running && !Fs::existsAny(q.folder("lab01")) && q.host.power(made.id) == VmPower::Unknown));
    }

    // Two on one disk would ruin it, and a VM that may run is not deleted.
    void doubtStopsIt()
    {
        Qemu q;
        const std::string id = q.host.create(q.request()).id;
        q.off = State::Silent;
        REQUIRE((!q.host.start(id).empty() && q.launched.empty()));
        REQUIRE((!q.host.remove(id).empty() && Fs::existsAny(q.folder("lab01"))));
        REQUIRE(!q.host.picture(id, "/x").empty());
        q.off = State::Gone;

        const std::string uuid = id.substr(0, 36);
        for (const std::string& other :
             { std::string(), uuid, uuid + ":", uuid + ":" + q.dir.path(), "x:" + q.folder("lab01"), uuid + ":lab01" })
        {
            REQUIRE_MESSAGE(
                (!q.host.start(other).empty() && !q.host.stop(other).empty() && !q.host.remove(other).empty()), other);
            REQUIRE((q.host.power(other) == VmPower::Unknown));
        }

        REQUIRE((q.launched.empty() && Fs::existsAny(q.folder("lab01"))));
    }

    void copies()
    {
        Qemu q;
        VmCreate c = q.request();
        c.bootDisk = q.dir.path() + "/b.img";
        REQUIRE(Fs::writeFileAtomic(c.bootDisk, "fat"));
        const std::string id = q.host.create(c).id;
        REQUIRE(Fs::writeFileAtomic(q.folder("lab01") + "/firmware.fd", "boot entries"));
        const VmSource size = q.host.source(id);
        REQUIRE((size.diskBytes == std::int64_t(20) << 30 && size.copyBytes == 4 && size.freeBytes > 0));
        VmCreate copy = q.request("lab02");
        copy.entry.spec.reset();
        copy.entry.mac = "52:54:00:12:34:57";
        copy.sourceId = id;
        UPDRAFT_COMPARE(q.host.start(id), std::string());
        UPDRAFT_COMPARE(q.host.create(copy).code, std::string("tool")); // while it runs
        REQUIRE(!Fs::existsAny(q.folder("lab02")));
        UPDRAFT_COMPARE(q.host.stop(id), std::string());
        const VmCreated made = q.host.create(copy);
        REQUIRE_MESSAGE(made.code.empty(), made.error);
        UPDRAFT_COMPARE(Fs::readFile(q.folder("lab02") + "/firmware.fd", 4096).value_or(""),
                        std::string("boot entries"));
        REQUIRE(!Fs::existsAny(q.folder("lab02") + "/boot.img"));
        const auto was = QemuHost::read(Fs::readFile(q.folder("lab01") + "/vm.json", 4096).value_or("")),
                   is = QemuHost::read(Fs::readFile(q.folder("lab02") + "/vm.json", 4096).value_or(""));
        REQUIRE((was && is && was->uuid != is->uuid && is->mac == copy.entry.mac && is->cpus == was->cpus &&
                 was->bootDisk && !is->bootDisk));

        copy.entry.name = "lab03"; // a template is such a VM's folder
        copy.sourceId.clear();
        copy.templateRef = q.folder("lab01");
        UPDRAFT_COMPARE(q.host.create(copy).code, std::string());
        copy.entry.name = "lab04";
        copy.templateRef = q.dir.path();
        UPDRAFT_COMPARE(q.host.create(copy).code, std::string("tool"));
        copy.templateRef.clear();
        copy.sourceId = "not-there";
        UPDRAFT_COMPARE(q.host.create(copy).code, std::string("tool"));
        REQUIRE(!Fs::existsAny(q.folder("lab04")));
    }

    void failuresLeaveNothing()
    {
        Qemu q;
        q.failing = "create";
        const VmCreated bad = q.host.create(q.request());
        UPDRAFT_COMPARE(bad.code, std::string("tool"));
        REQUIRE_MESSAGE((Text::contains(bad.error, "broke") && !Text::contains(bad.error, q.dir.path())), bad.error);
        REQUIRE(!Fs::existsAny(q.folder("lab01")));
        q.failing.clear();
        VmCreate c = q.request();
        c.dir = q.dir.path() + "/" + std::string(100, 'x');
        REQUIRE(Text::contains(q.host.create(c).error, "too long"));
        const std::string id = q.host.create(q.request()).id;
        q.failing = "launch";
        REQUIRE(!q.host.start(id).empty());
        q.failing.clear();
        q.stays = { true, false }; // it opened its socket, then gave up
        q.says = "one\nqemu-system-aarch64: " + q.folder("lab01") + "/disk.qcow2: not good\n";
        const std::string why = q.host.start(id);
        REQUIRE_MESSAGE((Text::contains(why, "not good") && !Text::contains(why, q.dir.path())), why);
        q.stays.clear();
        q.running = false;
        REQUIRE(Fs::removeTree(q.dir.path() + "/brew"));
        REQUIRE(Text::contains(q.host.start(id), "brew install qemu"));
    }

    void commandLines()
    {
        QemuHost::Vm vm
        {
            "0c0c0c0c-1111-4222-8333-444444444444",
            "52:54:00:00:00:01",
            "amd64",
            "windows",
            4,
            4096,
            64,
            false
        };

        const auto a = QemuHost::runArgs(vm, "lab01", "/v,x/lab01", "/fw", true);
        const auto has = [&](const std::string& o)
        {
            return std::find(a.begin(), a.end(), o) != a.end();
        };

        for (const char* o :
        {
            "q35", "hvf", "host", "nvme,serial=disk,drive=disk,bootindex=1",
            "e1000e,netdev=net,romfile=,mac=52:54:00:00:00:01"
        })
        {
            REQUIRE_MESSAGE(has(o), o);
        }

        REQUIRE(has("unix:/v,,x/lab01/qmp,server=on,wait=off")); // a comma in a path starts no option
        REQUIRE(has("if=none,id=disk,format=qcow2,discard=unmap,file=/v,,x/lab01/disk.qcow2"));
        const auto read = QemuHost::read(QemuHost::write(vm));
        REQUIRE((read && read->uuid == vm.uuid && read->guest == "windows" && read->memoryMib == 4096));

        for (const char* field : { "uuid", "mac", "arch", "cpus" })
        {
            Json o = *Json::parse(QemuHost::write(vm));
            o.set(field, "a,b=c");
            REQUIRE_MESSAGE(!QemuHost::read(o.dump()), field);
        }

        REQUIRE((!QemuHost::read("") && !QemuHost::read("[]") && !QemuHost::validNetwork("bridge:en0")));
    }

    // A QEMU that says other things first, says nothing, or is not there.
    void talksToTheSocket()
    {
        QmpClient::Answer out;

        for (const char* line : { R"({"QMP":{"version":{}}})", R"({"event":"SHUTDOWN"})", "[]", "x", "" })
        {
            REQUIRE_MESSAGE(!QmpClient::read(line, &out), line);
        }

        REQUIRE((QmpClient::read(R"({"error":{"class":"GenericError","desc":"no"}})", &out) && out.error == "no" &&
                 out.state == State::Said));
#ifndef _WIN32
        test::TempDir dir;
        const std::string path = dir.path() + "/q";
        REQUIRE((QmpClient::ask(path, "query-status", {}).state == State::Gone));
        sockaddr_un at{};
        at.sun_family = AF_UNIX;
        REQUIRE(path.size() < sizeof at.sun_path);
        std::memcpy(at.sun_path, path.c_str(), path.size() + 1);
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        REQUIRE((::bind(fd, reinterpret_cast<const sockaddr*>(&at), sizeof at) == 0 && ::listen(fd, 4) == 0));
        const auto served = [&](const std::string& first, const std::string& second)
        {
            std::string heard;
            std::thread qemu(
                [&]
                {
                    const int peer = ::accept(fd, nullptr, nullptr);
                    char some[512];
                    const std::string hello = "{\"QMP\":{}}\n" + first;
                    (void)!::write(peer, hello.data(), hello.size());

                    while (std::count(heard.begin(), heard.end(), '\n') < 2)
                    { // both may come in one piece
                        const ssize_t n = ::read(peer, some, sizeof some);

                        if (n <= 0)
                        {
                            break;
                        }

                        heard.append(some, std::size_t(n));
                    }

                    if (Text::contains(heard, "screendump"))
                    {
                        (void)!::write(peer, second.data(), second.size());
                    }

                    ::close(peer);
                });
            const auto answer = QmpClient::ask(path, "screendump", Json().set("filename", "a\"b"));
            qemu.join();

            if (!second.empty())
            {
                REQUIRE(Text::contains(heard, R"("filename":"a\"b")"));
            }

            return answer;
        };

        const auto good =
            served("{\"return\":{}}\n", "{\"event\":\"RESUME\"}\n{\"return\":{\"status\":\"running\"}}\n");
        REQUIRE((good.state == State::Said && good.result["status"].asString() == "running"));
        REQUIRE((served("{\"return\":{}}\n", "{\"event\":\"RES").state == State::Silent));
        ::close(fd);
        REQUIRE((QmpClient::ask(path, "query-status", {}).state == State::Gone)); // a crash leaves the file behind
#endif
    }

    void aRealQemu()
    {
        if (!std::getenv("UPDRAFT_QEMU_TESTS"))
        {
            UPDRAFT_SKIP("set UPDRAFT_QEMU_TESTS=1 on a Mac with Homebrew's QEMU");
        }

        test::TempDir dir;
        QemuHost host(QemuHost::defaultFolder(), QemuHost::defaultFolder() + "/qemu-img", VmHost::processExec(120000));
        for (const std::string& arch : fleet::Vms::archs())
        { // one of them emulated
            VmCreate c;
            c.entry.name = "t-" + arch;
            c.entry.mac = "52:54:00:12:34:56";
            c.entry.spec = fleet::VmSpec{};
            c.entry.spec->arch = arch;
            c.entry.spec->memoryMib = 1024;
            c.dir = dir.path();
            const VmCreated made = host.create(c);
            REQUIRE_MESSAGE(made.code.empty(), made.error);

            struct Gone
            {
                VmHost& host;
                std::string id;

                ~Gone()
                {
                    if (host.power(id) != VmPower::Unknown)
                    {
                        (void)host.remove(id);
                    }
                }
            } gone{ host, made.id };

            UPDRAFT_COMPARE(host.start(made.id), std::string());
            const std::string picture = dir.path() + "/p.png";
            UPDRAFT_COMPARE(host.picture(made.id, picture), std::string());
            UPDRAFT_COMPARE(VmRunner::pictureType(Fs::readFile(picture, VmRunner::kMaxPicture).value_or("")).empty(),
                            false);
            UPDRAFT_COMPARE(host.stop(made.id), std::string());
            VmCreate copy = c;
            copy.entry.spec.reset();
            copy.entry.name += "-copy";
            copy.entry.mac = "52:54:00:12:34:57";
            copy.sourceId = made.id;
            const VmCreated copied = host.create(copy);
            REQUIRE_MESSAGE(copied.code.empty(), copied.error);
            UPDRAFT_COMPARE(host.start(copied.id), std::string());
            UPDRAFT_COMPARE(host.remove(copied.id), std::string());
            UPDRAFT_COMPARE(host.remove(made.id), std::string());
        }
    }
};

#ifndef _WIN32 // no VMs with QEMU alone there: QmpClient has no socket
UPDRAFT_CASE(TstQemu, makesStartsAndDeletes)
UPDRAFT_CASE(TstQemu, doubtStopsIt)
UPDRAFT_CASE(TstQemu, copies)
UPDRAFT_CASE(TstQemu, failuresLeaveNothing)
#endif
UPDRAFT_CASE(TstQemu, commandLines)
UPDRAFT_CASE(TstQemu, talksToTheSocket)
UPDRAFT_CASE(TstQemu, aRealQemu)
