// +--------------------------------------------------------------------------------------------------+
// | File:        HelpFiles.h                                                                         |
// | Description: The help that is compiled into the program.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help/HelpBook.h"
#include "updraft/help_ui/Export.h"

namespace updraft::help_ui
{

// The help that is compiled into the program.
class UPDRAFT_HELP_UI_EXPORT HelpFiles
{
public:
    static const help::HelpBook& book();

private:
    static std::optional<std::string> file(const std::string& name);
};

} // namespace updraft::help_ui
