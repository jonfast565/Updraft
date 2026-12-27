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
    const Json json = key.empty() ? entry : SettingsSchema::at(entry, key);

    if (kind == Secret)
    {
        return {};
    }

    if (kind == Number)
    {
        return json.integer() ? std::to_string(*json.integer()) : std::string();
    }

    if (kind == Days)
    {
        return base::Text::join(Words::days(json), " ");
    }

    if (kind == Text || kind == Block)
    {
        return json.asString();
    }

    if (kind == Lines)
    {
        std::vector<std::string> all;

        for (const Json& one : json.array())
        {
            all.push_back(one.asString());
        }

        return base::Text::join(all, "\n");
    }

    const auto it = std::find(values.begin(), values.end(), json);
    return std::to_string(which ? which(entry) : it == values.end() ? 0 : int(it - values.begin()));
}

bool SettingPart::isSet(const Json& entry) const
{
    const Json json = key.empty() ? entry : SettingsSchema::at(entry, key);
    return kind == Secret ? LocalSettings::isKept(json) || !json.asString().empty() : !read(entry).empty();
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

    Json json;

    if (kind == Choice)
    {
        json = values.at(std::size_t(std::clamp<std::int64_t>(n, 0, std::int64_t(values.size()) - 1)));
    }
    else if (one.empty() || !problem(typed).empty())
    {
        json = Json();
    }
    else if (kind == Text || kind == Secret)
    {
        json = Json(one);
    }
    else if (kind == Number)
    {
        json = Json(n);
    }
    else
    {
        json = Json(Json::Array{});

        for (const std::string& line : base::Text::split(one, kind == Days ? ' ' : '\n'))
        {
            if (const std::string trimmed = base::Text::trimmed(line); !trimmed.empty())
            {
                json.push(trimmed);
            }
        }
    }

    if (!key.empty())
    {
        return SettingsSchema::set(entry, key, std::move(json));
    }

    *entry = !json.isNull() ? std::move(json) : kind == Lines ? Json(Json::Array{}) : Json("");
}

} // namespace updraft::settings
