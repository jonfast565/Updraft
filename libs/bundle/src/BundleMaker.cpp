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

    std::vector<std::string> paths;
    std::vector<std::string> names;

    const auto patterns = o.entries.find(name);
    for (const std::string& p : patterns == o.entries.end() ? std::vector<std::string>{} : patterns->second)
    {
        for (const std::string& f : OwnFile::find(p, o.never))
        {
            if (std::find(paths.begin(), paths.end(), f) == paths.end())
            {
                paths.push_back(f);
            }
        }
    }

    for (const std::string& p : paths)
    {
        if (cancelled(o))
        {
            return entry;
        }

        const std::int64_t max = std::min(tail, *room);
        auto t = int(entry.files.size()) < BundlePack::kMaxFiles && max > 0 ? OwnFile::tail(p, max) : OwnFile::Tail{};

        if (!t.ok)
        {
            ++entry.skipped;
            continue;
        }

        *room -= std::int64_t(t.data.size());
        std::string safeName = BundlePack::safeName(fileName(p));

        for (int i = 2; std::find(names.begin(), names.end(), safeName) != names.end(); ++i)
        {
            safeName = std::to_string(i) + "-" + BundlePack::safeName(fileName(p));
        }

        names.push_back(safeName);
        entry.files.push_back({ safeName, std::move(t.data), t.size });
    }

    return entry;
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
