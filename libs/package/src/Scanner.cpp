#include "Scanner.h"

#include "Builder.h"
#include "FileCloser.h"
#include "PackageFiles.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/package/GzipDecompressor.h"
#include "updraft/package/Package.h"
#include "updraft/package/PackageContents.h"
#include "updraft/package/PackageInfo.h"
#include "updraft/package/TarEntry.h"
#include "updraft/package/TarReader.h"
#include "updraft/package/ZstdDecompressor.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>

namespace updraft::pkg
{

namespace fs = std::filesystem;
using base::Error;
using base::Fs;
using base::Result;

namespace
{

constexpr std::int64_t kMaxPackageJson = 64 * 1024;

using File = std::unique_ptr<std::FILE, FileCloser>;

// Exclusive create: fails if anything (file, directory, link) already has this name.
File createNew(const fs::path& p)
{
    return File(std::fopen(base::Fs::utf8(p).c_str(), "wbx"));
}

}

Error Scanner::parseErr(std::string m)
{
    return Error(Error::Kind::Parse, std::move(m));
}

// 0755 if any exec bit is set (or for directories), else 0644.
fs::perms Scanner::permsFor(int mode, bool dir)
{
    return fs::perms((dir || (mode & 0111)) ? 0755 : 0644);
}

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
    const Target target = m_target;

    m_target = Target::None;

    if (target == Target::PackageJson)
    {
        return readPackageJson();
    }

    if (target != Target::PayloadFile)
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
    const auto parsed = base::Json::parse(m_pkgJson);

    if (!parsed || !parsed->isObject() || parsed->size() == 0)
    {
        return fail("package.json is not valid JSON");
    }

    const std::int64_t fv = (*parsed)["format_version"].integer().value_or(0);

    if (fv < 1)
    {
        return fail("package.json has no valid format_version");
    }

    if (fv > 1)
    {
        return fail("this package uses format version " + std::to_string(fv) + "; update Updraft to install it");
    }

    PackageInfo& info = m_res.listing.info;

    info =
    {
        int(fv), (*parsed)["product"].asString(), (*parsed)["version"].asString(), (*parsed)["platform"].asString()
    };

    if (info.product.empty() || info.version.empty() || info.platform.empty())
    {
        return fail("package.json is missing product, version or platform");
    }

    return true;
}

// What the archive's reader tells this object; `progress` outlives it.
TarReader::Handler Scanner::handler(const Package::ByteProgress& progress)
{
    const auto onEntryBegin = [this](const TarEntry& e)
    {
        return onEntry(e);
    };

    const auto onEntryData = [this, report = &progress](const char* d, std::int64_t n)
    {
        if (*report && (m_lastReport < 0 || m_inPos - m_lastReport >= std::int64_t(Builder::kChunk)))
        {
            (*report)(m_lastReport = m_inPos, m_inSize);
        }

        return onData(d, n);
    };

    const auto onEntryFinished = [this]
    {
        return onEntryEnd();
    };

    return { onEntryBegin, onEntryData, onEntryFinished };
}

std::optional<Error> Scanner::pump(std::ifstream& in, const std::string& path, const Package::ByteProgress& progress)
{
    TarReader tar(handler(progress));
    ZstdDecompressor decompressor;
    GzipDecompressor gz;
    std::optional<bool> gzip; // told by the first bytes

    std::string chunk(Builder::kChunk, '\0');
    const std::int64_t hardCap =
        m_lim.maxTotalBytes + std::int64_t(m_lim.maxEntries) * 1024 + (1 << 20); // data + headers/padding
    std::int64_t produced = 0;
    while (in)
    {
        in.read(chunk.data(), std::streamsize(chunk.size()));

        const std::int64_t n = in.gcount();

        if (in.bad())
        {
            return Builder::ioErr("read error on " + path);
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

            const auto refused = tar.feed(part.data(), std::int64_t(part.size()));

            return refused ? fail(refused->message) : true;
        };

        const auto damaged = *gzip ? gz.feed(bytes, unpacked) : decompressor.feed(bytes, unpacked);

        if (!m_failure.empty())
        {
            return parseErr(m_failure);
        }

        if (damaged)
        {
            return damaged;
        }
    }

    if (gzip.value_or(false) ? !gz.finished() : decompressor.midFrame() || !decompressor.finished())
    {
        return parseErr("package is truncated");
    }

    return tar.finish();
}

Result<PackageContents> Scanner::run(const std::string& path, const Package::ByteProgress& progress)
{
    std::ifstream in(path, std::ios::binary);

    if (!in)
    {
        return Builder::ioErr("cannot open " + path);
    }

    std::error_code ec;

    m_inSize = std::int64_t(fs::file_size(path, ec));

    if (m_extract)
    {
        fs::create_directories(m_dest, ec);

        if (!PackageFiles::isEmptyDir(m_dest))
        {
            return Builder::ioErr("extraction target " + m_dest + " must be an empty directory");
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

} // namespace updraft::pkg
