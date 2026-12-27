#include "updraft/legacy/Collector.h"

#include "StoredZstd.h"
#include "updraft/legacy/Charset.h"
#include "updraft/legacy/Paths.h"

#include <algorithm>

namespace updraft::legacy
{

using bundle::BundlePack;

namespace
{

constexpr std::int64_t kLongestTail = 4 * 1024 * 1024;
constexpr std::int64_t kShortestTail = 1024;
constexpr std::int64_t kAround =
    1024 + 200; // of a file in the archive: its header, the filling and its line in the list

}

std::string Collector::refusal(const fleet::Collect& c) const
{
    if (!m_config.enabled)
    {
        return "collect-off";
    }

    if (!c.vms.empty())
    {
        return "old-system";
    }

    const auto matches = [this](const std::string& n)
    {
        return m_config.entries.contains(n);
    };

    return std::all_of(c.names.begin(), c.names.end(), matches) ? "" : "not-listed";
}

Collector::Entry Collector::find(const std::string& name) const
{
    Entry entry
    {
        name,
        {},
        0
    };

    const Paths paths = m_host.paths();
    for (const std::string& pattern : m_config.entries.at(name))
    {
        const std::string folder = paths.folderOf(pattern);
        const std::string file = paths.nameOf(pattern);

        if (paths.within(m_host.realPath(folder), m_host.realPath(m_folder)))
        {
            continue;
        }

        for (const Host::Listed& l : m_host.list(folder))
        {
            const std::string path = paths.join(folder, l.name);
            const auto hasPath = [&](const Found& f)
            {
                return f.path == path;
            };

            const bool known = std::any_of(entry.files.begin(), entry.files.end(), hasPath);
            if (!known && paths.matches(file, l.name))
            {
                entry.files.push_back(
                    { path, BundlePack::safeName(Charset::toUtf8(l.name, m_host.charset())), l.size, l.changed });
            }
        }
    }

    const auto isBefore = [](const Found& a, const Found& b)
    {
        return a.changed != b.changed ? a.changed > b.changed : a.path < b.path;
    };

    std::sort(entry.files.begin(), entry.files.end(), isBefore);

    if (entry.files.size() > std::size_t(BundlePack::kMaxFiles))
    {
        entry.skipped = int(entry.files.size()) - BundlePack::kMaxFiles;
        entry.files.resize(std::size_t(BundlePack::kMaxFiles));
    }

    return entry;
}

std::int64_t Collector::tailFor(const std::vector<Entry>& entries, std::int64_t room) const
{
    for (std::int64_t tail = kLongestTail; tail >= kShortestTail; tail /= 2)
    {
        std::int64_t all = 0;

        for (const Entry& e : entries)
        {
            for (const Found& f : e.files)
            {
                all += std::min(f.size, tail) + kAround;
            }
        }

        if (all <= room)
        {
            return tail;
        }
    }

    return 0;
}

// The end of it. It may have grown since it was listed.
bool Collector::read(const Found& f, std::int64_t tail, BundlePack::File* out) const
{
    const auto in = m_host.openLog(f.path);

    if (!in)
    {
        return false;
    }

    std::int64_t from = std::max<std::int64_t>(0, f.size - tail), at = 0;
    char block[8192];
    std::ptrdiff_t n = 0;

    while (std::int64_t(out->data.size()) < std::min(f.size, tail) && (n = in->read(block, sizeof block)) > 0)
    {
        const std::int64_t skip = std::clamp<std::int64_t>(from - at, 0, n);
        out->data.append(block + skip, std::size_t(n - skip));
        at += n;
    }

    if (std::int64_t(out->data.size()) > tail)
    {
        out->data.resize(std::size_t(tail));
    }

    out->size = std::max<std::int64_t>(f.size, std::int64_t(out->data.size()));
    return n >= 0;
}

std::string Collector::freeName(const std::string& name, const std::vector<BundlePack::File>& taken)
{
    std::string out = name;
    const auto used = [&](const std::string& n)
    {
        const auto hasName = [&](const auto& f)
        {
            return f.name == n;
        };

        return std::any_of(taken.begin(), taken.end(), hasName);
    };

    for (int i = 2; used(out); ++i)
    {
        out = std::to_string(i) + "-" + name;
    }

    return out;
}

Collector::Made Collector::make(const fleet::Collect& c, const std::string& command, const std::string& machine) const
{
    std::vector<Entry> found;

    for (const std::string& name : c.names)
    {
        found.push_back(find(name));
    }

    const auto matches = [](const Entry& e)
    {
        return e.files.empty();
    };

    if (std::all_of(found.begin(), found.end(), matches))
    {
        return { "nothing", {}, {} };
    }

    const std::int64_t tail = tailFor(found, std::int64_t(m_config.maxKib) * 1024 - 8 * 1024);

    if (tail == 0)
    {
        return { "too-large", {}, {} };
    }

    std::vector<BundlePack::Entry> entries;

    for (const Entry& e : found)
    {
        BundlePack::Entry one
        {
            e.name,
            {},
            e.skipped
        };

        for (const Found& f : e.files)
        {
            BundlePack::File file
            {
                freeName(f.name, one.files),
                {},
                0
            };

            if (read(f, tail, &file))
            {
                one.files.push_back(std::move(file));
            }
            else
            {
                ++one.skipped;
            }
        }

        entries.push_back(std::move(one));
    }

    std::string tar;

    const auto why = [&tar](std::string_view b)
    {
        tar += b;
        return true;
    };

    if (!BundlePack::write(entries, command, machine, m_host.now(), why))
    {
        return { "too-large", {}, {} };
    }

    return { {}, StoredZstd::of(tar), BundlePack::summary(entries) };
}

} // namespace updraft::legacy
