#include "Tokens.h"

#include "support/FileInfo.h"
#include "updraft/base/Text.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <string>

using namespace updraft;

void Tokens::add(const std::string& from, const std::string& to)
{
    if (from.empty())
    {
        return;
    }

    // as written, canonical, and in Windows form (also escaped inside JSON)
    for (const std::string& p : { from, ::updraft::test::FileInfo(from).canonicalFilePath() })
    {
        if (p.empty())
        {
            continue;
        }

        m_map.emplace_back(p, to);
        m_map.emplace_back(::updraft::base::Text::replaceAll(std::string(p), std::string(1, '/'), std::string(1, '\\')),
                           to);
        m_map.emplace_back(::updraft::base::Text::replaceAll(std::string(p), std::string("/"), std::string("\\\\")),
                           to);
    }

    const auto isBefore = [](const auto& a, const auto& b)
    {
        return a.first.size() > b.first.size();
    };

    std::ranges::sort(m_map, isBefore);
}
