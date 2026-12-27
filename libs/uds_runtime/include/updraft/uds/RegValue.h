// +--------------------------------------------------------------------------------------------------+
// | File:        RegValue.h                                                                          |
// | Description: A registry value.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <string>

namespace updraft::uds
{

// A registry value. UTF-8 text; `type` is sz | expand | dword | qword | multi (lines joined by '\n') | bin (base64).
struct UPDRAFT_UDS_RUNTIME_EXPORT RegValue
{
    std::string type = "sz";
    std::string data;
    bool operator==(const RegValue&) const = default;
};

} // namespace updraft::uds
