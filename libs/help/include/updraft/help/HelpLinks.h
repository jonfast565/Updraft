// +--------------------------------------------------------------------------------------------------+
// | File:        HelpLinks.h                                                                         |
// | Description: What an article points at: other articles (help:add-a-machine), pictures            |
// |              (pictures/sign-in.png) and the web.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::help
{

// What an article points at: other articles (help:add-a-machine), pictures (pictures/sign-in.png) and the web.
class UPDRAFT_HELP_EXPORT HelpLinks
{
public:
    struct Link
    {
        std::string target;
        bool picture = false;
    };

    static std::vector<Link> of(std::string_view markdown);
    static bool validName(std::string_view name);        // of an article
    static std::string topic(std::string_view target);   // the article of "help:…", "" for anything else
    static std::string picture(std::string_view target); // the file of "pictures/…", "" for anything else
    static bool web(std::string_view target);            // https only

    static std::string anchor(std::string_view topic) { return "help:" + std::string(topic); }
};

} // namespace updraft::help
