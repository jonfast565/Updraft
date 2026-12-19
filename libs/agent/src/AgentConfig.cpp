#include "updraft/agent/AgentConfig.h"
#include "updraft/core/QtJson.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/core/Platform.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace updraft::agent {

std::optional<AgentConfig> AgentConfig::fromJson(const QByteArray &json, QString *error)
{
    auto fail = [&](const QString &m) -> std::optional<AgentConfig> { if (error) *error = m; return std::nullopt; };
    QJsonParseError pe;
    const QJsonObject o = QJsonDocument::fromJson(json, &pe).object();
    if (pe.error != QJsonParseError::NoError) return fail(QStringLiteral("config is not valid JSON: %1").arg(pe.errorString()));
    AgentConfig c;
    const QString scope = o.value("scope").toString("system");
    if (scope != u"system" && scope != u"user") return fail(QStringLiteral("scope must be 'system' or 'user'"));
    c.scope = scope == u"user" ? Scope::User : Scope::System;
    c.stateDir = o.value("state_dir").toString(paths::stateDir(c.scope));
    if (o.contains("source")) {
        const QJsonObject so = o.value("source").toObject();
        c.source.kind = so.value("kind").toString(c.source.kind);
        if (c.source.kind != u"github" && c.source.kind != u"https") return fail(QStringLiteral("source.kind must be 'github' or 'https'"));
        if (c.source.kind == u"https") {
            c.source.url = QUrl(so.value("url").toString());
            const QUrl &u = c.source.url;
            const bool local = u.scheme() == u"http" && (u.host() == u"127.0.0.1" || u.host() == u"localhost");
            // credentials go in "authorization", never in the URL (which is shown in status and logs)
            if (!u.userInfo().isEmpty()) return fail(QStringLiteral("source.url must not contain a user name or password; use source.authorization"));
            if (!u.isValid() || u.isRelative() || !(u.scheme() == u"https" || u.isLocalFile() || local) || u.hasQuery() || u.hasFragment())
                return fail(QStringLiteral("source.url must be an https URL (or file:/// for a local mirror), without ?query or #fragment"));
            c.source.authorization = so.value("authorization").toString().toUtf8();
            if (c.source.authorization.contains('\r') || c.source.authorization.contains('\n')) return fail(QStringLiteral("source.authorization must be a single line"));
        }
    }
    if (o.contains("report")) {
        const QJsonObject ro = o.value("report").toObject();
        c.report.url = QUrl(ro.value("url").toString());
        const QUrl &u = c.report.url;
        const bool local = u.scheme() == u"http" && (u.host() == u"127.0.0.1" || u.host() == u"localhost");
        if (!u.userInfo().isEmpty()) return fail(QStringLiteral("report.url must not contain a user name or password; use report.token"));
        if (!u.isValid() || u.isRelative() || !(u.scheme() == u"https" || local)) return fail(QStringLiteral("report.url must be an https URL"));
        c.report.state = ro.value("state").toBool(true);
        c.report.telemetry = ro.value("telemetry").toBool(false);
        c.report.identify = ro.value("identify").toBool(false);
        c.report.commands = ro.value("commands").toBool(false);
        c.report.label = ro.value("label").toString();
        if (c.report.label.size() > 60 || c.report.label.contains(u'\n')) return fail(QStringLiteral("report.label must be one line of at most 60 characters"));
        c.report.token = ro.value("token").toString();
        if (c.report.token.contains(u'\r') || c.report.token.contains(u'\n')) return fail(QStringLiteral("report.token must be a single line"));
    }
    if (o.contains("external_installers")) {
        const QJsonObject eo = o.value("external_installers").toObject();
        c.externalInstallers.enabled = eo.value("enabled").toBool(false);
        static const QRegularExpression productRe(QStringLiteral("^[A-Za-z0-9._-]{1,80}$")), hostRe(QStringLiteral("^[A-Za-z0-9.-]{1,253}$"));
        for (const QJsonValue &v : eo.value("products").toArray()) {
            if (!productRe.match(v.toString()).hasMatch()) return fail(QStringLiteral("external_installers.products must be product names"));
            c.externalInstallers.products << v.toString();
        }
        for (const QJsonValue &v : eo.value("licenses").toArray()) {
            if (v.toString().isEmpty() || v.toString().size() > 120) return fail(QStringLiteral("external_installers.licenses must be licence names"));
            c.externalInstallers.licenses << v.toString();
        }
        for (const QJsonValue &v : eo.value("hosts").toArray()) {
            if (!hostRe.match(v.toString()).hasMatch()) return fail(QStringLiteral("external_installers.hosts must be host names (no scheme, port or path)"));
            c.externalInstallers.hosts << v.toString().toLower();
        }
    }
    const bool github = c.source.kind == u"github";
    c.policyRepo = RepoRef::parse(o.value("policy_repo").toString().toStdString());
    if (github && !c.policyRepo.isValid()) return fail(QStringLiteral("policy_repo must be 'owner/repo'"));
    c.policyPath = o.value("policy_path").toString(c.policyPath);
    c.policyRef = o.value("policy_ref").toString(c.policyRef);
    c.publicKey = o.value("public_key").toString().toUtf8();
    if (c.publicKey.isEmpty()) return fail(QStringLiteral("public_key (base64 Ed25519) is required: updates are never accepted unsigned"));
    c.machineId = o.value("machine_id").toString(updraft::machineId());
    for (const QJsonValue &g : o.value("host_groups").toArray()) c.hostGroups << g.toString();
    c.platform = o.value("platform").toString(updraft::currentPlatformId());
    c.keepPackages = std::max(1, o.value("keep_packages").toInt(c.keepPackages));
    c.undoWindowHours = std::max(0, o.value("undo_window_hours").toInt(c.undoWindowHours));
    c.checkIntervalMinutes = std::max(1, o.value("check_interval_minutes").toInt(c.checkIntervalMinutes));
    c.jitterPercent = std::clamp(o.value("jitter_percent").toInt(c.jitterPercent), 0, 50);
    c.deferOnMetered = o.value("defer_on_metered").toBool(c.deferOnMetered);
    QString error_;
    static const QStringList kModes = {"auto", "ask", "download-only"};
    c.installMode = o.value("install_mode").toString(c.installMode);
    if (!kModes.contains(c.installMode)) {
        if (error) *error = QStringLiteral("install_mode must be auto, ask or download-only");
        return std::nullopt;
    }
    if (o.contains("install_schedule")) {
        std::string why0;
        const auto s = InstallSchedule::fromJson(QtJson::fromQt(o.value("install_schedule")), &why0);
        if (!s) { if (error) *error = QStringLiteral("install_schedule: ") + QString::fromStdString(why0); return std::nullopt; }
        c.installSchedule = *s;
    }
    c.maxBytesPerSec = std::max<qint64>(0, qint64(o.value("max_bytes_per_sec").toDouble(0)));
    QString why;
    if (o.contains("maintenance_window")) {
        std::string whyW;
        const auto w = MaintenanceWindow::fromJson(QtJson::fromQt(o.value("maintenance_window")), &whyW);
        if (!w) return fail(QString::fromStdString(whyW));
        c.maintenanceWindow = *w;
    }
    if (o.contains("proxy")) {
        std::string whyP;
        const auto px = ProxySpec::parse(o.value("proxy").toString().toStdString(), &whyP);
        if (!px) return fail(QString::fromStdString(whyP));
        c.proxy = px;
    }
    c.ipcName = o.value("ipc_name").toString(paths::ipcSocketName(c.scope));
    const QString api = o.value("github_api").toString();
    if (!api.isEmpty()) {
        const QUrl u(api);
        if (!u.isValid() || (u.scheme() != u"https" && u.host() != u"127.0.0.1" && u.host() != u"localhost"))
            return fail(QStringLiteral("github_api must be an https URL"));
        c.github.apiBase = u.toEncoded().toStdString();
    }
    c.github.token = o.value("github_token").toString().toStdString();
    c.swapHelper = o.value("swap_helper").toString();
    for (const QJsonValue &v : o.value("self_restart_command").toArray()) c.selfRestartCommand << v.toString();
    for (const QJsonValue &v : o.value("self_stop_command").toArray()) c.selfStopCommand << v.toString();
    for (const QJsonValue &v : o.value("products").toArray()) {
        const QJsonObject p = v.toObject();
        ProductConfig pc;
        pc.name = p.value("name").toString();
        pc.repo = RepoRef::parse(p.value("repo").toString().toStdString());
        if (pc.name.isEmpty() || (github && !pc.repo.isValid())) return fail(QStringLiteral("every product needs a name and a repo ('owner/repo')"));
        if (!github && !StaticLayout::validSegment(pc.name.toStdString())) return fail(QStringLiteral("product name '%1' cannot be used in an update server path").arg(pc.name));
        pc.channel = p.value("channel").toString(pc.channel);
        pc.installDir = p.value("install_dir").toString();
        pc.tagPrefix = p.value("tag_prefix").toString(pc.tagPrefix);
        for (const QJsonValue &h : p.value("health_check").toArray()) pc.healthCheck << h.toString();
        pc.healthCheckTimeoutMs = p.value("health_check_timeout_ms").toInt(pc.healthCheckTimeoutMs);
        pc.installMode = p.value("install_mode").toString();
        if (!pc.installMode.isEmpty() && !kModes.contains(pc.installMode)) {
            if (error) *error = QStringLiteral("%1: install_mode must be auto, ask or download-only").arg(pc.name);
            return std::nullopt;
        }
        if (p.contains("install_schedule")) {
            std::string why2;
            const auto s = InstallSchedule::fromJson(QtJson::fromQt(p.value("install_schedule")), &why2);
            if (!s) { if (error) *error = QStringLiteral("%1: install_schedule: %2").arg(pc.name, QString::fromStdString(why2)); return std::nullopt; }
            pc.installSchedule = *s;
        }
        pc.self = p.value("self").toBool(false);
        pc.selfConfirmMs = std::max(1, p.value("self_confirm_ms").toInt(pc.selfConfirmMs));
        pc.selfSwapTimeoutMs = std::max(pc.selfConfirmMs + 1000, p.value("self_swap_timeout_ms").toInt(pc.selfSwapTimeoutMs));
        c.products << pc;
    }
    return c;
}

} // namespace updraft::agent
