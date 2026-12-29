// +--------------------------------------------------------------------------------------------------+
// | File:        HelpTopic.h                                                                         |
// | Description: An article of the help.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::help
{

// An article of the help.
struct HelpTopic
{
    std::string name;    // "add-a-machine": its file, and its address in every viewer
    std::string title;   // its first line
    std::string section; // the heading it stands under in the contents
    std::string text;    // Markdown, without the title
};

} // namespace updraft::help
