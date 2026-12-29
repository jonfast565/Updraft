// +--------------------------------------------------------------------------------------------------+
// | File:        QtAgentClient.h                                                                     |
// | Description: The agent client for the window and the tray: client::AgentClient on a Qt reactor,  |
// |              with its listener turned into signals and its JSON into QJson.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/client/AgentClient.h"
#include "updraft/client/TrayState.h"
#include "updraft/io/QtReactor.h"
#include "updraft/ui/Export.h"
#include "updraft/ui_style/Working.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QStringList>

namespace updraft::ui
{

// The agent client for the window and the tray: client::AgentClient on a Qt reactor, with its listener turned into
// signals and its JSON into QJson. Lives on the GUI thread.
class UPDRAFT_UI_EXPORT QtAgentClient : public QObject
{
    Q_OBJECT
public:
    // `candidates`: socket names tried in turn (system agent first, then user agent).
    explicit QtAgentClient(const QStringList& candidates, QObject* parent = nullptr);
    ~QtAgentClient() override;

    void start() { m_client.start(); }

    const QStringList& candidates() const { return m_candidates; }

    void setRetryMs(int ms) { m_client.setRetry(std::chrono::milliseconds(ms)); }

    bool connected() const { return m_client.connected(); }

    QJsonObject status() const;
    QJsonArray products() const;
    QJsonObject computer() const;
    QJsonObject progress() const;    // the last jobProgress while a job runs, else {}
    QJsonObject progressNow() const; // the same, with elapsed/remaining moved on to now
    QJsonArray jobs() const;
    QJsonArray history() const;
    QJsonArray work() const;      // [{command, job?, kind, state, phase?, can}]: what may be stopped, paused, resumed
    QJsonArray schedules() const; // [{id, name, next?}]: scripts that run by themselves

    client::TrayState trayState() const { return m_client.trayState(); }

    // TrayText, in QString.
    static QString trayTooltip(client::TrayState s, const QJsonObject& status, const QJsonObject& progress);
    static QString humanEta(double seconds);
    static QString progressTimeText(const QJsonObject& progress);

    void refresh() { m_client.refresh(); }

    void checkNow() { m_client.checkNow(); }

    void install(const QString& product, const QString& version)
    {
        m_client.install(product.toStdString(), version.toStdString());
    }

    void rollback(const QString& product, const QString& version = {})
    {
        m_client.rollback(product.toStdString(), version.toStdString());
    }

    void cancel(int job) { m_client.cancel(job); }

    void stopJob(int job) { m_client.controlWork("stop", job); }

    void pauseJob(int job) { m_client.controlWork("pause", job); }

    void resumeJob(int job) { m_client.controlWork("resume", job); }

    // op = stop | pause | resume, for an install job (by number) or a signed command's work (by its id)
    void controlWork(const QString& op, int job, const QString& command = {})
    {
        m_client.controlWork(op.toStdString(), job, command.toStdString());
    }

    void loadWork() { m_client.loadWork(); }

    void loadSchedules() { m_client.loadSchedules(); }

    void setPaused(bool p) { m_client.setPaused(p); }

    void setChannel(const QString& product, const QString& channel)
    {
        m_client.setChannel(product.toStdString(), channel.toStdString());
    }

    void launchInstaller(const QString& product, const QString& version)
    {
        m_client.launchInstaller(product.toStdString(), version.toStdString());
    }

    void approve(const QString& product, const QString& version, const QString& when = QStringLiteral("now"))
    {
        m_client.approve(product.toStdString(), version.toStdString(), when.toStdString());
    }

    void skip(const QString& product, const QString& version)
    {
        m_client.skip(product.toStdString(), version.toStdString());
    }

    void loadHistory(int limit = 0) { m_client.loadHistory(limit); }

    void loadJobs(int limit = 0) { m_client.loadJobs(limit); }

    int historyLimit() const { return m_client.historyLimit(); }

    int jobsLimit() const { return m_client.jobsLimit(); }

signals:
    void connectionChanged(bool connected);
    void statusChanged();
    void productsChanged();
    void computerChanged();
    void progressChanged();                       // live job progress (download/install)
    void jobFinished(const QJsonObject& result);  // {product, version, ok, state, error, kind}
    void updateReady(const QJsonObject& release); // downloaded and verified; installs by itself at release.installAt
    void sessionNotice(
        const QString& kind,
        const QString& text); // a terminal, or services and logs, was opened here from the fleet console, or ended
    void
    approvalNeeded(const QJsonObject& release); // {product, version, notes, notify, forceAt, ...}: downloaded, waiting
    void historyChanged();
    void jobsChanged();
    void workChanged();
    void schedulesChanged();
    void workAnswered(const QString& op, const QString& error, bool pending); // error: the agent's refusal, if any
    void requestFailed(const QString& method, const QString& error);

private:
    client::AgentClient::Listener listener();
    static std::vector<std::string> names(const QStringList& l);
    static QJsonObject object(const base::Json& j);
    static QJsonArray array(const base::Json& j);

    QStringList m_candidates;
    io::QtReactor m_reactor; // before the client, which runs on it
    client::AgentClient m_client;
    ui_style::Working::Mark m_checking; // while the agent looks for updates
};

} // namespace updraft::ui
