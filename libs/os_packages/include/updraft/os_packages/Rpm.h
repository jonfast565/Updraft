// +--------------------------------------------------------------------------------------------------+
// | File:        Rpm.h                                                                               |
// | Description: What dnf, yum and zypper have in common: rpm says which version is installed, which |
// |              of two is newer, and what a removal would break.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/PackageManager.h"

namespace updraft::os_packages
{

// What dnf, yum and zypper have in common: rpm says which version is installed, which of two is newer, and what a
// removal would break.
class UPDRAFT_OS_PACKAGES_EXPORT Rpm : public PackageManager
{
public:
    bool needsRoot() const override { return true; }

    Argv query(const std::string& name) const override;
    std::optional<std::string> versionFrom(const std::string& output, int exitCode,
                                           const std::string& name = {}) const override;
    Argv compare(const std::string& a, const std::string& b) const override;
    std::optional<int> compareFrom(const std::string& output, int exitCode) const override;

    // rpm before 4.16 compares no epochs, so they are compared here. A second one without an epoch counts as 0, as in
    // rpm.
    bool lacksEpoch(const std::string& a, const std::string& b) const override;
    std::optional<int> compareEpochs(const std::string& a, const std::string& b) const override;
    std::string afterEpoch(const std::string& version) const override;

    Argv removalPreview(const std::vector<std::string>& installed) const override;

    // It fails when others need the package, which is an answer.
    bool previewed(int exitCode) const override { return exitCode == 0 || exitCode == 1; }

protected:
    std::optional<Names> goes(const std::string& output, const std::string& errors) const override;

private:
    static std::string packageName(const std::string& nevra); // curl of curl-8.21.0-8.fc45.aarch64; "" when it is none
};

} // namespace updraft::os_packages
