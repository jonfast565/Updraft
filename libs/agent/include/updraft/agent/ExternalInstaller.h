#pragma once
#include "updraft/agent/Export.h"
#include "updraft/model/Manifest.h"

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>
#include <optional>

namespace updraft::agent {

struct UPDRAFT_AGENT_EXPORT ExternalResult {
    bool ok = false;
    bool rebootRequired = false;
    bool uninstalled = false;   // an earlier version was removed before this one ran
    int exitCode = -1;
    QString error;
};

// Runs a vendor installer the publisher described in the signed manifest. Nothing here trusts the file by itself: it is
// re-hashed against the manifest immediately before launch, started without a shell, in a scrubbed environment, with a
// time limit, and its exit code decides the outcome from the publisher's own lists of success and restart codes.
class UPDRAFT_AGENT_EXPORT ExternalInstaller {
public:
    static constexpr qint64 kMaxCapture = 1024 * 1024;

    struct Command {
        QString program;
        QStringList args;
    };
    struct Host {
        const std::atomic<bool> *cancel = nullptr;
        std::function<void(const QString &)> line;   // one line of the installer's output
    };

    // `os` is windows, macos or linux. Fails when the type cannot run there (an MSI on a Mac).
    static std::optional<Command> command(const InstallerSpec &spec, const QString &file, const QString &os, QString *why);
    static ExternalResult run(const InstallerSpec &spec, const QString &file, const QString &sha256, qint64 size, const QString &os, const Host &host);
    // Checks the vendor signature the manifest declares. A signer that cannot be checked on this OS is a refusal, never a pass.
    static bool verifySigner(const InstallerSpec::Signer &signer, const QString &file, const QString &os, QString *why);
    static QString teamIdFrom(const QString &toolOutput);
    // Removes what an earlier run of `spec` installed. `file` is only needed (and re-hashed) when the uninstall arguments use {file}.
    static ExternalResult uninstall(const InstallerSpec &spec, const QString &file, const QString &sha256, qint64 size, const QString &os, const Host &host);
    static std::optional<Command> uninstallCommand(const InstallerSpec &spec, const QString &file, const QString &os, QString *why);
    static bool uninstallUsesFile(const InstallerSpec &spec);
    // Attended: re-verify, then start the installer detached with only its own `args` (its window is the point). The outcome is
    // the vendor's and the user's; `ok` only says it started.
    static ExternalResult launch(const InstallerSpec &spec, const QString &file, const QString &sha256, qint64 size, const QString &os);
    static ExternalResult execute(const Command &cmd, const InstallerSpec &spec, const QString &os, const Host &host);
    static QProcessEnvironment cleanEnvironment(const QString &os);
    static QString expand(const QString &arg, const QString &file, const QString &root);
};

} // namespace updraft::agent
