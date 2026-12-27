#include "updraft/ui_style/Notifier.h"

#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/NotificationCategory.h"
#include "updraft/ui_style/NotificationSink.h"

namespace updraft::notify
{

class Notifier::SettingsPreferences : public Preferences
{
public:
    explicit SettingsPreferences(QSettings* s)
        : m_s(s)
    {}

    bool value(const std::string& key, bool fallback) const override
    {
        return m_s->value(QString::fromStdString(key), fallback).toBool();
    }

    void setValue(const std::string& key, bool on) override { m_s->setValue(QString::fromStdString(key), on); }

private:
    QSettings* m_s;
};

std::string Notifier::s(const QString& q)
{
    return q.toStdString();
}

QString Notifier::q(const std::string& s)
{
    return QString::fromStdString(s);
}

Notifier::Notifier(NotificationSink* sink, QSettings* settings, QObject* parent)
    : QObject(parent),
      m_sink(sink),
      m_prefs(std::make_unique<SettingsPreferences>(settings)),
      m_gate(std::make_unique<Gate>(*m_prefs))
{
    connect(m_sink, &NotificationSink::clicked, this, &Notifier::clicked);
}

Notifier::~Notifier() = default;

void Notifier::addCategory(const NotificationCategory& c)
{
    m_categories.append(c);
    m_gate->addCategory({ s(c.id), s(c.title), s(c.description), c.defaultOn });
}

bool Notifier::enabled(const QString& category) const
{
    return m_gate->enabled(s(category));
}

void Notifier::setEnabled(const QString& category, bool on)
{
    m_gate->setEnabled(s(category), on);
    emit changed();
}

bool Notifier::muted() const
{
    return m_gate->muted();
}

void Notifier::setMuted(bool on)
{
    m_gate->setMuted(on);
    emit changed();
}

bool Notifier::notify(const Notification& n, const QDateTime& now)
{
    const auto shown = m_gate->admit({ s(n.category), s(n.key), s(n.title), s(n.body), n.severity, s(n.action) },
                                     base::TimePoint(std::chrono::milliseconds(now.toMSecsSinceEpoch())));

    for (const Message& m : shown)
    {
        m_sink->show({ q(m.category), q(m.key), q(m.title), q(m.body), m.severity, q(m.action) });
    }

    return !shown.empty();
}

QString Notifier::groupedTitle(int count, const QString& singular, const QString& plural)
{
    return q(Gate::groupedTitle(count, s(singular), s(plural)));
}

QString Notifier::nameList(const QStringList& names, int maxNames)
{
    std::vector<std::string> list;

    for (const QString& n : names)
    {
        list.push_back(s(n));
    }

    return q(Gate::nameList(list, maxNames));
}

} // namespace updraft::notify
