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
    const auto p = toDisk(path);
    std::error_code ec;
    const fs::path c = p ? fs::canonical(*p, ec) : fs::path();
    return !p || ec ? std::string() : fromDisk(c);
}

bool PayloadDisk::isFile(const std::string& path)
{
    std::error_code ec;
    const auto p = toDisk(path);
    return p && fs::is_regular_file(*p, ec);
}

bool PayloadDisk::isDir(const std::string& path)
{
    std::error_code ec;
    const auto p = toDisk(path);
    return p && fs::is_directory(*p, ec);
}

bool PayloadDisk::isSymLink(const std::string& path)
{
    std::error_code ec;
    const auto p = toDisk(path);
    return p && fs::is_symlink(fs::symlink_status(*p, ec));
}

bool PayloadDisk::ownerCanExecute(const std::string& path)
{
    std::error_code ec;
    const auto p = toDisk(path);

    if (!p)
    {
        return false;
    }

    const fs::file_status s = fs::status(*p, ec);
    return !ec && base::Fs::ownerCanExecute(*p, s);
}

std::vector<std::string> PayloadDisk::list(const std::string& dir)
{
    std::vector<std::string> names;
    const auto p = toDisk(dir);

    if (!p)
    {
        return names;
    }

    std::error_code ec;
    for (fs::directory_iterator it(*p, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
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
        const std::string p = dir + '/' + name;
        out->push_back(p);

        if (isDir(p) && !isSymLink(p))
        {
            walk(p, out, depth + 1);
        }
    }
}

} // namespace updraft::uds
