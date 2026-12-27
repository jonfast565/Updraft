// +--------------------------------------------------------------------------------------------------+
// | File:        RightsDesk.h                                                                        |
// | Description: Being this computer's administrator for a time: at once where that was allowed      |
// |              beforehand, else by asking for it; how much of it is left, and its end.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/ui/Export.h"
#include "updraft/ui/PortalLink.h"
#include "updraft/ui_style/Notifier.h"

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <vector>

namespace updraft::ui
{

// Being this computer's administrator for a time: at once where that was allowed beforehand, else by asking for it; how
// much of it is left, and its end. The agent gives and takes the rights; this only shows what it says.
class UPDRAFT_UI_EXPORT RightsDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(bool shown READ shown NOTIFY changed FINAL)  // there is something to say or to do
    Q_PROPERTY(QString line READ line NOTIFY changed FINAL) // "Administrator for 42 minutes more"
    Q_PROPERTY(int tone READ tone NOTIFY changed FINAL)
    Q_PROPERTY(bool running READ running NOTIFY changed FINAL) // or not taken back yet: it can be ended
    Q_PROPERTY(bool canBecome READ canBecome NOTIFY changed FINAL)
    Q_PROPERTY(bool canAsk READ canAsk NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
    // the form
    Q_PROPERTY(bool asking READ asking NOTIFY changed FINAL) // somebody has to allow it
    Q_PROPERTY(QStringList lengths READ lengths NOTIFY changed FINAL)
    Q_PROPERTY(int length READ length WRITE setLength NOTIFY changed FINAL) // into lengths
    Q_PROPERTY(QString reason READ reason WRITE setReason NOTIFY changed FINAL)
    Q_PROPERTY(QString reasonProblem READ reasonProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotSend READ whyNotSend NOTIFY changed FINAL)
public:
    RightsDesk(PortalLink* link, notify::Notifier* notifier, QObject* parent = nullptr);

    bool shown() const
    {
        return running() || canBecome() || canAsk() || (idle() && !m_now["why_not"].asString().empty());
    }

    QString line() const;
    int tone() const;

    bool running() const { return m_now["state"].isString(); }

    bool canBecome() const { return idle() && m_now["may"].asInt() > 0; }

    bool canAsk() const { return idle() && m_now["ask"].asBool(); }

    QString refused() const { return m_refused; }

    bool asking() const { return m_asking; }

    QStringList lengths() const;

    int length() const { return m_length; }

    void setLength(int i);

    QString reason() const { return m_reason; }

    void setReason(const QString& text);
    QString reasonProblem() const;
    QString whyNotSend() const;
    static QString howLong(qint64 minutes);

    Q_INVOKABLE void beginBecome() { begin(false); }

    Q_INVOKABLE void beginAsk() { begin(true); }

    Q_INVOKABLE void send();
    Q_INVOKABLE void end();

signals:
    void changed();
    void asked(); // show the form
    void sent();  // put it away

private:
    bool idle() const { return m_offered && !running() && !m_now["admin"].asBool() && !m_now["doing"].asBool(); }

    void connected();
    void load();
    void take(const base::Json& now);
    void begin(bool asking);
    void tick();
    qint64 left() const; // seconds
    std::vector<int> minutes() const;
    static QString reasonText(const std::string& code);
    PortalLink* m_link;
    notify::Notifier* m_notifier;
    base::Json m_now;
    QElapsedTimer m_since; // when m_now was told
    QTimer m_tick;
    QString m_reason;
    QString m_refused;
    int m_length = 0;
    bool m_offered = false;
    bool m_online = false;
    bool m_asking = false;
    bool m_sending = false;
    bool m_warned = false;
};

} // namespace updraft::ui
