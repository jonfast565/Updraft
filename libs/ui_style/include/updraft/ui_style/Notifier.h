#pragma once
#include "updraft/notify/Gate.h"
#include "updraft/ui_style/Export.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QSettings>
#include <QString>

#include <memory>

// The Qt face of notify::Gate: QString messages, QSettings preferences and signals for the widgets.
namespace updraft::notify {

struct Notification {
    QString category;   // a registered category id ("presence", "updates", ...)
    QString key;        // identity for de-duplication ("offline:<machine>"); empty = the title
    QString title;
    QString body;
    Severity severity = Severity::Info;
    QString action;     // opaque string handed back when the user clicks it ("page:machines")
};

// Where notifications are shown. The system tray implements it for real; tests use a recording sink.
class UPDRAFT_UI_STYLE_EXPORT NotificationSink : public QObject {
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

class UPDRAFT_UI_STYLE_EXPORT Notifier : public QObject {
    Q_OBJECT
public:
    static constexpr int kDedupeMinutes = Gate::kDedupeMinutes;
    static constexpr int kMaxPerMinute = Gate::kMaxPerMinute;

    // `settings` holds the preferences (muted, per-category); it must outlive the Notifier.
    Notifier(NotificationSink *sink, QSettings *settings, QObject *parent = nullptr);
    ~Notifier() override;

    void addCategory(const NotificationCategory &c);
    QList<NotificationCategory> categories() const { return m_categories; }
    bool enabled(const QString &category) const;
    void setEnabled(const QString &category, bool on);
    bool muted() const;
    void setMuted(bool on);

    // true when it was handed to the sink.
    bool notify(const Notification &n, const QDateTime &now = QDateTime::currentDateTimeUtc());

    static QString groupedTitle(int count, const QString &singular, const QString &plural);
    static QString nameList(const QStringList &names, int maxNames = 3);

signals:
    void changed();                          // preferences changed
    void clicked(const QString &action);     // the user clicked a notification

private:
    class SettingsPreferences;

    NotificationSink *m_sink;
    std::unique_ptr<SettingsPreferences> m_prefs;
    std::unique_ptr<Gate> m_gate;
    QList<NotificationCategory> m_categories;
};

} // namespace updraft::notify
