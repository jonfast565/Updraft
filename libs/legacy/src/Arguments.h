// +--------------------------------------------------------------------------------------------------+
// | File:        Arguments.h                                                                         |
// | Description: The silent switches an installer kit is known to take, unless the manifest names    |
// |              its own.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/InstallerSpec.h"

#include <cstdio>

namespace updraft::legacy
{

// The silent switches an installer kit is known to take, unless the manifest names its own.
class Arguments
{
public:
    static std::vector<std::string> of(const InstallerSpec& spec, const std::string& file);

private:
    static std::vector<std::string> defaults(InstallerSpec::Type type);
};

} // namespace updraft::legacy
