// +--------------------------------------------------------------------------------------------------+
// | File:        HelpPages.h                                                                         |
// | Description: The one table from a page of a window to the article about it, so that Help opens   |
// |              where somebody is.                                                                  |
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

// The one table from a page of a window to the article about it, so that Help opens where somebody is.
class UPDRAFT_HELP_EXPORT HelpPages
{
public:
    struct Page
    {
        const char* page; // "console.machines"
        const char* topic;
    };

    static constexpr const char* kFirst = "what-updraft-does"; // where Help begins without a page
    static const std::vector<Page>& all();
    static std::string topicOf(std::string_view page); // kFirst for a page that isn't in the table

    static bool known(std::string_view page) { return find(page) != nullptr; }

private:
    static const Page* find(std::string_view page);
};

} // namespace updraft::help
