#include "MacPackaging.h"
#include "updraft/core/QtText.h"
#include "NativePackaging.h"

#include "updraft/package/Package.h"
#include "updraft/uds/Program.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <cstdio>

using namespace updraft;

namespace {

constexpr int kOk = 0, kFail = 1, kUsage = 2;

QTextStream &out()
{
    static QTextStream s(stdout);
    return s;
}
QTextStream &err()
{
    static QTextStream s(stderr);
    return s;
}

bool parse(QCommandLineParser &p, const QStringList &args, const QList<QCommandLineOption> &options, int positional)
{
    p.addOptions(options);
    if (!p.parse(args)) { err() << "error: " << p.errorText() << "\n"; return false; }
    if (p.positionalArguments().size() != positional) { err() << "error: expected " << positional << " argument(s)\n"; return false; }
    if (!p.isSet("output")) { err() << "error: -o is required\n"; return false; }
    return true;
}

// Runs a tool and reports its output on failure. `quiet`: do not echo the output when it works.
bool run(const QString &program, const QStringList &argv, QString *output = nullptr, int timeoutMs = 10 * 60 * 1000)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program, argv);
    if (!p.waitForStarted(30000)) { err() << "error: cannot start " << program << ": " << p.errorString() << "\n"; return false; }
    if (!p.waitForFinished(timeoutMs)) { p.kill(); p.waitForFinished(2000); err() << "error: " << program << " did not finish\n"; return false; }
    const QString text = QString::fromLocal8Bit(p.readAll());
    if (output) *output = text;
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        err() << "error: " << QFileInfo(program).fileName() << " failed (exit " << p.exitCode() << "):\n" << text << "\n";
        return false;
    }
    return true;
}

// --sign-cmd "codesign --force --options runtime --timestamp -s 'Developer ID Application: …' {file}"
bool runSignCmd(const QString &cmd, const QString &file)
{
    QStringList argv = QProcess::splitCommand(cmd);
    bool usesFile = false;
    for (QString &a : argv) if (a.contains(QStringLiteral("{file}"))) { a.replace(QStringLiteral("{file}"), file); usesFile = true; }
    if (argv.isEmpty() || !usesFile) { err() << "error: --sign-cmd must name the file with {file}\n"; return false; }
    return run(argv.takeFirst(), argv);
}

QString sha256(const QString &path)
{
    QFile f(path);
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!f.open(QIODevice::ReadOnly) || !h.addData(&f)) return {};
    return QString::fromLatin1(h.result().toHex());
}

QString xml(const QString &s) { return s.toHtmlEscaped(); }

// The program inside a package (name, version, bundle id, icon), with its payload unpacked for the icon.
struct PackageFacts {
    uds::Program program;
    QString payloadDir;
};

std::optional<PackageFacts> readPackage(const QString &pkgPath, const QString &workDir)
{
    const auto c = pkg::Package::extract((pkgPath).toStdString(), (workDir).toStdString());
    if (!c) { err() << "error: " << pkgPath << ": " << c.error().message << "\n"; return std::nullopt; }
    QString perr;
    const auto prog = uds::Program::fromJson(QJsonDocument::fromJson(QtBytes::fromStd(c->installScript)).object(), &perr);
    if (!prog) { err() << "error: " << pkgPath << ": install script: " << perr << "\n"; return std::nullopt; }
    return PackageFacts{*prog, QString::fromStdString(c->payloadDir)};
}

// The wizard executable next to updraftctl (installed layout) or in the build tree's sibling folder.
QString defaultStub()
{
    const QString dir = QCoreApplication::applicationDirPath();
    for (const QString &p : {dir + QStringLiteral("/updraft-setup"), dir + QStringLiteral("/../updraft-setup/updraft-setup")})
        if (QFileInfo(p).isExecutable()) return QDir::cleanPath(p);
    return {};
}

QString defaultDeployTool()
{
    const QString found = QStandardPaths::findExecutable(QStringLiteral("macdeployqt"));
    return found;
}

// Folders the stub finds its own (non-Qt) libraries in: its LC_RPATH entries, so macdeployqt can copy them.
QStringList rpathsOf(const QString &binary)
{
    QString text;
    if (!run(QStringLiteral("/usr/bin/otool"), {QStringLiteral("-l"), binary}, &text)) return {};
    QStringList dirs;
    static const QRegularExpression re(QStringLiteral("^\\s*path (.+) \\(offset \\d+\\)$"), QRegularExpression::MultilineOption);
    for (auto it = re.globalMatch(text); it.hasNext();) {
        const QString d = it.next().captured(1);
        if (!d.startsWith(u'@') && QFileInfo(d).isDir()) dirs << d;
    }
    return dirs;
}

QString infoPlist(const uds::Program &p, const QString &bundleId, const QString &exe, bool icon)
{
    const QString version = p.version.isEmpty() ? QStringLiteral("1.0") : p.version;
    QString s = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleDevelopmentRegion</key><string>en</string>
	<key>CFBundleDisplayName</key><string>%1 Setup</string>
	<key>CFBundleExecutable</key><string>%2</string>
	<key>CFBundleIdentifier</key><string>%3</string>
	<key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
	<key>CFBundleName</key><string>%1 Setup</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>CFBundleShortVersionString</key><string>%4</string>
	<key>CFBundleVersion</key><string>%4</string>
	<key>LSMinimumSystemVersion</key><string>12.0</string>
	<key>NSHighResolutionCapable</key><true/>
	<key>NSPrincipalClass</key><string>NSApplication</string>
@ICON@</dict>
</plist>
)").arg(xml(p.name.isEmpty() ? p.product : p.name), xml(exe), xml(bundleId), xml(version));
    s.replace(QStringLiteral("@ICON@"), icon ? QStringLiteral("\t<key>CFBundleIconFile</key><string>AppIcon</string>\n") : QString());
    return s;
}

// The shell's single-quoted form of a value ('it'\''s').

} // namespace

int cmdMacApp(const QStringList &args)
{
    QCommandLineParser p;
    if (!parse(p, args, {QCommandLineOption({"o", "output"}, "Output app bundle (Name.app)", "dir"),
                         QCommandLineOption("bundle-id", "CFBundleIdentifier (default: the script's MacBundleId)", "id"),
                         QCommandLineOption("stub", "setup wizard executable (default: updraft-setup next to updraftctl)", "file"),
                         QCommandLineOption("signature", "package signature to bundle (default: PKG.sig when it exists)", "file"),
                         QCommandLineOption("deploy-tool", "macdeployqt, to copy Qt and the Updraft libraries into the app (default: from PATH)", "file"),
                         QCommandLineOption("no-deploy", "the stub needs no libraries beside it"),
                         QCommandLineOption("sign-cmd", "command that signs the finished app; {file} is its path (default: ad-hoc signature)", "cmd")},
               1))
        return kUsage;
    const QString pkgPath = p.positionalArguments()[0];
    QString app = QDir::cleanPath(QFileInfo(p.value("output")).absoluteFilePath());
    if (!app.endsWith(QStringLiteral(".app"))) { err() << "error: -o must end in .app\n"; return kUsage; }
    const QString stub = p.isSet("stub") ? p.value("stub") : defaultStub();
    if (stub.isEmpty() || !QFileInfo(stub).isExecutable()) { err() << "error: no setup executable found; give --stub\n"; return kUsage; }

    QTemporaryDir work;
    if (!work.isValid()) { err() << "error: cannot create a temporary folder\n"; return kFail; }
    const auto facts = readPackage(pkgPath, work.filePath(QStringLiteral("pkg")));
    if (!facts) return kFail;
    const uds::Program &prog = facts->program;
    const QString bundleId = p.isSet("bundle-id") ? p.value("bundle-id") : prog.macBundleId;
    if (bundleId.isEmpty()) { err() << "error: no bundle identifier: add MacBundleId \"com.example.app\" to the script or give --bundle-id\n"; return kUsage; }
    static const QRegularExpression idRe(QStringLiteral("^[A-Za-z0-9-]+(\\.[A-Za-z0-9-]+)+$"));
    if (!idRe.match(bundleId).hasMatch()) { err() << "error: '" << bundleId << "' is not a reverse-DNS bundle identifier\n"; return kUsage; }

    if (QFileInfo::exists(app) && !QDir(app).removeRecursively()) { err() << "error: cannot replace " << app << "\n"; return kFail; }
    const QString contents = app + QStringLiteral("/Contents");
    if (!QDir().mkpath(contents + QStringLiteral("/MacOS")) || !QDir().mkpath(contents + QStringLiteral("/Resources"))) {
        err() << "error: cannot create " << app << "\n";
        return kFail;
    }
    const QString exe = QStringLiteral("Setup");
    if (!QFile::copy(stub, contents + QStringLiteral("/MacOS/") + exe)) { err() << "error: cannot copy " << stub << "\n"; return kFail; }
    QFile::setPermissions(contents + QStringLiteral("/MacOS/") + exe, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                                                      QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther);
    // the package and its signature are resources: inside the bundle's seal, so a changed package breaks the signature
    const QString res = contents + QStringLiteral("/Resources/setup.upkg");
    if (!QFile::copy(pkgPath, res)) { err() << "error: cannot copy " << pkgPath << "\n"; return kFail; }
    const QString sigPath = p.isSet("signature") ? p.value("signature") : pkgPath + QStringLiteral(".sig");
    if (QFileInfo::exists(sigPath)) {
        if (!QFile::copy(sigPath, res + QStringLiteral(".sig"))) { err() << "error: cannot copy " << sigPath << "\n"; return kFail; }
    } else if (p.isSet("signature")) {
        err() << "error: " << sigPath << " does not exist\n";
        return kFail;
    } else {
        err() << "note: " << pkgPath << " has no .sig; setup programs built with a publisher key will refuse it\n";
    }
    // the publisher's WizardIcon as the app icon
    bool icon = false;
    if (!prog.wizardIcon.isEmpty()) {
        const QString png = QDir(facts->payloadDir).filePath(prog.wizardIcon);
        QString ignored;
        icon = QFileInfo(png).isFile() && run(QStringLiteral("/usr/bin/sips"), {QStringLiteral("-s"), QStringLiteral("format"), QStringLiteral("icns"), png,
                                                                                QStringLiteral("--out"), contents + QStringLiteral("/Resources/AppIcon.icns")}, &ignored);
        if (!icon) err() << "note: could not turn " << prog.wizardIcon << " into an app icon; the app uses the default one\n";
    }
    {
        QFile f(contents + QStringLiteral("/Info.plist"));
        if (!f.open(QIODevice::WriteOnly) || f.write(infoPlist(prog, bundleId, exe, icon).toUtf8()) < 0) { err() << "error: cannot write Info.plist\n"; return kFail; }
    }
    {
        QFile f(contents + QStringLiteral("/PkgInfo"));
        if (f.open(QIODevice::WriteOnly)) f.write("APPL????");
    }

    // Qt and the Updraft libraries, so the app runs on a computer without them
    if (!p.isSet("no-deploy")) {
        const QString tool = p.isSet("deploy-tool") ? p.value("deploy-tool") : defaultDeployTool();
        if (tool.isEmpty()) {
            err() << "error: macdeployqt not found; give --deploy-tool, or --no-deploy for a self-contained stub\n";
            return kUsage;
        }
        QStringList argv{app, QStringLiteral("-no-codesign"), QStringLiteral("-verbose=1")};
        for (const QString &d : rpathsOf(stub)) argv << QStringLiteral("-libpath=") + d;
        out() << "deploying Qt into " << QFileInfo(app).fileName() << "\n";
        if (!run(tool, argv)) return kFail;
    }

    // signed last, so the signature covers the libraries and the package
    if (p.isSet("sign-cmd")) {
        if (!runSignCmd(p.value("sign-cmd"), app)) return kFail;
    } else if (!run(QStringLiteral("/usr/bin/codesign"), {QStringLiteral("--force"), QStringLiteral("--deep"), QStringLiteral("--sign"), QStringLiteral("-"), app})) {
        return kFail;
    }
    if (sha256(res) != sha256(pkgPath)) { err() << "error: the signing step changed the bundled package; the app must not be used\n"; return kFail; }
    out() << "wrote " << app << " (" << bundleId << ", " << prog.name << " " << prog.version << ")\n";
    return kOk;
}

int cmdDmg(const QStringList &args)
{
    QCommandLineParser p;
    if (!parse(p, args, {QCommandLineOption({"o", "output"}, "Output disk image", "file"),
                         QCommandLineOption("volname", "volume name (default: the app's name)", "name"),
                         QCommandLineOption("sign-cmd", "command that signs the image; {file} is its path", "cmd")},
               1))
        return kUsage;
    const QString app = QDir::cleanPath(QFileInfo(p.positionalArguments()[0]).absoluteFilePath());
    if (!app.endsWith(QStringLiteral(".app")) || !QFileInfo(app + QStringLiteral("/Contents/Info.plist")).isFile()) {
        err() << "error: " << app << " is not an app bundle (make one with updraftctl macapp)\n";
        return kUsage;
    }
    const QString dmg = QFileInfo(p.value("output")).absoluteFilePath();
    const QString vol = p.isSet("volname") ? p.value("volname") : QFileInfo(app).completeBaseName();
    QTemporaryDir work;
    const QString stage = work.filePath(QStringLiteral("stage"));
    QDir().mkpath(stage);
    // ditto keeps the signature, symlinks and extended attributes intact
    if (!run(QStringLiteral("/usr/bin/ditto"), {app, stage + u'/' + QFileInfo(app).fileName()})) return kFail;
    if (!QFile::link(QStringLiteral("/Applications"), stage + QStringLiteral("/Applications"))) { err() << "error: cannot create the Applications link\n"; return kFail; }
    QFile::remove(dmg);
    if (!run(QStringLiteral("/usr/bin/hdiutil"), {QStringLiteral("create"), QStringLiteral("-volname"), vol, QStringLiteral("-srcfolder"), stage,
                                                  QStringLiteral("-fs"), QStringLiteral("HFS+"), QStringLiteral("-format"), QStringLiteral("UDZO"),
                                                  QStringLiteral("-ov"), dmg}))
        return kFail;
    if (p.isSet("sign-cmd") && !runSignCmd(p.value("sign-cmd"), dmg)) return kFail;
    out() << "wrote " << dmg << " (" << QFileInfo(dmg).size() << " bytes)\n";
    return kOk;
}

int cmdMacPkg(const QStringList &args)
{
    QCommandLineParser p;
    if (!parse(p, args, {QCommandLineOption({"o", "output"}, "Output installer package", "file"),
                         QCommandLineOption("identifier", "package identifier (default: the app's bundle id + .pkg)", "id"),
                         QCommandLineOption("set", "answer for the silent install, NAME=VALUE (repeatable)", "assignment"),
                         QCommandLineOption("sections", "sections to install (comma-separated)", "list"),
                         QCommandLineOption("agent-config", "agent config to place in /Library/Application Support/Updraft/agent.json when there is none (fleet enrolment)", "file"),
                         QCommandLineOption("sign", "Developer ID Installer identity for productbuild --sign", "identity")},
               1))
        return kUsage;
    const QString app = QDir::cleanPath(QFileInfo(p.positionalArguments()[0]).absoluteFilePath());
    const QString plist = app + QStringLiteral("/Contents/Info.plist");
    if (!app.endsWith(QStringLiteral(".app")) || !QFileInfo(plist).isFile()) {
        err() << "error: " << app << " is not an app bundle (make one with updraftctl macapp)\n";
        return kUsage;
    }
    QString bundleId, version, exe;
    if (!run(QStringLiteral("/usr/bin/plutil"), {QStringLiteral("-extract"), QStringLiteral("CFBundleIdentifier"), QStringLiteral("raw"), plist}, &bundleId) ||
        !run(QStringLiteral("/usr/bin/plutil"), {QStringLiteral("-extract"), QStringLiteral("CFBundleShortVersionString"), QStringLiteral("raw"), plist}, &version) ||
        !run(QStringLiteral("/usr/bin/plutil"), {QStringLiteral("-extract"), QStringLiteral("CFBundleExecutable"), QStringLiteral("raw"), plist}, &exe))
        return kFail;
    bundleId = bundleId.trimmed(), version = version.trimmed(), exe = exe.trimmed();
    // The postinstall runs as root. A per-user script would resolve $HOME, $LOCALAPPDATA… to the wrong account and leave
    // root-owned files in a home folder (seen in a real test install), so only computer-wide scripts are accepted.
    {
        QTemporaryDir probe;
        const auto facts = readPackage(app + QStringLiteral("/Contents/Resources/setup.upkg"), probe.filePath(QStringLiteral("pkg")));
        if (!facts) return kFail;
        if (facts->program.execLevel != u"admin") {
            err() << "error: this script installs for the current user (RequestExecutionLevel user), but an Installer package runs as root, "
                     "so it would put root-owned files in whichever home folder it finds. Use `RequestExecutionLevel admin` "
                     "(with InstallDir \"$APPDIR/...\" the product lands in /Applications), or ship the .dmg/.app for per-user installs.\n";
            return kFail;
        }
    }
    const QString identifier = p.isSet("identifier") ? p.value("identifier") : bundleId + QStringLiteral(".pkg");
    for (const QString &s : p.values("set"))
        if (!s.contains(u'=') || s.startsWith(u'=')) { err() << "error: --set needs NAME=VALUE (got '" << s << "')\n"; return kUsage; }

    QTemporaryDir work;
    const QString appName = QFileInfo(app).fileName();
    const QString rel = QStringLiteral("Library/Application Support/Updraft/Setup/") + appName;
    const QString root = work.filePath(QStringLiteral("root")), scripts = work.filePath(QStringLiteral("scripts"));
    QDir().mkpath(root + QStringLiteral("/Library/Application Support/Updraft/Setup"));
    QDir().mkpath(scripts);
    if (!run(QStringLiteral("/usr/bin/ditto"), {app, root + u'/' + rel})) return kFail;
    // postinstall runs as root after the app is copied: the setup app installs for the computer, silently
    // the same silent command line the deb and rpm use (NativePackaging.cpp)
    QStringList silent = QtText::fromStd(nativepkg::LinuxPackage::silentSetupArguments(QtText::toStd(p.values("set")), p.value("sections").toStdString()));
    const QString first = silent.takeFirst();   // "/S"
    QString cmd = QStringLiteral("\"$APP/Contents/MacOS/%1\" %3 --log \"/Library/Logs/Updraft/%2-setup.log\" %4")
                      .arg(exe, bundleId, first, silent.join(u' '));
    QString enrol;
    if (p.isSet("agent-config")) {
        QFile af(p.value("agent-config"));
        if (!af.open(QIODevice::ReadOnly) || !QJsonDocument::fromJson(af.readAll()).isObject()) { err() << "error: " << p.value("agent-config") << " is not a readable JSON object\n"; return kFail; }
        const QString staged = root + u'/' + rel + QStringLiteral(".agent.json");
        if (!QFile::copy(p.value("agent-config"), staged)) { err() << "error: cannot stage the agent config\n"; return kFail; }
        enrol = QStringLiteral("# enrol this machine: an agent config that is already there is never replaced\n"
                               "if [ ! -e \"/Library/Application Support/Updraft/agent.json\" ]; then\n"
                               "  cp \"$APP.agent.json\" \"/Library/Application Support/Updraft/agent.json\"\n"
                               "  chmod 600 \"/Library/Application Support/Updraft/agent.json\"\n"
                               "fi\n");
    }
    const QString script = QStringLiteral(
        "#!/bin/sh\n"
        "# Generated by updraftctl pkg: installs %1 silently with the setup app this package copied.\n"
        "set -e\n"
        "APP=\"$2/%2\"\n"
        "mkdir -p /Library/Logs/Updraft\n"
        "%4%3\n").arg(bundleId, rel, cmd, enrol);
    {
        QFile f(scripts + QStringLiteral("/postinstall"));
        if (!f.open(QIODevice::WriteOnly) || f.write(script.toUtf8()) < 0) { err() << "error: cannot write the postinstall script\n"; return kFail; }
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup | QFileDevice::ExeGroup |
                         QFileDevice::ReadOther | QFileDevice::ExeOther);
    }
    const QString component = work.filePath(QStringLiteral("component.pkg"));
    if (!run(QStringLiteral("/usr/bin/pkgbuild"), {QStringLiteral("--root"), root, QStringLiteral("--identifier"), identifier, QStringLiteral("--version"), version,
                                                   QStringLiteral("--scripts"), scripts, QStringLiteral("--install-location"), QStringLiteral("/"), component}))
        return kFail;
    const QString outPkg = QFileInfo(p.value("output")).absoluteFilePath();
    QFile::remove(outPkg);
    QStringList pb{QStringLiteral("--package"), component};
    if (p.isSet("sign")) pb << QStringLiteral("--sign") << p.value("sign");
    pb << outPkg;
    if (!run(QStringLiteral("/usr/bin/productbuild"), pb)) return kFail;
    out() << "wrote " << outPkg << " (" << identifier << " " << version << ")\n";
    return kOk;
}
