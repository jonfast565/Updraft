// +--------------------------------------------------------------------------------------------------+
// | File:        HelpBookWriter.h                                                                    |
// | Description: Reads the help from its folder and writes a book of it into another one.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help/HelpBook.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

// Reads the help from its folder and writes a book of it into another one.
class HelpBookWriter
{
public:
    HelpBookWriter(std::filesystem::path from, std::filesystem::path to);
    bool apple(std::string* why) const;
    bool chm(std::string* why) const;
    bool winHelp(std::string* why) const;

private:
    std::optional<updraft::help::HelpBook> book(std::string* why) const;
    std::vector<std::string> pictures() const;
    bool write(const std::map<std::string, std::string>& files, std::string* why) const;
    bool copyPictures(std::string* why) const;
    std::filesystem::path m_from;
    std::filesystem::path m_to;
};
