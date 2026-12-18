#include "updraft/model/Manifest.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace updraft {

namespace {
bool fail(QString *error, const QString &msg)
{
    if (error)
        *error = msg;
    return false;
}

bool isSha256Hex(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{64}$"));
    return re.match(s).hasMatch();
}

bool isSafeAssetName(const QString &s)
{
    return !s.isEmpty() && !s.contains(u'/') && !s.contains(u'\\') && s != u"." && s != u"..";
}
} // namespace

std::optional<Manifest> Manifest::fromJson(const QByteArray &json, QString *error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        fail(error, QStringLiteral("manifest: invalid JSON: %1").arg(pe.errorString()));
        return std::nullopt;
    }
    const QJsonObject o = doc.object();
    Manifest m;

    m.product = o.value(u"product").toString();
    if (m.product.isEmpty()) {
        fail(error, QStringLiteral("manifest: missing product"));
        return std::nullopt;
    }
    const auto v = Version::parse(o.value(u"version").toString());
    if (!v) {
        fail(error, QStringLiteral("manifest: invalid version"));
        return std::nullopt;
    }
    m.version = *v;

    if (o.contains(u"released")) {
        m.released = QDateTime::fromString(o.value(u"released").toString(), Qt::ISODate);
        if (!m.released.isValid()) {
            fail(error, QStringLiteral("manifest: invalid released timestamp"));
            return std::nullopt;
        }
    }
    if (o.contains(u"min_agent")) {
        m.minAgent = Version::parse(o.value(u"min_agent").toString());
        if (!m.minAgent) {
            fail(error, QStringLiteral("manifest: invalid min_agent"));
            return std::nullopt;
        }
    }
    m.notesMarkdown = o.value(u"notes_md").toString();

    const auto range = VersionRange::parse(o.value(u"upgrade_from").toString());
    if (!range) {
        fail(error, QStringLiteral("manifest: invalid upgrade_from"));
        return std::nullopt;
    }
    m.upgradeFrom = *range;
    m.downgradeAllowed = o.value(u"downgrade_allowed").toBool(false);   // opt-in: gates manual downgrades only
    m.undoAllowed = o.value(u"undo_allowed").toBool(true);              // opt-out: see Manifest.h

    const QJsonArray arts = o.value(u"artifacts").toArray();
    if (arts.isEmpty()) {
        fail(error, QStringLiteral("manifest: no artifacts"));
        return std::nullopt;
    }
    for (const QJsonValue &av : arts) {
        const QJsonObject a = av.toObject();
        Artifact art;
        art.platform = a.value(u"platform").toString();
        art.asset = a.value(u"asset").toString();
        art.size = a.value(u"size").toInteger(-1);
        art.sha256 = a.value(u"sha256").toString().toLower();
        art.requiresReboot = a.value(u"requires_reboot").toBool(false);
        for (const QJsonValue &dv : a.value(u"delta_from").toArray()) {
            const QJsonObject d = dv.toObject();
            DeltaRef ref;
            const auto from = Version::parse(d.value(u"version").toString());
            ref.asset = d.value(u"asset").toString();
            ref.size = d.value(u"size").toInteger(-1);
            ref.sha256 = d.value(u"sha256").toString().toLower();
            if (!from || !isSafeAssetName(ref.asset) || ref.size <= 0 || !isSha256Hex(ref.sha256)) {
                fail(error, QStringLiteral("manifest: invalid delta entry for '%1'").arg(art.platform));
                return std::nullopt;
            }
            ref.from = *from;
            if (art.deltaFrom(ref.from)) {
                fail(error, QStringLiteral("manifest: duplicate delta from %1 for '%2'").arg(ref.from.toString(), art.platform));
                return std::nullopt;
            }
            art.deltas.append(ref);
        }
        if (art.platform.isEmpty() || !isSafeAssetName(art.asset) || art.size <= 0 || !isSha256Hex(art.sha256)) {
            fail(error, QStringLiteral("manifest: invalid artifact entry for '%1'").arg(art.platform));
            return std::nullopt;
        }
        if (m.artifactFor(art.platform)) {
            fail(error, QStringLiteral("manifest: duplicate platform '%1'").arg(art.platform));
            return std::nullopt;
        }
        m.artifacts.append(art);
    }
    return m;
}

const Artifact *Manifest::artifactFor(const QString &platformId) const
{
    for (const Artifact &a : artifacts)
        if (a.platform == platformId)
            return &a;
    return nullptr;
}

} // namespace updraft
