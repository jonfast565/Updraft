#include "updraft/fleet/UserMessage.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;
using base::Text;

namespace
{

class Words
{
public:
    static std::string problem(std::string_view s, std::size_t max, bool lines, const std::string& what)
    {
        if (Text::trimmed(s).empty())
        {
            return what + " is empty";
        }

        if (Text::utf16Length(s) > max)
        {
            return what + " can have at most " + std::to_string(max) + " characters";
        }

        const bool plain =
            std::all_of(s.begin(), s.end(),
                        [lines](char c)
                        {
                            return (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) || (lines && c == '\n');
                        });
        return plain && Text::sanitizeUtf8(s) == s ? std::string() : what + " must be plain text";
    }
};

} // namespace

std::string UserMessage::titleProblem(std::string_view title)
{
    return Words::problem(title, kMaxTitle, false, "The title");
}

std::string UserMessage::textProblem(std::string_view text)
{
    return Words::problem(text, kMaxText, true, "The message");
}

bool UserMessage::read(const Json& o, UserMessage* out, std::string* why)
{
    const auto refuse = [why](std::string text)
    {
        if (why)
        {
            *why = std::move(text);
        }

        return false;
    };

    if (!o.isObject())
    {
        return refuse("message must be an object");
    }

    for (const auto& [key, v] : o.object())
    {
        if (key != "title" && key != "text" && key != "urgent")
        {
            return refuse("message: unknown field " + key);
        }
    }

    if (!o["title"].isString() || !o["text"].isString() || (o.contains("urgent") && !o["urgent"].isBool()))
    {
        return refuse("message needs a title and a text");
    }

    UserMessage m{ o["title"].asString(), o["text"].asString(), o["urgent"].asBool(false) };

    if (std::string bad = titleProblem(m.title); !bad.empty())
    {
        return refuse(std::move(bad));
    }

    if (std::string bad = textProblem(m.text); !bad.empty())
    {
        return refuse(std::move(bad));
    }

    *out = std::move(m);
    return true;
}

Json UserMessage::toJson(const UserMessage& m)
{
    Json o = Json().set("title", m.title).set("text", m.text);

    if (m.urgent)
    {
        o.set("urgent", true);
    }

    return o;
}

} // namespace updraft::fleet
