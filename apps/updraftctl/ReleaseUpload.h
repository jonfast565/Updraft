// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseUpload.h                                                                     |
// | Description: One built release on its way to a folder, a static host or GitHub.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "GitHub.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/publish/BuiltManifest.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>

using namespace updraft;

// One built release on its way to a folder, a static host or GitHub.
class ReleaseUpload
{
public:
    static constexpr int kFail = 1;

    static int fail(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kFail;
    }

    static int usage(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return GitHub::kUsage;
    }

    // Shared files (manifests, policies) are readable like any output; never a half-written one.
    static bool write(const std::string& path, std::string_view data, std::string* why)
    {
        return base::Fs::writeFileAtomic(path, data, base::Fs::Access::KeepOrShared, why);
    }

private:
    static std::string absolute(const std::string& path)
    {
        std::error_code ec;

        return base::Fs::utf8(std::filesystem::absolute(base::Fs::path(path), ec).lexically_normal());
    }

public:
    ReleaseUpload(const base::CommandLine& p, publish::BuiltManifest built, std::vector<std::string> files)
        : m_p(p),
          m_built(std::move(built)),
          m_files(std::move(files)),
          m_tag(p.isSet("tag") ? p.value("tag") : "v" + m_built.version)
    {}

    std::string manifestName() const;

    int toFolder() const;

    // A version that is there for other systems gets these too, so the key signs once more.
    int toServer(const std::string& server, const std::string& key) const;

    int toStaticHost(const std::string& key) const;

    int toGitHub(const std::string& notes) const;

private:
    const base::CommandLine& m_p;
    publish::BuiltManifest m_built;
    std::vector<std::string> m_files; // packages, hosted vendor installers and deltas
    std::string m_tag;
};
