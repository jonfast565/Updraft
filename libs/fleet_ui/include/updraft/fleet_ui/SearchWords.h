// +--------------------------------------------------------------------------------------------------+
// | File:        SearchWords.h                                                                       |
// | Description: What is typed into a search field: every word has to be somewhere, in any order.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QString>
#include <QStringList>

#include <algorithm>

namespace updraft::fleet_ui
{

// What is typed into a search field: every word has to be somewhere, in any order.
class SearchWords
{
public:
    explicit SearchWords(const QString& typed)
        : m_words(typed.split(u' ', Qt::SkipEmptyParts))
    {}

    bool in(const QString& text) const
    {
        const auto matches = [&](const QString& w)
        {
            return text.contains(w, Qt::CaseInsensitive);
        };

        return std::ranges::all_of(m_words, matches);
    }

private:
    QStringList m_words;
};

} // namespace updraft::fleet_ui
