// +--------------------------------------------------------------------------------------------------+
// | File:        ChmProject.h                                                                        |
// | Description: What the compiler of Updraft.chm needs beside the pages: the project, the contents  |
// |              and the index.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help_book/WebBook.h"

namespace updraft::help_book
{

// What the compiler of Updraft.chm needs beside the pages: the project, the contents and the index.
class UPDRAFT_HELP_BOOK_EXPORT ChmProject
{
public:
    static constexpr const char* kProject = "Updraft.hhp";

    static WebBook::Files files(const help::HelpBook& book, const WebBook::Files& pages,
                                const std::vector<std::string>& pictures);

private:
    static std::string entry(std::string_view title, std::string_view file);
    static std::string contents(const help::HelpBook& book);
    static std::string index(const help::HelpBook& book);
};

} // namespace updraft::help_book
