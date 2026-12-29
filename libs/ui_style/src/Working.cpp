#include "updraft/ui_style/Working.h"

namespace updraft::ui_style
{

Working* Working::instance()
{
    static Working* one = new Working; // marks may go after everything else has

    return one;
}

Working::Mark Working::begin()
{
    if (m_quiet > 0)
    {
        return {};
    }

    if (++m_marks == 1)
    {
        emit changed();
    }

    const auto onGone = [this](void*)
    {
        end();
    };

    return Mark(this, onGone);
}

void Working::end()
{
    if (--m_marks == 0)
    {
        emit changed();
    }
}

} // namespace updraft::ui_style
