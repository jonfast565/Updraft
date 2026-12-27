#include "updraft/bundle/BundleMaker.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Time.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/package/Zstd.h"

#include <algorithm>

namespace updraft::bundle
{

namespace
{

std::string fileName(const std::string& path)
{
    return base::Fs::utf8(base::Fs::path(path).filename());
}

}

BundleMaker::Result BundleMaker::make(const fleet::Collect& what, const Options& o)
{
    Result r;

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

        r.summary = BundlePack::summary(entries);

        if (std::all_of(entries.begin(), entries.end(),
                        [](const Entry& e)
                        {
                            return e.files.empty();
                        }))
        {
            r.code = "nothing";
            return r;
        }

        r.sealed =
            SealedFiles::seal(o.command, o.machine, archive(entries, o), o.readers, o.sign, SealedLetter::random());

        if (r.sealed.empty())
        {
            r.code = "seal";
            return r;
        }

        if (r.sealed.size() <= o.maxSealed)
        {
            return r;
        }
    }

    r.sealed.clear();
    r.code = "too-large";
    return r;
}

BundleMaker::Entry BundleMaker::made(const std::string& name, const std::map<std::string, std::string>& files,
                                     std::int64_t* room)
{
    Entry e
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
            ++e.skipped;
            continue;
        }

        *room -= size;
        e.files.push_back({ BundlePack::safeName(file), data, size });
    }

    return e;
}

BundleMaker::Entry BundleMaker::gather(const std::string& name, const Options& o, std::int64_t tail, std::int64_t* room)
{
    if (const auto it = o.whole.find(name); it != o.whole.end())
    {
        return made(name, it->second, room);
    }

    Entry e
    {
        name,
        {},
        0
    };

    std::vector<std::string> paths, names;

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
            return e;
        }

        const std::int64_t max = std::min(tail, *room);
        auto t = int(e.files.size()) < BundlePack::kMaxFiles && max > 0 ? OwnFile::tail(p, max) : OwnFile::Tail{};

        if (!t.ok)
        {
            ++e.skipped;
            continue;
        }

        *room -= std::int64_t(t.data.size());
        std::string n = BundlePack::safeName(fileName(p));

        for (int i = 2; std::find(names.begin(), names.end(), n) != names.end(); ++i)
        {
            n = std::to_string(i) + "-" + BundlePack::safeName(fileName(p));
        }

        names.push_back(n);
        e.files.push_back({ n, std::move(t.data), t.size });
    }

    return e;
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

    const bool ok = BundlePack::write(entries, o.command, o.machine, base::Time::now(),
                                      [&](std::string_view b)
                                      {
                                          return !cancelled(o) && zstd.write(b, sink);
                                      });
    return ok && zstd.finish(sink) ? out : std::string();
}

} // namespace updraft::bundle
