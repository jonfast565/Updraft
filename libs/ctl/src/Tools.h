// +--------------------------------------------------------------------------------------------------+
// | File:        Tools.h                                                                             |
// | Description: Small path and process helpers shared by the three commands.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PackageScript.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"

#include <filesystem>
#include <iostream>
#include <unistd.h>

using namespace updraft;
namespace fs = std::filesystem;

// Small path and process helpers shared by the three commands.
class Tools
{
public:
    static constexpr int kFail = 1;
    static constexpr int kUsage = 2;

    static int fail(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kFail;
    }

    static int usage(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

    // Folders the stub finds its own (non-Qt) libraries in: its LC_RPATH entries, so macdeployqt can copy them.
    static std::vector<std::string> rpathsOf(const std::string& binary);

public:
    // Absolute, with "." and ".." resolved and no trailing slash (shell completion adds one to Acme.app/).
    static std::string clean(const std::string& path);

    static std::string fileName(const std::string& path) { return base::Fs::utf8(base::Fs::path(path).filename()); }

    static bool isFile(const std::string& path)
    {
        std::error_code ec;

        return fs::is_regular_file(base::Fs::path(path), ec);
    }

    static bool isDir(const std::string& path)
    {
        std::error_code ec;

        return fs::is_directory(base::Fs::path(path), ec);
    }

    static bool exists(const std::string& path)
    {
        std::error_code ec;

        return fs::exists(base::Fs::path(path), ec);
    }

    static bool isExecutable(const std::string& path) { return isFile(path) && ::access(path.c_str(), X_OK) == 0; }

    static bool makeDir(const std::string& path) { return base::Fs::makeDirs(path); }

    static bool copy(const std::string& from, const std::string& to)
    {
        std::error_code ec;

        return fs::copy_file(base::Fs::path(from), base::Fs::path(to), fs::copy_options::none, ec) && !ec;
    }

    static bool setMode(const std::string& path, fs::perms mode)
    {
        std::error_code ec;

        fs::permissions(base::Fs::path(path), mode, fs::perm_options::replace, ec);
        return !ec;
    }

    static bool write(const std::string& path, std::string_view data)
    {
        return base::Fs::writeFileAtomic(path, data, base::Fs::Access::KeepOrShared);
    }

    // Runs a tool; on failure says which and shows what it printed.
    static bool run(const std::string& program, const std::vector<std::string>& argv, std::string* output = nullptr);

    // --sign-cmd "codesign --force --options runtime --timestamp -s \"Developer ID Application: …\" {file}"
    static bool runSignCmd(const std::string& cmd, const std::string& file);

    // Parses, checks the positional count and -o; false when the command should stop with kUsage.
    static bool parse(base::CommandLine& p, const std::vector<std::string>& args);

    static std::optional<PackageScript> readPackage(const std::string& pkgPath, const std::string& workDir);
};
