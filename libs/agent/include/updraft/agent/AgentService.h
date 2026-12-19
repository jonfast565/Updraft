#pragma once
#include "updraft/agent/AgentEngine.h"
#include "updraft/io/QtNetwork.h"
#include "updraft/ipc_qt/QtIpc.h"

namespace updraft::agent {

// Facade: an AgentEngine plus its IPC endpoint. This is what updraftd (and the tray app's embedded mode) hosts.
//   methods: status, listProducts, checkNow, install{product,version}, rollback{product,version?}, cancel{job},
//            history{limit?}, pause, resume, setChannel{product,channel}
//   events : every AgentEngine event (jobProgress, jobFinished, stateChanged, policyUpdated, log)
class UPDRAFT_AGENT_EXPORT AgentService : public QObject {
    Q_OBJECT
public:
    explicit AgentService(AgentConfig config, QObject *parent = nullptr);
    bool start(std::string *err);
    AgentEngine &engine() { return m_engine; }
    ipc_qt::IpcServer &server() { return m_server; }

    // Read-only methods (and checkNow) are open to anyone who can connect; everything that changes what is installed or
    // when (install, rollback, setChannel, pause, resume, cancel, ...) needs root/Administrators or the agent's own user.
    static QString authorize(const QString &method, const ipc_qt::Peer &peer);
    void setPeerLookup(std::function<ipc_qt::Peer(QLocalSocket *)> f) { m_server.setPeerLookup(std::move(f)); }   // tests

private:
    ipc_qt::Reply handle(const QString &method, const QJsonObject &params);

    static std::unique_ptr<io::QtNetwork> network(const AgentConfig &config);   // with the config's proxy

    std::unique_ptr<io::QtNetwork> m_network;   // before the engine, which runs on it
    AgentEngine m_engine;
    ipc_qt::IpcServer m_server;
};

} // namespace updraft::agent
