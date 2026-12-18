#pragma once
#include "updraft/model/Export.h"
#include "updraft/core/Version.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <optional>

namespace updraft {

// A binary delta that turns the package of `from` into this artifact's package (see package/Delta.h).
struct UPDRAFT_MODEL_EXPORT DeltaRef {
    Version from;
    QString asset;
    qint64 size = 0;
    QString sha256;        // of the .udelta asset
};

struct UPDRAFT_MODEL_EXPORT Artifact {
    QString platform;      // "windows-x64", "macos-arm64", ...
    QString asset;         // GitHub release asset file name
    qint64 size = 0;
    QString sha256;        // lower-case hex
    bool requiresReboot = false;
    QList<DeltaRef> deltas;   // optional shortcuts from older versions (the full package stays authoritative)
    const DeltaRef *deltaFrom(const Version &v) const
    {
        for (const DeltaRef &d : deltas)
            if (d.from == v) return &d;
        return nullptr;
    }
};

// manifest.json, attached to every GitHub release (with manifest.json.sig).
struct UPDRAFT_MODEL_EXPORT Manifest {
    QString product;
    Version version;
    QDateTime released;
    std::optional<Version> minAgent;
    QString notesMarkdown;
    QList<Artifact> artifacts;
    VersionRange upgradeFrom;     // empty = any
    bool downgradeAllowed = false;   // may this version be installed manually over a newer one (policy downgrades always may)
    bool undoAllowed = true;         // may a machine that just updated to this version go back to the one it had before
                                     // without that version's downgrade_allowed (false: e.g. it migrates data one way)

    // Parses and validates. On failure returns nullopt and sets *error.
    static std::optional<Manifest> fromJson(const QByteArray &json, QString *error = nullptr);

    const Artifact *artifactFor(const QString &platformId) const;
};

} // namespace updraft
