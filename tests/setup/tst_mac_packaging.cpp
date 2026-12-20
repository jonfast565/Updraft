// updraftctl macapp / dmg / pkg on this Mac: the bundle's layout and signature, an install run from the bundled
// package, the disk image's contents and the Installer package's payload and script. Nothing is installed for real
// (installing a .pkg needs an administrator).
#include "CustomPageSupport.h"
#include "../support/TestUtil.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

namespace {

struct Ran {
    int code = -1;
    QString out;
};

Ran run(const QString &program, const QStringList &args, int timeoutMs = 300000)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program, args);
    Ran r;
    if (!p.waitForFinished(timeoutMs)) { p.kill(); r.out = QStringLiteral("timed out"); return r; }
    r.code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    r.out = QString::fromLocal8Bit(p.readAll());
    return r;
}

} // namespace

class TstMacPackaging : public QObject {
    QTemporaryDir m_tmp;
    QString root, pkg, app;

public:
    void initTestCase()
    {
        REQUIRE(m_tmp.isValid());
        root = m_tmp.path();
        const QString payload = root + "/payload";
        QImage icon(256, 256, QImage::Format_ARGB32);
        icon.fill(QColor("#0F766E"));
        REQUIRE(QDir().mkpath(payload + "/art"));
        REQUIRE(icon.save(payload + "/art/icon.png"));
        REQUIRE(updraft::test::writeFile(payload + "/readme.txt", "hello"));
        const QByteArray script = R"(Product "acme"
Name "Acme Studio"
Version 2.1.0
MacBundleId "com.example.acme.setup"
RequestExecutionLevel admin
WizardIcon "art/icon.png"
InstallDir "$TEMP/acme"
Var COLOR
Page welcome
Page custom "look" "Look"
  Field text COLOR "Colour" "blue"
PageEnd
Page instfiles
Section "Main" MAIN
  SetOutPath "$INSTDIR"
  File "readme.txt"
  FileWrite "$INSTDIR/color.txt" "$COLOR"
SectionEnd
)";
        pkg = root + "/acme.upkg";
        QString err;
        REQUIRE_MESSAGE(buildScriptPackage(script, pkg, &err, payload), qPrintable(err));
        app = root + "/Acme Studio Setup.app";
    }

    void macappIsSignedAndSelfContained()
    {
        const Ran r = run(UPDRAFTCTL_EXE, {"macapp", pkg, "-o", app, "--stub", UPDRAFT_SETUP_EXE, "--deploy-tool", MACDEPLOYQT_EXE});
        REQUIRE_MESSAGE(r.code == 0, qPrintable(r.out));
        const QString c = app + "/Contents";
        for (const char *f : {"/Info.plist", "/MacOS/Setup", "/Resources/setup.upkg", "/Resources/AppIcon.icns", "/Frameworks/QtCore.framework", "/Frameworks/libupdraft_setup.0.dylib"})
            REQUIRE_MESSAGE(QFileInfo::exists(c + f), f);
        UPDRAFT_COMPARE(updraft::test::readAll(c + "/Resources/setup.upkg"), updraft::test::readAll(pkg));
        UPDRAFT_COMPARE(run("/usr/bin/plutil", {"-extract", "CFBundleIdentifier", "raw", c + "/Info.plist"}).out.trimmed(), QString("com.example.acme.setup"));
        UPDRAFT_COMPARE(run("/usr/bin/plutil", {"-extract", "CFBundleShortVersionString", "raw", c + "/Info.plist"}).out.trimmed(), QString("2.1.0"));
        UPDRAFT_COMPARE(run("/usr/bin/plutil", {"-extract", "CFBundleIconFile", "raw", c + "/Info.plist"}).out.trimmed(), QString("AppIcon"));
        // strict validation (which an installer with the package appended to its executable cannot pass)
        const Ran v = run("/usr/bin/codesign", {"--verify", "--deep", "--strict", "--verbose=2", app});
        REQUIRE_MESSAGE(v.code == 0, qPrintable(v.out));
        // nothing from the build machine: the executable looks for libraries only inside the bundle
        const Ran l = run("/usr/bin/otool", {"-l", c + "/MacOS/Setup"});
        REQUIRE_MESSAGE((!l.out.contains(QString(BUILD_DIR)) && l.out.contains("@executable_path/../Frameworks")), qPrintable(l.out));

        // the app installs from the package it carries
        const Ran i = run(c + "/MacOS/Setup", {"/S", "--sandbox", root + "/sb", "--dir", root + "/sb/inst", "--set", "COLOR=green"});
        REQUIRE_MESSAGE(i.code == 0, qPrintable(i.out));
        UPDRAFT_COMPARE(updraft::test::readAll(root + "/sb/inst/readme.txt"), QByteArray("hello"));
        UPDRAFT_COMPARE(updraft::test::readAll(root + "/sb/inst/color.txt"), QByteArray("green"));

        // the package is inside the signature: a changed package breaks it
        const QString copy = root + "/tampered.app";
        UPDRAFT_COMPARE(run("/usr/bin/ditto", {app, copy}).code, 0);
        QFile f(copy + "/Contents/Resources/setup.upkg");
        REQUIRE(f.open(QIODevice::Append));
        f.write("x");
        f.close();
        REQUIRE(run("/usr/bin/codesign", {"--verify", "--deep", "--strict", copy}).code != 0);
    }

    void macappNeedsABundleId()
    {
        QString err;
        REQUIRE(buildScriptPackage("Product \"x\"\nName \"X\"\nVersion 1.0.0\nSection \"s\"\nSectionEnd\n", root + "/x.upkg", &err));
        const Ran r = run(UPDRAFTCTL_EXE, {"macapp", root + "/x.upkg", "-o", root + "/X.app", "--stub", UPDRAFT_SETUP_EXE, "--no-deploy"});
        UPDRAFT_COMPARE(r.code, 2);
        REQUIRE_MESSAGE(r.out.contains("MacBundleId"), qPrintable(r.out));
        REQUIRE(!QFileInfo::exists(root + "/X.app"));
    }

    void dmgHoldsTheAppAndAnApplicationsLink()
    {
        REQUIRE(QFileInfo::exists(app));
        const QString dmg = root + "/Acme.dmg";
        const Ran r = run(UPDRAFTCTL_EXE, {"dmg", app, "-o", dmg, "--volname", "Acme Studio"});
        REQUIRE_MESSAGE(r.code == 0, qPrintable(r.out));
        const Ran v = run("/usr/bin/hdiutil", {"verify", dmg});
        REQUIRE_MESSAGE(v.code == 0, qPrintable(v.out));
        const QString mnt = root + "/mnt";
        REQUIRE(QDir().mkpath(mnt));
        const Ran a = run("/usr/bin/hdiutil", {"attach", "-nobrowse", "-readonly", "-noautoopen", "-mountpoint", mnt, dmg});
        REQUIRE_MESSAGE(a.code == 0, qPrintable(a.out));
        const bool hasApp = QFileInfo(mnt + "/Acme Studio Setup.app/Contents/MacOS/Setup").isExecutable();
        const QString link = QFileInfo(mnt + "/Applications").symLinkTarget();
        const Ran sig = run("/usr/bin/codesign", {"--verify", "--deep", "--strict", mnt + "/Acme Studio Setup.app"});
        run("/usr/bin/hdiutil", {"detach", mnt, "-force"});
        REQUIRE(hasApp);
        UPDRAFT_COMPARE(link, QString("/Applications"));
        REQUIRE_MESSAGE(sig.code == 0, qPrintable(sig.out));
    }

    void pkgCopiesTheAppAndRunsItSilently()
    {
        REQUIRE(QFileInfo::exists(app));
        const QString out = root + "/Acme.pkg";
        REQUIRE(updraft::test::writeFile(root + "/agent.json", "{\"x\":1}"));
        const Ran r = run(UPDRAFTCTL_EXE, {"pkg", app, "-o", out, "--set", "COLOR=it's red", "--sections", "MAIN", "--agent-config", root + "/agent.json"});
        REQUIRE_MESSAGE(r.code == 0, qPrintable(r.out));
        const QString x = root + "/expanded";
        const Ran e = run("/usr/sbin/pkgutil", {"--expand-full", out, x});
        REQUIRE_MESSAGE(e.code == 0, qPrintable(e.out));
        REQUIRE(QFileInfo(x + "/Distribution").isFile());
        const QString payloadApp = x + "/component.pkg/Payload/Library/Application Support/Updraft/Setup/Acme Studio Setup.app";
        REQUIRE(QFileInfo(payloadApp + "/Contents/Resources/setup.upkg").isFile());
        UPDRAFT_COMPARE(run("/usr/bin/codesign", {"--verify", "--deep", "--strict", payloadApp}).code, 0);
        const QString post = x + "/component.pkg/Scripts/postinstall";
        const QString script = QString::fromUtf8(updraft::test::readAll(post));
        REQUIRE_MESSAGE(script.contains("/Contents/MacOS/Setup\" /S --log \"/Library/Logs/Updraft/com.example.acme.setup-setup.log\" --set 'COLOR=it'\\''s red' --sections 'MAIN'"), qPrintable(script));
        // fleet enrolment: staged next to the app, copied only when the machine has no agent config yet
        REQUIRE(QFileInfo(payloadApp + ".agent.json").isFile());
        REQUIRE_MESSAGE(script.contains("if [ ! -e \"/Library/Application Support/Updraft/agent.json\" ]"), qPrintable(script));
        REQUIRE(QFileInfo(post).isExecutable());
        UPDRAFT_COMPARE(run("/bin/sh", {"-n", post}).code, 0);   // the shell accepts it
        // the quoting survives the shell: the value reaches the setup program as one argument
        const Ran echo = run("/bin/sh", {"-c", "printf '%s\\n' 'COLOR=it'\\''s red'"});
        UPDRAFT_COMPARE(echo.out.trimmed(), QString("COLOR=it's red"));
    }
};

UPDRAFT_CASE(TstMacPackaging, macappIsSignedAndSelfContained)
UPDRAFT_CASE(TstMacPackaging, macappNeedsABundleId)
UPDRAFT_CASE(TstMacPackaging, dmgHoldsTheAppAndAnApplicationsLink)
UPDRAFT_CASE(TstMacPackaging, pkgCopiesTheAppAndRunsItSilently)
