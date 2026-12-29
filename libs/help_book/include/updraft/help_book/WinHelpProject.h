// +--------------------------------------------------------------------------------------------------+
// | File:        WinHelpProject.h                                                                    |
// | Description: A book for the help viewer that Windows had from 3.0 to XP: the project and the RTF |
// |              that a help compiler makes a .hlp of.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help/HelpBook.h"
#include "updraft/help_book/Export.h"

#include <map>
#include <string>
#include <string_view>

namespace updraft::help_book
{

// A book for the help viewer that Windows had from 3.0 to XP: the project and the RTF that a help compiler makes a .hlp
// of. A topic is found by its title as a keyword.
class UPDRAFT_HELP_BOOK_EXPORT WinHelpProject
{
public:
    static constexpr const char* kProject = "Updraft.hpj";
    static std::map<std::string, std::string> files(const help::HelpBook& book);

    static std::string context(std::string_view name); // how a topic is called in links

private:
    static std::string contents(const help::HelpBook& book);
    static std::string topic(const help::HelpTopic& topic, int number);
    static std::string head(std::string_view context, std::string_view title, int number);
};

} // namespace updraft::help_book
