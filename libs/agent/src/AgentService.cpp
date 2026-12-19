#include "updraft/agent/AgentService.h"
#include "updraft/core/QtJson.h"

#include <QSet>

namespace updraft::agent {

using ipc_qt::Reply;

AgentService::AgentService(AgentConfig config, QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent), m_engine(std::move(config), nam),
      m_server([this](const QString &m, const QJsonObject &p) { return handle(m, p); })
{
    m_engine.addEventListener([this](const std::string &name, const base::Json &params) {
        m_server.broadcast(QString::fromStdString(name), QtJson::toQt(params).toObject());
    });
    m_server.setAuthorizer(&AgentService::authorize);
}

QString AgentService::authorize(const QString &method, const ipc_qt::Peer &peer)
{
    static const QSet<QString> open{QStringLiteral("status"), QStringLiteral("listProducts"), QStringLiteral("history"), QStringLiteral("jobs"), QStringLiteral("checkNow")};
    if (open.contains(method)) return {};
    if (peer.known && (peer.admin || peer.sameUser)) return {};
    return peer.known ? QStringLiteral("'%1' needs administrator rights").arg(method)
                      : QStringLiteral("'%1' refused: the caller could not be identified").arg(method);
}

bool AgentService::start(QString *err)
{
    if (!m_engine.start(err)) return false;
    // System daemons: the socket is group-accessible, for the daemon's own primary group (root's: no "updraft" group is
    // created). User daemons: owner only. Either way, changes need a privileged peer (authorize()).
    return m_server.listen(QString::fromStdString(m_engine.config().ipcName), m_engine.config().scope == Scope::System, err);
}

Reply AgentService::handle(const QString &method, const QJsonObject &p)
{
    QString err;
    const auto qt = [](const base::Json &j) { return QtJson::toQt(j); };
    if (method == u"status") return Reply::ok(qt(m_engine.status()).toObject());
    if (method == u"listProducts") return Reply::ok({{"products", qt(m_engine.products())}});
    if (method == u"history") return Reply::ok({{"events", qt(m_engine.history(std::clamp(p.value("limit").toInt(100), 1, 1000)))}});
    if (method == u"jobs") return Reply::ok({{"jobs", qt(m_engine.jobs(std::clamp(p.value("limit").toInt(50), 1, 1000)))}});
    if (method == u"checkNow") { m_engine.checkNow(); return Reply::ok(); }
    if (method == u"pause") { m_engine.setPaused(true); return Reply::ok(); }
    if (method == u"resume") { m_engine.setPaused(false); m_engine.checkNow(); return Reply::ok(); }
    if (method == u"install") {
        if (!m_engine.install(p.value("product").toString(), p.value("version").toString(), &err)) return Reply::fail(err);
        return Reply::ok();
    }
    if (method == u"rollback") {
        if (!m_engine.rollback(p.value("product").toString(), p.value("version").toString(), &err)) return Reply::fail(err);
        return Reply::ok();
    }
    if (method == u"approve") {
        if (!m_engine.approve(p.value("product").toString(), p.value("version").toString(), p.value("when").toString(QStringLiteral("now")), &err)) return Reply::fail(err);
        return Reply::ok();
    }
    if (method == u"launchInstaller") {
        if (!m_engine.launchInstaller(p.value("product").toString(), p.value("version").toString(), &err)) return Reply::fail(err);
        return Reply::ok();
    }
    if (method == u"skip") {
        if (!m_engine.skip(p.value("product").toString(), p.value("version").toString(), &err)) return Reply::fail(err);
        return Reply::ok();
    }
    if (method == u"cancel") return m_engine.cancel(p.value("job").toInt(-1)) ? Reply::ok() : Reply::fail(QStringLiteral("no such running job"));
    if (method == u"setChannel") {
        const QString product = p.value("product").toString(), channel = p.value("channel").toString();
        auto rec = m_engine.db().product(product.toStdString());
        if (!rec) return Reply::fail(QStringLiteral("unknown product '%1'").arg(product));
        if (channel.isEmpty()) return Reply::fail(QStringLiteral("channel is required"));
        rec->channel = channel.toStdString();
        m_engine.db().upsertProduct(*rec);
        m_engine.checkNow();
        return Reply::ok();
    }
    return Reply::fail(QStringLiteral("unknown method '%1'").arg(method));
}

} // namespace updraft::agent
