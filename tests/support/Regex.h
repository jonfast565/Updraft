// +--------------------------------------------------------------------------------------------------+
// | File:        Regex.h                                                                             |
// | Description: An ECMAScript regular expression; match() finds the first match anywhere, as        |
// |              QRegularExpression::match did.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RegexMatch.h"
#include "RegexMatchIterator.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::test
{

// An ECMAScript regular expression; match() finds the first match anywhere, as QRegularExpression::match did.
class Regex
{
public:
    enum PatternOption
    {
        NoPatternOption = 0,
        CaseInsensitiveOption = 1
    };

    Regex() = default;

    Regex(std::string_view pattern, int options = NoPatternOption)
        : m_pattern(pattern)
    {
        try
        {
            m_re = std::regex(m_pattern, (options & CaseInsensitiveOption) ? std::regex::ECMAScript | std::regex::icase
                                                                           : std::regex::ECMAScript);
            m_valid = true;
        }
        catch (const std::regex_error&)
        {
            m_valid = false;
        }
    }

    bool isValid() const { return m_valid; }

    const std::string& pattern() const { return m_pattern; }

    RegexMatch match(const std::string& subject) const
    {
        std::smatch currentMatch;

        if (!m_valid || !std::regex_search(subject, currentMatch, m_re))
        {
            return {};
        }

        return RegexMatch(currentMatch, subject);
    }

    // Every match, left to right (QRegularExpression::globalMatch).
    RegexMatchIterator globalMatch(const std::string& subject) const
    {
        std::vector<RegexMatch> all;

        if (m_valid)
        {
            for (std::sregex_iterator it(subject.begin(), subject.end(), m_re), end; it != end; ++it)
            {
                all.emplace_back(*it, subject);
            }
        }

        return RegexMatchIterator(std::move(all));
    }

private:
    std::string m_pattern;
    std::regex m_re;
    bool m_valid = false;
};

} // namespace updraft::test
