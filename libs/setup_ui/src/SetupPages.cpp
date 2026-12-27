#include "updraft/setup_ui/SetupPages.h"

#include "updraft/base/Text.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/setup_ui/FolderCheck.h"

namespace updraft::setup_ui
{

// ---- welcome ----

void WelcomePage::enter()
{
    m_missing.clear();
    m_installs.clear();

    if (m_says.mode() != Mode::Uninstall && !m_session.program().requirements.empty())
    {
        for (const uds::RequirementStatus& r : m_session.requirements())
        {
            if (!r.met)
            {
                r.willInstall ? m_installs << SetupWords::q(r.what) : m_missing << SetupWords::q(r.message);
            }
        }
    }

    emit changed();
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

// ---- license ----

void LicensePage::accept(bool on)
{
    if (on == m_accepted)
    {
        return;
    }

    m_accepted = on;
    emit changed();
}

// ---- folder ----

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

// ---- components ----

void SectionChoice::set(bool on)
{
    if (fixed || on == m_on)
    {
        return;
    }

    m_on = on;
    emit changed();
}

SectionsPage::SectionsPage(setup::SetupSession& session, const SetupWords& says, QObject* parent)
    : SetupPage(Sections, parent),
      m_session(session),
      m_says(says)
{
    const bool modify = says.mode() == Mode::Modify;
    const QStringList installed = QtText::fromStd(session.installedSections());
    for (const uds::SectionIR& s : session.program().sections)
    {
        const QString key = SetupWords::q(s.id.empty() ? s.name : s.id);
        const bool on = s.required || (modify ? installed.contains(key, Qt::CaseInsensitive) : !s.optional);
        const QString note = s.required     ? QObject::tr("Always installed")
                             : modify && on ? QObject::tr("Installed")
                                            : QString();
        m_choices << new SectionChoice(key, SetupWords::script(session, s.name), note, s.required, on, this);
    }
}

SectionChoice* SectionsPage::choice(const QString& key) const
{
    for (SectionChoice* c : m_choices)
    {
        if (c->key == key)
        {
            return c;
        }
    }

    return nullptr;
}

bool SectionsPage::leave()
{
    std::vector<std::string> keys;

    for (const SectionChoice* c : std::as_const(m_choices))
    {
        if (c->on())
        {
            keys.push_back(c->key.toStdString());
        }
    }

    m_session.setSections(keys);
    return true;
}

// ---- finish ----

QString FinishPage::happened() const
{
    const uds::RunResult& r = m_run->result();

    if (r.ok)
    {
        return QObject::tr("The operation completed successfully.");
    }

    if (r.cancelled && r.rolledBack)
    {
        return QObject::tr("The operation was cancelled and changes were rolled back.");
    }

    if (r.cancelled)
    {
        return QObject::tr("The operation was cancelled. Some changes may remain.");
    }

    return QObject::tr("The operation failed: %1\n%2")
        .arg(SetupWords::q(r.error),
             r.rolledBack ? QObject::tr("All changes were rolled back.") : QObject::tr("Some changes may remain."));
}

QString FinishPage::text() const
{
    const uds::RunResult& r = m_run->result();
    QStringList all{ happened() };

    if (r.rebootRequired)
    {
        all << QObject::tr("Restart your computer to finish removing files that were in use.");
    }

    if (!r.warnings.empty())
    {
        all << SetupWords::q(base::Text::join(r.warnings, "\n"));
    }

    if (offersDefaultApps())
    {
        all << QObject::tr("To open its files with %1 by default, choose it in Settings.").arg(m_says.product());
    }

    return all.join(QStringLiteral("\n\n"));
}

QUrl FinishPage::defaultApps() const
{
    static constexpr std::string_view kStart = "default-apps ";
    for (const std::string& f : m_run->result().followUps)
    {
        if (f.starts_with(kStart))
        {
            return QUrl(SetupWords::q(f.substr(kStart.size())));
        }
    }

    return {};
}

void FinishPage::chooseDefaultApp() const
{
    if (offersDefaultApps())
    {
        m_open(defaultApps());
    }
}

} // namespace updraft::setup_ui
