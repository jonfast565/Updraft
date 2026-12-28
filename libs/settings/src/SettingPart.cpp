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
        std::int64_t number = 0;

        return base::Text::toInt64(whole, &number) && number >= least && number <= most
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

    for (const std::string& line : filledIn(typed, '\n'))
    {
        if (const std::string why = check(line); !why.empty())
        {
            return why;
        }
    }

    return {};
}

std::vector<std::string> SettingPart::filledIn(const std::string& text, char separator)
{
    std::vector<std::string> all;

    for (const std::string& piece : base::Text::split(text, separator))
    {
        if (std::string trimmed = base::Text::trimmed(piece); !trimmed.empty())
        {
            all.push_back(std::move(trimmed));
        }
    }

    return all;
}

void SettingPart::write(Json* entry, const std::string& typed) const
{
    const std::string one = base::Text::trimmed(typed);
    std::int64_t number = 0;

    if (kind == Choice || kind == Number)
    {
        base::Text::toInt64(one, &number);
    }

    if (pick)
    {
        return pick(entry, int(number));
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
        json = values.at(std::size_t(std::clamp<std::int64_t>(number, 0, std::int64_t(values.size()) - 1)));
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
        json = Json(number);
    }
    else
    {
        json = Json(Json::Array{});

        for (const std::string& line : filledIn(one, kind == Days ? ' ' : '\n'))
        {
            json.push(line);
        }
    }

    if (!key.empty())
    {
        return SettingsSchema::set(entry, key, std::move(json));
    }

    *entry = !json.isNull() ? std::move(json) : kind == Lines ? Json(Json::Array{}) : Json("");
}

} // namespace updraft::settings
