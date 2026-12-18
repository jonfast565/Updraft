#pragma once
#include "updraft/core/Result.h"
#include "updraft/publish/Export.h"

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace updraft::publish {

struct UPDRAFT_PUBLISH_EXPORT ManifestInput {
    QStringList packages;              // .upkg files, one per platform; product+version must agree
    QString notesMarkdown;
    QString minAgent;                  // optional semver
    QString upgradeFrom;               // optional version range, e.g. ">=1.0.0"
    bool downgradeAllowed = false;
    bool undoAllowed = true;
    bool requiresReboot = false;
    // Optional shortcuts: {version the delta upgrades FROM, .udelta file}. Each delta's header names its target
    // package, which must be one of `packages` (matched by SHA-256).
    QList<QPair<QString, QString>> deltas;
    QString released;                  // ISO-8601 UTC; empty = now (set explicitly for reproducible builds)
};

struct UPDRAFT_PUBLISH_EXPORT BuiltManifest {
    QString product, version;
    QByteArray json;                   // exact bytes that get signed and uploaded
    QByteArray signature;              // contents of manifest.json.sig
    QStringList assetNames;            // the .upkg file names the manifest references
    QStringList deltaNames;            // the .udelta file names (upload them with the packages)
};

// Reads each package's header, hashes it, and emits a signed manifest.json that the agent's parser accepts
// (the result is round-tripped through Manifest::fromJson before being returned).
UPDRAFT_PUBLISH_EXPORT Result<BuiltManifest> buildManifest(const ManifestInput &in, const QByteArray &secretKey);

} // namespace updraft::publish
