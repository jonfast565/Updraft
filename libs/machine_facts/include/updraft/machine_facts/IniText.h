// +--------------------------------------------------------------------------------------------------+
// | File:        IniText.h                                                                           |
// | Description: Settings files made of groups and `key=value` lines.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/Export.h"

#include <map>
#include <string>

namespace updraft::agent
{

// Settings files made of groups and `key=value` lines.
class UPDRAFT_MACHINE_FACTS_EXPORT IniText
{
public:
    using Groups = std::map<std::string, std::map<std::string, std::string>>;
    static Groups read(const std::string& text);
    static std::string with(const std::string& text, const std::string& group, const std::string& key,
                            const std::string& value); // the rest stays as it is

private:
    static std::string groupIn(const std::string& line);
    static bool remark(const std::string& line);
};

} // namespace updraft::agent
