// +--------------------------------------------------------------------------------------------------+
// | File:        PackageLoad.h                                                                       |
// | Description: Opens a setup's package: makes a private copy, checks its digest and who vouches    |
// |              for it, and only then unpacks it.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/LoadedPackage.h"
#include "updraft/setup/SetupOptions.h"

#include <functional>
#include <string>
#include <utility>

namespace updraft::setup
{

// Opens a setup's package: makes a private copy, checks its digest and who vouches for it, and only then unpacks it.
class PackageLoad
{
public:
    using Progress = std::function<void(double fraction, const std::string& stage)>;

    // work: the private folder. The package goes into `package`, as far as it gets.
    PackageLoad(SetupOptions& options, std::string work, LoadedPackage& package, Progress progress)
        : m_options(options),
          m_work(std::move(work)),
          m_package(package),
          m_progress(std::move(progress))
    {}

    bool run(std::string* err);

private:
    std::function<void(double)> stage(double from, double to, const std::string& name);
    void useBundledPackage();
    bool copyToWork(const std::string& pkgPath, std::string* err);
    bool checkDigest(const std::string& pkgPath, std::string* err);
    bool authenticate(const std::string& pkgPath, std::string* err);
    bool unpack(const std::string& pkgPath, std::string* err);

    SetupOptions& m_options;
    std::string m_work;
    LoadedPackage& m_package;
    Progress m_progress;
};

} // namespace updraft::setup
