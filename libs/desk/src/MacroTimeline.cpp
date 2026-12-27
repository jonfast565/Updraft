#include "updraft/desk/MacroTimeline.h"

#include "Expander.h"

namespace updraft::desk
{

using fleet::Macro;
using fleet::MacroStep;
using Kind = MacroStep::Kind;

std::vector<MacroTimeline::Entry> MacroTimeline::expand(const Macro& m, std::optional<Point> from)
{
    Expander expander(from);

    for (std::size_t i = 0; i < m.steps.size(); ++i)
    {
        expander.step(m, m.steps[i], int(i));
    }

    return expander.take();
}

std::optional<MacroTimeline::Point> MacroTimeline::endsAt(const Macro& m)
{
    for (auto s = m.steps.rbegin(); s != m.steps.rend(); ++s)
    {
        if (s->kind == Kind::Move)
        {
            return Point
            {
                s->x,
                s->y
            };
        }

        if (s->kind == Kind::Drag)
        {
            return Point
            {
                s->toX,
                s->toY
            };
        }
    }

    return std::nullopt;
}

} // namespace updraft::desk
