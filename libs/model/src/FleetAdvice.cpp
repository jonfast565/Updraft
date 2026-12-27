#include "updraft/model/FleetAdvice.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using base::Text;

namespace
{

bool oneLine(const std::string& s, std::size_t most)
{
    const bool plain = std::none_of(s.begin(), s.end(),
                                    [](char c)
                                    {
                                        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
                                    });
    return plain && Text::sanitizeUtf8(s) == s && Text::utf16Length(s) <= most;
}

}

std::string FleetAdvice::line(const std::string& title)
{
    std::string s = Text::sanitizeUtf8(title);
    std::replace_if(
        s.begin(), s.end(),
        [](char c)
        {
            return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
        },
        ' ');
    return Text::leftUtf16(s, kMaxTitle);
}

bool FleetAdvice::validText(const std::string& text)
{
    return oneLine(text, kMaxText);
}

Json FleetAdvice::toJson() const
{
    Json list
    {
        Json::Array{}
    };

    for (const Item& i : items)
    {
        list.push(Json().set("title", i.title).set("text", i.text));
    }

    return list;
}

std::optional<FleetAdvice> FleetAdvice::read(const Json& list)
{
    if (!list.isArray() || list.size() > kMost)
    {
        return std::nullopt;
    }

    FleetAdvice out;

    for (const Json& j : list.array())
    {
        if (!j["title"].isString() || !j["text"].isString())
        {
            return std::nullopt;
        }

        Item i
        {
            j["title"].asString(),
            j["text"].asString()
        };

        if (i.title.empty() || !oneLine(i.title, kMaxTitle) || !validText(i.text))
        {
            return std::nullopt;
        }

        out.items.push_back(std::move(i));
    }

    return out;
}

} // namespace updraft
