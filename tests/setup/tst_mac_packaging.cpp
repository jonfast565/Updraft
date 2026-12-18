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
#include <QTest>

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
    Q_OBJECT
    QTemporaryDir m_tmp;
    QString root, pkg, app;

private slots:
    void initTestCase()
    {
        QVERIFY(m_tmp.isValid());
        root = m_tmp.path();
        const QString payload = root + "/payload";
        QImage icon(256, 256, QImage::Format_ARGB32);
        icon.fill(QColor("#0F766E"));
        QVERIFY(QDir().mkpath(payload + "/art"));
        QVERIFY(icon.save(payload + "/art/icon.png"));
        QVERIFY(updraft::test::writeFile(payload + "/readme.txt", "hello"));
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
        QVERIFY2(buildScriptPackage(script, pkg, &err, payload), qPrintable(err));
        app = root + "/Acme Studio Setup.app";
    }

    void macappIsSignedAndSelfContained()
    {
        const Ran r = run(UPDRAFTCTL_EXE, {"macapp", pkg, "-o", app, "--stub", UPDRAFT_SETUP_EXE, "--deploy-tool", MACDEPLOYQT_EXE});
        QVERIFY2(r.code == 0, qPrintable(r.out));
        const QString c = app + "/Contents";
        for (const char *f : {"/Info.plist", "/MacOS/Setup", "/Resources/setup.upkg", "/Resources/AppIcon.icns", "/Frameworks/QtCore.framework", "/Frameworks/libupdraft_setup.0.dylib"})
            QVERIFY2(QFileInfo::exists(c + f), f);
        QCOMPARE(updraft::test::readAll(c + "/Resources/setup.upkg"), updraft::test::readAll(pkg));
        QCOMPARE(run("/usr/bin/plutil", {"-extract", "CFBundleIdentifier", "raw", c + "/Info.plist"}).out.trimmed(), QString("com.example.acme.setup"));
        QCOMPARE(run("/usr/bin/plutil", {"-extract", "CFBundleShortVersionString", "raw", c + "/Info.plist"}).out.trimmed(), QString("2.1.0"));
        QCOMPARE(run("/usr/bin/plutil", {"-extract", "CFBundleIconFile", "raw", c + "/Info.plist"}).out.trimmed(), QString("AppIcon"));
        // strict validation (which an installer with the package appended to its executable cannot pass)
        const Ran v = run("/usr/bin/codesign", {"--verify", "--deep", "--strict", "--verbose=2", app});
        QVERIFY2(v.code == 0, qPrintable(v.out));
        // nothing from the build machine: the executable looks for libraries only inside the bundle
        const Ran l = run("/usr/bin/otool", {"-l", c + "/MacOS/Setup"});
        QVERIFY2(!l.out.contains(QString(BUILD_DIR)) && l.out.contains("@executable_path/../Frameworks"), qPrintable(l.out));

        // the app installs from the package it carries
        const Ran i = run(c + "/MacOS/Setup", {"/S", "--sandbox", root + "/sb", "--dir", root + "/sb/inst", "--set", "COLOR=green"});
        QVERIFY2(i.code == 0, qPrintable(i.out));
        QCOMPARE(updraft::test::readAll(root + "/sb/inst/readme.txt"), QByteArray("hello"));
        QCOMPARE(updraft::test::readAll(root + "/sb/inst/color.txt"), QByteArray("green"));

        // the package is inside the signature: a changed package breaks it
        const QString copy = root + "/tampered.app";
        QCOMPARE(run("/usr/bin/ditto", {app, copy}).code, 0);
        QFile f(copy + "/Contents/Resources/setup.upkg");
        QVERIFY(f.open(QIODevice::Append));
        f.write("x");
        f.close();
        QVERIFY(run("/usr/bin/codesign", {"--verify", "--deep", "--strict", copy}).code != 0);
    }

    void macappNeedsABundleId()
    {
        QString err;
        QVERIFY(buildScriptPackage("Product \"x\"\nName \"X\"\nVersion 1.0.0\nSection \"s\"\nSectionEnd\n", root + "/x.upkg", &err));
        const Ran r = run(UPDRAFTCTL_EXE, {"macapp", root + "/x.upkg", "-o", root + "/X.app", "--stub", UPDRAFT_SETUP_EXE, "--no-deploy"});
        QCOMPARE(r.code, 2);
        QVERIFY2(r.out.contains("MacBundleId"), qPrintable(r.out));
        QVERIFY(!QFileInfo::exists(root + "/X.app"));
    }

    void dmgHoldsTheAppAndAnApplicationsLink()
    {
        QVERIFY(QFileInfo::exists(app));
        const QString dmg = root + "/Acme.dmg";
        const Ran r = run(UPDRAFTCTL_EXE, {"dmg", app, "-o", dmg, "--volname", "Acme Studio"});
        QVERIFY2(r.code == 0, qPrintable(r.out));
        const Ran v = run("/usr/bin/hdiutil", {"verify", dmg});
        QVERIFY2(v.code == 0, qPrintable(v.out));
        const QString mnt = root + "/mnt";
        QVERIFY(QDir().mkpath(mnt));
        const Ran a = run("/usr/bin/hdiutil", {"attach", "-nobrowse", "-readonly", "-noautoopen", "-mountpoint", mnt, dmg});
        QVERIFY2(a.code == 0, qPrintable(a.out));
        const bool hasApp = QFileInfo(mnt + "/Acme Studio Setup.app/Contents/MacOS/Setup").isExecutable();
        const QString link = QFileInfo(mnt + "/Applications").symLinkTarget();
        const Ran sig = run("/usr/bin/codesign", {"--verify", "--deep", "--strict", mnt + "/Acme Studio Setup.app"});
        run("/usr/bin/hdiutil", {"detach", mnt, "-force"});
        QVERIFY(hasApp);
        QCOMPARE(link, QString("/Applications"));
        QVERIFY2(sig.code == 0, qPrintable(sig.out));
    }

    void pkgCopiesTheAppAndRunsItSilently()
    {
        QVERIFY(QFileInfo::exists(app));
        const QString out = root + "/Acme.pkg";
        QVERIFY(updraft::test::writeFile(root + "/agent.json", "{\"x\":1}"));
        const Ran r = run(UPDRAFTCTL_EXE, {"pkg", app, "-o", out, "--set", "COLOR=it's red", "--sections", "MAIN", "--agent-config", root + "/agent.json"});
        QVERIFY2(r.code == 0, qPrintable(r.out));
        const QString x = root + "/expanded";
        const Ran e = run("/usr/sbin/pkgutil", {"--expand-full", out, x});
        QVERIFY2(e.code == 0, qPrintable(e.out));
        QVERIFY(QFileInfo(x + "/Distribution").isFile());
        const QString payloadApp = x + "/component.pkg/Payload/Library/Application Support/Updraft/Setup/Acme Studio Setup.app";
        QVERIFY(QFileInfo(payloadApp + "/Contents/Resources/setup.upkg").isFile());
        QCOMPARE(run("/usr/bin/codesign", {"--verify", "--deep", "--strict", payloadApp}).code, 0);
        const QString post = x + "/component.pkg/Scripts/postinstall";
        const QString script = QString::fromUtf8(updraft::test::readAll(post));
        QVERIFY2(script.contains("/Contents/MacOS/Setup\" /S --log \"/Library/Logs/Updraft/com.example.acme.setup-setup.log\" --set 'COLOR=it'\\''s red' --sections 'MAIN'"),
                 qPrintable(script));
        // fleet enrolment: staged next to the app, copied only when the machine has no agent config yet
        QVERIFY(QFileInfo(payloadApp + ".agent.json").isFile());
        QVERIFY2(script.contains("if [ ! -e \"/Library/Application Support/Updraft/agent.json\" ]"), qPrintable(script));
        QVERIFY(QFileInfo(post).isExecutable());
        QCOMPARE(run("/bin/sh", {"-n", post}).code, 0);   // the shell accepts it
        // the quoting survives the shell: the value reaches the setup program as one argument
        const Ran echo = run("/bin/sh", {"-c", "printf '%s\\n' 'COLOR=it'\\''s red'"});
        QCOMPARE(echo.out.trimmed(), QString("COLOR=it's red"));
    }
};

QTEST_GUILESS_MAIN(TstMacPackaging)
#include "tst_mac_packaging.moc"
