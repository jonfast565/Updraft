// +--------------------------------------------------------------------------------------------------+
// | File:        PackageRun.h                                                                        |
// | Description: An update by the system's own installer: it installs the package that the plan      |
// |              names, and puts the previous one back.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/swap/SwapDir.h"
#include "updraft/swap/SwapPlan.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::selfswap
{

// An update by the system's own installer: it installs the package that the plan names, and puts the previous one back.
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

    virtual ~PackageRun() = default;
    static std::unique_ptr<PackageRun> of(const SwapDir& dir, const SwapPlan& plan); // for the plan's kind of package

    // "" when it is installed; adds what a person should know to *warnings.
    std::string install(std::vector<std::string>* warnings) const;
    std::string putBack(std::vector<std::string>* warnings) const;

protected:
    virtual std::string run(const std::string& file, Way way, std::vector<std::string>* warnings) const = 0;

    const SwapDir& m_dir;
    const SwapPlan& m_plan;

private:
    std::string copyChecked(const std::string& to) const;
};

} // namespace updraft::selfswap
