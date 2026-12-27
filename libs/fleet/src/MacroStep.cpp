#include "updraft/fleet/MacroStep.h"

#include "MacroText.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Macro.h"

#include <cmath>

namespace updraft::fleet
{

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
        return MacroText::codePoints(text) * Macro::kCharMs;
    case Kind::Press:
    case Kind::Release:
    case Kind::Scroll:
        return Macro::kTapMs;
    }

    return 0;
}

} // namespace updraft::fleet
