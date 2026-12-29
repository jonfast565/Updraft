// +--------------------------------------------------------------------------------------------------+
// | File:        HelpText.h                                                                          |
// | Description: The help of the old clients: the articles in help/old as plain text, for systems    |
// |              whose own viewer can't show them.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Contents.h"
#include "updraft/legacy/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// The help of the old clients: the articles in help/old as plain text, for systems whose own viewer can't show them.
class UPDRAFT_LEGACY_EXPORT HelpText
{
public:
    struct Topic
    {
        std::string name; // "get-software", as its page is called
        std::string title;
        std::string text;
    };

    struct Article
    {
        const char* name;
        const char* markdown;
    };

    static std::vector<Topic> topics();
    static int of(Contents::Tab tab); // the topic about this page of the window
    static std::string plain(std::string_view markdown);

private:
    static std::string line(std::string_view markdown); // without its marks
    static std::string upper(std::string text);
    static const Article s_articles[]; // cmake/OldHelp.cmake writes them; a null at the end
};

} // namespace updraft::legacy
