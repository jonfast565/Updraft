#include "updraft/fleet_ui/NoticesDesk.h"

namespace updraft::fleet_ui
{

NoticesDesk::NoticesDesk(QObject* parent)
    : QObject(parent),
      m_kinds({ "title", "hint", "wanted" })
{}

void NoticesDesk::setNotifier(notify::Notifier* notifier)
{
    m_notifier = notifier;
    connect(notifier, &notify::Notifier::changed, this, &NoticesDesk::look); // the tray mutes as well
    look();
}

void NoticesDesk::look()
{
    QList<QVariantMap> rows;

    for (const notify::NotificationCategory& c : m_notifier->categories())
    {
        rows << QVariantMap
        {
            {
                "key",
                c.id
            },
            {
                "title",
                c.title
            },
            {
                "hint",
                c.description
            },
            {
                "wanted",
                m_notifier->enabled(c.id)
            }
        };
    }

    m_kinds.put(rows);
    emit changed();
}

QString NoticesDesk::words() const
{
    if (!there())
    {
        return tr("This console shows no notifications.");
    }

    return muted()            ? tr("All are muted. The switches below apply again after that.")
           : m_said.isEmpty() ? tr("A switch applies at once.")
                              : m_said;
}

void NoticesDesk::setMuted(bool on)
{
    if (!m_notifier || on == muted())
    {
        return;
    }

    m_said = on ? QString() : tr("Saved. Notifications are shown again.");
    m_notifier->setMuted(on);
}

void NoticesDesk::set(const QString& kind, bool on)
{
    const int row = m_kinds.rowOf(kind);

    if (!m_notifier || muted() || row < 0)
    {
        return;
    }

    m_said = (on ? tr("Saved. On: %1.") : tr("Saved. Off: %1."))
                 .arg(m_kinds.rows()[row].value(QStringLiteral("title")).toString());
    m_notifier->setEnabled(kind, on);
    look();
}

} // namespace updraft::fleet_ui
