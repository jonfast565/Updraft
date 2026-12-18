#include "updraft/notify/Notifier.h"

namespace updraft::notify {

namespace {
QString catKey(const QString &id) { return QStringLiteral("notifications/%1").arg(id); }
}

Notifier::Notifier(NotificationSink *sink, QSettings *settings, QObject *parent) : QObject(parent), m_sink(sink), m_settings(settings)
{
    connect(m_sink, &NotificationSink::clicked, this, &Notifier::clicked);
}

void Notifier::addCategory(const NotificationCategory &c) { m_categories.append(c); }

bool Notifier::enabled(const QString &category) const
{
    for (const NotificationCategory &c : m_categories)
        if (c.id == category) return m_settings->value(catKey(category), c.defaultOn).toBool();
    return false;   // an unregistered category never speaks
}

void Notifier::setEnabled(const QString &category, bool on)
{
    m_settings->setValue(catKey(category), on);
    emit changed();
}

bool Notifier::muted() const { return m_settings->value(QStringLiteral("notifications/muted"), false).toBool(); }

void Notifier::setMuted(bool on)
{
    m_settings->setValue(QStringLiteral("notifications/muted"), on);
    emit changed();
}

bool Notifier::allowed(const Notification &n, const QDateTime &now)
{
    if (muted() || !enabled(n.category)) return false;
    const QString key = n.category + u'|' + (n.key.isEmpty() ? n.title : n.key);
    const auto seen = m_seen.constFind(key);
    if (seen != m_seen.constEnd() && seen->secsTo(now) < kDedupeMinutes * 60) return false;
    m_seen.insert(key, now);
    return true;
}

bool Notifier::notify(const Notification &n, const QDateTime &now)
{
    if (!allowed(n, now)) return false;
    while (!m_recent.isEmpty() && m_recent.first().secsTo(now) >= 60) m_recent.removeFirst();
    if (m_recent.size() >= kMaxPerMinute) {   // over the cap: count it, say so once the minute has passed
        ++m_overflow;
        m_overflowAction = n.action;
        return false;
    }
    flushOverflow(now);
    m_recent.append(now);
    m_sink->show(n);
    return true;
}

void Notifier::flushOverflow(const QDateTime &now)
{
    if (m_overflow == 0) return;
    Notification more{QStringLiteral("overflow"), {}, QStringLiteral("%1 more notifications").arg(m_overflow),
                      QStringLiteral("Open the app to see everything that happened."), Severity::Info, m_overflowAction};
    m_overflow = 0;
    m_recent.append(now);
    m_sink->show(more);
}

QString Notifier::groupedTitle(int count, const QString &singular, const QString &plural)
{
    return count == 1 ? singular : plural.arg(count);
}

QString Notifier::nameList(const QStringList &names, int maxNames)
{
    if (names.size() <= maxNames) return names.join(QStringLiteral(", "));
    return QStringLiteral("%1 and %2 more").arg(names.mid(0, maxNames).join(QStringLiteral(", "))).arg(names.size() - maxNames);
}

} // namespace updraft::notify
