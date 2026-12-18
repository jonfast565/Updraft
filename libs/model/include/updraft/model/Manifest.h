#pragma once
#include "updraft/model/Export.h"
#include "updraft/core/Version.h"

#include <QDateTime>
#include <QJsonObject>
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

// How to run a vendor installer that is not an Updraft package (an MSI, a setup .exe, a .pkg, a Qt Installer Framework
// binary...). It lives in the signed manifest, so the publisher decides the command line; the agent never builds one from
// anything it downloads. `args` is an argv list, never a shell string.
struct UPDRAFT_MODEL_EXPORT InstallerSpec {
    enum class Type { Msi, Nsis, Inno, Pkg, Qtifw, Custom };
    struct Signer { QString subject; QString teamId; };   // vendor identity the file must carry (either may be empty, not both)
    struct License { QString name; QString textUrl; QString sha256; };

    static constexpr int kMaxArgs = 64, kMaxArgLength = 512, kMaxTimeoutMinutes = 720;

    Type type = Type::Custom;
    QStringList args;                  // replaces the type's default arguments when not empty; {file} and {root} are filled in
    QList<int> successCodes{0};
    QList<int> rebootCodes;            // exit codes that mean "installed, restart needed"
    int timeoutMinutes = 60;
    // How to remove what this installer put in place, so a rollback can go back to an older version. msi can leave it empty
    // (msiexec /x {file}); every other type names the vendor's uninstaller program (absolute path after {root} is filled in).
    struct Uninstall {
        QString program;
        QStringList args;
    };
    std::optional<Uninstall> uninstall;
    bool attended = false;   // not run silently: verified and held until the signed-in user starts it (vendor GUI, sign-in, questions)
    QString root;                      // where {root} points (an install location for installers that take one)
    std::optional<Signer> signer;
    std::optional<License> license;

    static QString typeName(Type t);
    static std::optional<Type> typeFromName(const QString &name);
    // Strict: any unknown type, non-string argument, unknown placeholder or out-of-range number rejects the whole object.
    static std::optional<InstallerSpec> fromJson(const QJsonObject &o, QString *error = nullptr);
    QJsonObject toJson() const;
};

struct UPDRAFT_MODEL_EXPORT Artifact {
    QString platform;      // "windows-x64", "macos-arm64", ...
    QString asset;         // GitHub release asset file name (empty when `url` is used)
    QString url;           // pinned vendor download (https; http only to this machine), only for `installer` artifacts
    std::optional<InstallerSpec> installer;   // set = a vendor installer, not an Updraft package
    bool external() const { return installer.has_value(); }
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
