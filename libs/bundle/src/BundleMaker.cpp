#include "updraft/bundle/BundleMaker.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/package/Tar.h"
#include "updraft/package/Zstd.h"
#include "updraft/sealed/SealedBox.h"

#include <algorithm>

namespace updraft::bundle {

using base::Json;

BundleMaker::Result BundleMaker::make(const fleet::Collect &what, const Options &o)
{
    Result r;
    for (std::int64_t tail = 4 * 1024 * 1024; tail >= 16 * 1024; tail /= 4) {
        std::vector<Entry> entries;
        std::int64_t room = kMaxRaw;
        for (const std::string &name : what.names) entries.push_back(gather(name, o, tail, &room));
        if (cancelled(o)) return {"cancelled", {}, {}};
        r.summary = summary(entries);
        if (std::all_of(entries.begin(), entries.end(), [](const Entry &e) { return e.files.empty(); })) { r.code = "nothing"; return r; }
        r.sealed = sealed::SealedBox::seal(what.sealTo, archive(entries, o));
        if (r.sealed.empty()) { r.code = "seal"; return r; }
        if (r.sealed.size() <= o.maxSealed) return r;
    }
    r.sealed.clear();
    r.code = "too-large";
    return r;
}

BundleMaker::Entry BundleMaker::made(const std::string &name, const std::map<std::string, std::string> &files, std::int64_t *room)
{
    Entry e{name, {}, 0};
    for (const auto &[file, data] : files) {
        const std::int64_t size = std::int64_t(data.size());
        if (size > *room) { ++e.skipped; continue; }
        *room -= size;
        e.files.push_back({safeName(file), data, size});
    }
    return e;
}

BundleMaker::Entry BundleMaker::gather(const std::string &name, const Options &o, std::int64_t tail, std::int64_t *room)
{
    if (const auto it = o.whole.find(name); it != o.whole.end()) return made(name, it->second, room);
    Entry e{name, {}, 0};
    std::vector<std::string> paths, names;
    const auto patterns = o.entries.find(name);
    for (const std::string &p : patterns == o.entries.end() ? std::vector<std::string>{} : patterns->second)
        for (const std::string &f : OwnFile::find(p, o.never))
            if (std::find(paths.begin(), paths.end(), f) == paths.end()) paths.push_back(f);
    for (const std::string &p : paths) {
        if (cancelled(o)) return e;
        const std::int64_t max = std::min(tail, *room);
        auto t = int(e.files.size()) < kMaxFiles && max > 0 ? OwnFile::tail(p, max) : OwnFile::Tail{};
        if (!t.ok) { ++e.skipped; continue; }
        *room -= std::int64_t(t.data.size());
        std::string n = safeName(p);
        for (int i = 2; std::find(names.begin(), names.end(), n) != names.end(); ++i) n = std::to_string(i) + "-" + safeName(p);
        names.push_back(n);
        e.files.push_back({n, std::move(t.data), t.size});
    }
    return e;
}

// A name every system can unpack, short enough for the archive.
std::string BundleMaker::safeName(const std::string &path)
{
    std::string n = base::Text::sanitizeUtf8(base::Fs::utf8(base::Fs::path(path).filename()));
    for (char &c : n)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f || std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos) c = '_';
    if (n.size() <= 80) return n;
    std::size_t from = n.size() - 80;   // the end says more: a date, .log
    while (from < n.size() && (static_cast<unsigned char>(n[from]) & 0xC0) == 0x80) ++from;
    return n.substr(from);
}

std::string BundleMaker::list(const std::vector<Entry> &entries, const Options &o)
{
    Json all = Json::Array{};
    for (const Entry &e : entries) {
        Json files = Json::Array{};
        for (const File &f : e.files) files.push(Json().set("name", f.name).set("size", f.size).set("cut", f.size > std::int64_t(f.data.size())));
        all.push(Json().set("name", e.name).set("files", std::move(files)).set("skipped", e.skipped));
    }
    return Json().set("v", 1).set("command", o.command).set("machine", o.machine).set("made", base::Time::toIso(base::Time::now())).set("entries", std::move(all)).dump();
}

std::string BundleMaker::archive(const std::vector<Entry> &entries, const Options &o)
{
    std::string out;
    pkg::ZstdCompressor zstd;
    const auto sink = [&out](std::string_view b) { out.append(b); return true; };
    pkg::TarWriter tar([&](const char *d, std::int64_t n) { return zstd.write({d, std::size_t(n)}, sink); });
    const auto add = [&tar](const std::string &path, const std::string &data) {
        std::string why;
        return tar.beginFile(path, std::int64_t(data.size()), 0600, &why) && tar.writeData(data.data(), std::int64_t(data.size())) && tar.endFile();
    };
    bool ok = add(kList, list(entries, o));
    for (const Entry &e : entries)
        for (const File &f : e.files) ok = ok && !cancelled(o) && add(e.name + "/" + f.name, f.data);
    return ok && tar.finish() && zstd.finish(sink) ? out : std::string();
}

std::string BundleMaker::summary(const std::vector<Entry> &entries)
{
    std::string out;
    for (const Entry &e : entries) {
        std::int64_t bytes = 0;
        int cut = 0;
        for (const File &f : e.files) { bytes += std::int64_t(f.data.size()); cut += f.size > std::int64_t(f.data.size()); }
        out += e.name + ": " + (e.files.empty() ? "no files" : std::to_string(e.files.size()) + (e.files.size() == 1 ? " file, " : " files, ") + std::to_string((bytes + 1023) / 1024) + " KiB");
        if (cut) out += ", " + std::to_string(cut) + " cut to the newest part";
        if (e.skipped) out += ", " + std::to_string(e.skipped) + " left out";
        out += "\n";
    }
    return out;
}

} // namespace updraft::bundle
