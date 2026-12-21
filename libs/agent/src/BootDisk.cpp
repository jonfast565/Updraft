#include "updraft/agent/BootDisk.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"

#include <filesystem>
#include <system_error>

namespace updraft::agent {

namespace fs = std::filesystem;
using base::Fs;

std::string BootDisk::script(const std::string &bootUrl)
{
    return "#!ipxe\n"
           ":retry\n"
           "dhcp || goto wait\n"
           "chain " + bootUrl + " && exit ||\n"
           ":wait\n"
           "echo Updraft: the boot server is not answering yet; trying again\n"
           "sleep 5\n"
           "goto retry\n";
}

std::string BootDisk::loaderName(fleet::BootProfile::Arch arch)
{
    return arch == fleet::BootProfile::Arch::Arm64 ? "BOOTAA64.EFI" : "BOOTX64.EFI";
}

std::string BootDisk::write(const std::string &path, fleet::BootProfile::Arch arch, const std::string &ipxeEfi, const std::string &bootUrl)
{
#ifdef _WIN32
    (void)path; (void)arch; (void)ipxeEfi; (void)bootUrl;
    return "boot disks are not made on Windows";
#else
    const base::ScratchDir scratch;
    if (!scratch.isValid()) return "cannot make a scratch folder";
    const std::string dir = scratch.path() + "/disk";
    if (std::string why = stage(dir, arch, ipxeEfi, bootUrl); !why.empty()) return why;
    return makeImage(dir, path);
#endif
}

std::string BootDisk::stage(const std::string &dir, fleet::BootProfile::Arch arch, const std::string &ipxeEfi, const std::string &bootUrl)
{
    std::string err;
    if (!Fs::makeDirs(dir + "/EFI/BOOT", &err)) return err;
    std::error_code ec;
    fs::copy_file(Fs::path(ipxeEfi), Fs::path(dir + "/EFI/BOOT/" + loaderName(arch)), ec);
    if (ec) return "cannot copy " + ipxeEfi + ": " + ec.message();
    if (!Fs::writeFileAtomic(dir + "/autoexec.ipxe", script(bootUrl), Fs::Access::KeepOrShared, &err)) return err;
    return {};
}

// hdiutil writes <base>.cdr: a raw image with no partition map, which UEFI reads as one FAT volume.
std::string BootDisk::makeImage(const std::string &dir, const std::string &path)
{
    base::Process::Options o;
    o.timeoutMs = 60000;
    o.mergeStderr = true;
    Fs::remove(path);
#ifdef __APPLE__
    const std::string base = path + ".building";
    Fs::remove(base + ".cdr");
    const auto r = base::Process::run("/usr/bin/hdiutil", {"create", "-quiet", "-srcfolder", dir, "-fs", "MS-DOS", "-volname", "UPDRAFT",
                                                         "-layout", "NONE", "-format", "UDTO", "-o", base}, o);
    if (!r.ok()) return "hdiutil could not make the boot disk: " + r.output + r.error;
    std::error_code ec;
    fs::rename(Fs::path(base + ".cdr"), Fs::path(path), ec);
    return ec ? "cannot move the boot disk into place: " + ec.message() : std::string();
#else
    for (const auto &step : std::vector<std::vector<std::string>>{
             {"truncate", "-s", "16M", path}, {"mkfs.vfat", "-n", "UPDRAFT", path},
             {"mcopy", "-s", "-i", path, dir + "/EFI", dir + "/autoexec.ipxe", "::/"}}) {
        const auto r = base::Process::run(step[0], {step.begin() + 1, step.end()}, o);
        if (!r.ok()) return step[0] + " could not make the boot disk: " + r.output + r.error;
    }
    return {};
#endif
}

} // namespace updraft::agent
