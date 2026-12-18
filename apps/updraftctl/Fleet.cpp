#include "Fleet.h"
#include "updraft/base/Time.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtText.h"

#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleSchema.h"

#include <QFile>
#include "updraft/publish/SigningKey.h"

#include <QCommandLineParser>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTextStream>
#include <QUrlQuery>

namespace {
constexpr int kOk = 0, kFail = 1, kUsage = 2;
QTextStream &out() { static QTextStream s(stdout); return s; }
QTextStream &err() { static QTextStream s(stderr); return s; }
} // namespace

namespace {
// One admin API call; nullopt (and *error) when it can't be made or the server says no.
std::optional<QJsonObject> adminCall(const QString &server, const QString &token, const QByteArray &method, const QString &path, const QByteArray &body, QString *error)
{
    QUrl url(server);
    if (!url.isValid() || (url.scheme() != u"https" && url.scheme() != u"http")) { *error = QStringLiteral("--server must be an http(s) URL"); return std::nullopt; }
    url.setPath((url.path().endsWith(u'/') ? url.path().chopped(1) : url.path()) + path);
    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    req.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray("application/json"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(30000);
    QNetworkReply *reply = nam.sendCustomRequest(req, method, body);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
    if (status == 401) { *error = QStringLiteral("the fleet server refused the token (--token)"); return std::nullopt; }
    if (status != 200) { *error = status ? QStringLiteral("fleet server: HTTP %1 %2").arg(status).arg(o.value(u"message").toString()) : reply->errorString(); return std::nullopt; }
    return o;
}

QString tokenFrom(const QCommandLineParser &p) { return p.isSet("token") ? p.value("token") : qEnvironmentVariable("UPDRAFT_FLEET_TOKEN"); }

int cmdMachines(const QCommandLineParser &p)
{
    QString why;
    const auto r = adminCall(p.value("server"), tokenFrom(p), "GET", QStringLiteral("/admin/machines"), {}, &why);
    if (!r) { err() << "error: " << why << "\n"; return kFail; }
    if (p.isSet("json")) { out() << QJsonDocument(*r).toJson(); return kOk; }
    const QJsonArray ms = r->value(u"machines").toArray();
    if (ms.isEmpty()) { out() << "no machines yet\n"; return kOk; }
    for (const QJsonValue &v : ms) {
        const QJsonObject m = v.toObject();
        const QJsonObject c = m.value(u"compliance").toObject();
        QStringList products;
        for (const QJsonValue &pv : m.value(u"products").toArray()) products << pv.toObject().value(u"product").toString() + ' ' + pv.toObject().value(u"installed").toString();
        out() << m.value(u"id").toString().left(12) << "  " << m.value(u"presence").toString().leftJustified(8) << "  "
              << (m.value(u"label").toString().isEmpty() ? QStringLiteral("-") : m.value(u"label").toString()) << "  [" << products.join(", ") << "]  "
              << "pass " << c.value(u"pass").toInt() << " fail " << c.value(u"fail").toInt() << " unknown " << c.value(u"unknown").toInt() << "\n";
    }
    return kOk;
}

int cmdCompliance(const QCommandLineParser &p)
{
    QString why;
    const auto r = adminCall(p.value("server"), tokenFrom(p), "GET", QStringLiteral("/admin/compliance"), {}, &why);
    if (!r) { err() << "error: " << why << "\n"; return kFail; }
    if (p.isSet("json")) { out() << QJsonDocument(*r).toJson(); return kOk; }
    const QJsonArray rules = r->value(u"rules").toArray();
    if (rules.isEmpty()) { out() << "no compliance rules (PUT /admin/rules, or add one in the console)\n"; return kOk; }
    bool anyFail = false;
    for (const QJsonValue &v : rules) {
        const QJsonObject o = v.toObject();
        out() << o.value(u"id").toString() << ": pass " << o.value(u"pass").toInt() << ", fail " << o.value(u"fail").toInt() << ", unknown " << o.value(u"unknown").toInt() << "   " << o.value(u"title").toString() << "\n";
        for (const QJsonValue &f : o.value(u"failing").toArray()) { out() << "    " << f.toObject().value(u"machine").toString().left(12) << "  " << f.toObject().value(u"evidence").toString() << "\n"; anyFail = true; }
    }
    return p.isSet("fail-on-noncompliant") && anyFail ? kFail : kOk;   // for scripts and CI
}

int cmdPush(const QCommandLineParser &p)
{
    using namespace updraft::fleet;
    const auto action = CommandCodec::actionFromName(p.value("action").toStdString());
    if (!action) { err() << "error: --action must be install, rollback, check-now, pause or resume\n"; return kUsage; }
    CommandTarget target;
    target.all = p.isSet("all");
    target.groups = updraft::QtText::toStd(p.values("group"));
    target.machines = updraft::QtText::toStd(p.values("machine"));
    if (int(target.all) + int(!target.groups.empty()) + int(!target.machines.empty()) != 1) { err() << "error: choose exactly one of --all, --group G (repeatable), --machine ID (repeatable)\n"; return kUsage; }
    const auto key = updraft::publish::loadSigningKey(p.value("key"));
    if (!key.ok()) { err() << "error: " << key.error << "\n"; return kUsage; }
    QString why;
    const QString token = tokenFrom(p);
    const auto existing = adminCall(p.value("server"), token, "GET", QStringLiteral("/admin/commands"), {}, &why);
    if (!existing) { err() << "error: " << why << "\n"; return kFail; }
    const int minutes = p.isSet("valid-for") ? p.value("valid-for").toInt() : 24 * 60;
    const auto built = CommandBuilder::build(*action, p.value("product").toStdString(), p.value("version").toStdString(), target, p.isSet("override-window"),
                                             updraft::base::Time::now(), CommandBuilder::highestSerial(updraft::QtJson::fromQt(existing->value(u"commands"))),
                                             minutes, p.value("accept-license").toStdString());
    if (!built.command) { err() << "error: " << built.error << "\n"; return kUsage; }
    const QByteArray envelope = updraft::QtBytes::fromStd(CommandSigner::sign(*built.command, updraft::QtBytes::view(key.key)));
    if (envelope.isEmpty()) { err() << "error: could not sign the command with that key\n"; return kFail; }
    if (p.isSet("dry-run")) { out() << QString::fromUtf8(envelope) << "\n"; return kOk; }
    const auto sent = adminCall(p.value("server"), token, "POST", QStringLiteral("/admin/commands"), envelope, &why);
    if (!sent) { err() << "error: " << why << "\n"; return kFail; }
    out() << "queued " << sent->value(u"id").toString() << " (serial " << built.command->serial << "); machines pick it up at their next report\n";
    return kOk;
}
} // namespace

std::optional<QJsonObject> fetchFleetSummary(const QString &server, const QString &token, const QString &product, const QString &channel,
                                             int staleDays, QString *error)
{
    QUrl url(server);
    if (!url.isValid() || (url.scheme() != u"https" && url.scheme() != u"http")) { *error = QStringLiteral("--server must be an http(s) URL"); return std::nullopt; }
    url.setPath(url.path().endsWith(u'/') ? url.path() + QStringLiteral("admin/fleet") : url.path() + QStringLiteral("/admin/fleet"));
    QUrlQuery q;
    if (!product.isEmpty()) q.addQueryItem(QStringLiteral("product"), product);
    if (!channel.isEmpty()) q.addQueryItem(QStringLiteral("channel"), channel);
    q.addQueryItem(QStringLiteral("stale_days"), QString::number(staleDays));
    url.setQuery(q);
    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(30000);
    QNetworkReply *reply = nam.get(req);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
    if (status == 401) { *error = QStringLiteral("the fleet server refused the token (--token)"); return std::nullopt; }
    if (status != 200) { *error = status ? QStringLiteral("fleet server: HTTP %1 %2").arg(status).arg(o.value(u"message").toString()) : reply->errorString(); return std::nullopt; }
    return o;
}

QString newestVersionLine(const QJsonObject &product, double maxRate, bool *above)
{
    const QJsonObject n = product.value(u"newest").toObject();
    *above = false;
    if (n.isEmpty()) return {};
    const double rate = n.value(u"failure_rate").toDouble();
    *above = rate > maxRate;
    return QStringLiteral("newest %1: %2 attempt(s), %3 failed (%4%)")
        .arg(n.value(u"version").toString()).arg(n.value(u"attempts").toInt()).arg(n.value(u"failed").toInt())
        .arg(QString::number(rate * 100, 'f', rate * 100 < 10 ? 1 : 0));
}

// updraftctl fleet rules check FILE [--json]   |   updraftctl fleet rules reference
int cmdRules(const QStringList &args)
{
    using namespace updraft::fleet;
    QCommandLineParser p;
    p.addOption({"json", "check: print the compiled rules as the JSON the server stores"});
    p.addPositionalArgument("verb", "check FILE | reference");
    if (!p.parse(args)) { err() << "error: " << p.errorText() << "\n"; return kUsage; }
    const QStringList a = p.positionalArguments();
    if (a.value(0) == "reference" && a.size() == 1) { out() << RuleSchema::markdown(); return kOk; }
    if (a.value(0) != "check" || a.size() != 2) {
        err() << "usage: updraftctl fleet rules check FILE [--json]\n       updraftctl fleet rules reference\n";
        return kUsage;
    }
    QFile f(a[1]);
    if (!f.open(QIODevice::ReadOnly)) { err() << "error: cannot read " << a[1] << ": " << f.errorString() << "\n"; return kFail; }
    const QByteArray text = f.readAll();
    const RuleLanguage::Result r = RuleLanguage::parse(std::string_view(text.constData(), size_t(text.size())));
    for (const Diagnostic &d : r.errors) err() << a[1] << ":" << d.line << ":" << d.column << ": error: " << d.message << "\n";
    if (!r.ok()) { err() << r.errors.size() << " error(s); nothing was accepted\n"; return kFail; }
    if (p.isSet("json")) {
        QJsonArray rules;
        for (const ComplianceRule &rule : r.rules) rules.append(updraft::QtJson::toQt(RuleParser::toJson(rule)));
        out() << QJsonDocument(QJsonObject{{"rules", rules}}).toJson();
    } else out() << r.rules.size() << " rule(s) OK\n";
    return kOk;
}

int cmdFleet(const QStringList &args)
{
    if (args.value(1) == "rules") return cmdRules(args.mid(1));
    QCommandLineParser p;
    p.addOptions({{"server", "Fleet server base URL (updraft-fleet-server)", "url"}, {"token", "Admin token (or UPDRAFT_FLEET_TOKEN)", "token"},
                  {"product", "Only this product (push: the product to install or roll back)", "name"}, {"channel", "Only machines on this channel", "name"},
                  {"stale-days", "List machines not seen for this many days (default 7)", "n"},
                  {"max-failure-rate", "Warn when the newest version fails more often than this (default 0.05)", "rate"},
                  {"json", "Print the server's JSON"},
                  {"fail-on-noncompliant", "compliance: exit 1 when any machine fails a rule"},
                  {"action", "push: install, rollback, check-now, pause or resume", "name"}, {"version", "push install: version to install", "x.y.z"},
                  {"all", "push: every machine"}, {"group", "push: machines in this host group (repeatable)", "group"}, {"machine", "push: this machine id (repeatable)", "id"},
                  {"key", "push: Ed25519 secret key file (or UPDRAFT_SIGNING_KEY)", "file"}, {"valid-for", "push: minutes the command stays valid (default 1440)", "minutes"},
                  {"override-window", "push install: ignore the maintenance window"}, {"accept-license", "push install: the licence of a vendor installer you accept for these machines", "name"}, {"dry-run", "push: print the signed command instead of sending it"}});
    p.addPositionalArgument("status", "status|machines|compliance|push");
    if (!p.parse(args)) { err() << "error: " << p.errorText() << "\n"; return kUsage; }
    const QStringList verbs{"status", "machines", "compliance", "push"};
    if (p.positionalArguments().size() != 1 || !verbs.contains(p.positionalArguments().first()) || !p.isSet("server")) {
        err() << "usage: updraftctl fleet status --server URL --token T [--product P] [--channel C] [--stale-days N] [--max-failure-rate R] [--json]\n"
                 "       updraftctl fleet machines|compliance --server URL --token T [--json] [--fail-on-noncompliant]\n"
                 "       updraftctl fleet rules check FILE [--json] | reference      (the rule language; no server needed)\n"
                 "       updraftctl fleet push --server URL --token T --key FILE --action install|rollback|check-now|pause|resume [--product P --version V]\n"
                 "                             (--all | --group G ... | --machine ID ...) [--valid-for MIN] [--override-window] [--accept-license NAME] [--dry-run]\n";
        return kUsage;
    }
    const QString verb = p.positionalArguments().first();
    if (verb == "machines") return cmdMachines(p);
    if (verb == "compliance") return cmdCompliance(p);
    if (verb == "push") return cmdPush(p);
    const QString token = p.isSet("token") ? p.value("token") : qEnvironmentVariable("UPDRAFT_FLEET_TOKEN");
    const int stale = p.isSet("stale-days") ? p.value("stale-days").toInt() : 7;
    const double maxRate = p.isSet("max-failure-rate") ? p.value("max-failure-rate").toDouble() : 0.05;
    QString why;
    const auto s = fetchFleetSummary(p.value("server"), token, p.value("product"), p.value("channel"), stale, &why);
    if (!s) { err() << "error: " << why << "\n"; return kFail; }
    if (p.isSet("json")) { out() << QJsonDocument(*s).toJson(); return kOk; }
    const QJsonArray products = s->value(u"products").toArray();
    if (products.isEmpty()) { out() << "no reports yet\n"; return kOk; }
    for (const QJsonValue &pv : products) {
        const QJsonObject pr = pv.toObject();
        out() << pr.value(u"product").toString() << ": " << pr.value(u"machines").toInt() << " machine(s)\n";
        QStringList versions;
        for (const QJsonValue &v : pr.value(u"versions").toArray())
            versions << QStringLiteral("%1 ×%2").arg(v.toObject().value(u"version").toString()).arg(v.toObject().value(u"machines").toInt());
        out() << "  versions:   " << versions.join(QStringLiteral("   ")) << "\n";
        bool above = false;
        if (const QString n = newestVersionLine(pr, maxRate, &above); !n.isEmpty())
            out() << "  " << n << (above ? QStringLiteral("   <- above %1%: consider pausing the rollout").arg(maxRate * 100) : QString()) << "\n";
        QStringList failures;
        for (const QJsonValue &f : pr.value(u"failures").toArray())
            failures << QStringLiteral("%1 %2 ×%3").arg(f.toObject().value(u"version").toString(), f.toObject().value(u"error_code").toString()).arg(f.toObject().value(u"count").toInt());
        out() << "  failures:   " << (failures.isEmpty() ? QStringLiteral("none") : failures.join(QStringLiteral(", "))) << "\n";
        out() << "  rollbacks:  " << pr.value(u"rollbacks").toInt() << "\n";
        QStringList ready;
        for (const QJsonValue &r : pr.value(u"ready").toArray())
            ready << QStringLiteral("%1 ×%2 (%3)").arg(r.toObject().value(u"version").toString()).arg(r.toObject().value(u"machines").toInt()).arg(r.toObject().value(u"reason").toString());
        if (!ready.isEmpty()) out() << "  downloaded: " << ready.join(QStringLiteral("   ")) << "\n";
        QStringList scheduled;
        for (const QJsonValue &r : pr.value(u"scheduled").toArray())
            scheduled << QStringLiteral("%1 ×%2").arg(r.toObject().value(u"install_at").toString()).arg(r.toObject().value(u"machines").toInt());
        if (!scheduled.isEmpty()) out() << "  installs at: " << scheduled.join(QStringLiteral("   ")) << "\n";
        const QJsonArray staleList = pr.value(u"stale").toArray();
        out() << "  not seen for " << stale << " day(s): " << (staleList.isEmpty() ? QStringLiteral("none") : QString::number(staleList.size())) << "\n";
        for (const QJsonValue &m : staleList)
            out() << "    " << m.toObject().value(u"machine").toString() << "  " << m.toObject().value(u"version").toString() << "  last seen " << m.toObject().value(u"last_seen").toString() << "\n";
    }
    return kOk;
}
