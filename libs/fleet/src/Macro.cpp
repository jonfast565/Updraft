#include "updraft/fleet/Macro.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace updraft::fleet
{

using base::Json;
using Kind = MacroStep::Kind;

namespace
{

int codePoints(std::string_view utf8)
{
    return int(std::count_if(utf8.begin(), utf8.end(),
                             [](char c)
                             {
                                 return (static_cast<unsigned char>(c) & 0xC0) != 0x80;
                             }));
}

// Reads one macro. Each function returns false with the reason in m_why.
class Reader
{
public:
    explicit Reader(std::string* why)
        : m_why(why)
    {}

    bool read(const Json& o, Macro* out)
    {
        if (!o.isObject())
        {
            return fail("a macro must be an object");
        }

        if (!known(o, { "name", "display", "repeat", "steps" }))
        {
            return fail("a macro has only name, display, repeat and steps");
        }

        Macro m;

        if (!name(o["name"], &m.name))
        {
            return false;
        }

        if (!whole(o, "display", Number::Display, 0, &m.display))
        {
            return fail("display must be 0 to 15");
        }

        if (!whole(o, "repeat", Number::Repeat, 1, &m.repeat))
        {
            return fail("repeat must be 1 to 1000");
        }

        const Json& steps = o["steps"];

        if (!steps.isArray() || steps.size() == 0)
        {
            return fail("steps must be a list with at least one step");
        }

        if (steps.size() > Macro::kMaxSteps)
        {
            return fail("a macro can have at most 2000 steps");
        }

        for (std::size_t i = 0; i < steps.size(); ++i)
        {
            MacroStep s;

            if (!step(steps[i], &s))
            {
                return fail(at(i) + m_reason);
            }

            m.steps.push_back(std::move(s));
        }

        if (const auto wrong = Macro::heldWrongly(m.steps))
        {
            return fail(at(wrong->step) + wrong->why);
        }

        if (m.durationMs() > Macro::kMaxMs)
        {
            return fail("a macro can run for at most 10 minutes, repeats included");
        }

        *out = std::move(m);
        return true;
    }

    bool step(const Json& o, MacroStep* s)
    {
        if (!o.isObject())
        {
            return fail("must be an object");
        }

        for (const Verb& v : verbs())
        {
            if (!o.contains(v.name))
            {
                continue;
            }

            if (!known(o, { v.name, v.extra }))
            {
                return fail(std::string("a ") + v.name + " step has an unknown field");
            }

            s->kind = v.kind;
            return (this->*v.read)(o, s);
        }

        return fail("unknown step");
    }

private:
    using Number = Macro::Number;
    using StepFn = bool (Reader::*)(const Json&, MacroStep*);

    struct Verb
    {
        const char* name;
        Kind kind;
        StepFn read;
        const char* extra;
    }; // extra: the one more field it may have

    static const std::vector<Verb>& verbs()
    {
        static const std::vector<Verb> table
        {
            {
                "move",
                Kind::Move,
                &Reader::move,
                "ms"
            },
            {
                "click",
                Kind::Click,
                &Reader::click,
                "count"
            },
            {
                "wait",
                Kind::Wait,
                &Reader::wait,
                ""
            },
            {
                "key",
                Kind::Key,
                &Reader::key,
                ""
            },
            {
                "text",
                Kind::Text,
                &Reader::text,
                ""
            },
            {
                "press",
                Kind::Press,
                &Reader::hold,
                ""
            },
            {
                "release",
                Kind::Release,
                &Reader::hold,
                ""
            },
            {
                "scroll",
                Kind::Scroll,
                &Reader::scroll,
                ""
            },
            {
                "drag",
                Kind::Drag,
                &Reader::drag,
                "ms"
            },
        };

        return table;
    }

    bool fail(std::string why)
    {
        if (m_why)
        {
            *m_why = why;
        }

        m_reason = std::move(why);
        return false;
    }

    static bool known(const Json& o, const std::set<std::string_view>& keys)
    {
        return std::all_of(o.object().begin(), o.object().end(),
                           [&](const auto& e)
                           {
                               return !e.first.empty() && keys.contains(e.first);
                           });
    }

    static std::string at(std::size_t step) { return "step " + std::to_string(step + 1) + ": "; }

    static bool whole(const Json& o, const char* key, Number which, int def, int* out)
    {
        *out = def;

        if (!o.contains(key))
        {
            return true;
        }

        const auto n = o[key].integer();

        if (!n || !Macro::range(which).holds(double(*n)))
        {
            return false;
        }

        *out = int(*n);
        return true;
    }

    bool name(const Json& v, std::string* out)
    {
        *out = v.asString();
        return (v.isString() && Macro::goodName(*out)) || fail("name must be one line of 1 to 80 characters");
    }

    static bool point(const Json& v, double* x, double* y)
    {
        if (!v.isArray() || v.size() != 2 || !v[0].isNumber() || !v[1].isNumber())
        {
            return false;
        }

        *x = v[0].asNumber();
        *y = v[1].asNumber();
        const Macro::Range r = Macro::range(Number::Position);
        return r.holds(*x) && r.holds(*y);
    }

    bool time(const Json& o, int* ms)
    {
        return whole(o, "ms", Number::Duration, 0, ms) || fail("ms must be 0 to 60000");
    }

    bool move(const Json& o, MacroStep* s)
    {
        return (point(o["move"], &s->x, &s->y) || fail("move must be [x, y] with both from 0 to 1")) && time(o, &s->ms);
    }

    bool drag(const Json& o, MacroStep* s)
    {
        const Json& v = o["drag"];
        if (!v.isArray() || v.size() != 2 || !point(v[0], &s->x, &s->y) || !point(v[1], &s->toX, &s->toY))
        {
            return fail("drag must be [[x, y], [x, y]] with all from 0 to 1");
        }

        return time(o, &s->ms);
    }

    bool click(const Json& o, MacroStep* s)
    {
        const auto b = Keys::button(o["click"].asString());

        if (!b)
        {
            return fail("click must be left, right, middle, back or forward");
        }

        s->button = *b;
        return whole(o, "count", Number::Clicks, 1, &s->count) || fail("count must be 1 to 3");
    }

    bool wait(const Json& o, MacroStep* s)
    {
        return whole(o, "wait", Number::Wait, 0, &s->ms) || fail("wait must be 0 to 600000 ms");
    }

    bool key(const Json& o, MacroStep* s)
    {
        const auto c = KeyCombo::parse(o["key"].asString());

        if (!c)
        {
            return fail("unknown key \"" + shown(o["key"].asString()) + "\"");
        }

        s->keys = *c;
        return true;
    }

    bool hold(const Json& o, MacroStep* s)
    {
        const std::string& n = o[s->kind == Kind::Press ? "press" : "release"].asString();
        const auto u = Keys::usage(n);

        if (!u)
        {
            return fail("unknown key \"" + shown(n) + "\"");
        }

        s->keys.key = *u;
        return true;
    }

    bool text(const Json& o, MacroStep* s)
    {
        const Json& v = o["text"];
        s->text = v.asString();

        if (!v.isString() || !Macro::goodText(s->text))
        {
            return fail("text must be 1 to 2000 characters without control characters");
        }

        return true;
    }

    bool scroll(const Json& o, MacroStep* s)
    {
        const Json& v = o["scroll"];
        const auto dx = v[0].integer(), dy = v[1].integer();

        const Macro::Range r = Macro::range(Number::Lines);
        if (!v.isArray() || v.size() != 2 || !dx || !dy || !r.holds(double(*dx)) || !r.holds(double(*dy)))
        {
            return fail("scroll must be [x, y] in whole lines from -100 to 100");
        }

        s->dx = int(*dx);
        s->dy = int(*dy);
        return true;
    }

    static std::string shown(const std::string& s) { return base::Text::leftUtf16(s, 40); }

    std::string* m_why;
    std::string m_reason;
};

Json pointJson(double x, double y)
{
    Json p = Json::Array{};
    return p.push(x).push(y);
}

Json stepJson(const MacroStep& s)
{
    Json o;

    switch (s.kind)
    {
    case Kind::Move:
        o.set("move", pointJson(s.x, s.y));
        break;
    case Kind::Click:
        o.set("click", Keys::buttonName(s.button));
        break;
    case Kind::Wait:
        return o.set("wait", s.ms);
    case Kind::Key:
        return o.set("key", s.keys.text());
    case Kind::Text:
        return o.set("text", s.text);
    case Kind::Press:
        return o.set("press", Keys::name(s.keys.key));
    case Kind::Release:
        return o.set("release", Keys::name(s.keys.key));
    case Kind::Scroll:
        return o.set("scroll", Json(Json::Array{}).push(s.dx).push(s.dy));
    case Kind::Drag:
        o.set("drag", Json(Json::Array{}).push(pointJson(s.x, s.y)).push(pointJson(s.toX, s.toY)));
        break;
    }

    if (s.kind == Kind::Click && s.count != 1)
    {
        o.set("count", s.count);
    }

    if (s.kind != Kind::Click && s.ms != 0)
    {
        o.set("ms", s.ms);
    }

    return o;
}

} // namespace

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
    return n >= 1 && n <= 80 &&
           std::all_of(name.begin(), name.end(),
                       [](char c)
                       {
                           return static_cast<unsigned char>(c) >= 0x20 && c != 0x7F;
                       });
}

bool Macro::goodText(std::string_view text)
{
    const int n = codePoints(text);
    return n >= 1 && n <= int(kMaxText) &&
           std::all_of(text.begin(), text.end(),
                       [](char c)
                       {
                           return (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) || c == '\n' || c == '\t';
                       });
}

std::string Macro::stepProblem(const MacroStep& s)
{
    std::string why;
    MacroStep back;
    return Reader(&why).step(stepJson(s), &back) ? std::string() : why;
}

// One pass must release every key it presses, so nothing is held when it repeats or ends.
std::optional<Macro::Fault> Macro::heldWrongly(const std::vector<MacroStep>& steps)
{
    std::map<std::uint16_t, std::size_t> held; // and the step that pressed it

    for (std::size_t i = 0; i < steps.size(); ++i)
    {
        const MacroStep& s = steps[i];
        const std::uint16_t key = s.keys.key;

        if (s.kind == Kind::Press && !held.emplace(key, i).second)
        {
            return Fault
            {
                i,
                Keys::name(key) + " is already pressed"
            };
        }

        if (s.kind == Kind::Release && held.erase(key) == 0)
        {
            return Fault
            {
                i,
                Keys::name(key) + " is not pressed"
            };
        }

        if (s.kind == Kind::Key && held.contains(key))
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

int MacroStep::durationMs() const
{
    switch (kind)
    {
    case Kind::Move:
    case Kind::Wait:
        return ms;
    case Kind::Drag:
        return ms + 2 * Macro::kDragHoldMs;
    case Kind::Click:
        return count * Macro::kHoldMs + (count - 1) * Macro::kGapMs;
    case Kind::Key:
        return Macro::kKeyMs;
    case Kind::Text:
        return codePoints(text) * Macro::kCharMs;
    case Kind::Press:
    case Kind::Release:
    case Kind::Scroll:
        return Macro::kTapMs;
    }

    return 0;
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
        n += codePoints(s.text);
    }

    return n;
}

bool Macro::read(const Json& o, Macro* out, std::string* why)
{
    return Reader(why).read(o, out);
}

std::optional<Macro> Macro::parse(std::string_view json, std::string* why)
{
    std::string e;
    const auto doc = Json::parse(json, &e);

    if (!doc)
    {
        if (why)
        {
            *why = "not valid JSON: " + e;
        }

        return std::nullopt;
    }

    Macro m;

    if (!read(*doc, &m, why))
    {
        return std::nullopt;
    }

    return m;
}

Json Macro::toJson(const Macro& m)
{
    Json steps = Json::Array{};

    for (const MacroStep& s : m.steps)
    {
        steps.push(stepJson(s));
    }

    Json o;
    return o.set("name", m.name).set("display", m.display).set("repeat", m.repeat).set("steps", std::move(steps));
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
