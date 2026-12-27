#include "updraft/results/ValueTable.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::results
{

using base::Json;

std::optional<ValueTable> ValueTable::of(const Report& r, const std::vector<std::size_t>& which, const TextStore& texts)
{
    std::vector<std::pair<std::size_t, std::string>> lines;
    std::vector<Json> objects;

    for (const std::size_t i : which)
    {
        const Row& row = r.rows[i];

        if (!row.ran())
        {
            continue;
        }

        if ((row.text != Row::Text::Complete && row.text != Row::Text::ServerOpened &&
             (row.text != Row::Text::Unproven || row.part)) ||
            !row.err.empty() || texts.size(row.out) > std::int64_t(kMaxValue))
        {
            return std::nullopt;
        }

        std::string text = base::Text::trimmed(texts.text(row.out, kMaxValue));

        const auto doc = !text.empty() && text.front() == '{' ? Json::parse(text) : std::nullopt;
        if (doc && doc->isObject())
        {
            objects.push_back(*doc);
        }
        else if (text.empty() || text.find('\n') != std::string::npos)
        {
            return std::nullopt;
        }

        lines.emplace_back(i, std::move(text));
    }

    if (lines.empty() || (!objects.empty() && objects.size() != lines.size()))
    {
        return std::nullopt;
    }

    ValueTable t;

    if (objects.empty())
    {
        t.columns = { "Value" };

        for (auto& [i, text] : lines)
        {
            t.entries.push_back({ i, { std::move(text) } });
        }

        return t;
    }

    for (const Json& o : objects)
    {
        for (const auto& [key, v] : o.object())
        {
            if (std::find(t.columns.begin(), t.columns.end(), key) == t.columns.end())
            {
                t.columns.push_back(key);
            }
        }
    }

    if (t.columns.empty() || t.columns.size() > kMaxColumns)
    {
        return std::nullopt;
    }

    for (std::size_t n = 0; n < lines.size(); ++n)
    {
        Entry e
        {
            lines[n].first,
            {}
        };

        for (const std::string& c : t.columns)
        {
            const Json& v = objects[n][c];
            e.values.push_back(v.isNull() && !objects[n].contains(c) ? std::string()
                               : v.isString()                        ? v.asString()
                                                                     : v.dump());
        }

        t.entries.push_back(std::move(e));
    }

    return t;
}

} // namespace updraft::results
