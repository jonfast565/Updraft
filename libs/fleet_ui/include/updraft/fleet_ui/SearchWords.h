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
        return std::all_of(m_words.begin(), m_words.end(),
                           [&](const QString& w)
                           {
                               return text.contains(w, Qt::CaseInsensitive);
                           });
    }

private:
    QStringList m_words;
};

} // namespace updraft::fleet_ui
