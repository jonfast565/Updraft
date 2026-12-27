#include "updraft/model/UndoRule.h"

namespace updraft
{

std::string UndoRule::refusal(const Facts& f, base::TimePoint now)
{
    const std::string from = f.from.toString();

    if (f.hours <= 0)
    {
        return "Undoing updates is turned off on this computer (undo_window_hours is 0)";
    }

    if (!f.previous || *f.previous != f.to)
    {
        return f.to.toString() + " is not the version installed before " + from;
    }

    if (!f.allowed)
    {
        return "The publisher does not allow going back from " + from +
               " (--no-undo), or it is not known here whether it does";
    }

    if (!f.installed || *f.installed > now)
    {
        return "When " + from + " was installed is not known"; // or this computer's clock went back
    }

    if (now - *f.installed < std::chrono::hours(f.hours))
    {
        return {};
    }

    return from + " was installed more than " + std::to_string(f.hours) + " hours ago, too long to undo it";
}

} // namespace updraft
