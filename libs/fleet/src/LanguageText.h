// +--------------------------------------------------------------------------------------------------+
// | File:        LanguageText.h                                                                      |
// | Description: Looks up a text in the lists of the script language definitions.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

class LanguageText
{
public:
    static bool has(const std::vector<std::string>& v, std::string_view x)
    {
        return std::find(v.begin(), v.end(), x) != v.end();
    }
};

} // namespace updraft::fleet
