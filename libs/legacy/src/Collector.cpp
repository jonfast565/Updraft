#include "updraft/legacy/Collector.h"

#include "StoredZstd.h"
#include "updraft/legacy/Paths.h"
#include "updraft/stuffit/Charset.h"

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

    for (const std::string& pattern : m_config.entries.at(name))
    {
        addFiles(pattern, &entry.files);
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

void Collector::addFiles(const std::string& pattern, std::vector<Found>* files) const
{
    const Paths paths = m_host.paths();
    const std::string folder = paths.folderOf(pattern);
    const std::string file = paths.nameOf(pattern);

    if (paths.within(m_host.realPath(folder), m_host.realPath(m_folder)))
    {
        return;
    }

    for (const Host::Listed& listed : m_host.list(folder))
    {
        const std::string path = paths.join(folder, listed.name);

        const auto hasPath = [&](const Found& found)
        {
            return found.path == path;
        };

        const bool known = std::any_of(files->begin(), files->end(), hasPath);
        if (!known && paths.matches(file, listed.name))
        {
            files->push_back(
            {
                path, BundlePack::safeName(Charset::toUtf8(listed.name, m_host.charset())), listed.size, listed.changed
            });
        }
    }
}

std::int64_t Collector::tailFor(const std::vector<Entry>& entries, std::int64_t room) const
{
    for (std::int64_t tail = kLongestTail; tail >= kShortestTail; tail /= 2)
    {
        if (sizeWith(entries, tail) <= room)
        {
            return tail;
        }
    }

    return 0;
}

std::int64_t Collector::sizeWith(const std::vector<Entry>& entries, std::int64_t tail)
{
    std::int64_t all = 0;

    for (const Entry& entry : entries)
    {
        for (const Found& file : entry.files)
        {
            all += std::min(file.size, tail) + kAround;
        }
    }

    return all;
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

Collector::Made Collector::make(const fleet::Collect& collect, const std::string& command,
                                const std::string& machine) const
{
    std::vector<Entry> found;

    for (const std::string& name : collect.names)
    {
        found.push_back(find(name));
    }

    const auto hasNoFiles = [](const Entry& entry)
    {
        return entry.files.empty();
    };

    if (std::all_of(found.begin(), found.end(), hasNoFiles))
    {
        return { "nothing", {}, {} };
    }

    const std::int64_t tail = tailFor(found, std::int64_t(m_config.maxKib) * 1024 - 8 * 1024);

    if (tail == 0)
    {
        return { "too-large", {}, {} };
    }

    std::vector<BundlePack::Entry> entries;

    for (const Entry& entry : found)
    {
        entries.push_back(packed(entry, tail));
    }

    std::string tar;

    const auto append = [&tar](std::string_view bytes)
    {
        tar += bytes;
        return true;
    };

    if (!BundlePack::write(entries, command, machine, m_host.now(), append))
    {
        return { "too-large", {}, {} };
    }

    return { {}, StoredZstd::of(tar), BundlePack::summary(entries) };
}

BundlePack::Entry Collector::packed(const Entry& entry, std::int64_t tail) const
{
    BundlePack::Entry out
    {
        entry.name,
        {},
        entry.skipped
    };

    for (const Found& found : entry.files)
    {
        BundlePack::File file
        {
            freeName(found.name, out.files),
            {},
            0
        };

        if (read(found, tail, &file))
        {
            out.files.push_back(std::move(file));
        }
        else
        {
            ++out.skipped;
        }
    }

    return out;
}

} // namespace updraft::legacy
