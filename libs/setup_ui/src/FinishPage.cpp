#include "updraft/setup_ui/FinishPage.h"

#include "updraft/base/Text.h"

namespace updraft::setup_ui
{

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
