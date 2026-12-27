// +--------------------------------------------------------------------------------------------------+
// | File:        RegexMatchIterator.h                                                                |
// | Description: Steps through all matches of a regular expression in a text, one after the other.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RegexMatch.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace updraft::test
{

class RegexMatchIterator
{
public:
    explicit RegexMatchIterator(std::vector<RegexMatch> all)
        : m_all(std::move(all))
    {}

    bool hasNext() const { return m_at < m_all.size(); }

    RegexMatch next() { return m_all[m_at++]; }

private:
    std::vector<RegexMatch> m_all;
    std::size_t m_at = 0;
};

} // namespace updraft::test
