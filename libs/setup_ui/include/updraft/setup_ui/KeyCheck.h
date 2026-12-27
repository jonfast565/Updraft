// +--------------------------------------------------------------------------------------------------+
// | File:        KeyCheck.h                                                                          |
// | Description: Asks the publisher's server about the license key (`Activation` in the script).     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/HttpClient.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/setup_ui/ActivityLog.h"
#include "updraft/setup_ui/Export.h"

#include <QNetworkAccessManager>
#include <QObject>

#include <memory>

namespace updraft::setup_ui
{

// Asks the publisher's server about the license key (`Activation` in the script).
class UPDRAFT_SETUP_UI_EXPORT KeyCheck : public QObject
{
    Q_OBJECT
public:
    KeyCheck(setup::SetupSession& session, ActivityLog* log, QObject* parent = nullptr);
    void start();
    void forget(); // the answer was about another key

    bool running() const { return m_running; }

    QString status() const { return m_status; }

    QString problem() const { return m_problem; }

    bool mayRetry() const { return m_retry; } // a refused key needs another key, not a retry

signals:
    void changed();
    void approved(); // or it may go on without

private:
    void answered(const setup::ActivationOutcome& o);
    setup::SetupSession& m_session;
    ActivityLog* m_log;
    // the client goes first and gives up a request that still runs
    QNetworkAccessManager m_network;
    std::unique_ptr<io::HttpClient> m_http;
    std::unique_ptr<setup::ActivationClient> m_client;
    QString m_status;
    QString m_problem;
    bool m_running = false;
    bool m_retry = false;
};

} // namespace updraft::setup_ui
