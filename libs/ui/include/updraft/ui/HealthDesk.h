// +--------------------------------------------------------------------------------------------------+
// | File:        HealthDesk.h                                                                        |
// | Description: How this computer is, for whoever sits at it: what needs attention, its disks,      |
// |              memory and load.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Theme.h"
#include <QVariantMap>
#include "updraft/base/Json.h"
#include "updraft/ui/Export.h"
#include "updraft/ui/PortalLink.h"

#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace updraft::ui
{

// How this computer is, for whoever sits at it: what needs attention, its disks, memory and load. The agent finds it
// out when asked, so it is asked only while somebody looks.
class UPDRAFT_UI_EXPORT HealthDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(bool offered READ offered NOTIFY changed FINAL) // the agent is there, and the owner lets people see it
    Q_PROPERTY(bool looking READ looking NOTIFY changed FINAL) // and nothing is known yet
    Q_PROPERTY(bool shown READ shown WRITE setShown NOTIFY changed FINAL) // somebody looks
    Q_PROPERTY(QVariantList needs READ needs NOTIFY changed FINAL)        // [{title, text, tone}], the worst first
    Q_PROPERTY(QVariantList advice READ advice NOTIFY changed FINAL)      // the same, of the fleet's rules
    Q_PROPERTY(QString verdict READ verdict NOTIFY changed FINAL)         // when nothing needs attention
    Q_PROPERTY(QString fleetNote READ fleetNote NOTIFY changed FINAL)     // whose word the advice is, and of when
    Q_PROPERTY(QVariantList volumes READ volumes NOTIFY changed FINAL)    // [{name, share, text, full}]
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL)        // [{label, value, tone}]
public:
    static constexpr int kFullPercent = 90;
    explicit HealthDesk(PortalLink* link, QObject* parent = nullptr);

    bool offered() const { return m_offered; }

    bool looking() const { return m_offered && !known(); }

    bool shown() const { return m_shown; }

    void setShown(bool on);
    QVariantList needs() const;
    QVariantList advice() const;
    QString verdict() const;
    QString fleetNote() const;
    QVariantList volumes() const;
    QVariantList facts() const;

    void setEvery(int ms) { m_again.setInterval(ms); }

signals:
    void changed();

private:
    static QString q(const base::Json& j);
    static QString number(double v);
    static QVariantMap need(const QString& title, const QString& text, ui_style::Tone tone);

    bool known() const { return m_health["at"].isString(); }

    void connected();
    void ask();
    static QString called(const base::Json& volume);
    static QString healthText(const base::Json& disk);
    PortalLink* m_link;
    QTimer m_again;
    base::Json m_health;
    bool m_offered = false;
    bool m_shown = false;
    bool m_online = false;
    bool m_asking = false;
};

} // namespace updraft::ui
