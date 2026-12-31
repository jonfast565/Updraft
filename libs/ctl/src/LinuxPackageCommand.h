// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxPackageCommand.h                                                               |
// | Description: The updraftctl command that wraps a setup package into a deb or rpm, after checking |
// |              its inputs.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PackageScript.h"
#include "Spec.h"
#include "updraft/base/CommandLine.h"

#include <iostream>

using namespace updraft;

class LinuxPackageCommand
{
    static constexpr int kOk = 0;
    static constexpr int kFail = 1;
    static constexpr int kUsage = 2;
    static constexpr std::size_t kMaxInput = std::size_t(4) << 30;

public:
    explicit LinuxPackageCommand(bool rpm)
        : m_rpm(rpm),
          m_kind(rpm ? "rpm" : "deb")
    {}

    int run(const std::vector<std::string>& args);

private:
    base::CommandLine options() const;

    static int fail(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kFail;
    }

    static int usage(const std::string& text)
    {
        std::cerr << text;
        return kUsage;
    }

    static bool elfMatches(const std::string& b, const std::string& arch);

    std::optional<PackageScript> scriptFacts(const std::string& pkgPath) const;

    // Checks the script, the architecture and the inputs, and reads them into the spec.
    int fill(const base::CommandLine& p, const PackageScript& f, const std::string& pkgPath, nativepkg::Spec* s) const;

    static int readInputs(const base::CommandLine& p, const std::string& pkgPath, nativepkg::Spec* s);

    bool m_rpm;
    std::string m_kind;
};
