#include "updraft/vm_hosts/BootDisk.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/ScratchDir.h"

#include <filesystem>
#include <system_error>

namespace updraft::vm_hosts
{

namespace fs = std::filesystem;
using base::Fs;

std::string BootDisk::script(const std::string& bootUrl)
{
    return "#!ipxe\n"
           ":retry\n"
           "dhcp || goto wait\n"
           "chain " +
           bootUrl +
           " && exit ||\n"
           ":wait\n"
           "echo Updraft: the boot server is not answering yet; trying again\n"
           "sleep 5\n"
           "goto retry\n";
}

std::string BootDisk::loaderName(fleet::BootProfile::Arch arch)
{
    return arch == fleet::BootProfile::Arch::Arm64 ? "BOOTAA64.EFI" : "BOOTX64.EFI";
}

std::string BootDisk::write(const std::string& path, fleet::BootProfile::Arch arch, const std::string& ipxeEfi,
                            const std::string& bootUrl)
{
#ifdef _WIN32
    (void)path;
    (void)arch;
    (void)ipxeEfi;
    (void)bootUrl;
    return "boot disks are not made on Windows";
#else
    const base::ScratchDir scratch;

    if (!scratch.isValid())
    {
        return "cannot make a scratch folder";
    }

    const std::string dir = scratch.path() + "/disk";

    if (std::string why = stage(dir, arch, ipxeEfi, bootUrl); !why.empty())
    {
        return why;
    }

    return makeImage(dir, path, "UPDRAFT");
#endif
}

// The file may hold a password's hash or a code to join a fleet, so nobody else may read the disk.
std::string BootDisk::writeSeed(const std::string& path, const std::string& vmName, const std::string& userDataFile)
{
#ifdef _WIN32
    (void)path;
    (void)vmName;
    (void)userDataFile;
    return "seed disks are not made on Windows";
#else
    const auto userData =
        userDataFile.empty() ? std::optional<std::string>("#cloud-config\n{}\n") : Fs::readFile(userDataFile, kMaxSeed);

    if (!userData || userData->empty())
    {
        return "the seed file is missing, empty or larger than 1 MiB";
    }

    const base::ScratchDir scratch;
    const std::string dir = scratch.path() + "/disk";

    if (!scratch.isValid() || !Fs::makeDirs(dir))
    {
        return "cannot make a scratch folder";
    }

    // a new instance-id is what makes cloud-init do its work once more
    const std::string id = vmName + "-" + base::Crypto::toHex(base::Crypto::randomBytes(8));
    if (!Fs::writeFileAtomic(dir + "/user-data", *userData) ||
        !Fs::writeFileAtomic(dir + "/meta-data", "instance-id: \"" + id + "\"\nlocal-hostname: \"" + vmName + "\"\n"))
    {
        return "cannot write the seed disk";
    }

    if (std::string why = makeImage(dir, path, "CIDATA"); !why.empty())
    {
        return why;
    }

    std::error_code ec;

    fs::permissions(Fs::path(path), fs::perms::owner_read | fs::perms::owner_write, ec);
    return ec ? "cannot protect the seed disk" : "";
#endif
}

std::string BootDisk::stage(const std::string& dir, fleet::BootProfile::Arch arch, const std::string& ipxeEfi,
                            const std::string& bootUrl)
{
    std::string err;

    if (!Fs::makeDirs(dir + "/EFI/BOOT", &err))
    {
        return err;
    }

    std::error_code ec;

    fs::copy_file(Fs::path(ipxeEfi), Fs::path(dir + "/EFI/BOOT/" + loaderName(arch)), ec);

    if (ec)
    {
        return "cannot copy " + ipxeEfi + ": " + ec.message();
    }

    if (!Fs::writeFileAtomic(dir + "/autoexec.ipxe", script(bootUrl), Fs::Access::KeepOrShared, &err))
    {
        return err;
    }

    return {};
}

// hdiutil writes <base>.cdr: a raw image with no partition map, which UEFI reads as one FAT volume.
std::string BootDisk::makeImage(const std::string& dir, const std::string& path, const std::string& label)
{
    base::Process::Options options;
    options.timeoutMs = 60000;
    options.mergeStderr = true;

    Fs::remove(path);

#ifdef __APPLE__
    const std::string base = path + ".building";

    Fs::remove(base + ".cdr");

    const auto otherResult = base::Process::run("/usr/bin/hdiutil",
                                                {
                                                    "create", "-quiet", "-srcfolder", dir, "-fs", "MS-DOS", "-volname",
                                                    label, "-layout", "NONE", "-format", "UDTO", "-o", base
                                                },
                                                options);
    if (!otherResult.ok())
    {
        return "hdiutil could not make the boot disk: " + otherResult.output + otherResult.error;
    }

    std::error_code ec;

    fs::rename(Fs::path(base + ".cdr"), Fs::path(path), ec);
    return ec ? "cannot move the boot disk into place: " + ec.message() : std::string();
#else
    std::vector<std::string> copy{ "mcopy", "-s", "-i", path };

    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(Fs::path(dir), ec))
    {
        copy.push_back(Fs::utf8(entry.path()));
    }

    copy.push_back("::/");

    for (const auto& step : std::vector<std::vector<std::string>>
    {
        { "truncate", "-s", "16M", path },
        { "mkfs.vfat", "-n", label, path },
        copy
    })
    {
        std::string tool = base::Process::findExecutable(step[0]);

        if (tool.empty())
        {
            tool = "/usr/sbin/" + step[0]; // where Debian has mkfs.vfat, and a user's PATH doesn't go
        }

        const auto result = base::Process::run(tool, { step.begin() + 1, step.end() }, options);
        if (!result.ok())
        {
            return step[0] + " could not make the boot disk: " + result.output + result.error;
        }
    }

    return {};
#endif
}

} // namespace updraft::vm_hosts
