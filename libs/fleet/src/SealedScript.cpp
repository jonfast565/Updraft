#include "updraft/fleet/SealedScript.h"

#include "updraft/base/Json.h"

namespace updraft::fleet
{

using base::Json;

std::optional<Script> SealedScript::open(const Command& c, const Open& with, std::string* why)
{
    const auto refuse = [why](const std::string& text)
    {
        if (why)
        {
            *why = text;
        }

        return std::nullopt;
    };

    const auto one = with(about(c), c.sealedScript);

    if (!one.text)
    {
        return refuse(one.mine ? "it does not belong to this command, or was changed" : "it is sealed to other keys");
    }

    const auto json = Json::parse(*one.text);
    Script out;

    if (!json)
    {
        return refuse("it is not a script");
    }

    if (!Script::read(*json, &out, why))
    {
        return std::nullopt;
    }

    return out;
}

std::string SealedScript::openIn(Command* c, const Open& with, std::string* why)
{
    if (c->action != CommandAction::RunScript)
    {
        return {};
    }

    if (c->sealedScript.empty())
    {
        return "clear-text";
    }

    bool opened = false;

    const auto openLetter = [&](std::string_view about, std::string_view letter)
    {
        auto one = with(about, letter);

        opened = one.text.has_value();
        return one;
    };

    auto script = open(*c, openLetter, why);

    if (!script)
    {
        return opened ? "script" : "sealed-key";
    }

    c->script = std::move(*script);
    return {};
}

} // namespace updraft::fleet
