#pragma once
#include "updraft/notify/Export.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSettings>
#include <QString>

namespace updraft::notify {

enum class Severity { Info, Warning, Critical };

struct Notification {
    QString category;   // a registered category id ("presence", "updates", ...)
    QString key;        // identity for de-duplication ("offline:<machine>"); empty = the title
    QString title;
    QString body;
    Severity severity = Severity::Info;
    QString action;     // opaque string handed back when the user clicks it ("page:machines")
};

// Where notifications are shown. The system tray implements it for real; tests use a recording sink.
class UPDRAFT_NOTIFY_EXPORT NotificationSink : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void show(const Notification &n) = 0;
signals:
    void clicked(const QString &action);
};

struct NotificationCategory {
    QString id, title, description;
    bool defaultOn = true;
};

// Decides whether a notification is shown. Order of checks: muted, category switched off, same key seen within the
// de-duplication window, rate cap. Over the cap, the rest of the minute collapses into one "and N more" notice.
class UPDRAFT_NOTIFY_EXPORT Notifier : public QObject {
    Q_OBJECT
public:
    static constexpr int kDedupeMinutes = 10;
    static constexpr int kMaxPerMinute = 4;

    // `settings` holds the preferences (muted, per-category); it must outlive the Notifier.
    Notifier(NotificationSink *sink, QSettings *settings, QObject *parent = nullptr);

    void addCategory(const NotificationCategory &c);
    QList<NotificationCategory> categories() const { return m_categories; }
    bool enabled(const QString &category) const;
    void setEnabled(const QString &category, bool on);
    bool muted() const;
    void setMuted(bool on);

    // true when it was handed to the sink.
    bool notify(const Notification &n, const QDateTime &now = QDateTime::currentDateTimeUtc());

    // "Build Mac went offline" for one, "12 machines went offline" for many (names listed up to `maxNames`).
    static QString groupedTitle(int count, const QString &singular, const QString &plural);
    static QString nameList(const QStringList &names, int maxNames = 3);

signals:
    void changed();                          // preferences changed
    void clicked(const QString &action);     // the user clicked a notification

private:
    bool allowed(const Notification &n, const QDateTime &now);
    void flushOverflow(const QDateTime &now);

    NotificationSink *m_sink;
    QSettings *m_settings;
    QList<NotificationCategory> m_categories;
    QHash<QString, QDateTime> m_seen;
    QList<QDateTime> m_recent;
    int m_overflow = 0;
    QString m_overflowAction;
};

} // namespace updraft::notify
