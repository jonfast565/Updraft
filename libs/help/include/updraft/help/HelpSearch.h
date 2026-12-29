// +--------------------------------------------------------------------------------------------------+
// | File:        HelpSearch.h                                                                        |
// | Description: Finds the articles that have every word somebody typed: the title counts most, then |
// |              headings, then the text.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help/Export.h"
#include "updraft/help/HelpBook.h"
#include "updraft/help/HelpHit.h"

namespace updraft::help
{

// Finds the articles that have every word somebody typed: the title counts most, then headings, then the text.
class UPDRAFT_HELP_EXPORT HelpSearch
{
public:
    static std::vector<HelpHit> find(const HelpBook& book, std::string_view words); // the best first; none for no words
    static std::string plain(std::string_view markdownLine);                        // without its marks

private:
    static HelpHit look(const HelpTopic& topic, const std::vector<std::string>& words);
    static int count(std::string_view text, std::string_view word);
};

} // namespace updraft::help
