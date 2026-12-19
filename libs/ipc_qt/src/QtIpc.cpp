#include "updraft/ipc_qt/QtIpc.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtText.h"

#include <memory>

#include <QEventLoop>
#include <QJsonDocument>
#include <QPointer>
#include <QTimer>


namespace updraft::ipc_qt {

namespace {
QByteArray bytes(const std::string &s) { return QtBytes::fromStd(s); }
ipc::Reply toStd(const Reply &r)
{
    return r.error.isEmpty() ? ipc::Reply::ok(QtJson::fromQt(r.result)) : ipc::Reply::fail(r.error.toStdString());
}
Reply fromStd(const ipc::Reply &r)
{
    return r.failed() ? Reply::fail(QString::fromStdString(r.error)) : Reply::ok(QtJson::toQt(r.result).toObject());
}
} // namespace

// ---------- server ----------

IpcServer::~IpcServer()
{
    // Sockets are children and fire `disconnected` (whose lambda touches m_clients) while the QObject base is torn
    // down, i.e. after m_clients is gone. Detach them here, while the map is still alive.
    std::map<QLocalSocket *, Client> clients;
    clients.swap(m_clients);
    for (auto &entry : clients) {
        const std::unique_ptr<QLocalSocket> socket(entry.first);   // destroyed now, not by the QObject base later
        socket->disconnect(this);
        socket->abort();
    }
}

Peer peerOf(QLocalSocket *socket) { return Peer::of(std::intptr_t(socket->socketDescriptor())); }

IpcServer::IpcServer(Handler handler, QObject *parent) : QObject(parent), m_handler(std::move(handler))
{
    connect(&m_server, &QLocalServer::newConnection, this, &IpcServer::onNewConnection);
}

bool IpcServer::listen(const QString &name, bool allowGroup, QString *err)
{
    QLocalServer::removeServer(name);   // stale socket from a crashed daemon
    m_server.setSocketOptions(allowGroup ? QLocalServer::GroupAccessOption : QLocalServer::UserAccessOption);
    if (!m_server.listen(name)) {
        if (err) *err = m_server.errorString();
        return false;
    }
    return true;
}

void IpcServer::onNewConnection()
{
    while (QLocalSocket *s = m_server.nextPendingConnection()) {
        m_clients.emplace(s, Client{{}, m_peerOf(s)});   // looked up once, when the peer connects
        connect(s, &QLocalSocket::readyRead, this, [this, s] { onReadyRead(s); });
        connect(s, &QLocalSocket::disconnected, this, [this, s] { m_clients.erase(s); s->deleteLater(); });
    }
}

void IpcServer::onReadyRead(QLocalSocket *s)
{
    auto it = m_clients.find(s);
    if (it == m_clients.end()) return;
    std::vector<std::string> lines;
    if (!it->second.lines.feed(QtBytes::view(s->readAll()), &lines)) { s->disconnectFromServer(); return; }
    const QPointer<QLocalSocket> guard(s);
    const Peer peer = it->second.peer;   // the handler may run a nested loop that erases this entry
    for (const std::string &l : lines) {
        if (!guard) return;
        const auto req = ipc::Protocol::parseRequest(l);
        if (!req) {
            s->write(bytes(ipc::Protocol::malformed()));
            continue;
        }
        const QString method = QString::fromStdString(req->method);
        const QString denied = m_authorize ? m_authorize(method, peer) : QString();
        const Reply r = denied.isEmpty() ? m_handler(method, QtJson::toQt(req->params).toObject()) : Reply::fail(denied);
        if (guard) s->write(bytes(ipc::Protocol::response(req->id, toStd(r))));
    }
}

void IpcServer::broadcast(const QString &event, const QJsonObject &params)
{
    const QByteArray l = bytes(ipc::Protocol::event(event.toStdString(), QtJson::fromQt(params)));
    // Writing can make a socket report a disconnect synchronously, which erases it from m_clients:
    // iterate over a snapshot of guarded pointers, never over the map itself.
    QList<QPointer<QLocalSocket>> targets;
    for (const auto &entry : m_clients) targets.append(entry.first);
    for (const auto &t : targets)
        if (t && m_clients.count(t.data())) t->write(l);
}

// ---------- client ----------

IpcClient::IpcClient(QObject *parent) : QObject(parent)
{
    connect(&m_socket, &QLocalSocket::connected, this, &IpcClient::connected);
    connect(&m_socket, &QLocalSocket::disconnected, this, [this] {
        std::map<int, std::function<void(Reply)>> pending;
        pending.swap(m_pending);
        for (auto &entry : pending) entry.second(Reply::fail(QStringLiteral("connection closed")));
        emit disconnected();
    });
    connect(&m_socket, &QLocalSocket::readyRead, this, &IpcClient::onReadyRead);
}

void IpcClient::connectTo(const QString &name) { m_socket.connectToServer(name); }

bool IpcClient::waitConnected(int timeoutMs) { return isConnected() || m_socket.waitForConnected(timeoutMs); }

void IpcClient::call(const QString &method, const QJsonObject &params, std::function<void(Reply)> cb)
{
    const int id = m_nextId++;
    m_pending.emplace(id, std::move(cb));
    m_socket.write(bytes(ipc::Protocol::request(id, method.toStdString(), QtJson::fromQt(params))));
}

Reply IpcClient::callSync(const QString &method, const QJsonObject &params, int timeoutMs)
{
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    Reply out = Reply::fail(QStringLiteral("timed out"));
    bool done = false;
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    call(method, params, [&](Reply r) { out = std::move(r); done = true; loop.quit(); });
    if (!done) { timer.start(timeoutMs); loop.exec(); }
    return out;
}

void IpcClient::onReadyRead()
{
    std::vector<std::string> lines;
    if (!m_lines.feed(QtBytes::view(m_socket.readAll()), &lines)) { m_socket.disconnectFromServer(); return; }
    for (const std::string &l : lines) {
        const ipc::Incoming in = ipc::Protocol::parseIncoming(l);
        if (in.kind == ipc::Incoming::Kind::Event) {
            emit event(QString::fromStdString(in.event), QtJson::toQt(in.params).toObject());
            continue;
        }
        const auto it = in.kind == ipc::Incoming::Kind::Response ? m_pending.find(int(in.id)) : m_pending.end();
        if (it == m_pending.end()) continue;
        const auto cb = std::move(it->second);   // moved out first: the callback may re-enter call()/disconnect
        m_pending.erase(it);
        cb(fromStd(in.reply));
    }
}

} // namespace updraft::ipc_qt
