#include "updraft/ipc/Ipc.h"

#include <memory>

#include <QEventLoop>
#include <QJsonDocument>
#include <QPointer>
#include <QTimer>

#ifdef Q_OS_UNIX
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif
#ifdef Q_OS_WIN
#include <QtCore/qt_windows.h>
#endif

namespace updraft::ipc {

namespace {
QByteArray line(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n'; }

// Splits complete lines out of `buf`; returns false when the peer exceeded kMaxLine without a newline.
bool takeLines(QByteArray &buf, QList<QByteArray> *out)
{
    int nl;
    while ((nl = buf.indexOf('\n')) >= 0) {
        if (nl > kMaxLine) return false;
        out->append(buf.left(nl));
        buf.remove(0, nl + 1);
    }
    return buf.size() <= kMaxLine;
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

Peer peerOf(QLocalSocket *socket)
{
    Peer p;
    const qintptr fd = socket->socketDescriptor();
    if (fd == -1) return p;
#if defined(Q_OS_LINUX)
    struct ucred cr{};
    socklen_t len = sizeof cr;
    if (::getsockopt(int(fd), SOL_SOCKET, SO_PEERCRED, &cr, &len) != 0) return p;   // untested
    p.uid = cr.uid;
#elif defined(Q_OS_UNIX)
    uid_t uid = 0;
    gid_t gid = 0;
    if (::getpeereid(int(fd), &uid, &gid) != 0) return p;
    p.uid = uid;
#endif
#ifdef Q_OS_UNIX
    p.known = true;
    p.sameUser = p.uid == qint64(::geteuid());
    p.admin = p.uid == 0;
#elif defined(Q_OS_WIN)
    // untested: the pipe's client process -> its token -> user SID and enabled groups
    ULONG pid = 0;
    if (!GetNamedPipeClientProcessId(reinterpret_cast<HANDLE>(fd), &pid)) return p;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return p;
    HANDLE tok = nullptr, mine = nullptr;
    const bool ok = OpenProcessToken(proc, TOKEN_QUERY, &tok) && OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &mine);
    CloseHandle(proc);
    auto info = [](HANDLE t, TOKEN_INFORMATION_CLASS c) {
        DWORD len = 0;
        GetTokenInformation(t, c, nullptr, 0, &len);
        QByteArray b(int(len), Qt::Uninitialized);
        if (!len || !GetTokenInformation(t, c, b.data(), len, &len)) b.clear();
        return b;
    };
    if (ok) {
        const QByteArray user = info(tok, TokenUser), myUser = info(mine, TokenUser), groups = info(tok, TokenGroups);
        if (!user.isEmpty() && !myUser.isEmpty()) {
            const PSID sid = reinterpret_cast<const TOKEN_USER *>(user.constData())->User.Sid;
            p.known = true;
            p.sameUser = EqualSid(sid, reinterpret_cast<const TOKEN_USER *>(myUser.constData())->User.Sid) != FALSE;
            p.admin = IsWellKnownSid(sid, WinLocalSystemSid) != FALSE;
            if (!groups.isEmpty()) {
                const auto *g = reinterpret_cast<const TOKEN_GROUPS *>(groups.constData());
                for (DWORD i = 0; i < g->GroupCount; ++i)
                    if ((g->Groups[i].Attributes & SE_GROUP_ENABLED) && IsWellKnownSid(g->Groups[i].Sid, WinBuiltinAdministratorsSid)) p.admin = true;
            }
        }
    }
    if (tok) CloseHandle(tok);
    if (mine) CloseHandle(mine);
#endif
    return p;
}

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
    it->second.buffer += s->readAll();
    QList<QByteArray> lines;
    if (!takeLines(it->second.buffer, &lines)) { it->second.buffer.clear(); s->disconnectFromServer(); return; }
    const QPointer<QLocalSocket> guard(s);
    for (const QByteArray &l : lines) {
        if (!guard) return;
        QJsonParseError pe;
        const QJsonObject req = QJsonDocument::fromJson(l, &pe).object();
        if (pe.error != QJsonParseError::NoError || !req.contains("method")) {
            s->write(line({{"error", "malformed request"}}));
            continue;
        }
        const QString method = req.value("method").toString();
        const QString denied = m_authorize ? m_authorize(method, it->second.peer) : QString();
        const Reply r = denied.isEmpty() ? m_handler(method, req.value("params").toObject()) : Reply::fail(denied);
        QJsonObject resp{{"id", req.value("id")}};
        if (r.error.isEmpty()) resp["result"] = r.result; else resp["error"] = r.error;
        s->write(line(resp));
    }
}

void IpcServer::broadcast(const QString &event, const QJsonObject &params)
{
    const QByteArray l = line({{"event", event}, {"params", params}});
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
    m_socket.write(line({{"id", id}, {"method", method}, {"params", params}}));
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
    m_buffer += m_socket.readAll();
    QList<QByteArray> lines;
    if (!takeLines(m_buffer, &lines)) { m_socket.disconnectFromServer(); return; }
    for (const QByteArray &l : lines) {
        const QJsonObject o = QJsonDocument::fromJson(l).object();
        if (o.contains("event")) { emit event(o.value("event").toString(), o.value("params").toObject()); continue; }
        const int id = o.value("id").toInt(-1);
        const auto it = m_pending.find(id);
        if (it == m_pending.end()) continue;
        const auto cb = std::move(it->second);   // moved out first: the callback may re-enter call()/disconnect
        m_pending.erase(it);
        cb(o.contains("error") ? Reply::fail(o.value("error").toString()) : Reply::ok(o.value("result").toObject()));
    }
}

} // namespace updraft::ipc
