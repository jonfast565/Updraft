#include "updraft/setup_ui/LicensePage.h"

namespace updraft::setup_ui
{

void LicensePage::accept(bool on)
{
    if (on == m_accepted)
    {
        return;
    }

    m_accepted = on;
    emit changed();
}

} // namespace updraft::setup_ui
