// +--------------------------------------------------------------------------------------------------+
// | File:        Tokens.h                                                                            |
// | Description: Folders replaced by tokens, longest first.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"

#include <doctest/doctest.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace updraft;

// Folders replaced by tokens, longest first.
class Tokens
{
public:
    void add(const std::string& from, const std::string& to);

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
