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

    const auto o = with(about(c), c.sealedScript);

    if (!o.text)
    {
        return refuse(o.mine ? "it does not belong to this command, or was changed" : "it is sealed to other keys");
    }

    const auto json = Json::parse(*o.text);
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
    auto script = open(
        *c,
        [&](std::string_view about, std::string_view letter)
        {
            auto o = with(about, letter);
            opened = o.text.has_value();
            return o;
        },
        why);

    if (!script)
    {
        return opened ? "script" : "sealed-key";
    }

    c->script = std::move(*script);
    return {};
}

} // namespace updraft::fleet
