// +--------------------------------------------------------------------------------------------------+
// | File:        IniText.h                                                                           |
// | Description: An INI file edited line by line (WriteINIStr, ReadINIStr, DeleteINIStr): comments,  |
// |              order, blank lines and the file's line ending stay as they were.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::uds
{

// An INI file edited line by line (WriteINIStr, ReadINIStr, DeleteINIStr): comments, order, blank lines and the
// file's line ending stay as they were. Section and key names match ignoring case.
class UPDRAFT_UDS_RUNTIME_EXPORT IniText
{
public:
    static IniText parse(std::string_view text);
    std::string serialize() const;

    void set(const std::string& section, const std::string& key, const std::string& value);
    bool remove(const std::string& section, const std::string& key);
    std::optional<std::string> get(const std::string& section, const std::string& key) const;

private:
    static bool header(const std::string& line, std::string* name);
    static bool sameName(const std::string& a, const std::string& b);
    std::pair<int, int> section(const std::string& name) const; // body lines [begin, end); begin -1 if absent
    int findKey(int begin, int end, const std::string& key) const;

    std::vector<std::string> m_lines;
    std::string m_eol = "\n";
};

} // namespace updraft::uds
