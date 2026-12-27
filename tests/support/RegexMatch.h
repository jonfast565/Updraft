// +--------------------------------------------------------------------------------------------------+
// | File:        RegexMatch.h                                                                        |
// | Description: The result of a regular expression search, read like QRegularExpressionMatch.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <regex>
#include <string>
#include <vector>

namespace updraft::test
{

class RegexMatch
{
public:
    RegexMatch() = default;

    RegexMatch(std::smatch m, std::string subject)
        : m_subject(std::move(subject)),
          m_found(!m.empty())
    {
        for (const auto& g : m)
        {
            m_groups.push_back(g.matched ? g.str() : std::string());
        }
    }

    bool hasMatch() const { return m_found; }

    std::string captured(int n = 0) const
    {
        return n >= 0 && std::size_t(n) < m_groups.size() ? m_groups[std::size_t(n)] : std::string();
    }

    int lastCapturedIndex() const { return int(m_groups.size()) - 1; }

private:
    std::string m_subject;
    std::vector<std::string> m_groups;
    bool m_found = false;
};

} // namespace updraft::test
