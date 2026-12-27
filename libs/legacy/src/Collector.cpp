#include "updraft/legacy/Collector.h"

#include "updraft/legacy/Charset.h"
#include "updraft/legacy/Paths.h"

#include <algorithm>

namespace updraft::legacy
{

using bundle::BundlePack;

namespace
{

// Zstandard's format, which the console reads, without its compression: blocks that are stored as they are.
class StoredZstd
{
public:
    static std::string of(std::string_view data)
    {
        constexpr std::size_t kBlock = 128 * 1024;
        std::string out("\x28\xb5\x2f\xfd\x00\x38", 6); // the mark, no extras, a window of 128 KiB

        do
        {
            const std::string_view block = data.substr(0, kBlock);
            data.remove_prefix(block.size());

            const std::size_t head = block.size() << 3 | (data.empty() ? 1 : 0);
            for (int shift = 0; shift < 24; shift += 8)
            {
                out += char(head >> shift & 0xff);
            }

            out += block;
        } while (!data.empty());

        return out;
    }
};

constexpr std::int64_t kLongestTail = 4 * 1024 * 1024, kShortestTail = 1024;
constexpr std::int64_t kAround =
    1024 + 200; // of a file in the archive: its header, the filling and its line in the list

} // namespace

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

    return std::all_of(c.names.begin(), c.names.end(),
                       [this](const std::string& n)
                       {
                           return m_config.entries.contains(n);
                       })
               ? ""
               : "not-listed";
}

Collector::Entry Collector::find(const std::string& name) const
{
    Entry e
    {
        name,
        {},
        0
    };

    const Paths paths = m_host.paths();
    for (const std::string& pattern : m_config.entries.at(name))
    {
        const std::string folder = paths.folderOf(pattern), file = paths.nameOf(pattern);

        if (paths.within(m_host.realPath(folder), m_host.realPath(m_folder)))
        {
            continue;
        }

        for (const Host::Listed& l : m_host.list(folder))
        {
            const std::string path = paths.join(folder, l.name);
            const bool known = std::any_of(e.files.begin(), e.files.end(),
                                           [&](const Found& f)
                                           {
                                               return f.path == path;
                                           });
            if (!known && paths.matches(file, l.name))
            {
                e.files.push_back(
                    { path, BundlePack::safeName(Charset::toUtf8(l.name, m_host.charset())), l.size, l.changed });
            }
        }
    }

    std::sort(e.files.begin(), e.files.end(),
              [](const Found& a, const Found& b)
              {
                  return a.changed != b.changed ? a.changed > b.changed : a.path < b.path;
              });

    if (e.files.size() > std::size_t(BundlePack::kMaxFiles))
    {
        e.skipped = int(e.files.size()) - BundlePack::kMaxFiles;
        e.files.resize(std::size_t(BundlePack::kMaxFiles));
    }

    return e;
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
        return std::any_of(taken.begin(), taken.end(),
                           [&](const auto& f)
                           {
                               return f.name == n;
                           });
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

    if (std::all_of(found.begin(), found.end(),
                    [](const Entry& e)
                    {
                        return e.files.empty();
                    }))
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

    if (!BundlePack::write(entries, command, machine, m_host.now(),
                           [&tar](std::string_view b)
                           {
                               tar += b;
                               return true;
                           }))
    {
        return { "too-large", {}, {} };
    }

    return { {}, StoredZstd::of(tar), BundlePack::summary(entries) };
}

} // namespace updraft::legacy
