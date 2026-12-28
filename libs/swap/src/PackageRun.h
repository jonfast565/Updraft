// +--------------------------------------------------------------------------------------------------+
// | File:        PackageRun.h                                                                        |
// | Description: An update by Windows Installer: it runs the .msi that the plan names, and puts the  |
// |              previous one back.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/swap/SwapDir.h"
#include "updraft/swap/SwapPlan.h"

#include <string>
#include <vector>

namespace updraft::selfswap
{

// An update by Windows Installer: it runs the .msi that the plan names, and puts the previous one back. Windows
// Installer keeps the account of the files and undoes an install that fails by itself.
class PackageRun
{
public:
    enum class Way
    {
        Forward,
        Back // over a newer version, which the package refuses otherwise
    };

    PackageRun(const SwapDir& dir, const SwapPlan& plan)
        : m_dir(dir),
          m_plan(plan)
    {}

    // "" when it is installed; adds what a person should know to *warnings.
    std::string install(std::vector<std::string>* warnings) const;
    std::string putBack(std::vector<std::string>* warnings) const;

private:
    std::string copyChecked(const std::string& to) const;
    std::string run(const std::string& file, Way way, std::vector<std::string>* warnings) const;
    int start(const std::vector<std::string>& args, std::string* why) const;
    const SwapDir& m_dir;
    const SwapPlan& m_plan;
};

} // namespace updraft::selfswap
