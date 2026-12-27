// +--------------------------------------------------------------------------------------------------+
// | File:        Words.h                                                                             |
// | Description: Sentences about a value, for lists and summaries.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

namespace updraft::settings
{

// Sentences about a value, for lists and summaries.
class Words
{
public:
    static std::vector<std::string> days(const base::Json& days);

    static std::string dayNames(const base::Json& list);

    static std::string upper(std::string s)
    {
        if (!s.empty() && s[0] >= 'a' && s[0] <= 'z')
        {
            s[0] = char(s[0] - 'a' + 'A');
        }

        return s;
    }

    static std::string window(const base::Json& w)
    {
        return w.size() == 0 ? "At any time"
                             : dayNames(w["days"]) + ", " + w["start"].asString() + " to " + w["end"].asString();
    }

    static std::string schedule(const base::Json& s);

    static std::string more(std::size_t count)
    {
        return count > 1 ? " and " + std::to_string(count - 1) + " more" : "";
    }
};

} // namespace updraft::settings
