#pragma once
#include "updraft/agent/AgentEngine.h"
#include "updraft/ipc/Ipc.h"

namespace updraft::agent {

// Facade: an AgentEngine plus its IPC endpoint. This is what updraftd (and the tray app's embedded mode) hosts.
//   methods: status, listProducts, checkNow, install{product,version}, rollback{product,version?}, cancel{job},
//            history{limit?}, pause, resume, setChannel{product,channel}
//   events : every AgentEngine event (jobProgress, jobFinished, stateChanged, policyUpdated, log)
class UPDRAFT_AGENT_EXPORT AgentService : public QObject {
    Q_OBJECT
public:
    explicit AgentService(AgentConfig config, QNetworkAccessManager *nam = nullptr, QObject *parent = nullptr);
    bool start(QString *err);
    AgentEngine &engine() { return m_engine; }
    ipc::IpcServer &server() { return m_server; }

    // Read-only methods (and checkNow) are open to anyone who can connect; everything that changes what is installed or
    // when (install, rollback, setChannel, pause, resume, cancel, ...) needs root/Administrators or the agent's own user.
    static QString authorize(const QString &method, const ipc::Peer &peer);
    void setPeerLookup(std::function<ipc::Peer(QLocalSocket *)> f) { m_server.setPeerLookup(std::move(f)); }   // tests

private:
    ipc::Reply handle(const QString &method, const QJsonObject &params);

    AgentEngine m_engine;
    ipc::IpcServer m_server;
};

} // namespace updraft::agent
