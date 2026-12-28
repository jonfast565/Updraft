#include "updraft/setup_ui/WelcomePage.h"

namespace updraft::setup_ui
{

void WelcomePage::enter()
{
    m_missing.clear();
    m_installs.clear();

    if (m_says.mode() != Mode::Uninstall && !m_session.program().requirements.empty())
    {
        checkRequirements();
    }

    emit changed();
}

void WelcomePage::checkRequirements()
{
    for (const uds::RequirementStatus& requirement : m_session.requirements())
    {
        if (requirement.met || !requirement.section.empty()) // a part's own: SectionsPage says it
        {
            continue;
        }

        if (requirement.willInstall)
        {
            m_installs << SetupWords::q(requirement.what);
        }
        else
        {
            m_missing << SetupWords::q(requirement.message);
        }
    }
}

QString WelcomePage::why() const
{
    return m_missing.isEmpty() ? QString() : QObject::tr("This computer does not meet the requirements.");
}

QString WelcomePage::installs() const
{
    return m_installs.isEmpty()
               ? QString()
               : QObject::tr("Setup will also install: %1.").arg(m_installs.join(QStringLiteral(", ")));
}

} // namespace updraft::setup_ui
