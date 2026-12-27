// +--------------------------------------------------------------------------------------------------+
// | File:        Paths.h                                                                             |
// | Description: Prefix rewriting, longest first, so a payload inside the include root maps to the   |
// |              payload.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QString>

#include <algorithm>
#include <utility>
#include <vector>

namespace updraft::test::corpus
{

// Prefix rewriting, longest first, so a payload inside the include root maps to the payload.
class Paths
{
public:
    void add(const QString& from, const QString& to)
    {
        if (!from.isEmpty())
        {
            m_map.emplace_back(from, to);
        }

        const auto isBefore = [](const auto& a, const auto& b)
        {
            return a.first.size() > b.first.size();
        };

        std::ranges::sort(m_map, isBefore);
    }

    QString apply(QString s) const
    {
        for (const auto& [from, to] : m_map)
        {
            s.replace(from, to);
        }

        return s;
    }

private:
    std::vector<std::pair<QString, QString>> m_map;
};

} // namespace updraft::test::corpus
