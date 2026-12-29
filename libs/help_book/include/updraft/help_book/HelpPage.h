// +--------------------------------------------------------------------------------------------------+
// | File:        HelpPage.h                                                                          |
// | Description: An article as a web page, for the viewers of macOS and Windows.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help/HelpTopic.h"
#include "updraft/help_book/Export.h"

#include <string>
#include <string_view>

namespace updraft::help_book
{

// An article as a web page, for the viewers of macOS and Windows. It is plain ASCII: the viewer of Windows reads titles
// and its index in the code page of the computer.
class UPDRAFT_HELP_BOOK_EXPORT HelpPage
{
public:
    static std::string file(std::string_view topic) { return std::string(topic) + ".html"; }

    static std::string of(const help::HelpTopic& topic);
    static std::string body(std::string_view markdown);   // of an article
    static std::string escaped(std::string_view text);    // for a text or an attribute
    static std::string summary(std::string_view article); // its first paragraph, which results of a search show
    static std::string around(std::string_view title, std::string_view head, std::string_view body);
    static std::string style();

private:
    static std::string ascii(std::string_view html);
};

} // namespace updraft::help_book
