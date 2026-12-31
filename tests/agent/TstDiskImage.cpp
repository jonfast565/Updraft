// New VMs from a disk image: which images are refused, what qemu-img is asked for, and what each host does with the
// disk.
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/vm_hosts/BootDisk.h"
#include "updraft/vm_hosts/DiskImage.h"
#include "updraft/vm_hosts/FusionHost.h"
#include "updraft/vm_hosts/HyperVHost.h"
#include "updraft/vm_hosts/LibvirtHost.h"
#include "updraft/vm_hosts/ProxmoxHost.h"
#include "updraft/vm_hosts/UtmHost.h"
#include "updraft/vm_hosts/VirtualBoxHost.h"

#include <algorithm>

using namespace updraft;
using namespace updraft::vm_hosts;
using base::Fs;
using base::Text;

namespace
{

base::Process::Outcome answer(std::string out, int code = 0, std::string err = {})
{
    base::Process::Outcome outcome;
    outcome.started = true;
    outcome.exitCode = code;
    outcome.output = std::move(out);
    outcome.errorOutput = std::move(err);

    return outcome;
}

std::string info(const std::string& more = {}, const std::string& file = "/i/d.qcow2",
                 const std::string& child = "/i/d.qcow2")
{
    return R"({"children":[{"name":"file","info":{"children":[],"virtual-size":10,"filename":")" + child +
           R"(","format":"file"}}],"virtual-size":3221225472,"filename":")" + file +
           R"(","format":"qcow2","actual-size":353030144,"format-specific":{"type":"qcow2","data":{"corrupt":false)" +
           more + "}}}";
}

VmCreate request(const std::string& dir)
{
    VmCreate order;
    order.entry.name = "lab01";
    order.entry.mac = "52:54:00:12:34:56";
    order.entry.network = "lab";
    order.entry.boot = "disk";
    order.entry.spec = fleet::VmSpec{};
    order.dir = dir;
    order.disk = dir + "/lab01-disk";

    order.network.places =
    {
        {
            "fusion",
            "nat"
        },
        {
            "utm",
            "shared"
        },
        {
            "libvirt",
            "user"
        },
        {
            "hyperv",
            "Lab"
        },
        {
            "tart",
            "shared"
        },
        {
            "virtualbox",
            "nat"
        },
        {
            "proxmox",
            "vmbr0"
        }
    };

    REQUIRE(Fs::writeFileAtomic(order.disk, "the disk"));
    return order;
}

}

class TstDiskImage
{
public:
    void onlyAnImageByItself()
    {
        DiskImage::Size size;

        UPDRAFT_COMPARE(DiskImage::read(info(), "/i/d.qcow2", "qcow2", &size), std::string());
        UPDRAFT_COMPARE(size.disk, std::int64_t(3221225472));

        const std::string elsewhere = "another file";

        const auto refused = [&](const std::string& json, const std::string& why)
        {
            const std::string got = DiskImage::read(json, "/i/d.qcow2", "qcow2", &size);

            REQUIRE_MESSAGE(Text::contains(got, why), got);
        };

        refused(info(R"(,"data-file":"/i/d.qcow2")"), elsewhere);
        refused(info(R"(},"x":{"backing-filename":"/etc/passwd")"), elsewhere);
        refused(info(R"(},"x":{"full-backing-filename":"")"), elsewhere);
        refused(info(R"(,"extents":[{"filename":"/i/d.qcow2"},{"filename":"/i/d-flat.vmdk"}])"), elsewhere);
        refused(info({}, "/i/d.qcow2", "/i/other"), elsewhere);
        refused(info({}, "/i/other"), "could not be read");
        refused(Text::replaceAll(info(), "\"corrupt\":false", "\"corrupt\":true"), "damaged");
        refused(Text::replaceAll(info(), "3221225472", "-1"), "how large");
        refused(Text::replaceAll(info(), "\"format\":\"qcow2\"", "\"format\":\"raw\""), "not a qcow2");

        for (const char* bad : { "", "[]", "{", "null" })
        {
            refused(bad, "could not be read");
        }
    }

    void formatsAreNamedNotGuessed()
    {
        UPDRAFT_COMPARE(DiskImage::formatOf("/i/Debian.QCOW2"), std::string("qcow2"));
        UPDRAFT_COMPARE(DiskImage::formatOf("C:\\i\\w.vhdx"), std::string("vhdx"));

        for (const char* file : { "/i/noble.img", "/i/x", "/i.raw/x", "/i/x.iso", "/i/qcow2", "" })
        {
            UPDRAFT_COMPARE(DiskImage::formatOf(file), std::string());
        }

        for (const char* good : { "local:import/debian-13.qcow2", "nas_1:import/a.raw" })
        {
            REQUIRE_MESSAGE(ProxmoxHost::validImage(good), good);
        }

        for (const char* bad :
        {
            "", "local", "local:iso/a.raw", "local:import/", "local:import/a.iso", "local:import/../a.raw",
            "local:import/a,size=1.raw", "/etc/a.raw", "local:import/a b.raw", "local:import/-a.raw", ":import/a.raw"
        })
        {
            REQUIRE_MESSAGE(!ProxmoxHost::validImage(bad), bad);
        }
    }

    void itIsGrownAndCopied()
    {
        test::TempDir dir;
        const std::string target = dir.path() + "/lab01-disk.vmdk";
        const std::string file = "/i/d.qcow2";
        std::vector<std::string> calls;
        std::string failing;

        const auto exec = [&](const std::string& program, const std::vector<std::string>& a)
        {
            UPDRAFT_COMPARE(program, std::string("/q/qemu-img"));
            calls.push_back(Text::join(a, " "));

            if (a[0] == "create")
            {
                REQUIRE(Fs::writeFileAtomic(target, "x"));
            }

            if (a[0] == failing)
            {
                return answer({}, 1, "qemu-img: " + target + ": could not read " + file);
            }

            return answer(a[0] == "info" ? info() : "");
        };

        const DiskImage image("/q/qemu-img", exec);

        UPDRAFT_COMPARE(image.write(file, "qcow2", target, "vmdk", 20).detail, std::string());
        REQUIRE((calls == std::vector<std::string>
        {
            "info -f qcow2 --output=json /i/d.qcow2", "create -q -f vmdk " + target + " 20G",
            "convert -n --target-is-zero -f qcow2 -O vmdk /i/d.qcow2 " + target
        }));
        UPDRAFT_COMPARE(image.write(file, "qcow2", target, "vmdk", 2).code, std::string("image-size"));
        UPDRAFT_COMPARE(image.write("/i/e.qcow2", "qcow2", target, "vmdk", 20).code,
                        std::string("image-file")); // qemu-img speaks of another
        failing = "convert";

        const auto written = image.write(file, "qcow2", target, "vmdk", 20);

        UPDRAFT_COMPARE(written.code, std::string("tool"));
        REQUIRE_MESSAGE((!Text::contains(written.detail, dir.path()) && !Text::contains(written.detail, "/i/")),
                        written.detail);
        REQUIRE(!Fs::existsAny(target));

        const auto runNothing = [](const std::string&, const std::vector<std::string>&)
        {
            return base::Process::Outcome{};
        };

        const DiskImage none("/q/none", runNothing);

        REQUIRE(Text::contains(none.write(file, "qcow2", target, "vmdk", 20).detail, "vms.qemu_img"));
    }

    // With the real tool, where there is one: what it says is what the reader expects, for every way an image can point
    // elsewhere.
    void theRealTool()
    {
        const std::string tool = base::Process::findExecutable("qemu-img");

        if (tool.empty())
        {
            MESSAGE("skipped: no qemu-img here");
            return;
        }

        test::TempDir dir;
        const auto exec = VmHost::processExec(60000, {}, true);

        const auto at = [&](const std::string& name)
        {
            return dir.path() + "/" + name;
        };

        const auto make = [&](std::vector<std::string> a)
        {
            a.insert(a.begin(), { "create", "-q", "-f" });

            const auto result = exec(tool, a);

            REQUIRE_MESSAGE(result.ok(), (result.output + result.errorOutput));
        };

        make({ "raw", at("a.raw"), "8M" });

        const DiskImage image(tool, exec);

        for (const std::string format : { "qcow2", "raw", "vmdk", "vhdx" })
        {
            make({ format, at("a." + format), "8M" });

            for (const std::string to : { "qcow2", "vmdk", "vdi" })
            {
                const auto written = image.write(at("a." + format), format, at("out." + to), to, 1);

                REQUIRE_MESSAGE(written.code.empty(), (format + " to " + to + ": " + written.detail));
                REQUIRE(Text::contains(exec(tool, { "info", "--output=json", at("out." + to) }).output,
                                       "\"virtual-size\": 1073741824"));
            }
        }

        make({ "qcow2", "-b", at("a.raw"), "-F", "raw", at("backed.qcow2") });
        make({ "qcow2", "-o", "data_file=" + at("data.raw") + ",data_file_raw=on", at("outside.qcow2"), "8M" });
        make({ "vmdk", "-o", "subformat=monolithicFlat", at("flat.vmdk"), "8M" });
        make({ "vmdk", "-b", at("a.vmdk"), "-F", "vmdk", at("child.vmdk") });

        for (const std::string name : { "backed.qcow2", "outside.qcow2", "flat.vmdk", "child.vmdk" })
        {
            const auto written = image.write(at(name), DiskImage::formatOf(name), at("out.x"), "qcow2", 1);

            REQUIRE_MESSAGE((written.code == "image-file" && Text::contains(written.detail, "another file")),
                            (name + ": " + written.detail));
        }

        UPDRAFT_COMPARE(image.write(at("a.raw"), "qcow2", at("out.x"), "qcow2", 1).code, std::string("image-file"));
    }

    void hostsTakeTheDisk()
    {
        const auto done = [](const std::vector<std::vector<std::string>>& calls, const std::string& verb)
        {
            const auto matches = [&](const auto& c)
            {
                return std::ranges::find(c, verb) != c.end();
            };

            return std::ranges::any_of(calls, matches);
        };

        for (const std::string which : { "fusion", "libvirt", "virtualbox" })
        {
            test::TempDir dir;
            const VmCreate order = request(dir.path());
            std::vector<std::vector<std::string>> calls;

            const VmHost::Exec exec = [&](const std::string&, const std::vector<std::string>& a)
            {
                calls.push_back(a);

                if (a[0] == "VM")
                {
                    REQUIRE(Fs::makeDirs(a[5]));
                    REQUIRE(Fs::writeFileAtomic(a[5] + "/lab01.vmx", "x"));
                }

                return answer("");
            };

            std::unique_ptr<VmHost> host;

            if (which == "fusion")
            {
                host = std::make_unique<FusionHost>("/f/vmcli", "/f/vmrun", exec);
            }

            if (which == "libvirt")
            {
                host = std::make_unique<LibvirtHost>("/l/virsh", "/l/qemu-img", exec);
            }

            if (which == "virtualbox")
            {
                REQUIRE(Fs::makeDirs(dir.path() + "/none"));

                const auto runNothing = [](int) {};

                host = std::make_unique<VirtualBoxHost>("/v/VBoxManage", exec, exec, runNothing);
            }

            (void)host->create(order);
            REQUIRE_MESSAGE(!done(calls, which == "virtualbox" ? "createmedium"
                                         : which == "fusion"   ? "Disk"
                                                               : "create"),
                            which);

            if (which == "fusion")
            {
                UPDRAFT_COMPARE(Fs::readFile(dir.path() + "/lab01.vmwarevm/lab01.vmdk", 99).value_or(""),
                                std::string("the disk"));
            }

            if (which == "libvirt")
            {
                UPDRAFT_COMPARE(Fs::readFile(dir.path() + "/lab01/disk.qcow2", 99).value_or(""),
                                std::string("the disk"));
            }

            REQUIRE_MESSAGE(!host->diskFormat().empty(), which);
        }

        test::TempDir dir;
        VmCreate order = request(dir.path());

        UPDRAFT_COMPARE(UtmHost::createValues(order).back(), order.disk);
        order.disk.clear();
        order.image = "/i/w.vhdx";

        std::map<std::string, std::string> sent;

        const auto run = [&](const std::string&, const HyperVHost::Values& v)
        {
            sent.insert(v.begin(), v.end());
            return answer("id 1\nmac 525400123456\n");
        };

        HyperVHost hyperv(run);

        (void)hyperv.create(order);
        UPDRAFT_COMPARE(Fs::path(sent["IMAGE"]).filename().string(), std::string("w.vhdx"));
        REQUIRE((hyperv.diskFormat().empty() && Text::contains(HyperVHost::kCreate, "$image.ParentPath")));
    }

#ifndef _WIN32
    // On a Mac hdiutil makes it; on Linux mtools, where they are.
    void aSeedDisk()
    {
        test::TempDir dir;
        const std::string seed = dir.path() + "/user-data";
        const std::string disk = dir.path() + "/seed.img";

        REQUIRE(!BootDisk::writeSeed(disk, "lab01", seed).empty());
        REQUIRE(Fs::writeFileAtomic(seed, ""));
        REQUIRE(!BootDisk::writeSeed(disk, "lab01", seed).empty());
        REQUIRE(Fs::writeFileAtomic(seed, "#cloud-config\npassword: x\n"));

#ifndef __APPLE__
        if (base::Process::findExecutable("mcopy").empty() || base::Process::findExecutable("mkfs.vfat").empty())
        {
            MESSAGE("skipped: no mtools here");
            return;
        }
#endif

        UPDRAFT_COMPARE(BootDisk::writeSeed(disk, "lab01", seed), std::string());

        const std::string bytes = Fs::readFile(disk, 1 << 26).value_or("");
        for (const char* part :
             { "CIDATA", "#cloud-config\npassword: x\n", "instance-id: \"lab01-", "local-hostname: \"lab01\"" })
        {
            REQUIRE_MESSAGE(Text::contains(bytes, part), part);
        }

        const auto mode = std::filesystem::status(Fs::path(disk)).permissions();

        REQUIRE((mode & (std::filesystem::perms::group_all | std::filesystem::perms::others_all)) ==
                std::filesystem::perms::none);
    }
#endif
};

UPDRAFT_CASE(TstDiskImage, onlyAnImageByItself)
UPDRAFT_CASE(TstDiskImage, formatsAreNamedNotGuessed)
UPDRAFT_CASE(TstDiskImage, itIsGrownAndCopied)
UPDRAFT_CASE(TstDiskImage, theRealTool)
UPDRAFT_CASE(TstDiskImage, hostsTakeTheDisk)
#ifndef _WIN32
UPDRAFT_CASE(TstDiskImage, aSeedDisk)
#endif
