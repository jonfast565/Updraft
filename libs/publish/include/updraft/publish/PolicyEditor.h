#pragma once
#include "updraft/core/Result.h"
#include "updraft/publish/Export.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <optional>

namespace updraft::publish {

// Edits channels.json (the push/recall control plane). Unknown keys are preserved. Every mutation validates its
// inputs; `finish()` bumps the serial, re-validates the whole document with the agent's own parser and signs it.
class UPDRAFT_PUBLISH_EXPORT PolicyEditor {
public:
    static Result<PolicyEditor> parse(const QByteArray &json);   // empty input = a new empty policy
    static PolicyEditor empty();

    // Make `version` the target of `channel` (the old target becomes `previous`, which is what recalled/out-of-rollout machines use).
    QString promote(const QString &product, const QString &channel, const QString &version, int rolloutPct = 100);
    // Scheduling and pre-download for a channel's target (fields left unset are not changed).
    struct ChannelOptions {
        std::optional<QString> installAt;        // "" removes it; not before this moment (no UTC offset = each machine's local time)
        std::optional<bool> predownload;         // machines outside the rollout download the target too and hold it
        std::optional<QString> next;             // a version to download and hold without targeting it yet; "" removes it
        std::optional<int> forceAfterHours;      // -1 removes it
    };
    QString setChannelOptions(const QString &product, const QString &channel, const ChannelOptions &o);
    // When a host group's machines may install: {"install_at": ...} and/or {"days": [...], "at": "03:00", "duration_minutes": 120}
    QString setSchedule(const QString &product, const QString &group, const QJsonObject &schedule);
    QString clearSchedule(const QString &product, const QString &group);
    QString setRollout(const QString &product, const QString &channel, int rolloutPct);
    // Recall: add to `recalled`; channels targeting it fall back to their `previous` (or `fallbackTo`). Machines on it get moved.
    QString recall(const QString &product, const QString &version, const QString &fallbackTo = {});
    QString unrecall(const QString &product, const QString &version);
    QString pin(const QString &product, const QString &key, const QString &version);   // key: machine:<id> | host-group:<name>
    QString unpin(const QString &product, const QString &key);
    QString setPlatformOverride(const QString &product, const QString &platform, const QString &channel, const QString &version);
    QString clearPlatformOverride(const QString &product, const QString &platform, const QString &channel);

    // Human-readable notes from the last mutation (e.g. "pin machine:x still targets the recalled version").
    QStringList warnings() const { return m_warnings; }
    qint64 serial() const { return int64_t(m_root.value("serial").toDouble()); }

    struct Signed { QByteArray json; QByteArray signature; qint64 serial = 0; };
    // Returns the new signed document, or an error message in `error`.
    std::optional<Signed> finish(const QByteArray &secretKey, QString *error);

private:
    QJsonObject product(const QString &name) const { return m_root.value("products").toObject().value(name).toObject(); }
    void setProduct(const QString &name, const QJsonObject &p);

    QJsonObject m_root;
    QStringList m_warnings;
};

} // namespace updraft::publish
