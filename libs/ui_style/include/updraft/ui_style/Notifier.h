// +--------------------------------------------------------------------------------------------------+
// | File:        Notifier.h                                                                          |
// | Description: The Qt face of notify::Gate: QString messages, QSettings preferences and signals.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/notify/Gate.h"
#include "updraft/ui_style/Export.h"
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/NotificationCategory.h"
#include "updraft/ui_style/NotificationSink.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>

#include <memory>

namespace updraft::notify
{

// The Qt face of notify::Gate: QString messages, QSettings preferences and signals.
class UPDRAFT_UI_STYLE_EXPORT Notifier : public QObject
{
    Q_OBJECT
public:
    static constexpr int kDedupeMinutes = Gate::kDedupeMinutes;
    static constexpr int kMaxPerMinute = Gate::kMaxPerMinute;

    // `settings` holds the preferences (muted, per-category); it must outlive the Notifier.
    Notifier(NotificationSink* sink, QSettings* settings, QObject* parent = nullptr);
    ~Notifier() override;

    void addCategory(const NotificationCategory& c);

    QList<NotificationCategory> categories() const { return m_categories; }

    bool enabled(const QString& category) const;
    void setEnabled(const QString& category, bool on);
    bool muted() const;
    void setMuted(bool on);

    // true when it was handed to the sink.
    bool notify(const Notification& n, const QDateTime& now = QDateTime::currentDateTimeUtc());

    static QString groupedTitle(int count, const QString& singular, const QString& plural);
    static QString nameList(const QStringList& names, int maxNames = 3);

signals:
    void changed();                      // preferences changed
    void clicked(const QString& action); // the user clicked a notification

private:
    class SettingsPreferences;

    static std::string s(const QString& q);
    static QString q(const std::string& s);

    NotificationSink* m_sink;
    std::unique_ptr<SettingsPreferences> m_prefs;
    std::unique_ptr<Gate> m_gate;
    QList<NotificationCategory> m_categories;
};

} // namespace updraft::notify
