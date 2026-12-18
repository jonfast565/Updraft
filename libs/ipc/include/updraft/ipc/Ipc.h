#pragma once
#include "updraft/ipc/Export.h"

#include <QHash>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <functional>
#include <map>

// JSON-lines RPC over a local socket (named pipe on Windows, Unix socket elsewhere).
//   request   {"id":7,"method":"status","params":{...}}
//   response  {"id":7,"result":{...}}  |  {"id":7,"error":"message"}
//   event     {"event":"jobProgress","params":{...}}      (server -> every client)
// One JSON document per line, at most kMaxLine bytes: a peer cannot make the other side buffer without bound.
namespace updraft::ipc {

constexpr qint64 kMaxLine = 1 << 20;

// Handler outcome: either a result object or an error message.
struct Reply {
    QJsonObject result;
    QString error;
    static Reply ok(QJsonObject r = {}) { Reply x; x.result = std::move(r); return x; }
    static Reply fail(QString e) { Reply x; x.error = std::move(e); return x; }
};
using Handler = std::function<Reply(const QString &method, const QJsonObject &params)>;

// Who is on the other end of a connection, from the operating system (not from anything the peer sends).
struct UPDRAFT_IPC_EXPORT Peer {
    bool known = false;      // false: the OS could not tell (treat as unprivileged)
    qint64 uid = -1;         // POSIX
    bool sameUser = false;   // the peer runs as the same user as this process
    bool admin = false;      // root, or (Windows, untested) SYSTEM / an enabled Administrators membership
};
UPDRAFT_IPC_EXPORT Peer peerOf(QLocalSocket *socket);
// "" = allowed, else the error returned to the peer instead of calling the handler.
using Authorizer = std::function<QString(const QString &method, const Peer &peer)>;

class UPDRAFT_IPC_EXPORT IpcServer : public QObject {
    Q_OBJECT
public:
    ~IpcServer() override;
    explicit IpcServer(Handler handler, QObject *parent = nullptr);
    // `allowGroup`: the socket is also open to the process's primary group (system daemons); otherwise owner-only.
    bool listen(const QString &name, bool allowGroup, QString *err);
    void setAuthorizer(Authorizer a) { m_authorize = std::move(a); }
    void setPeerLookup(std::function<Peer(QLocalSocket *)> f) { m_peerOf = std::move(f); }   // tests
    void broadcast(const QString &event, const QJsonObject &params);
    int clientCount() const { return m_clients.size(); }
    QString name() const { return m_server.fullServerName(); }

private:
    struct Client { QByteArray buffer; Peer peer; };
    void onNewConnection();
    void onReadyRead(QLocalSocket *s);

    Handler m_handler;
    Authorizer m_authorize;
    std::function<Peer(QLocalSocket *)> m_peerOf = peerOf;
    QLocalServer m_server;
    std::map<QLocalSocket *, Client> m_clients;
};

class UPDRAFT_IPC_EXPORT IpcClient : public QObject {
    Q_OBJECT
public:
    explicit IpcClient(QObject *parent = nullptr);
    void connectTo(const QString &name);
    bool waitConnected(int timeoutMs = 3000);
    bool isConnected() const { return m_socket.state() == QLocalSocket::ConnectedState; }
    void call(const QString &method, const QJsonObject &params, std::function<void(Reply)> cb);
    // Blocking convenience for CLIs and tests (spins a local event loop).
    Reply callSync(const QString &method, const QJsonObject &params = {}, int timeoutMs = 10000);

signals:
    void connected();
    void disconnected();
    void event(const QString &name, const QJsonObject &params);

private:
    void onReadyRead();

    QLocalSocket m_socket;
    QByteArray m_buffer;
    int m_nextId = 1;
    std::map<int, std::function<void(Reply)>> m_pending;
};

} // namespace updraft::ipc
