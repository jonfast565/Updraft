#include "WindowsFiles.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Process.h"
#include "updraft/base/Sha256.h"
#include "updraft/fleet/Fetch.h"

#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;
using updraft::base::CommandLine;
using updraft::base::Fs;
using updraft::base::Json;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;

} // namespace

int WindowsFiles::fail(const std::string& msg)
{
    std::cerr << "error: " << msg << "\n";
    return kFail;
}

const WindowsFiles::Part WindowsFiles::kParts[3] =
{
    {
        "efi/microsoft/boot/bcd",
        "-bcd",
        "bcd"
    },
    {
        "boot/boot.sdi",
        "-boot.sdi",
        "boot_sdi"
    },
    {
        "sources/boot.wim",
        "-boot.wim",
        "boot_wim"
    }
};

int WindowsFiles::run(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl fleet netboot windows-files", "Copy WinPE's files out of a Windows install ISO");

    line.add(
    {
        "dir", "folder",
        "where to write the three files (the boot server's downloads folder, or a folder to fetch from)", ""
    })
        .add({ "name", "prefix", "the files' name prefix, e.g. win11-24h2-arm64 (default win)", "" })
        .positionals(1, 1, "SOURCE");

    std::string why;

    if (!line.parse(args, &why) || line.helpRequested() || !line.isSet("dir"))
    {
        std::cerr << "usage: updraftctl fleet netboot windows-files ISO-OR-FOLDER --dir DIR [--name PREFIX]\n";
        return kUsage;
    }

    const std::string source = line.positional()[0];
    const std::string prefix = line.isSet("name") ? line.value("name") : "win";

    if (!updraft::fleet::Fetch::validName(prefix + "-boot.wim"))
    {
        return fail("--name must be a plain file name prefix");
    }

    if (!Fs::makeDirs(line.value("dir"), &why))
    {
        return fail("cannot create " + line.value("dir") + ": " + why);
    }

    std::error_code ec;
    if (fs::is_directory(Fs::path(source), ec))
    {
        return copy(source, line.value("dir"), prefix);
    }

    const std::string mountPoint = line.value("dir") + "/.iso-" + prefix;
    const std::string root = attach(source, mountPoint, &why);

    if (root.empty())
    {
        return fail(why);
    }

    const int rc = copy(root, line.value("dir"), prefix);

    detach(mountPoint);
    return rc;
}

int WindowsFiles::copy(const std::string& root, const std::string& dir, const std::string& prefix)
{
    Json pins;

    for (const Part& part : kParts)
    {
        const std::string from = root + "/" + part.inIso;
        const std::string name = prefix + part.suffix;
        const std::string to = dir + "/" + name;
        std::error_code ec;

        if (Fs::existsAny(to))
        {
            return fail(to + " already exists; nothing more was written");
        }

        if (!fs::copy_file(Fs::path(from), Fs::path(to), ec))
        {
            return fail("cannot copy " + from + ": " + ec.message() + " (is this a Windows install ISO?)");
        }

        const auto digest = updraft::base::Sha256::file(to);

        if (!digest)
        {
            return fail("cannot read " + to);
        }

        pins.set(part.key, Json().set("name", name).set("sha256", updraft::base::Crypto::toHex(*digest)));
    }

    std::cout << "wrote " << prefix << "-bcd, -boot.sdi and -boot.wim to " << dir << "; for the windows profile:\n"
              << pins.dump(2) << "\n";
    return kOk;
}

// Read-only, out of Finder's sight, at a mount point inside --dir; macOS only.
std::string WindowsFiles::attach(const std::string& iso, const std::string& mountPoint, std::string* why)
{
#ifdef __APPLE__
    std::string err;
    if (!Fs::makeDirs(mountPoint, &err))
    {
        *why = "cannot create " + mountPoint + ": " + err;

        return {};
    }

    const auto result = updraft::base::Process::run(
        "/usr/bin/hdiutil", { "attach", "-readonly", "-nobrowse", "-mountpoint", mountPoint, iso });

    if (result.ok())
    {
        return mountPoint;
    }

    std::error_code ec;

    fs::remove(Fs::path(mountPoint), ec);

    const bool busy = result.output.find("Resource busy") != std::string::npos;
    *why = busy ? iso + " is attached already; give its folder (in /Volumes) instead"
                : "hdiutil could not attach " + iso + ": " + result.output + result.error;
#else
    (void)iso;
    (void)mountPoint;

    *why = "mount the ISO first and give its folder (only macOS attaches it here)";
#endif

    return {};
}

void WindowsFiles::detach(const std::string& mountPoint)
{
#ifdef __APPLE__
    updraft::base::Process::run("/usr/bin/hdiutil", { "detach", "-quiet", mountPoint });

    std::error_code ec;

    fs::remove(Fs::path(mountPoint), ec);
#else
    (void)mountPoint;
#endif
}
