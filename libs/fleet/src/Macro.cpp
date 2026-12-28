#include "updraft/fleet/Macro.h"

#include "MacroReader.h"
#include "MacroText.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Keys.h"
#include "updraft/fleet/MacroStep.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace updraft::fleet
{

using base::Json;
using Kind = MacroStep::Kind;

Json Macro::pointJson(double x, double y)
{
    Json array = Json::Array{};

    return array.push(x).push(y);
}

Json Macro::stepJson(const MacroStep& s)
{
    Json json;

    switch (s.kind)
    {
    case Kind::Move:
        json.set("move", pointJson(s.x, s.y));
        break;
    case Kind::Click:
        json.set("click", Keys::buttonName(s.button));
        break;
    case Kind::Wait:
        return json.set("wait", s.ms);
    case Kind::Key:
        return json.set("key", s.keys.text());
    case Kind::Text:
        return json.set("text", s.text);
    case Kind::Press:
        return json.set("press", Keys::name(s.keys.key));
    case Kind::Release:
        return json.set("release", Keys::name(s.keys.key));
    case Kind::Scroll:
        return json.set("scroll", Json(Json::Array{}).push(s.dx).push(s.dy));
    case Kind::Drag:
        json.set("drag", Json(Json::Array{}).push(pointJson(s.x, s.y)).push(pointJson(s.toX, s.toY)));
        break;
    }

    if (s.kind == Kind::Click && s.count != 1)
    {
        json.set("count", s.count);
    }

    if (s.kind != Kind::Click && s.ms != 0)
    {
        json.set("ms", s.ms);
    }

    return json;
}

bool Macro::Range::holds(double v) const
{
    return v >= low && v <= high && (!whole || v == std::floor(v));
}

Macro::Range Macro::range(Number n)
{
    switch (n)
    {
    case Number::Display:
        return { 0, 15 };
    case Number::Repeat:
        return { 1, double(kMaxRepeat) };
    case Number::Position:
        return { 0, 1, false };
    case Number::Duration:
        return { 0, 60000 };
    case Number::Wait:
        return { 0, double(kMaxMs) };
    case Number::Clicks:
        return { 1, 3 };
    case Number::Lines:
        return { -100, 100 };
    }

    return {};
}

bool Macro::goodName(std::string_view name)
{
    const std::size_t n = base::Text::utf16Length(name);

    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) >= 0x20 && c != 0x7F;
    };

    return n >= 1 && n <= 80 && std::all_of(name.begin(), name.end(), matches);
}

bool Macro::goodText(std::string_view text)
{
    const int n = MacroText::codePoints(text);

    const auto matches = [](char c)
    {
        return (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) || c == '\n' || c == '\t';
    };

    return n >= 1 && n <= int(kMaxText) && std::all_of(text.begin(), text.end(), matches);
}

std::string Macro::stepProblem(const MacroStep& s)
{
    std::string why;
    MacroStep back;

    return MacroReader(&why).step(stepJson(s), &back) ? std::string() : why;
}

// One pass must release every key it presses, so nothing is held when it repeats or ends.
std::optional<Macro::Fault> Macro::heldWrongly(const std::vector<MacroStep>& steps)
{
    std::map<std::uint16_t, std::size_t> held; // and the step that pressed it

    for (std::size_t i = 0; i < steps.size(); ++i)
    {
        const MacroStep& step = steps[i];
        const std::uint16_t key = step.keys.key;

        if (step.kind == Kind::Press && !held.emplace(key, i).second)
        {
            return Fault
            {
                i,
                Keys::name(key) + " is already pressed"
            };
        }

        if (step.kind == Kind::Release && held.erase(key) == 0)
        {
            return Fault
            {
                i,
                Keys::name(key) + " is not pressed"
            };
        }

        if (step.kind == Kind::Key && held.contains(key))
        {
            return Fault
            {
                i,
                Keys::name(key) + " is already pressed"
            };
        }
    }

    if (held.empty())
    {
        return std::nullopt;
    }

    return Fault
    {
        held.begin()->second,
        Keys::name(held.begin()->first) + " is pressed but never released"
    };
}

std::int64_t Macro::durationMs() const
{
    std::int64_t one = 0;

    for (const MacroStep& s : steps)
    {
        one += s.durationMs();
    }

    return one * repeat;
}

int Macro::characters() const
{
    int n = 0;

    for (const MacroStep& s : steps)
    {
        n += MacroText::codePoints(s.text);
    }

    return n;
}

bool Macro::read(const Json& o, Macro* out, std::string* why)
{
    return MacroReader(why).read(o, out);
}

std::optional<Macro> Macro::parse(std::string_view json, std::string* why)
{
    std::string text;
    const auto doc = Json::parse(json, &text);

    if (!doc)
    {
        if (why)
        {
            *why = "not valid JSON: " + text;
        }

        return std::nullopt;
    }

    Macro macro;

    if (!read(*doc, &macro, why))
    {
        return std::nullopt;
    }

    return macro;
}

Json Macro::toJson(const Macro& m)
{
    Json steps = Json::Array{};

    for (const MacroStep& s : m.steps)
    {
        steps.push(stepJson(s));
    }

    Json json;

    return json.set("name", m.name).set("display", m.display).set("repeat", m.repeat).set("steps", std::move(steps));
}

std::string Macro::pretty(const Macro& m)
{
    std::string out = "{\"name\": " + Json(m.name).dump() + ", \"display\": " + std::to_string(m.display) +
                      ", \"repeat\": " + std::to_string(m.repeat) + ", \"steps\": [\n";

    for (std::size_t i = 0; i < m.steps.size(); ++i)
    {
        out += "  " + stepJson(m.steps[i]).dump() + (i + 1 < m.steps.size() ? ",\n" : "\n");
    }

    return out + "]}\n";
}

} // namespace updraft::fleet
