#include "updraft/bundle/BundlePack.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/package/TarWriter.h"

namespace updraft::bundle
{

using base::Json;

// Goes back to the last * when the rest does not fit: linear for one star, and never recursive.
bool BundlePack::matches(std::string_view p, std::string_view s)
{
    std::size_t i = 0;

    std::size_t j = 0;
    std::size_t star = std::string_view::npos;
    std::size_t from = 0;
    while (j < s.size())
    {
        if (i < p.size() && p[i] == '*')
        {
            star = i++;
            from = j;
            continue;
        }

        if (i < p.size() && (p[i] == '?' || p[i] == s[j]))
        {
            ++i;
            ++j;
            continue;
        }

        if (star == std::string_view::npos)
        {
            return false;
        }

        i = star + 1;
        j = ++from;
    }

    while (i < p.size() && p[i] == '*')
    {
        ++i;
    }

    return i == p.size();
}

// A name every system can unpack, short enough for the archive.
std::string BundlePack::safeName(std::string_view fileName)
{
    std::string clean = base::Text::sanitizeUtf8(fileName);

    for (char& c : clean)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f ||
            std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos)
        {
            c = '_';
        }
    }

    if (clean.size() <= 80)
    {
        return clean;
    }

    std::size_t from = clean.size() - 80; // the end says more: a date, .log

    while (from < clean.size() && (static_cast<unsigned char>(clean[from]) & 0xC0) == 0x80)
    {
        ++from;
    }

    return clean.substr(from);
}

std::string BundlePack::list(const std::vector<Entry>& entries, const std::string& command, const std::string& machine,
                             base::TimePoint now)
{
    Json all = Json::Array{};

    for (const Entry& e : entries)
    {
        Json files = Json::Array{};

        for (const File& f : e.files)
        {
            files.push(Json().set("name", f.name).set("size", f.size).set("cut", f.size > std::int64_t(f.data.size())));
        }

        all.push(Json().set("name", e.name).set("files", std::move(files)).set("skipped", e.skipped));
    }

    return Json()
        .set("v", 1)
        .set("command", command)
        .set("machine", machine)
        .set("made", base::Time::toIso(now))
        .set("entries", std::move(all))
        .dump();
}

bool BundlePack::write(const std::vector<Entry>& entries, const std::string& command, const std::string& machine,
                       base::TimePoint now, const Sink& to)
{
    const auto sink = [&to](const char* d, std::int64_t n)
    {
        return to({ d, std::size_t(n) });
    };

    pkg::TarWriter tar(sink);

    const auto add = [&tar](const std::string& path, const std::string& data)
    {
        std::string why;

        return tar.beginFile(path, std::int64_t(data.size()), 0600, &why) &&
               tar.writeData(data.data(), std::int64_t(data.size())) && tar.endFile();
    };

    bool ok = add(kList, list(entries, command, machine, now));

    for (const Entry& e : entries)
    {
        for (const File& f : e.files)
        {
            ok = ok && add(e.name + "/" + f.name, f.data);
        }
    }

    return ok && tar.finish();
}

std::string BundlePack::summary(const std::vector<Entry>& entries)
{
    std::string out;

    for (const Entry& e : entries)
    {
        std::int64_t bytes = 0;
        int cut = 0;

        for (const File& f : e.files)
        {
            bytes += std::int64_t(f.data.size());
            cut += f.size > std::int64_t(f.data.size());
        }

        out += e.name + ": " +
               (e.files.empty() ? "no files"
                                : std::to_string(e.files.size()) + (e.files.size() == 1 ? " file, " : " files, ") +
                                      std::to_string((bytes + 1023) / 1024) + " KiB");

        if (cut)
        {
            out += ", " + std::to_string(cut) + " cut to the newest part";
        }

        if (e.skipped)
        {
            out += ", " + std::to_string(e.skipped) + " left out";
        }

        out += "\n";
    }

    return out;
}

} // namespace updraft::bundle
