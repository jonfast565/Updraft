#include "updraft/mac_apps/DiskImage.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/mac_apps/Tool.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace updraft::mac_apps
{

using base::Fs;
using base::Process;
using base::Text;
namespace fs = std::filesystem;

namespace
{

constexpr const char* kHdiutil = "/usr/bin/hdiutil";

}

bool DiskImage::looksLikeOne(const std::string& file)
{
    std::ifstream f(Fs::path(file), std::ios::binary | std::ios::ate);

    if (!f || f.tellg() < std::streamoff(512))
    {
        return false;
    }

    char mark[4] = {};

    f.seekg(-512, std::ios::end);
    return f.read(mark, 4) && std::string_view(mark, 4) == "koly";
}

bool DiskImage::encrypted(const std::string& file)
{
    return Fs::readPrefix(file, 8).value_or("") == "encrcdsa";
}

std::string DiskImage::open(const std::string& image, const Process::Options& limits)
{
    if (encrypted(image))
    {
        return "the disk image is encrypted";
    }

    if (!Fs::makeDirs(m_mount))
    {
        return "cannot create " + m_mount;
    }

    // A password or an answer about a licence is read from the input, where there is nothing: nothing is agreed to.
    return Tool::run(kHdiutil,
                     { "attach", "-readonly", "-nobrowse", "-noautoopen", "-stdinpass", "-mountpoint", m_mount, image },
                     "the disk image cannot be opened, or it asks to agree to a licence", limits);
}

bool DiskImage::mounted() const
{
#ifdef _WIN32
    return false;
#else
    struct stat a, b;
    const std::string above = Fs::utf8(Fs::path(m_mount).parent_path());

    return stat(m_mount.c_str(), &a) != 0 || stat(above.c_str(), &b) != 0 || a.st_dev != b.st_dev;
#endif
}

bool DiskImage::close() const
{
    if (!Fs::existsAny(m_mount))
    {
        return true;
    }

    Process::Options options;
    options.timeoutMs = 60000;

    for (int i = 0; i < 5 && mounted(); ++i)
    {
        if (i > 0)
        {
            std::this_thread::sleep_for(std::chrono::seconds(1)); // something may be looking at the new disk
        }

        Tool::ask(kHdiutil, { "detach", m_mount }, options);
    }

    if (mounted())
    {
        Tool::ask(kHdiutil, { "detach", "-force", m_mount }, options);
    }

    std::error_code ec;

    return !mounted() && fs::remove(Fs::path(m_mount), ec); // only when it is empty
}

std::vector<std::string> DiskImage::named(const char* ending, bool folder, std::string* why) const
{
    std::vector<std::string> found;
    std::error_code ec;

    for (fs::directory_iterator it(Fs::path(m_mount), ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string name = Fs::utf8(it->path().filename());

        if (name.front() == '.' || it->is_symlink(ec) || it->is_directory(ec) != folder)
        {
            continue;
        }

        if (Text::lower(name).ends_with(ending) &&
            (!folder || Fs::existsAny(m_mount + "/" + name + "/Contents/Info.plist")))
        {
            found.push_back(name);
        }
    }

    *why = ec ? "the disk image cannot be read" : "";

    std::ranges::sort(found);
    return found;
}

std::vector<std::string> DiskImage::applications(std::string* why) const
{
    return named(".app", true, why);
}

std::vector<std::string> DiskImage::packages(std::string* why) const
{
    return named(".pkg", false, why);
}

std::string DiskImage::make(const std::string& app, const std::string& image, const std::string& work,
                            const Process::Options& limits)
{
    std::int64_t size = 0;
    std::error_code ec;

    for (fs::recursive_directory_iterator it(Fs::path(app), ec), end; !ec && it != end; it.increment(ec))
    {
        size += 4096 + (it->is_symlink(ec) || !it->is_regular_file(ec) ? 0 : std::int64_t(it->file_size(ec)));
    }

    if (ec)
    {
        return "cannot read " + app;
    }

    const std::string blank = work + "/blank.dmg";
    const std::string name = Fs::utf8(Fs::path(app).filename());
    const bool isApp = Text::lower(name).ends_with(".app");
    const std::string title = isApp ? Fs::utf8(Fs::path(app).stem()) : name;
    const std::string megabytes = std::to_string(size / (1 << 20) * 11 / 10 + 16) + "m";

    // Filled by hand: "hdiutil create -srcfolder" does the same several times slower.
    std::string why = Tool::run(
        kHdiutil, { "create", "-ov", "-size", megabytes, "-fs", "HFS+", "-layout", "NONE", "-volname", title, blank },
        "cannot make a disk image", limits);

    if (!why.empty())
    {
        return why;
    }

    const DiskImage disk(work + "/disk");

    if (!Fs::makeDirs(disk.folder()))
    {
        return "cannot create " + disk.folder();
    }

    why = Tool::run(kHdiutil, { "attach", "-nobrowse", "-noautoopen", "-mountpoint", disk.folder(), blank },
                    "cannot open the new disk image", limits);

    if (why.empty())
    {
        why =
            Tool::run("/usr/bin/ditto", { "--noqtn", app, disk.folder() + "/" + name }, "cannot copy " + name, limits);
    }

    if (why.empty() && isApp)
    {
        fs::create_directory_symlink("/Applications", Fs::path(disk.folder() + "/Applications"), ec);
    }

    if (!disk.close() && why.empty())
    {
        why = "the new disk image could not be closed";
    }

    if (!why.empty())
    {
        return why;
    }

    return Tool::run(kHdiutil, { "convert", "-ov", "-format", "UDZO", "-o", image, blank },
                     "cannot compress the disk image", limits);
}

} // namespace updraft::mac_apps
