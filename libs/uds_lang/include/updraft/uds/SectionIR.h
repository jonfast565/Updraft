// +--------------------------------------------------------------------------------------------------+
// | File:        SectionIR.h                                                                         |
// | Description: A component of a compiled script: whether it is optional or required, and its       |
// |              instructions.                                                                       |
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

struct UPDRAFT_UDS_LANG_EXPORT SectionIR
{
    std::string name;
    std::string id;
    bool optional = false; // /o: not selected by default
    bool required = false; // /required: always selected
    std::vector<Instr> code;
};

} // namespace updraft::uds
