#include "updraft/bundle/BundleMaker.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Result.h"
#include "updraft/base/Time.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/model/SealedFiles.h"
#include "updraft/package/ZstdCompressor.h"

#include <algorithm>

namespace updraft::bundle
{

std::string BundleMaker::fileName(const std::string& path)
{
    return base::Fs::utf8(base::Fs::path(path).filename());
}

BundleMaker::Result BundleMaker::make(const fleet::Collect& what, const Options& o)
{
    Result result;

    for (std::int64_t tail = 4 * 1024 * 1024; tail >= 16 * 1024; tail /= 4)
    {
        std::vector<Entry> entries;

        std::int64_t room = kMaxRaw;
        for (const std::string& name : what.names)
        {
            entries.push_back(gather(name, o, tail, &room));
        }

        if (cancelled(o))
        {
            return { "cancelled", {}, {} };
        }

        result.summary = BundlePack::summary(entries);

        const auto matches = [](const Entry& e)
        {
            return e.files.empty();
        };

        if (std::all_of(entries.begin(), entries.end(), matches))
        {
            result.code = "nothing";
            return result;
        }

        result.sealed =
            SealedFiles::seal(o.command, o.machine, archive(entries, o), o.readers, o.sign, SealedLetter::random());

        if (result.sealed.empty())
        {
            result.code = "seal";
            return result;
        }

        if (result.sealed.size() <= o.maxSealed)
        {
            return result;
        }
    }

    result.sealed.clear();
    result.code = "too-large";
    return result;
}

BundleMaker::Entry BundleMaker::made(const std::string& name, const std::map<std::string, std::string>& files,
                                     std::int64_t* room)
{
    Entry entry
    {
        name,
        {},
        0
    };

    for (const auto& [file, data] : files)
    {
        const std::int64_t size = std::int64_t(data.size());

        if (size > *room)
        {
            ++entry.skipped;
            continue;
        }

        *room -= size;
        entry.files.push_back({ BundlePack::safeName(file), data, size });
    }

    return entry;
}

BundleMaker::Entry BundleMaker::gather(const std::string& name, const Options& o, std::int64_t tail, std::int64_t* room)
{
    if (const auto it = o.whole.find(name); it != o.whole.end())
    {
        return made(name, it->second, room);
    }

    Entry entry
    {
        name,
        {},
        0
    };

    std::vector<std::string> names;
    for (const std::string& path : pathsOf(name, o))
    {
        if (cancelled(o))
        {
            return entry;
        }

        const std::int64_t max = std::min(tail, *room);
        const bool hasRoom = int(entry.files.size()) < BundlePack::kMaxFiles && max > 0;
        auto newest = hasRoom ? OwnFile::tail(path, max) : OwnFile::Tail{};

        if (!newest.ok)
        {
            ++entry.skipped;
            continue;
        }

        *room -= std::int64_t(newest.data.size());

        std::string safeName = BundlePack::safeName(fileName(path));

        for (int i = 2; std::find(names.begin(), names.end(), safeName) != names.end(); ++i)
        {
            safeName = std::to_string(i) + "-" + BundlePack::safeName(fileName(path));
        }

        names.push_back(safeName);
        entry.files.push_back({ safeName, std::move(newest.data), newest.size });
    }

    return entry;
}

std::vector<std::string> BundleMaker::pathsOf(const std::string& name, const Options& o)
{
    std::vector<std::string> paths;
    const auto patterns = o.entries.find(name);

    if (patterns == o.entries.end())
    {
        return paths;
    }

    for (const std::string& pattern : patterns->second)
    {
        addNew(OwnFile::find(pattern, o.never), &paths);
    }

    return paths;
}

void BundleMaker::addNew(const std::vector<std::string>& found, std::vector<std::string>* paths)
{
    for (const std::string& path : found)
    {
        if (std::find(paths->begin(), paths->end(), path) == paths->end())
        {
            paths->push_back(path);
        }
    }
}

std::string BundleMaker::archive(const std::vector<Entry>& entries, const Options& o)
{
    std::string out;
    pkg::ZstdCompressor zstd;

    const auto sink = [&out](std::string_view b)
    {
        out.append(b);
        return true;
    };

    const auto why = [&](std::string_view b)
    {
        return !cancelled(o) && zstd.write(b, sink);
    };

    const bool ok = BundlePack::write(entries, o.command, o.machine, base::Time::now(), why);

    return ok && zstd.finish(sink) ? out : std::string();
}

} // namespace updraft::bundle
