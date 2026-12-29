// +--------------------------------------------------------------------------------------------------+
// | File:        WebBook.h                                                                           |
// | Description: All pages of the help with their front page and style sheet, each by its file's     |
// |              name.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help/HelpBook.h"
#include "updraft/help_book/Export.h"

#include <map>
#include <string>

namespace updraft::help_book
{

// All pages of the help with their front page and style sheet, each by its file's name. Pictures are not in it: they
// are files of their own already.
class UPDRAFT_HELP_BOOK_EXPORT WebBook
{
public:
    using Files = std::map<std::string, std::string>;
    static constexpr const char* kTitle = "Updraft Help"; // the Mac finds the book by it

    static Files pages(const help::HelpBook& book);

private:
    static std::string front(const help::HelpBook& book);
};

} // namespace updraft::help_book
