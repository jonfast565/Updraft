#pragma once
#include "updraft/client/Export.h"
#include "updraft/ipc/Ipc.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QTimer>

namespace updraft::client {

// What the tray icon should show. Computed from agent state by `trayStateFor` (a pure function, unit-tested).
enum class TrayState { Offline, Idle, Checking, Working, UpdateAvailable, Error, Paused };
UPDRAFT_CLIENT_EXPORT TrayState trayStateFor(bool connected, const QJsonObject &status, const QJsonArray &products);
UPDRAFT_CLIENT_EXPORT QString trayTooltip(TrayState s, const QJsonObject &status, const QJsonObject &progress);
UPDRAFT_CLIENT_EXPORT QString humanBytes(double bytes);
UPDRAFT_CLIENT_EXPORT QString humanEta(double seconds);
// "0:14 elapsed · about 0:30 left" from a jobProgress event's elapsed/remaining (empty when it has neither).
UPDRAFT_CLIENT_EXPORT QString progressTimeText(const QJsonObject &progress);

// A reconnecting, GUI-free view of one agent. Widgets (or QML, or tests) bind to its signals; it keeps the
// latest status/products/progress so a late-created view can render immediately.
class UPDRAFT_CLIENT_EXPORT AgentClient : public QObject {
    Q_OBJECT
public:
    // `candidates`: socket names tried in order (system agent first, then user agent).
    explicit AgentClient(QStringList candidates, QObject *parent = nullptr);
    ~AgentClient() override;
    void start();                      // connect (and keep reconnecting every `retryMs`)
    void setRetryMs(int ms) { m_retry.setInterval(ms); }

    bool connected() const { return m_connected; }
    QJsonObject status() const { return m_status; }
    QJsonArray products() const { return m_products; }
    QJsonObject progress() const { return m_progress; }    // last jobProgress while a job runs, else {}
    // The same, with elapsed/remaining moved on by the time since it arrived (for a once-a-second refresh).
    QJsonObject progressNow() const;
    QJsonArray jobs() const { return m_jobs; }               // recent jobs with timing, newest first
    QJsonArray history() const { return m_history; }
    TrayState trayState() const { return trayStateFor(m_connected, m_status, m_products); }

    void refresh();
    void checkNow() { send("checkNow"); }
    void install(const QString &product, const QString &version) { send("install", {{"product", product}, {"version", version}}); }
    void rollback(const QString &product, const QString &version = {}) { send("rollback", {{"product", product}, {"version", version}}); }
    void cancel(int job) { send("cancel", {{"job", job}}); }
    void setPaused(bool p) { send(p ? "pause" : "resume"); }
    void setChannel(const QString &product, const QString &channel) { send("setChannel", {{"product", product}, {"channel", channel}}); }
    // a release waiting for approval (install_mode ask): when = "now" | "window" (the next maintenance window)
    void launchInstaller(const QString &product, const QString &version)
    {
        send("launchInstaller", {{"product", product}, {"version", version}});
    }
    void approve(const QString &product, const QString &version, const QString &when = QStringLiteral("now"))
    {
        send("approve", {{"product", product}, {"version", version}, {"when", when}});
    }
    void skip(const QString &product, const QString &version) { send("skip", {{"product", product}, {"version", version}}); }
    void loadHistory(int limit = 200);
    void loadJobs(int limit = 50);

signals:
    void connectionChanged(bool connected);
    void statusChanged();
    void productsChanged();
    void progressChanged();                         // live job progress (download/install)
    void jobFinished(const QJsonObject &result);    // {product, version, ok, state, error, kind}
    void updateReady(const QJsonObject &release);    // downloaded and verified; installs by itself at release.installAt (a schedule or window)
    void approvalNeeded(const QJsonObject &release); // {product, version, notes, notify, forceAt, ...}: downloaded, waiting
    void historyChanged();
    void jobsChanged();
    void requestFailed(const QString &method, const QString &error);

private:
    void tryConnect();
    void dropIpc();
    void send(const QString &method, const QJsonObject &params = {});
    void onEvent(const QString &name, const QJsonObject &p);

    QStringList m_candidates;
    int m_candidate = 0;
    std::unique_ptr<ipc::IpcClient> m_ipc;
    QTimer m_retry;
    bool m_connected = false;
    QJsonObject m_status, m_progress;
    QJsonArray m_products, m_history, m_jobs;
    QElapsedTimer m_progressAge;
};

} // namespace updraft::client
