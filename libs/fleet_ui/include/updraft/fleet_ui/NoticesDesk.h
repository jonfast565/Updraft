// +--------------------------------------------------------------------------------------------------+
// | File:        NoticesDesk.h                                                                       |
// | Description: "Notifications" in Settings: one switch for each kind, and one for all.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/ui_style/Notifier.h"

#include <QPointer>

namespace updraft::fleet_ui
{

// "Notifications" in Settings: one switch for each kind, and one for all. A switch applies at once.
class UPDRAFT_FLEET_UI_EXPORT NoticesDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SettingsDesk")
    Q_PROPERTY(bool there READ there NOTIFY changed FINAL)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* kinds READ kinds CONSTANT FINAL)
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL) // what the last switch did, or why the others are off
public:
    explicit NoticesDesk(QObject* parent = nullptr);
    void setNotifier(notify::Notifier* notifier); // not owned

    bool there() const { return m_notifier; }

    bool muted() const { return m_notifier && m_notifier->muted(); }

    void setMuted(bool on);

    RowsModel* kinds() { return &m_kinds; }

    QString words() const;
    Q_INVOKABLE void set(const QString& kind, bool on);

signals:
    void changed();

private:
    void look();
    QPointer<notify::Notifier> m_notifier;
    RowsModel m_kinds;
    QString m_said;
};

} // namespace updraft::fleet_ui
