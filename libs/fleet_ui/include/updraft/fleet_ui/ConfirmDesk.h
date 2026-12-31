// +--------------------------------------------------------------------------------------------------+
// | File:        ConfirmDesk.h                                                                       |
// | Description: The server approves only for somebody who showed a second factor lately.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_forms/QtFleetClient.h"

#include <QtQmlIntegration/qqmlintegration.h>

namespace updraft::fleet_ui
{

// The server approves only for somebody who showed a second factor lately. This asks for the code when a request was
// refused for want of one; the client then sends that request again (QtFleetClient::setConfirm). Requests that are
// refused meanwhile wait for the same code.
class UPDRAFT_FLEET_UI_EXPORT ConfirmDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
public:
    explicit ConfirmDesk(QtFleetClient* client, QObject* parent = nullptr);
    ~ConfirmDesk() override;

    bool busy() const { return m_busy; }

    QString problem() const { return m_problem; }

    Q_INVOKABLE void confirm(const QString& code);
    Q_INVOKABLE void close(); // those who wait hear that it was refused

signals:
    void asked();
    void finished();
    void changed();

private:
    void ask(std::function<void(bool)> then);
    void tell(bool confirmed);
    QtFleetClient* m_client;
    std::vector<std::function<void(bool)>> m_waiting;
    bool m_busy = false;
    QString m_problem;
    int m_round = 0; // an answer to a question that was closed says nothing
};

} // namespace updraft::fleet_ui
