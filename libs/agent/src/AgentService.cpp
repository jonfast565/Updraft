#include "updraft/agent/AgentService.h"
#include "updraft/core/QtJson.h"

#include <QSet>

namespace updraft::agent {

using ipc_qt::Reply;

AgentService::AgentService(AgentConfig config, QObject *parent)
    : QObject(parent), m_network(network(config)),
      m_engine(std::move(config), AgentIo{m_network->http(), m_network->scheduler(), &io::QtNetwork::metered}),
      m_server([this](const QString &m, const QJsonObject &p) { return handle(m, p); })
{
    m_engine.addEventListener([this](const std::string &name, const base::Json &params) {
        m_server.broadcast(QString::fromStdString(name), QtJson::toQt(params).toObject());
    });
    m_server.setAuthorizer(&AgentService::authorize);
}

std::unique_ptr<io::QtNetwork> AgentService::network(const AgentConfig &config)
{
    auto net = std::make_unique<io::QtNetwork>();
    if (const auto &px = config.proxy)
        net->setProxy({px->type == ProxySpec::Type::Socks5, px->host, px->port, px->user, px->password});
    return net;
}

QString AgentService::authorize(const QString &method, const ipc_qt::Peer &peer)
{
    static const QSet<QString> open{QStringLiteral("status"), QStringLiteral("listProducts"), QStringLiteral("history"), QStringLiteral("jobs"), QStringLiteral("checkNow")};
    if (open.contains(method)) return {};
    if (peer.known && (peer.admin || peer.sameUser)) return {};
    return peer.known ? QStringLiteral("'%1' needs administrator rights").arg(method)
                      : QStringLiteral("'%1' refused: the caller could not be identified").arg(method);
}

bool AgentService::start(std::string *err)
{
    if (!m_engine.start(err)) return false;
    // System daemons: the socket is group-accessible, for the daemon's own primary group (root's: no "updraft" group is
    // created). User daemons: owner only. Either way, changes need a privileged peer (authorize()).
    QString why;
    if (m_server.listen(QString::fromStdString(m_engine.config().ipcName), m_engine.config().scope == Scope::System, &why)) return true;
    if (err) *err = why.toStdString();
    return false;
}

Reply AgentService::handle(const QString &method, const QJsonObject &p)
{
    const auto qt = [](const base::Json &j) { return QtJson::toQt(j); };
    const auto arg = [&p](const char *key) { return p.value(QLatin1StringView(key)).toString().toStdString(); };
    std::string serr;
    const auto done = [&serr](bool ok) { return ok ? Reply::ok() : Reply::fail(QString::fromStdString(serr)); };
    if (method == u"status") return Reply::ok(qt(m_engine.status()).toObject());
    if (method == u"listProducts") return Reply::ok({{"products", qt(m_engine.products())}});
    if (method == u"history") return Reply::ok({{"events", qt(m_engine.history(std::clamp(p.value("limit").toInt(100), 1, 1000)))}});
    if (method == u"jobs") return Reply::ok({{"jobs", qt(m_engine.jobs(std::clamp(p.value("limit").toInt(50), 1, 1000)))}});
    if (method == u"checkNow") { m_engine.checkNow(); return Reply::ok(); }
    if (method == u"pause") { m_engine.setPaused(true); return Reply::ok(); }
    if (method == u"resume") { m_engine.setPaused(false); m_engine.checkNow(); return Reply::ok(); }
    if (method == u"install") return done(m_engine.install(arg("product"), arg("version"), &serr));
    if (method == u"rollback") return done(m_engine.rollback(arg("product"), arg("version"), &serr));
    if (method == u"approve") return done(m_engine.approve(arg("product"), arg("version"), p.value("when").toString(QStringLiteral("now")).toStdString(), &serr));
    if (method == u"launchInstaller") return done(m_engine.launchInstaller(arg("product"), arg("version"), &serr));
    if (method == u"skip") return done(m_engine.skip(arg("product"), arg("version"), &serr));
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
