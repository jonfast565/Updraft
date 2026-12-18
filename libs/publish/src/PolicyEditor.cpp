#include "updraft/publish/PolicyEditor.h"
#include "updraft/core/QtText.h"
#include "updraft/core/QtJson.h"

#include "updraft/core/Version.h"
#include "updraft/model/InstallSchedule.h"
#include "updraft/model/Policy.h"
#include "updraft/model/SignedDocument.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace updraft::publish {

namespace {
QString badVersion(const QString &v) { return Version::parse(v) ? QString() : QStringLiteral("'%1' is not a valid semantic version").arg(v); }
QString canon(const QString &v) { return Version::parse(v)->toString(); }
} // namespace

PolicyEditor PolicyEditor::empty()
{
    PolicyEditor e;
    e.m_root = {{"serial", 0}, {"products", QJsonObject()}};
    return e;
}

Result<PolicyEditor> PolicyEditor::parse(const QByteArray &json)
{
    if (json.trimmed().isEmpty()) return empty();
    QJsonParseError pe;
    const QJsonDocument d = QJsonDocument::fromJson(json, &pe);
    if (d.isNull() || !d.isObject()) return Error{Error::Kind::Parse, QStringLiteral("policy is not valid JSON: %1").arg(pe.errorString())};
    PolicyEditor e;
    e.m_root = d.object();
    if (!e.m_root.contains("products")) e.m_root["products"] = QJsonObject();
    std::string why;
    if (!Policy::fromJson(QtBytes::view(json), &why)) return Error{Error::Kind::Parse, QStringLiteral("existing policy is invalid: %1").arg(QString::fromStdString(why))};
    return e;
}

void PolicyEditor::setProduct(const QString &name, const QJsonObject &p)
{
    QJsonObject all = m_root.value("products").toObject();
    all[name] = p;
    m_root["products"] = all;
}

QString PolicyEditor::promote(const QString &prod, const QString &channel, const QString &version, int pct)
{
    m_warnings.clear();
    if (prod.isEmpty() || channel.isEmpty()) return QStringLiteral("product and channel are required");
    if (const QString e = badVersion(version); !e.isEmpty()) return e;
    if (pct < 0 || pct > 100) return QStringLiteral("rollout must be 0..100");
    QJsonObject p = product(prod);
    if (p.value("recalled").toArray().contains(canon(version))) return QStringLiteral("%1 is recalled: un-recall it first").arg(version);
    QJsonObject channels = p.value("channels").toObject();
    QJsonObject c = channels.value(channel).toObject();
    const QString old = c.value("version").toString();
    // a schedule or announcement belonged to the version it was set for, not to the next one
    if (!old.isEmpty() && canon(old) != canon(version)) c.remove("install_at");
    if (c.value("next").toString() == canon(version)) c.remove("next");
    if (!old.isEmpty() && canon(old) != canon(version)) c["previous"] = old;           // the thing to fall back to
    else if (old.isEmpty()) c.remove("previous");
    if (c.value("previous").toString() == canon(version)) c.remove("previous");
    c["version"] = canon(version);
    c["rollout_pct"] = pct;
    if (pct < 100 && !c.contains("previous")) m_warnings << QStringLiteral("rollout %1% with no previous version: machines outside the rollout will stay on whatever they have").arg(pct);
    channels[channel] = c;
    p["channels"] = channels;
    setProduct(prod, p);
    return {};
}

QString PolicyEditor::setChannelOptions(const QString &prod, const QString &channel, const ChannelOptions &o)
{
    m_warnings.clear();
    QJsonObject p = product(prod);
    QJsonObject channels = p.value("channels").toObject();
    if (!channels.contains(channel)) return QStringLiteral("%1 has no channel '%2'").arg(prod, channel);
    QJsonObject c = channels.value(channel).toObject();
    if (o.installAt) {
        if (o.installAt->isEmpty()) c.remove("install_at");
        else {
            const auto t = InstallSchedule::parseTime(o.installAt->toStdString());
            if (!t) return QStringLiteral("install-at must be a date and time like 2026-12-20T02:00 or 2026-12-20T02:00:00Z");
            if (*t < base::Time::now()) m_warnings << QStringLiteral("install-at is in the past: machines will install as soon as they have downloaded it");
            c["install_at"] = *o.installAt;
            if (!o.installAt->contains(QRegularExpression(QStringLiteral("(Z|[+-]\\d{2}:?\\d{2})$"))))
                m_warnings << QStringLiteral("install-at has no UTC offset: every machine uses its own local time (add Z or +01:00 for one moment everywhere)");
        }
    }
    if (o.predownload) { if (*o.predownload) c["predownload"] = true; else c.remove("predownload"); }
    if (o.next) {
        if (o.next->isEmpty()) c.remove("next");
        else {
            if (const QString e = badVersion(*o.next); !e.isEmpty()) return e;
            if (p.value("recalled").toArray().contains(canon(*o.next))) return QStringLiteral("%1 is recalled").arg(*o.next);
            c["next"] = canon(*o.next);
        }
    }
    if (o.forceAfterHours) {
        if (*o.forceAfterHours < 0) c.remove("force_after_hours");
        else if (*o.forceAfterHours > 24 * 365) return QStringLiteral("force-after must be at most 8760 hours");
        else c["force_after_hours"] = *o.forceAfterHours;
    }
    channels[channel] = c;
    p["channels"] = channels;
    setProduct(prod, p);
    return {};
}

QString PolicyEditor::setSchedule(const QString &prod, const QString &group, const QJsonObject &schedule)
{
    m_warnings.clear();
    if (group.isEmpty()) return QStringLiteral("a schedule needs a host group");
    QJsonObject p = product(prod);
    if (p.isEmpty()) return QStringLiteral("unknown product '%1'").arg(prod);
    std::string why;
    if (!InstallSchedule::fromJson(QtJson::fromQt(schedule), &why)) return QString::fromStdString(why);
    QJsonObject all = p.value("schedules").toObject();
    all[QStringLiteral("host-group:") + group] = schedule;
    p["schedules"] = all;
    setProduct(prod, p);
    return {};
}

QString PolicyEditor::clearSchedule(const QString &prod, const QString &group)
{
    m_warnings.clear();
    QJsonObject p = product(prod);
    QJsonObject all = p.value("schedules").toObject();
    const QString key = QStringLiteral("host-group:") + group;
    if (!all.contains(key)) return QStringLiteral("no schedule for host group '%1'").arg(group);
    all.remove(key);
    if (all.isEmpty()) p.remove("schedules"); else p["schedules"] = all;
    setProduct(prod, p);
    return {};
}

QString PolicyEditor::setRollout(const QString &prod, const QString &channel, int pct)
{
    m_warnings.clear();
    if (pct < 0 || pct > 100) return QStringLiteral("rollout must be 0..100");
    QJsonObject p = product(prod);
    QJsonObject channels = p.value("channels").toObject();
    if (!channels.contains(channel)) return QStringLiteral("%1 has no channel '%2'").arg(prod, channel);
    QJsonObject c = channels.value(channel).toObject();
    c["rollout_pct"] = pct;
    channels[channel] = c;
    p["channels"] = channels;
    setProduct(prod, p);
    return {};
}

QString PolicyEditor::recall(const QString &prod, const QString &version, const QString &fallbackTo)
{
    m_warnings.clear();
    if (const QString e = badVersion(version); !e.isEmpty()) return e;
    if (!fallbackTo.isEmpty()) if (const QString e = badVersion(fallbackTo); !e.isEmpty()) return e;
    QJsonObject p = product(prod);
    if (p.isEmpty()) return QStringLiteral("unknown product '%1'").arg(prod);
    const QString v = canon(version);
    QJsonArray recalled = p.value("recalled").toArray();
    if (p.value("recalled").toArray().contains(v)) return QStringLiteral("%1 is already recalled").arg(v);
    recalled.append(v);
    QJsonObject channels = p.value("channels").toObject();
    for (auto it = channels.begin(); it != channels.end(); ++it) {
        QJsonObject c = it.value().toObject();
        if (c.value("version").toString() != v) continue;
        QString to = fallbackTo.isEmpty() ? c.value("previous").toString() : canon(fallbackTo);
        if (to.isEmpty()) return QStringLiteral("channel '%1' targets %2 and has no previous version: pass a fallback version").arg(it.key(), v);
        if (to == v || recalled.contains(to)) return QStringLiteral("fallback %1 for channel '%2' is itself recalled").arg(to, it.key());
        c["version"] = to;
        c["rollout_pct"] = 100;
        c.remove("previous");
        it.value() = c;
        m_warnings << QStringLiteral("channel '%1' now targets %2").arg(it.key(), to);
    }
    const QJsonObject pins = p.value("pins").toObject();
    for (auto it = pins.begin(); it != pins.end(); ++it)
        if (it.value().toString() == v) m_warnings << QStringLiteral("pin %1 still targets the recalled version (it will be ignored by agents)").arg(it.key());
    p["channels"] = channels;
    p["recalled"] = recalled;
    setProduct(prod, p);
    return {};
}

QString PolicyEditor::unrecall(const QString &prod, const QString &version)
{
    m_warnings.clear();
    if (const QString e = badVersion(version); !e.isEmpty()) return e;
    QJsonObject p = product(prod);
    QJsonArray out;
    bool found = false;
    for (const QJsonValue &v : p.value("recalled").toArray()) { if (v.toString() == canon(version)) found = true; else out.append(v); }
    if (!found) return QStringLiteral("%1 is not recalled").arg(version);
    p["recalled"] = out;
    setProduct(prod, p);
    return {};
}

QString PolicyEditor::pin(const QString &prod, const QString &key, const QString &version)
{
    m_warnings.clear();
    if (!key.startsWith("machine:") && !key.startsWith("host-group:")) return QStringLiteral("pin key must be machine:<id> or host-group:<name>");
    if (key.indexOf(':') == key.size() - 1) return QStringLiteral("pin key is missing its id");
    if (const QString e = badVersion(version); !e.isEmpty()) return e;
    QJsonObject p = product(prod);
    if (p.isEmpty()) return QStringLiteral("unknown product '%1'").arg(prod);
    if (p.value("recalled").toArray().contains(canon(version))) return QStringLiteral("%1 is recalled: pinning to it would be ignored").arg(version);
    QJsonObject pins = p.value("pins").toObject();
    pins[key] = canon(version);
    p["pins"] = pins;
    setProduct(prod, p);
    return {};
}

QString PolicyEditor::unpin(const QString &prod, const QString &key)
{
    m_warnings.clear();
    QJsonObject p = product(prod);
    QJsonObject pins = p.value("pins").toObject();
    if (!pins.contains(key)) return QStringLiteral("no pin '%1'").arg(key);
    pins.remove(key);
    if (pins.isEmpty()) p.remove("pins"); else p["pins"] = pins;
    setProduct(prod, p);
    return {};
}

QString PolicyEditor::setPlatformOverride(const QString &prod, const QString &platform, const QString &channel, const QString &version)
{
    m_warnings.clear();
    if (const QString e = badVersion(version); !e.isEmpty()) return e;
    QJsonObject p = product(prod);
    if (p.isEmpty()) return QStringLiteral("unknown product '%1'").arg(prod);
    QJsonObject all = p.value("platform_overrides").toObject();
    QJsonObject per = all.value(platform).toObject();
    per[channel] = canon(version);
    all[platform] = per;
    p["platform_overrides"] = all;
    setProduct(prod, p);
    return {};
}

QString PolicyEditor::clearPlatformOverride(const QString &prod, const QString &platform, const QString &channel)
{
    m_warnings.clear();
    QJsonObject p = product(prod);
    QJsonObject all = p.value("platform_overrides").toObject();
    QJsonObject per = all.value(platform).toObject();
    if (!per.contains(channel)) return QStringLiteral("no override for %1/%2").arg(platform, channel);
    per.remove(channel);
    if (per.isEmpty()) all.remove(platform); else all[platform] = per;
    if (all.isEmpty()) p.remove("platform_overrides"); else p["platform_overrides"] = all;
    setProduct(prod, p);
    return {};
}

std::optional<PolicyEditor::Signed> PolicyEditor::finish(const QByteArray &secretKey, QString *error)
{
    QJsonObject root = m_root;
    const qint64 next = serial() + 1;
    root["serial"] = double(next);
    // The newer keys are only readable by an agent that knows them: say so, so an older one refuses instead of ignoring
    bool usesNewKeys = false;
    const QJsonObject products = root.value("products").toObject();
    for (auto pi = products.begin(); pi != products.end() && !usesNewKeys; ++pi) {
        const QJsonObject po = pi.value().toObject();
        usesNewKeys = po.contains("schedules");
        const QJsonObject chans = po.value("channels").toObject();
        for (auto ci = chans.begin(); ci != chans.end(); ++ci) {
            const QJsonObject co = ci.value().toObject();
            usesNewKeys = usesNewKeys || co.contains("install_at") || co.contains("predownload") || co.contains("next");
        }
    }
    if (usesNewKeys) root["format"] = 2; else root.remove("format");
    Signed s;
    s.serial = next;
    s.json = QJsonDocument(root).toJson(QJsonDocument::Indented);
    std::string why;
    if (!Policy::fromJson(QtBytes::view(s.json), &why)) { if (error) *error = QStringLiteral("the edited policy is invalid (nothing written): %1").arg(QString::fromStdString(why)); return std::nullopt; }
    s.signature = QtBytes::fromStd(SignedDocument::sign(QtBytes::view(s.json), QtBytes::view(secretKey)));
    if (s.signature.isEmpty()) { if (error) *error = QStringLiteral("signing failed: is the key a valid 64-byte Ed25519 secret key?"); return std::nullopt; }
    m_root = root;
    return s;
}

} // namespace updraft::publish
