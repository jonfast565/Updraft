// +--------------------------------------------------------------------------------------------------+
// | File:        Paths.h                                                                             |
// | Description: Prefix rewriting, longest first, so a payload inside the include root maps to the   |
// |              payload.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace updraft::test::corpus
{

// Prefix rewriting, longest first, so a payload inside the include root maps to the payload.
class Paths
{
public:
    void add(const std::string& from, const std::string& to)
    {
        if (!from.empty())
        {
            m_map.emplace_back(from, to);
        }

        const auto isBefore = [](const auto& a, const auto& b)
        {
            return a.first.size() > b.first.size();
        };

        std::ranges::sort(m_map, isBefore);
    }

    std::string apply(std::string s) const
    {
        for (const auto& [from, to] : m_map)
        {
            s = ::updraft::base::Text::replaceAll(s, from, to);
        }

        return s;
    }

private:
    std::vector<std::pair<std::string, std::string>> m_map;
};

} // namespace updraft::test::corpus
