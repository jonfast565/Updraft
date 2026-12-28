#include "MacroReader.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/Keys.h"
#include "updraft/fleet/Macro.h"
#include "updraft/fleet/MacroStep.h"

#include <cmath>

namespace updraft::fleet
{

bool MacroReader::read(const base::Json& o, Macro* out)
{
    if (!o.isObject())
    {
        return fail("a macro must be an object");
    }

    if (!known(o, { "name", "display", "repeat", "steps" }))
    {
        return fail("a macro has only name, display, repeat and steps");
    }

    Macro macro;

    if (!name(o["name"], &macro.name))
    {
        return false;
    }

    if (!whole(o, "display", Number::Display, 0, &macro.display))
    {
        return fail("display must be 0 to 15");
    }

    if (!whole(o, "repeat", Number::Repeat, 1, &macro.repeat))
    {
        return fail("repeat must be 1 to 1000");
    }

    const base::Json& steps = o["steps"];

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
        MacroStep macroStep;

        if (!step(steps[i], &macroStep))
        {
            return fail(at(i) + m_reason);
        }

        macro.steps.push_back(std::move(macroStep));
    }

    if (const auto wrong = Macro::heldWrongly(macro.steps))
    {
        return fail(at(wrong->step) + wrong->why);
    }

    if (macro.durationMs() > Macro::kMaxMs)
    {
        return fail("a macro can run for at most 10 minutes, repeats included");
    }

    *out = std::move(macro);

    return true;
}

bool MacroReader::step(const base::Json& o, MacroStep* s)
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

const std::vector<MacroReader::Verb>& MacroReader::verbs()
{
    static const std::vector<Verb> table
    {
        {
            "move",
            Kind::Move,
            &MacroReader::move,
            "ms"
        },
        {
            "click",
            Kind::Click,
            &MacroReader::click,
            "count"
        },
        {
            "wait",
            Kind::Wait,
            &MacroReader::wait,
            ""
        },
        {
            "key",
            Kind::Key,
            &MacroReader::key,
            ""
        },
        {
            "text",
            Kind::Text,
            &MacroReader::text,
            ""
        },
        {
            "press",
            Kind::Press,
            &MacroReader::hold,
            ""
        },
        {
            "release",
            Kind::Release,
            &MacroReader::hold,
            ""
        },
        {
            "scroll",
            Kind::Scroll,
            &MacroReader::scroll,
            ""
        },
        {
            "drag",
            Kind::Drag,
            &MacroReader::drag,
            "ms"
        },
    };

    return table;
}

bool MacroReader::fail(std::string why)
{
    if (m_why)
    {
        *m_why = why;
    }

    m_reason = std::move(why);
    return false;
}

bool MacroReader::whole(const base::Json& o, const char* key, Number which, int def, int* out)
{
    *out = def;

    if (!o.contains(key))
    {
        return true;
    }

    const auto one = o[key].integer();

    if (!one || !Macro::range(which).holds(double(*one)))
    {
        return false;
    }

    *out = int(*one);

    return true;
}

bool MacroReader::point(const base::Json& v, double* x, double* y)
{
    if (!v.isArray() || v.size() != 2 || !v[0].isNumber() || !v[1].isNumber())
    {
        return false;
    }

    *x = v[0].asNumber();
    *y = v[1].asNumber();
    const Macro::Range range = Macro::range(Number::Position);

    return range.holds(*x) && range.holds(*y);
}

bool MacroReader::drag(const base::Json& o, MacroStep* s)
{
    const base::Json& drag = o["drag"];
    if (!drag.isArray() || drag.size() != 2 || !point(drag[0], &s->x, &s->y) || !point(drag[1], &s->toX, &s->toY))
    {
        return fail("drag must be [[x, y], [x, y]] with all from 0 to 1");
    }

    return time(o, &s->ms);
}

bool MacroReader::click(const base::Json& o, MacroStep* s)
{
    const auto button = Keys::button(o["click"].asString());

    if (!button)
    {
        return fail("click must be left, right, middle, back or forward");
    }

    s->button = *button;
    return whole(o, "count", Number::Clicks, 1, &s->count) || fail("count must be 1 to 3");
}

bool MacroReader::key(const base::Json& o, MacroStep* s)
{
    const auto combo = KeyCombo::parse(o["key"].asString());

    if (!combo)
    {
        return fail("unknown key \"" + shown(o["key"].asString()) + "\"");
    }

    s->keys = *combo;
    return true;
}

bool MacroReader::hold(const base::Json& o, MacroStep* s)
{
    const std::string& one = o[s->kind == Kind::Press ? "press" : "release"].asString();
    const auto usage = Keys::usage(one);

    if (!usage)
    {
        return fail("unknown key \"" + shown(one) + "\"");
    }

    s->keys.key = *usage;
    return true;
}

bool MacroReader::text(const base::Json& o, MacroStep* s)
{
    const base::Json& text = o["text"];

    s->text = text.asString();

    if (!text.isString() || !Macro::goodText(s->text))
    {
        return fail("text must be 1 to 2000 characters without control characters");
    }

    return true;
}

bool MacroReader::scroll(const base::Json& o, MacroStep* s)
{
    const base::Json& scroll = o["scroll"];
    const auto dx = scroll[0].integer();
    const auto dy = scroll[1].integer();

    const Macro::Range range = Macro::range(Number::Lines);
    if (!scroll.isArray() || scroll.size() != 2 || !dx || !dy || !range.holds(double(*dx)) || !range.holds(double(*dy)))
    {
        return fail("scroll must be [x, y] in whole lines from -100 to 100");
    }

    s->dx = int(*dx);
    s->dy = int(*dy);
    return true;
}

} // namespace updraft::fleet
