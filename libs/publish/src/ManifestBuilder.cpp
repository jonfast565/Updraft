#include "updraft/publish/ManifestBuilder.h"
#include "updraft/core/Result.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtText.h"

#include "updraft/core/Crypto.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/SignedDocument.h"
#include "updraft/package/Delta.h"
#include "updraft/package/Package.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include "updraft/core/Version.h"

namespace updraft::publish {

Result<BuiltManifest> buildManifest(const ManifestInput &in, const QByteArray &secretKey)
{
    if (in.packages.isEmpty() && in.externals.isEmpty()) return Error{Error::Kind::Parse, QStringLiteral("no packages given")};
    BuiltManifest out;
    out.product = in.product;
    out.version = in.version;
    QJsonArray artifacts;
    QSet<QString> platforms, assets;
    for (const QString &path : in.packages) {
        const auto listing = pkg::Package::inspect((path).toStdString());
        if (!listing) return Error{Error::Kind::Parse, QStringLiteral("%1: %2").arg(path, QString::fromStdString(listing.error().message))};
        const struct { QString product, version, platform; } info{QString::fromStdString(listing->info.product), QString::fromStdString(listing->info.version),
                                                                  QString::fromStdString(listing->info.platform)};
        if (out.product.isEmpty()) { out.product = info.product; out.version = info.version; }
        if (info.product != out.product || info.version != out.version)
            return Error{Error::Kind::Parse, QStringLiteral("%1 is %2 %3 but the release is %4 %5: one release must hold one product version")
                                                 .arg(path, info.product, info.version, out.product, out.version)};
        if (platforms.contains(info.platform))
            return Error{Error::Kind::Parse, QStringLiteral("two packages target %1").arg(info.platform)};
        platforms.insert(info.platform);
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return Error{Error::Kind::Io, QStringLiteral("cannot read %1").arg(path)};
        const QByteArray bytes = f.readAll();
        const QString name = QFileInfo(path).fileName();
        if (assets.contains(name)) return Error{Error::Kind::Parse, QStringLiteral("duplicate file name %1").arg(name)};
        assets.insert(name);
        QJsonObject a{{"platform", info.platform}, {"asset", name}, {"size", double(bytes.size())}, {"sha256", crypto::sha256Hex(bytes)}};
        if (in.requiresReboot) a["requires_reboot"] = true;
        artifacts.append(a);
        out.assetNames << name;
    }
    for (const ExternalInput &e : in.externals) {
        if (out.product.isEmpty() || !Version::parse(out.version)) return Error{Error::Kind::Parse, QStringLiteral("a release of vendor installers needs --product and a valid --version")};
        if (e.platform.isEmpty() || platforms.contains(e.platform)) return Error{Error::Kind::Parse, QStringLiteral("two artifacts target '%1'").arg(e.platform)};
        platforms.insert(e.platform);
        QJsonObject a{{"platform", e.platform}, {"installer", QtJson::toQt(e.installer.toJson())}};
        if (!e.file.isEmpty() == !e.url.isEmpty()) return Error{Error::Kind::Parse, QStringLiteral("%1: give a file or a url, not both or neither").arg(e.platform)};
        if (!e.file.isEmpty()) {
            QFile f(e.file);
            QCryptographicHash h(QCryptographicHash::Sha256);
            if (!f.open(QIODevice::ReadOnly) || !h.addData(&f)) return Error{Error::Kind::Io, QStringLiteral("cannot read %1").arg(e.file)};
            const QString name = QFileInfo(e.file).fileName();
            if (assets.contains(name)) return Error{Error::Kind::Parse, QStringLiteral("duplicate file name %1").arg(name)};
            assets.insert(name);
            a["asset"] = name;
            a["size"] = double(f.size());
            a["sha256"] = QString::fromLatin1(h.result().toHex());
            out.assetNames << name;
        } else {
            a["url"] = e.url;
            a["size"] = double(e.size);
            a["sha256"] = e.sha256.toLower();
        }
        artifacts.append(a);
    }
    for (const auto &[fromVersion, deltaPath] : in.deltas) {
        if (!Version::parse(fromVersion)) return Error{Error::Kind::Parse, QStringLiteral("delta: '%1' is not a version").arg(fromVersion)};
        const auto di = pkg::Delta::readInfo(QString(deltaPath).toStdString());
        if (!di) return Error{Error::Kind::Parse, QStringLiteral("%1: %2").arg(deltaPath, di.error().message)};
        QFile df(deltaPath);
        if (!df.open(QIODevice::ReadOnly)) return Error{Error::Kind::Io, QStringLiteral("cannot read %1").arg(deltaPath)};
        const QByteArray bytes = df.readAll();
        const QString name = QFileInfo(deltaPath).fileName();
        if (assets.contains(name)) return Error{Error::Kind::Parse, QStringLiteral("duplicate file name %1").arg(name)};
        bool matched = false;
        for (int i = 0; i < artifacts.size() && !matched; ++i) {
            QJsonObject a = artifacts[i].toObject();
            if (a.value("sha256").toString() != di->targetSha256) continue;
            QJsonArray d = a.value("delta_from").toArray();
            d.append(QJsonObject{{"version", fromVersion}, {"asset", name}, {"size", double(bytes.size())}, {"sha256", crypto::sha256Hex(bytes)}});
            a["delta_from"] = d;
            artifacts[i] = a;
            matched = true;
        }
        if (!matched) return Error{Error::Kind::Parse, QStringLiteral("%1 does not rebuild any of the packages in this release").arg(deltaPath)};
        assets.insert(name);
        out.deltaNames << name;
    }
    QJsonObject m{{"product", out.product}, {"version", out.version},
                  {"released", in.released.isEmpty() ? QDateTime::currentDateTimeUtc().toString(Qt::ISODate) : in.released},
                  {"artifacts", artifacts}, {"downgrade_allowed", in.downgradeAllowed}, {"undo_allowed", in.undoAllowed}};
    if (!in.notesMarkdown.isEmpty()) m["notes_md"] = in.notesMarkdown;
    if (!in.minAgent.isEmpty()) m["min_agent"] = in.minAgent;
    if (!in.upgradeFrom.isEmpty()) m["upgrade_from"] = in.upgradeFrom;
    out.json = QJsonDocument(m).toJson(QJsonDocument::Indented);
    std::string why;
    if (!Manifest::fromJson(QtBytes::view(out.json), &why))
        return Error{Error::Kind::Parse, QStringLiteral("the manifest would be rejected by agents: %1").arg(QString::fromStdString(why))};
    out.signature = QtBytes::fromStd(SignedDocument::sign(QtBytes::view(out.json), QtBytes::view(secretKey)));
    if (out.signature.isEmpty()) return Error{Error::Kind::Signature, QStringLiteral("signing failed: is the key a valid 64-byte Ed25519 secret key?")};
    return out;
}

} // namespace updraft::publish
