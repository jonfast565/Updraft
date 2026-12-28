#include "Archive.h"

#include "Unpacker.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <filesystem>
#include <vector>

namespace updraft::packager
{

using base::Fs;
using base::Process;
using base::Text;
namespace fs = std::filesystem;

// macOS and Windows have a tar that reads all of these; a Linux system has unzip for the one its tar does not.
Unpacker Archive::unpackerFor(const std::string& file, const std::string& folder)
{
#if defined(_WIN32)
    return { base::Environment::system().value("SystemRoot") + "\\System32\\tar.exe", { "-xf", file, "-C", folder } };
#elif defined(__APPLE__)
    return { "/usr/bin/tar", { "-xf", file, "-C", folder } };
#else
    if (Text::lower(file).ends_with(".zip"))
    {
        return { "unzip", { "-q", file, "-d", folder } };
    }

    if (Text::lower(file).ends_with(".7z"))
    {
        return { "7z", { "x", "-y", "-o" + folder, file } };
    }

    return { "tar", { "--no-same-owner", "-xf", file, "-C", folder } };
#endif
}

bool Archive::isOne(const std::string& file)
{
    static const std::vector<std::string> endings =
    {
        ".zip", ".tar", ".tgz", ".tar.gz", ".tbz", ".tar.bz2", ".txz", ".tar.xz", ".tar.zst", ".7z"
    };

    const std::string lower = Text::lower(file);

    const auto matches = [&lower](const std::string& e)
    {
        return lower.ends_with(e);
    };

    return std::ranges::any_of(endings, matches);
}

std::string Archive::unpack(const std::string& file, const std::string& folder, const std::function<bool()>& cancelled)
{
    const std::string whole = Fs::absolutePath(file);
    const Unpacker unpacker = unpackerFor(whole, folder);
    Process::Options options;
    options.timeoutMs = 60 * 60 * 1000;
    options.maxOutput = 1 << 20;
    options.cancelled = cancelled;
    const auto result = Process::run(unpacker.program, unpacker.args, options);

    if (result.cancelled)
    {
        return "cancelled";
    }

    if (!result.started)
    {
        return "it cannot be unpacked here: " + unpacker.program + " is missing";
    }

    if (result.ok())
    {
        return strayLink(folder).empty()
                   ? std::string()
                   : "it holds a link that leads out of it, or can't be read whole: " + strayLink(folder);
    }

    const std::string said = Text::trimmedUnicode(Text::sanitizeUtf8(result.output));

    return "it cannot be unpacked: it is damaged, or it has a password" +
           (said.empty() ? std::string() : " (" + Text::rightUtf16(said, 160) + ")");
}

bool Archive::isLitter(const std::string& name)
{
    static const std::vector<std::string> names = { ".DS_Store", "__MACOSX", "Thumbs.db", "desktop.ini", ".localized" };

    return std::ranges::find(names, name) != names.end();
}

std::vector<fs::directory_entry> Archive::entriesOf(const std::string& folder, std::error_code& ec)
{
    std::vector<fs::directory_entry> found;

    for (fs::directory_iterator it(Fs::path(folder), ec), end; !ec && it != end; it.increment(ec))
    {
        if (!isLitter(Fs::utf8(it->path().filename())))
        {
            found.push_back(*it);
        }
    }

    return found;
}

std::string Archive::contents(std::string folder)
{
    for (int depth = 0; depth < 8; ++depth)
    {
        std::error_code ec;
        const std::vector<fs::directory_entry> found = entriesOf(folder, ec);

        const bool one = !ec && found.size() == 1 && !found.front().is_symlink(ec) && found.front().is_directory(ec);
        if (!one || Text::lower(Fs::utf8(found.front().path())).ends_with(".app"))
        {
            return folder;
        }

        folder = Fs::utf8(found.front().path());
    }

    return folder;
}

std::string Archive::strayLink(const std::string& folder)
{
    std::error_code ec;

    const fs::path top = fs::weakly_canonical(Fs::path(folder), ec);
    for (fs::recursive_directory_iterator it(Fs::path(folder), ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_symlink(ec))
        {
            continue;
        }

        const fs::path to = fs::read_symlink(it->path(), ec);
        const fs::path leads = fs::weakly_canonical(to.is_absolute() ? to : it->path().parent_path() / to, ec);
        const auto [inTop, rest] = std::mismatch(top.begin(), top.end(), leads.begin(), leads.end());
        if (inTop != top.end() || ec)
        {
            return Fs::utf8(it->path().filename());
        }
    }

    return ec ? "a folder that can't be read" : std::string(); // what was not looked at is not safe
}

} // namespace updraft::packager
