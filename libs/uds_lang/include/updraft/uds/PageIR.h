// +--------------------------------------------------------------------------------------------------+
// | File:        PageIR.h                                                                            |
// | Description: A wizard page as compiled from a script, with its fields and the function that      |
// |              checks them.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/FieldIR.h"
#include "updraft/uds_lang/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

struct UPDRAFT_UDS_LANG_EXPORT PageIR
{
    std::string type;
    std::vector<std::string> args;
    std::string id; // custom pages: unique id
    std::string title;
    std::vector<FieldIR> fields;
    std::string validate; // custom pages: Function run when the user leaves the page; `Abort "text"` keeps it open
};

} // namespace updraft::uds
