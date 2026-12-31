#include "updraft/agent_install/PackageCache.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Version.h"

#include <algorithm>
#include <filesystem>
#include <set>

namespace fs = std::filesystem;

namespace updraft::agent
{

PackageCache::PackageCache(std::string dir, std::string platform)
    : m_dir(std::move(dir)),
      m_platform(std::move(platform))
{}

std::string PackageCache::path(const std::string& product, const std::string& version) const
{
    return m_dir + '/' + product + '-' + version + '-' + m_platform + ".upkg";
}

std::vector<std::string> PackageCache::files() const
{
    std::vector<std::string> out;

    std::error_code ec;
    for (fs::directory_iterator it(base::Fs::path(m_dir), ec), end; !ec && it != end; it.increment(ec))
    {
        if (it->is_regular_file(ec) && it->path().extension() == ".upkg")
        {
            out.push_back(base::Fs::utf8(it->path()));
        }
    }

    return out;
}

void PackageCache::prune(const std::string& product, const std::vector<std::string>& keep, int keepPackages) const
{
    std::set<std::string> kept;

    for (const std::string& v : keep)
    {
        if (!v.empty())
        {
            kept.insert(product + '-' + v + '-' + m_platform + ".upkg");
        }
    }

    const std::string head = product + '-';
    const std::string tail = '-' + m_platform + ".upkg";

    struct File
    {
        fs::path path;
        fs::file_time_type time;
    };

    std::vector<File> files;
    std::error_code ec;

    for (fs::directory_iterator it(base::Fs::path(m_dir), ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string name = base::Fs::utf8(it->path().filename());

        if (!it->is_regular_file(ec) || name.size() <= head.size() + tail.size())
        {
            continue;
        }

        if (!name.starts_with(head) || !name.ends_with(tail))
        {
            continue;
        }

        if (!base::Version::parse(std::string_view(name).substr(head.size(), name.size() - head.size() - tail.size())))
        {
            continue;
        }

        if (kept.count(name))
        {
            continue;
        }

        files.push_back({ it->path(), it->last_write_time(ec) });
    }

    const auto byTime = [](const File& a, const File& b)
    {
        return a.time > b.time;
    };

    std::ranges::sort(files,
                      byTime); // newest first

    const std::size_t extra = std::size_t(std::max(0, keepPackages - int(kept.size())));
    for (std::size_t i = extra; i < files.size(); ++i)
    {
        fs::remove(files[i].path, ec);
    }
}

} // namespace updraft::agent
