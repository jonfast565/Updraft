// +--------------------------------------------------------------------------------------------------+
// | File:        BuildVersion.h                                                                      |
// | Description: The version of this build of Updraft, from cmake/UpdraftVersion.cmake.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <string>

namespace updraft::base
{

// The version of this build of Updraft, from cmake/UpdraftVersion.cmake. Every program says it, with --version or in
// its window.
class UPDRAFT_BASE_EXPORT BuildVersion
{
public:
    static const char* text();                           // "1.4.0"
    static std::string line(const std::string& program); // "updraftd 1.4.0"
};

} // namespace updraft::base
