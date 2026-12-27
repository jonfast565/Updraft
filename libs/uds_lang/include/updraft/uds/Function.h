// +--------------------------------------------------------------------------------------------------+
// | File:        Function.h                                                                          |
// | Description: A named function of a compiled script and its instructions.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/Instr.h"
#include "updraft/uds_lang/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT Function
{
    std::string name;
    std::vector<Instr> code;
};

} // namespace updraft::uds
