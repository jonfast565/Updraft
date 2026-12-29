// +--------------------------------------------------------------------------------------------------+
// | File:        MsiTexts.h                                                                          |
// | Description: The names in an .msi. wixl writes them in Windows-1252 and crashes on others, so it |
// |              is given placeholders, and the real names go into the finished tables as UTF-8.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <map>
#include <string>

namespace updraft::installers
{

// The names in an .msi. wixl writes them in Windows-1252 and crashes on others, so it is given placeholders, and the
// real names go into the finished tables as UTF-8.
class MsiTexts
{
public:
    std::string holder(const std::string& text); // what stands for it; the same for the same text
    std::string named(const std::string& name);  // the same for a file or folder, which also needs a short name

    std::string fill(const std::string& table) const; // a table as "msiinfo export" writes it

private:
    std::string add(const std::string& text);
    static std::string shortName(std::size_t number, const std::string& name);

    std::map<std::string, std::string> m_holders; // by text
    std::map<std::string, std::string> m_texts;   // by holder
};

} // namespace updraft::installers
