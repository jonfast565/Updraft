#pragma once
#include "updraft/setup/Export.h"

#include <QString>
#include <QStringList>

namespace updraft::setup {

UPDRAFT_SETUP_EXPORT bool isElevated();
// Re-runs this executable with `args` plus --elevated through the platform's elevation prompt (pkexec on Linux,
// an osascript administrator prompt on macOS, ShellExecute "runas" on Windows in UPDRAFT_WINDOWS_SUPPORT builds).
// On success the elevated process has already finished; *exitCode is its exit status.
UPDRAFT_SETUP_EXPORT bool relaunchElevated(const QStringList &args, int *exitCode, QString *err);
// The arguments the elevated child gets: --elevated (and --sha256 of the package the parent checked) go first, because
// /D= takes everything after it.
UPDRAFT_SETUP_EXPORT QStringList elevatedArguments(const QStringList &args, const QString &packageSha256);
// One Windows command line from argv, quoted the way CommandLineToArgvW / the MSVC runtime split it back.
UPDRAFT_SETUP_EXPORT QString windowsCommandLine(const QStringList &args);

} // namespace updraft::setup
