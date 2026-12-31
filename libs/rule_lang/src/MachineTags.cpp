#include "updraft/rule_lang/MachineTags.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Text;

bool MachineTags::valid(std::string_view tag)
{
    const auto plain = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    };

    const auto ends = [](char c)
    {
        return c == '.' || c == '-';
    };

    return !tag.empty() && tag.size() <= kMaxTagChars && std::all_of(tag.begin(), tag.end(), plain) &&
           !ends(tag.front()) && !ends(tag.back());
}

bool MachineTags::validNote(std::string_view note)
{
    const auto control = [](char c)
    {
        return (static_cast<unsigned char>(c) < 0x20 && c != '\n') || c == 0x7f;
    };

    return Text::utf16Length(note) <= kMaxNoteChars && std::none_of(note.begin(), note.end(), control);
}

std::string MachineTags::tidy(std::string_view typed)
{
    return Text::replaceAll(Text::lower(Text::trimmed(std::string(typed))), " ", "-");
}

std::string MachineTags::fact(std::string_view tag)
{
    return std::string(kFactPrefix) + std::string(tag) + std::string(kFactSuffix);
}

bool MachineTags::read(const base::Json& list, std::vector<std::string>* out, std::string* why)
{
    const auto refuse = [&](const std::string& reason)
    {
        if (why)
        {
            *why = reason;
        }

        return false;
    };

    if (list.isNull())
    {
        return true;
    }

    if (!list.isArray())
    {
        return refuse("tags must be a list");
    }

    for (const base::Json& t : list.array())
    {
        if (!t.isString() || !valid(t.asString()))
        {
            return refuse(kTagRule);
        }

        if (std::find(out->begin(), out->end(), t.asString()) != out->end())
        {
            return refuse("each tag once");
        }

        out->push_back(t.asString());
    }

    return out->size() <= kMaxTags || refuse("at most " + std::to_string(kMaxTags) + " tags");
}

std::string MachineTags::condition(const std::vector<std::string>& anyOf)
{
    std::vector<std::string> parts;

    for (const std::string& t : anyOf)
    {
        parts.push_back(fact(t) + " == true");
    }

    return Text::join(parts, " or ");
}

} // namespace updraft::fleet
