// +--------------------------------------------------------------------------------------------------+
// | File:        DebRun.h                                                                            |
// | Description: An update of an agent that came as a .deb, by apt-get: so dpkg goes on knowing      |
// |              which version is here, and what the new one needs comes along.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PackageRun.h"
#include "updraft/base/Process.h"

#include <string>
#include <vector>

namespace updraft::selfswap
{

// An update of an agent that came as a .deb, by apt-get: so dpkg goes on knowing which version is here, and what the
// new one needs comes along.
class DebRun : public PackageRun
{
public:
    using PackageRun::PackageRun;

private:
    std::string run(const std::string& file, Way way, std::vector<std::string>* warnings) const override;
    base::Process::Outcome start(const std::string& program, const std::vector<std::string>& args) const;
    std::string forcedBack(const std::string& file, const std::string& log) const;
};

} // namespace updraft::selfswap
