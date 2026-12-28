#include "PayloadDisk.h"

#include "ScriptText.h"
#include "updraft/base/Fs.h"

#include <system_error>

namespace updraft::uds
{

namespace fs = std::filesystem;

std::string PayloadDisk::fromDisk(const fs::path& p)
{
    const std::string name = ScriptText::read(base::Fs::utf8(p.generic_u8string())); // '/' on Windows too

#ifdef __APPLE__
    return base::Text::nfc(name);
#else
    return name;
#endif
}

std::optional<fs::path> PayloadDisk::toDisk(const std::string& name)
{
    if (name.find('\0') != std::string::npos)
    {
        return std::nullopt;
    }

#ifdef __APPLE__
    return base::Fs::path(base::Text::nfd(name));
#else
    return base::Fs::path(name);
#endif
}

std::string PayloadDisk::canonical(const std::string& path)
{
    const auto onDisk = toDisk(path);
    std::error_code ec;
    const fs::path canonical = onDisk ? fs::canonical(*onDisk, ec) : fs::path();

    return !onDisk || ec ? std::string() : fromDisk(canonical);
}

bool PayloadDisk::isFile(const std::string& path)
{
    std::error_code ec;
    const auto onDisk = toDisk(path);

    return onDisk && fs::is_regular_file(*onDisk, ec);
}

bool PayloadDisk::isDir(const std::string& path)
{
    std::error_code ec;
    const auto onDisk = toDisk(path);

    return onDisk && fs::is_directory(*onDisk, ec);
}

bool PayloadDisk::isSymLink(const std::string& path)
{
    std::error_code ec;
    const auto onDisk = toDisk(path);

    return onDisk && fs::is_symlink(fs::symlink_status(*onDisk, ec));
}

bool PayloadDisk::ownerCanExecute(const std::string& path)
{
    std::error_code ec;
    const auto onDisk = toDisk(path);

    if (!onDisk)
    {
        return false;
    }

    const fs::file_status status = fs::status(*onDisk, ec);

    return !ec && base::Fs::ownerCanExecute(*onDisk, status);
}

std::vector<std::string> PayloadDisk::list(const std::string& dir)
{
    std::vector<std::string> names;
    const auto onDisk = toDisk(dir);

    if (!onDisk)
    {
        return names;
    }

    std::error_code ec;
    for (fs::directory_iterator it(*onDisk, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec))
    {
        names.push_back(fromDisk(it->path().filename()));
    }

    return names;
}

void PayloadDisk::walk(const std::string& dir, std::vector<std::string>* out, int depth)
{
    if (depth > 256)
    {
        return; // deeper than any real payload; a loop cannot form without following links
    }

    for (const std::string& name : list(dir))
    {
        const std::string text = dir + '/' + name;

        out->push_back(text);

        if (isDir(text) && !isSymLink(text))
        {
            walk(text, out, depth + 1);
        }
    }
}

} // namespace updraft::uds
