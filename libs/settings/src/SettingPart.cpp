#include "updraft/settings/SettingPart.h"

#include "updraft/base/Text.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/settings/LocalSettings.h"
#include "Words.h"

#include <algorithm>

namespace updraft::settings
{

using base::Text;

std::string SettingPart::read(const Json& entry) const
{
    const Json v = key.empty() ? entry : SettingsSchema::at(entry, key);

    if (kind == Secret)
    {
        return {};
    }

    if (kind == Number)
    {
        return v.integer() ? std::to_string(*v.integer()) : std::string();
    }

    if (kind == Days)
    {
        return base::Text::join(Words::days(v), " ");
    }

    if (kind == Text || kind == Block)
    {
        return v.asString();
    }

    if (kind == Lines)
    {
        std::vector<std::string> all;

        for (const Json& one : v.array())
        {
            all.push_back(one.asString());
        }

        return base::Text::join(all, "\n");
    }

    const auto it = std::find(values.begin(), values.end(), v);
    return std::to_string(which ? which(entry) : it == values.end() ? 0 : int(it - values.begin()));
}

bool SettingPart::isSet(const Json& entry) const
{
    const Json v = key.empty() ? entry : SettingsSchema::at(entry, key);
    return kind == Secret ? LocalSettings::isKept(v) || !v.asString().empty() : !read(entry).empty();
}

std::string SettingPart::problem(const std::string& typed) const
{
    const std::string whole = base::Text::trimmed(typed);
    if (kind == Number && !whole.empty())
    {
        std::int64_t n = 0;
        return base::Text::toInt64(whole, &n) && n >= least && n <= most
                   ? std::string()
                   : "A number from " + std::to_string(least) + " to " + std::to_string(most) + ".";
    }

    if (check && kind == Block)
    {
        return check(typed);
    }

    if (!check || (kind != Text && kind != Lines && kind != Secret))
    {
        return {};
    }

    for (const std::string& line : base::Text::split(typed, '\n'))
    {
        if (const std::string one = base::Text::trimmed(line); !one.empty())
        {
            if (const std::string why = check(one); !why.empty())
            {
                return why;
            }
        }
    }

    return {};
}

void SettingPart::write(Json* entry, const std::string& typed) const
{
    const std::string one = base::Text::trimmed(typed);
    std::int64_t n = 0;

    if (kind == Choice || kind == Number)
    {
        base::Text::toInt64(one, &n);
    }

    if (pick)
    {
        return pick(entry, int(n));
    }

    if (kind == Secret && one.empty())
    {
        return;
    }

    if (kind == Block)
    {
        return SettingsSchema::set(entry, key, problem(typed).empty() ? Json(typed) : Json(""));
    }

    Json v;

    if (kind == Choice)
    {
        v = values.at(std::size_t(std::clamp<std::int64_t>(n, 0, std::int64_t(values.size()) - 1)));
    }
    else if (one.empty() || !problem(typed).empty())
    {
        v = Json();
    }
    else if (kind == Text || kind == Secret)
    {
        v = Json(one);
    }
    else if (kind == Number)
    {
        v = Json(n);
    }
    else
    {
        v = Json(Json::Array{});

        for (const std::string& line : base::Text::split(one, kind == Days ? ' ' : '\n'))
        {
            if (const std::string l = base::Text::trimmed(line); !l.empty())
            {
                v.push(l);
            }
        }
    }

    if (!key.empty())
    {
        return SettingsSchema::set(entry, key, std::move(v));
    }

    *entry = !v.isNull() ? std::move(v) : kind == Lines ? Json(Json::Array{}) : Json("");
}

} // namespace updraft::settings
