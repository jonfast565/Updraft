// +--------------------------------------------------------------------------------------------------+
// | File:        RestartNotice.h                                                                     |
// | Description: Tells the person at this machine that it will restart, and lets them put that off.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/client/RestartPlan.h"
#include "updraft/ui/Export.h"
#include "updraft/ui/Notice.h"

#include <QDateTime>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace updraft::ui
{

// Tells the person at this machine that it will restart, and lets them put that off. It takes no focus when it appears.
class UPDRAFT_UI_EXPORT RestartNotice : public Notice
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by RestartController")
    Q_PROPERTY(QString headline READ headline NOTIFY changed FINAL)
    Q_PROPERTY(QString details READ details NOTIFY changed FINAL)
    Q_PROPERTY(QString countdown READ countdown NOTIFY changed FINAL)
    Q_PROPERTY(QString latest READ latest NOTIFY changed FINAL)
    Q_PROPERTY(bool canHour READ canHour NOTIFY changed FINAL)
    Q_PROPERTY(bool canLatest READ canLatest NOTIFY changed FINAL)
public:
    explicit RestartNotice(const client::RestartPlan& plan, QObject* parent = nullptr);
    void setPlan(const client::RestartPlan& plan);
    void setProblem(const QString& text); // why it could not be put off
    QString headline() const;

    QString details() const { return m_details; }

    QString countdown() const;
    QString latest() const; // the latest time it can be put off to
    bool canHour() const;   // an hour from now is later than the plan and earlier than the limit

    bool canLatest() const { return m_plan.postpone; }

    Q_INVOKABLE void postponeHour() { emit postponeRequested(60); }

    Q_INVOKABLE void postponeLatest();
    Q_INVOKABLE void close();

signals:
    void changed();
    void postponeRequested(int minutes);
    void closed();

private:
    static QDateTime local(base::TimePoint t);
    client::RestartPlan m_plan;
    QString m_details;
    QTimer m_timer;
};

} // namespace updraft::ui
