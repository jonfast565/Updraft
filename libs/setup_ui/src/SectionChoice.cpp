#include "updraft/setup_ui/SectionChoice.h"

namespace updraft::setup_ui
{

void SectionChoice::set(bool on)
{
    if (fixed || on == m_on)
    {
        return;
    }

    m_on = on;
    emit changed();
}

} // namespace updraft::setup_ui
