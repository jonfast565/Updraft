#include "updraft/setup_ui/FolderPage.h"

#include "updraft/setup_ui/FolderCheck.h"

namespace updraft::setup_ui
{

FolderPage::FolderPage(setup::SetupSession& session, const SetupWords& says, const Pick& pick, QObject* parent)
    : SetupPage(Folder, parent),
      m_session(session),
      m_pick(pick),
      m_product(says.product())
{}

void FolderPage::enter()
{
    if (!m_chosen)
    {
        m_path = SetupWords::q(m_session.installDir());
    }

    look();
}

void FolderPage::look()
{
    const FolderCheck check(m_path, m_session.listing().payloadBytes,
                            m_session.needsElevation() || m_session.options().dryRun);

    m_space = check.space();
    m_problem = check.problem();
    emit changed();
}

void FolderPage::setPath(const QString& path)
{
    if (path == m_path)
    {
        return;
    }

    m_path = path;
    m_chosen = true;
    look();
}

void FolderPage::browse()
{
    if (const QString chosen = m_pick(m_path); !chosen.isEmpty())
    {
        setPath(chosen);
    }
}

bool FolderPage::leave()
{
    look();

    if (!m_problem.isEmpty())
    {
        return false;
    }

    m_session.setInstallDir(m_path.trimmed().toStdString());
    return true;
}

} // namespace updraft::setup_ui
