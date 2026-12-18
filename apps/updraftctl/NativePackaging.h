#pragma once
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// Native Linux packages around the setup program (NativePackaging.cpp), plus what they share with the macOS .pkg.
//   deb PKG.upkg -o acme.deb --stub updraft-setup   a Debian package; its post-install script runs the setup silently
//   rpm PKG.upkg -o acme.rpm --stub updraft-setup   the same as an RPM
// Both are written by this program (no dpkg-deb / rpmbuild needed, so they can be made on any OS). The layout is the
// one the macOS .pkg uses: the setup program and the .upkg sit in a fixed place and a script runs them with /S.
int cmdDeb(const QStringList &args);
int cmdRpm(const QStringList &args);

namespace updraft::nativepkg {

// The command line that installs silently with the given answers; the same for pkg, deb and rpm.
//   sets: NAME=VALUE ; sections: comma list or empty
QStringList silentSetupArguments(const QStringList &sets, const QString &sections);
QString shellQuote(const QString &s);

// "1.2.0-beta.1" -> "1.2.0~beta.1" (sorts before 1.2.0 in dpkg and rpm); other '-' become '.'
QString nativeVersion(const QString &semver);
// Debian package names: lowercase letters, digits, '+', '-', '.', at least two characters, starting with a letter or digit
QString debianName(const QString &product);

struct FileEntry {
    QString path;          // absolute, e.g. /usr/lib/updraft/setup/acme/setup.upkg
    int mode = 0644;
    QByteArray data;
    bool dir = false;
};

struct Spec {
    QString product, name, version, description, maintainer;
    QString arch;          // "amd64"/"arm64" for deb, "x86_64"/"aarch64" for rpm
    QByteArray stub, upkg, signature, agentConfig;
    QStringList sets;
    QString sections;
    QString instDir;       // where the setup installs (for removal); empty = no removal hook
};

QString setupDirFor(const QString &product);                 // /usr/lib/updraft/setup/<product>
QList<FileEntry> payloadFiles(const Spec &s);                // directories first, sorted by path
QString postInstallBody(const Spec &s);                      // shell commands (no shebang)
QString preRemoveBody(const Spec &s);                        // shell commands, run only when the product is removed

// The container formats, exposed for the tests' readers to be checked against
QByteArray buildDeb(const Spec &s, QString *error);
QByteArray buildRpm(const Spec &s, QString *error);

} // namespace updraft::nativepkg
