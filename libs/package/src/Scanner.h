// +--------------------------------------------------------------------------------------------------+
// | File:        Scanner.h                                                                           |
// | Description: One pass over the archive; an empty `dest` lists only.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FileCloser.h"
#include "updraft/base/Fs.h"
#include "updraft/package/Package.h"
#include "updraft/package/PackageContents.h"
#include "updraft/package/PackageLimits.h"
#include "updraft/package/TarEntry.h"
#include "updraft/package/TarReader.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <set>

namespace updraft::pkg
{

namespace fs = std::filesystem;

// One pass over the archive; an empty `dest` lists only.
class Scanner
{
    using File = std::unique_ptr<std::FILE, FileCloser>;

public:
    Scanner(const std::string& dest, const PackageLimits& lim)
        : m_dest(dest),
          m_lim(lim),
          m_extract(!dest.empty())
    {
        m_payloadRoot = m_extract ? base::Fs::utf8(base::Fs::path(dest) / "payload") : std::string();
    }

    base::Result<PackageContents> run(const std::string& path, const Package::ByteProgress& progress);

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

    static base::Error parseErr(std::string m);
    static std::filesystem::perms permsFor(int mode, bool dir);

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
    TarReader::Handler handler(const Package::ByteProgress& progress);
    std::optional<base::Error> pump(std::ifstream& in, const std::string& path, const Package::ByteProgress& progress);
    base::Result<PackageContents> result();

    std::string m_dest;
    std::string m_payloadRoot;
    PackageLimits m_lim;
    bool m_extract;
    PackageContents m_res;
    int m_entryCount = 0;
    std::int64_t m_declared = 0;
    bool m_first = true;
    bool m_haveInstall = false;
    bool m_haveUninstall = false;
    std::set<std::string> m_seen;
    std::string m_pkgJson;
    Target m_target = Target::None;
    File m_out;
    fs::path m_outPath;
    int m_outMode = 0;
    std::string m_failure;
    std::int64_t m_inPos = 0;
    std::int64_t m_inSize = 0;
    std::int64_t m_lastReport = -1;
};

} // namespace updraft::pkg
