// +--------------------------------------------------------------------------------------------------+
// | File:        IniReader.h                                                                         |
// | Description: Its own reader: Windows' GetPrivateProfileString reads the whole file again for     |
// |              every value.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/legacy/View.h"

#include <map>

namespace updraft::legacy
{

// Its own reader: Windows' GetPrivateProfileString reads the whole file again for every value.
class IniReader
{
public:
    explicit IniReader(std::string_view text);

    std::string text(const std::string& section, const char* key) const;

    bool flag(const std::string& section, const char* key) const { return text(section, key) == "1"; }

    int number(const std::string& section, const char* key) const
    {
        std::int64_t n = 0;

        return base::Text::toInt64(text(section, key), &n) && n >= 0 && n < 100 ? int(n) : 0;
    }

    View::Badge badge(const std::string& section, const char* key) const;

    bool has(const std::string& section) const { return m_sections.count(section) > 0; }

private:
    std::map<std::string, std::map<std::string, std::string>> m_sections;
};

} // namespace updraft::legacy
