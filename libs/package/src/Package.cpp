#include "updraft/package/Package.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/package/Tar.h"
#include "updraft/package/Gzip.h"
#include "updraft/package/Zstd.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <set>

namespace updraft::pkg
{

namespace fs = std::filesystem;
using base::Error;
using base::Fs;
using base::Result;

namespace
{

constexpr std::int64_t kMaxPackageJson = 64 * 1024;
constexpr std::size_t kChunk = 256 * 1024;

Error ioErr(std::string m)
{
    return Error(Error::Kind::Io, std::move(m));
}

Error parseErr(std::string m)
{
    return Error(Error::Kind::Parse, std::move(m));
}

// 0755 if any exec bit is set (or for directories), else 0644.
fs::perms permsFor(int mode, bool dir)
{
    return fs::perms((dir || (mode & 0111)) ? 0755 : 0644);
}

bool isEmptyDir(const fs::path& p)
{
    std::error_code ec;
    return fs::is_directory(p, ec) && fs::is_empty(p, ec) && !ec;
}

struct FileCloser
{
    void operator()(std::FILE* f) const { std::fclose(f); }
};

using File = std::unique_ptr<std::FILE, FileCloser>;

// Exclusive create: fails if anything (file, directory, link) already has this name.
File createNew(const fs::path& p)
{
    return File(std::fopen(base::Fs::utf8(p).c_str(), "wbx"));
}

std::string packageJson(const PackageInfo& i)
{
    base::Json o;
    o.set("format_version", std::int64_t(i.formatVersion))
        .set("product", i.product)
        .set("version", i.version)
        .set("platform", i.platform);
    return o.dump();
}

// ---------------------------------------------------------------- build

struct Item
{
    std::string rel;
    fs::path abs;
    bool dir;
    std::int64_t size;
    int mode;
};

Result<std::vector<Item>> collectPayload(const std::string& payloadDir)
{
    std::vector<Item> items;

    if (payloadDir.empty())
    {
        return items;
    }

    std::error_code ec;
    const fs::path root = fs::absolute(payloadDir, ec);

    if (ec || !fs::is_directory(root))
    {
        return ioErr("payload directory " + payloadDir + " does not exist");
    }

    for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
    {
        const fs::file_status st = it->symlink_status();
        const std::string rel = Fs::utf8(it->path().lexically_relative(root));

        if (fs::is_symlink(st))
        {
            return ioErr("symlinks are not allowed in a payload: " + rel);
        }

        const bool dir = fs::is_directory(st);

        if (!dir && !fs::is_regular_file(st))
        {
            return ioErr("not a regular file or directory: " + rel);
        }

        if (const std::string why = Package::validateEntryPath(rel); !why.empty())
        {
            return ioErr("payload path '" + rel + "' is not allowed: " + why);
        }

        const bool exec = Fs::ownerCanExecute(it->path(), st);
        items.push_back({ rel, it->path(), dir, dir ? 0 : std::int64_t(it->file_size()), exec ? 0755 : 0644 });
    }

    if (ec)
    {
        return ioErr("cannot read " + payloadDir + ": " + ec.message());
    }

    std::sort(items.begin(), items.end(),
              [](const Item& a, const Item& b)
              {
                  return a.rel < b.rel;
              });
    return items;
}

// Streams tar entries through zstd into `out`.
class Builder
{
public:
    Builder(std::FILE* out, const BuildOptions& o)
        : m_progress(o.progress),
          m_z(o.compressionLevel),
          m_gz(o.compressionLevel),
          m_gzip(o.compression == BuildOptions::Compression::Gzip),
          m_tar(
              [this](const char* d, std::int64_t n)
              {
                  const std::string_view part(d, size_t(n));
                  return m_gzip ? m_gz.write(part, m_sink) : m_z.write(part, m_sink);
              })
    {
        m_sink = [this, out](std::string_view b)
        {
            return m_ok = m_ok && std::fwrite(b.data(), 1, b.size(), out) == b.size();
        };
    }

    std::optional<Error> blob(const std::string& name, std::string_view data)
    {
        TarEntry e;
        e.path = name;
        e.data = std::string(data);

        if (data.empty())
        {
            e.size = -1;
        }

        return add(e);
    }

    std::optional<Error> dir(const std::string& name)
    {
        TarEntry d;
        d.path = name;
        d.type = '5';
        d.mode = 0755;
        return add(d);
    }

    std::optional<Error> file(const std::string& name, const Item& it);

    void expect(std::int64_t bytes) { m_total = bytes; }

    bool finish() { return m_tar.finish() && (m_gzip ? m_gz.finish(m_sink) : m_z.finish(m_sink)) && m_ok; }

private:
    std::optional<Error> add(const TarEntry& e)
    {
        std::string err;

        if (m_tar.addEntry(e, &err))
        {
            return std::nullopt;
        }

        return ioErr(err.empty() ? "cannot write package" : err);
    }

    bool went(std::int64_t bytes)
    {
        m_done += bytes;
        return !m_progress || m_progress(m_done, m_total);
    }

    std::function<bool(std::int64_t, std::int64_t)> m_progress;
    std::int64_t m_done = 0, m_total = 0;
    ZstdCompressor m_z;
    GzipCompressor m_gz;
    bool m_gzip;
    ZstdCompressor::Sink m_sink;
    TarWriter m_tar;
    bool m_ok = true;
    std::string m_buf = std::string(kChunk, '\0');
};

std::optional<Error> Builder::file(const std::string& name, const Item& it)
{
    std::ifstream f(it.abs, std::ios::binary);

    if (!f)
    {
        return ioErr("cannot read " + base::Fs::utf8(it.abs));
    }

    std::string err;
    if (!m_tar.beginFile(name, it.size, it.mode, &err))
    {
        return ioErr(err);
    }

    const std::string changed = base::Fs::utf8(it.abs) + " changed while the package was being built";

    for (std::int64_t left = it.size; left > 0;)
    {
        f.read(m_buf.data(), std::streamsize(std::min<std::int64_t>(std::int64_t(m_buf.size()), left)));
        const std::int64_t n = f.gcount();

        if (n <= 0)
        {
            return ioErr(changed);
        }

        if (!m_tar.writeData(m_buf.data(), n))
        {
            return ioErr("write failed");
        }

        left -= n;

        if (!went(n))
        {
            return ioErr("cancelled");
        }
    }

    if (f.peek() != std::char_traits<char>::eof())
    {
        return ioErr(changed);
    }

    if (!m_tar.endFile())
    {
        return ioErr("internal error finishing " + name);
    }

    return std::nullopt;
}

std::optional<Error> writeArchive(Builder& b, const PackageInfo& info, std::string_view install,
                                  std::string_view uninstall, const std::vector<Item>& items)
{
    std::int64_t bytes = 0;

    for (const Item& it : items)
    {
        bytes += it.size;
    }

    b.expect(bytes);

    if (auto e = b.blob("package.json", packageJson(info)))
    {
        return e;
    }

    if (auto e = b.blob("install.udsc", install))
    {
        return e;
    }

    if (!uninstall.empty())
    {
        if (auto e = b.blob("uninstall.udsc", uninstall))
        {
            return e;
        }
    }

    if (!items.empty())
    {
        if (auto e = b.dir("payload"))
        {
            return e;
        }
    }

    for (const Item& it : items)
    {
        const std::string name = "payload/" + it.rel;
        if (auto e = it.dir ? b.dir(name) : b.file(name, it))
        {
            return e;
        }
    }

    return std::nullopt;
}

// ---------------------------------------------------------------- read

// One pass over the archive; an empty `dest` lists only.
class Scanner
{
public:
    Scanner(const std::string& dest, const PackageLimits& lim)
        : m_dest(dest),
          m_lim(lim),
          m_extract(!dest.empty())
    {
        m_payloadRoot = m_extract ? base::Fs::utf8(base::Fs::path(dest) / "payload") : std::string();
    }

    Result<PackageContents> run(const std::string& path, const Package::ByteProgress& progress);

private:
    enum class Target
    {
        None,
        PackageJson,
        Install,
        Uninstall,
        PayloadFile,
        Skip
    };

    bool fail(std::string m)
    {
        if (m_failure.empty())
        {
            m_failure = std::move(m);
        }

        return false;
    }

    bool onEntry(const TarEntry& e);
    bool onScript(const TarEntry& e);
    bool onPayload(const TarEntry& e);
    bool onData(const char* d, std::int64_t n);
    bool onEntryEnd();
    bool readPackageJson();
    std::optional<Error> pump(std::ifstream& in, const std::string& path, const Package::ByteProgress& progress);
    Result<PackageContents> result();

    std::string m_dest, m_payloadRoot;
    PackageLimits m_lim;
    bool m_extract;
    PackageContents m_res;
    int m_entryCount = 0;
    std::int64_t m_declared = 0;
    bool m_first = true, m_haveInstall = false, m_haveUninstall = false;
    std::set<std::string> m_seen;
    std::string m_pkgJson;
    Target m_target = Target::None;
    File m_out;
    fs::path m_outPath;
    int m_outMode = 0;
    std::string m_failure;
    std::int64_t m_inPos = 0, m_inSize = 0, m_lastReport = -1;
};

bool Scanner::onEntry(const TarEntry& e)
{
    if (++m_entryCount > m_lim.maxEntries)
    {
        return fail("package has too many entries");
    }

    if (const std::string why = Package::validateEntryPath(e.path); !why.empty())
    {
        return fail("unsafe path '" + e.path + "' in package: " + why);
    }

    if (!m_seen.insert(base::Text::lower(e.path)).second)
    {
        return fail("duplicate entry '" + e.path + "' in package");
    }

    if (m_first)
    {
        if (e.path != "package.json" || e.type != '0')
        {
            return fail("package.json must be the first entry");
        }

        if (e.size > kMaxPackageJson)
        {
            return fail("package.json is too large");
        }

        m_target = Target::PackageJson;
        m_first = false;
        return true;
    }

    m_declared += e.size;

    if (m_declared > m_lim.maxTotalBytes)
    {
        return fail("package contents exceed the " + std::to_string(m_lim.maxTotalBytes) + " byte limit");
    }

    if (e.path == "install.udsc" || e.path == "uninstall.udsc")
    {
        return onScript(e);
    }

    if (e.path == "payload")
    {
        if (e.type != '5')
        {
            return fail("'payload' must be a directory");
        }

        m_target = Target::Skip;
        return true;
    }

    if (e.path.rfind("payload/", 0) != 0)
    {
        return fail("unexpected entry '" + e.path + "' in package");
    }

    return onPayload(e);
}

bool Scanner::onScript(const TarEntry& e)
{
    if (e.type != '0')
    {
        return fail(e.path + " must be a file");
    }

    if (e.size > m_lim.maxScriptBytes)
    {
        return fail(e.path + " is too large");
    }

    const bool install = e.path == "install.udsc";
    (install ? m_haveInstall : m_haveUninstall) = true;
    m_target = install ? Target::Install : Target::Uninstall;
    return true;
}

bool Scanner::onPayload(const TarEntry& e)
{
    const std::string rel = e.path.substr(8);
    m_res.listing.entries.push_back({ rel, e.size, e.mode, e.type == '5' });

    if (e.type == '0')
    {
        m_res.listing.payloadBytes += e.size;
    }

    m_target = Target::Skip;

    if (!m_extract)
    {
        return true;
    }

    const fs::path abs = base::Fs::path(m_payloadRoot) / base::Fs::path(rel);
    std::error_code ec;

    if (e.type == '5')
    {
        fs::create_directories(abs, ec);

        if (ec || !fs::is_directory(fs::symlink_status(abs)))
        {
            return fail("cannot create directory '" + rel + "' (conflicts with another entry?)");
        }

        fs::permissions(abs, permsFor(0755, true), ec);
        return true;
    }

    fs::create_directories(abs.parent_path(), ec);

    if (ec || !fs::is_directory(fs::symlink_status(abs.parent_path())))
    {
        return fail("cannot create parent of '" + rel + "' (conflicts with another entry?)");
    }

    m_out = createNew(abs);

    if (!m_out)
    {
        return fail("cannot create '" + rel + "' (conflicts with another entry?)");
    }

    m_outPath = abs;
    m_outMode = e.mode;
    m_target = Target::PayloadFile;
    return true;
}

bool Scanner::onData(const char* d, std::int64_t n)
{
    switch (m_target)
    {
    case Target::PackageJson:
        m_pkgJson.append(d, size_t(n));
        return true;
    case Target::Install:
        m_res.installScript.append(d, size_t(n));
        return true;
    case Target::Uninstall:
        m_res.uninstallScript.append(d, size_t(n));
        return true;
    case Target::PayloadFile:
        if (std::fwrite(d, 1, size_t(n), m_out.get()) != size_t(n))
        {
            return fail("write failed (disk full?)");
        }

        return true;
    default:
        return true;
    }
}

bool Scanner::onEntryEnd()
{
    const Target t = m_target;
    m_target = Target::None;

    if (t == Target::PackageJson)
    {
        return readPackageJson();
    }

    if (t != Target::PayloadFile)
    {
        return true;
    }

    if (std::fclose(m_out.release()) != 0)
    {
        return fail("write failed (disk full?)");
    }

    std::error_code ec;
    fs::permissions(m_outPath, permsFor(m_outMode, false), ec);
    return true;
}

bool Scanner::readPackageJson()
{
    const auto o = base::Json::parse(m_pkgJson);

    if (!o || !o->isObject() || o->size() == 0)
    {
        return fail("package.json is not valid JSON");
    }

    const std::int64_t fv = (*o)["format_version"].integer().value_or(0);

    if (fv < 1)
    {
        return fail("package.json has no valid format_version");
    }

    if (fv > 1)
    {
        return fail("this package uses format version " + std::to_string(fv) + "; update Updraft to install it");
    }

    PackageInfo& info = m_res.listing.info;
    info = { int(fv), (*o)["product"].asString(), (*o)["version"].asString(), (*o)["platform"].asString() };

    if (info.product.empty() || info.version.empty() || info.platform.empty())
    {
        return fail("package.json is missing product, version or platform");
    }

    return true;
}

std::optional<Error> Scanner::pump(std::ifstream& in, const std::string& path, const Package::ByteProgress& progress)
{
    TarReader tar(
    {
        [this](const TarEntry& e)
        {
            return onEntry(e);
        },
        [this, &progress](const char* d, std::int64_t n)
        {
            if (progress && (m_lastReport < 0 || m_inPos - m_lastReport >= std::int64_t(kChunk)))
            {
                progress(m_lastReport = m_inPos, m_inSize);
            }

            return onData(d, n);
        },
        [this]
        {
            return onEntryEnd();
        }
    });
    ZstdDecompressor z;
    GzipDecompressor gz;
    std::optional<bool> gzip; // told by the first bytes

    std::string chunk(kChunk, '\0');
    const std::int64_t hardCap =
        m_lim.maxTotalBytes + std::int64_t(m_lim.maxEntries) * 1024 + (1 << 20); // data + headers/padding
    std::int64_t produced = 0;
    while (in)
    {
        in.read(chunk.data(), std::streamsize(chunk.size()));
        const std::int64_t n = in.gcount();

        if (in.bad())
        {
            return ioErr("read error on " + path);
        }

        m_inPos += n;
        const std::string_view bytes(chunk.data(), size_t(n));

        if (!gzip)
        {
            gzip = GzipDecompressor::is(bytes);
        }

        const auto unpacked = [&](std::string_view part)
        {
            produced += std::int64_t(part.size());

            if (produced > hardCap)
            {
                return fail("package expands beyond the allowed size (decompression bomb?)");
            }

            const auto te = tar.feed(part.data(), std::int64_t(part.size()));
            return te ? fail(te->message) : true;
        };

        const auto zerr = *gzip ? gz.feed(bytes, unpacked) : z.feed(bytes, unpacked);

        if (!m_failure.empty())
        {
            return parseErr(m_failure);
        }

        if (zerr)
        {
            return zerr;
        }
    }

    if (gzip.value_or(false) ? !gz.finished() : z.midFrame() || !z.finished())
    {
        return parseErr("package is truncated");
    }

    if (auto te = tar.finish())
    {
        return te;
    }

    return std::nullopt;
}

Result<PackageContents> Scanner::run(const std::string& path, const Package::ByteProgress& progress)
{
    std::ifstream in(path, std::ios::binary);

    if (!in)
    {
        return ioErr("cannot open " + path);
    }

    std::error_code ec;
    m_inSize = std::int64_t(fs::file_size(path, ec));

    if (m_extract)
    {
        fs::create_directories(m_dest, ec);

        if (!isEmptyDir(m_dest))
        {
            return ioErr("extraction target " + m_dest + " must be an empty directory");
        }
    }

    const auto err = pump(in, path, progress);
    m_out.reset();

    if (err)
    {
        return *err;
    }

    return result();
}

Result<PackageContents> Scanner::result()
{
    if (m_first)
    {
        return parseErr("package is empty");
    }

    if (!m_haveInstall)
    {
        return parseErr("package has no install.udsc");
    }

    m_res.listing.hasUninstallScript = m_haveUninstall;

    if (m_extract)
    {
        std::error_code ec;
        fs::create_directories(m_payloadRoot, ec); // packages without a payload still get an (empty) directory
        m_res.payloadDir = m_payloadRoot;
    }

    return m_res;
}

// Never leaves a half-extracted tree behind; a directory that existed (empty) before stays, emptied again.
void cleanUp(const std::string& destDir, bool preExisting)
{
    std::error_code ec;

    if (!preExisting)
    {
        fs::remove_all(destDir, ec);
        return;
    }

    for (const auto& e : fs::directory_iterator(destDir, ec))
    {
        fs::remove_all(e.path(), ec);
    }
}

} // namespace

Result<bool> Package::build(const std::string& outPath, const PackageInfo& info, std::string_view installScript,
                            std::string_view uninstallScript, const std::string& payloadDir, const BuildOptions& opt)
{
    auto items = collectPayload(payloadDir);

    if (!items)
    {
        return items.error();
    }

    // written next to the target and renamed into place only when complete
    const std::string tmp = outPath + ".part";
    std::error_code ec;
    fs::remove(tmp, ec);
    File out(std::fopen(tmp.c_str(), "wb"));

    if (!out)
    {
        return ioErr("cannot write " + outPath);
    }

    std::optional<Error> err;

    {
        Builder b(out.get(), opt);
        err = writeArchive(b, info, installScript, uninstallScript, *items);

        if (!err && !b.finish())
        {
            err = ioErr("cannot write " + outPath);
        }
    }

    if (!err && std::fclose(out.release()) != 0)
    {
        err = ioErr("cannot write " + outPath);
    }

    if (!err)
    {
        fs::rename(tmp, outPath, ec);
    }

    if (!err && ec)
    {
        err = ioErr("cannot finalize " + outPath + ": " + ec.message());
    }

    if (!err)
    {
        return true;
    }

    out.reset();
    fs::remove(tmp, ec);
    return *err;
}

Result<PackageListing> Package::inspect(const std::string& path, const PackageLimits& limits)
{
    auto r = Scanner({}, limits).run(path, {});

    if (!r)
    {
        return r.error();
    }

    return r->listing;
}

Result<PackageContents> Package::extract(const std::string& path, const std::string& destDir,
                                         const PackageLimits& limits, const ByteProgress& progress)
{
    if (destDir.empty())
    {
        return ioErr("no destination directory");
    }

    // Checked before anything can be cleaned up: never touch a directory that did not start empty.
    std::error_code ec;
    const bool preExisting = fs::exists(fs::symlink_status(destDir, ec));

    if (preExisting && !isEmptyDir(destDir))
    {
        return ioErr("extraction target " + destDir + " must be an empty directory");
    }

    auto r = Scanner(destDir, limits).run(path, progress);

    if (!r)
    {
        cleanUp(destDir, preExisting);
        return r.error();
    }

    if (progress)
    {
        const auto size = std::int64_t(fs::file_size(path, ec));
        progress(size, size);
    }

    return r;
}

} // namespace updraft::pkg
