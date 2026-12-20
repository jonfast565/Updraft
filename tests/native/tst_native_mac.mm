// Native macOS: RegisterFileAssoc /default against the real LaunchServices database.
// It changes which app opens a made-up file type (.updrafttest) on this Mac, then puts it back, so it only runs with
// UPDRAFT_NATIVE_TESTS=1. Two throwaway app bundles are built in a temporary folder and unregistered afterwards.
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>
#include <QUuid>

using namespace updraft::uds;

namespace {

const char *kLsregister = "/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister";
const QString kExt = QStringLiteral("updrafttest");

// A minimal app bundle that declares it opens .updrafttest files.
bool makeApp(const QString &path, const QString &bundleId)
{
    if (!QDir().mkpath(path + "/Contents/MacOS")) return false;
    QFile exe(path + "/Contents/MacOS/app");
    if (!exe.open(QIODevice::WriteOnly)) return false;
    exe.write("#!/bin/sh\nexit 0\n");
    exe.close();
    exe.setPermissions(exe.permissions() | QFileDevice::ExeOwner);
    const QString plist = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleIdentifier</key><string>%1</string>
  <key>CFBundleName</key><string>%1</string>
  <key>CFBundleExecutable</key><string>app</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleDocumentTypes</key><array><dict>
    <key>CFBundleTypeName</key><string>Updraft test document</string>
    <key>CFBundleTypeRole</key><string>Viewer</string>
    <key>LSHandlerRank</key><string>Default</string>
    <key>CFBundleTypeExtensions</key><array><string>%2</string></array>
  </dict></array>
</dict></plist>
)").arg(bundleId, kExt);
    QFile f(path + "/Contents/Info.plist");
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(plist.toUtf8());
    return true;
}

QString currentHandler()
{
    @autoreleasepool {
        UTType *type = [UTType typeWithFilenameExtension:kExt.toNSString()];
        NSURL *app = type ? [[NSWorkspace sharedWorkspace] URLForApplicationToOpenContentType:type] : nil;
        NSString *bid = app ? [NSBundle bundleWithURL:app].bundleIdentifier : nil;
        return bid ? QString::fromNSString(bid) : QString();
    }
}

Program compileFor(const QString &bundleId, const QString &product)
{
    const QByteArray src = QStringLiteral("Product \"%1\"\nName \"%1\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n"
                                          "  RegisterFileAssoc \".%2\" \"$INSTDIR/Test.app\" /bundleid %3 /default\nSectionEnd\n")
                               .arg(product, kExt, bundleId).toUtf8();
    CompileOptions o;
    o.target = *Target::parse("macos-arm64");
    const auto r = compileSource("native.uds", src.toStdString(), o);
    if (!r.ok()) { qWarning() << (r.diagnostics.empty() ? QString() : QString::fromStdString(r.diagnostics.front().toString())); return {}; }
    return *r.program;
}

RunOptions hostOptions(const QString &instDir, const QString &work)
{
    RunOptions o;
    o.system = SystemContext::host();   // the real system: no sandbox
    o.instDir = QString(instDir).toStdString();
    o.backupDir = QString(work + "/backup").toStdString();
    o.allowForeignTarget = true;        // an x64 Mac runs the arm64-targeted script just as well here
    return o;
}

} // namespace

// macOS may ask the person at the Mac to confirm each change of default app: give them time to click.
constexpr int kConfirmMs = 120000;

class TstNativeMac : public QObject {
    // not under $TMPDIR: LaunchServices ignores apps in temporary folders ("in-temp-dir", launch-disabled)
    QTemporaryDir m_dir{QDir::homePath() + "/Library/Caches/updraft-native-test-XXXXXX"};
    QStringList m_apps;

public:
    void initTestCase()
    {
        if (qEnvironmentVariable("UPDRAFT_NATIVE_TESTS") != u"1")
            UPDRAFT_SKIP("changes this Mac's default app for .updrafttest files; run with UPDRAFT_NATIVE_TESTS=1");
        REQUIRE(m_dir.isValid());
        qWarning("macOS may ask up to three times to confirm the default app for .%s: confirm each to let the test pass",
                 qPrintable(kExt));
    }

    void defaultAppIsSetAndRestored()
    {
        const QString tag = QUuid::createUuid().toString(QUuid::Id128).left(8);
        const QString idA = "com.updraft.nativetest.a" + tag, idB = "com.updraft.nativetest.b" + tag;
        const QString dirA = m_dir.filePath("a"), dirB = m_dir.filePath("b");
        REQUIRE(makeApp(dirA + "/Test.app", idA));
        REQUIRE(makeApp(dirB + "/Test.app", idB));
        m_apps << dirA + "/Test.app" << dirB + "/Test.app";

        const Program a = compileFor(idA, "nativea"), b = compileFor(idB, "nativeb");
        const RunResult ra = Interpreter::run(a, hostOptions(dirA, m_dir.filePath("wa")));
        REQUIRE_MESSAGE(ra.ok, ra.error.c_str());
        UPDRAFT_TRY_COMPARE(currentHandler(), idA, kConfirmMs);

        const RunResult rb = Interpreter::run(b, hostOptions(dirB, m_dir.filePath("wb")));
        REQUIRE_MESSAGE(rb.ok, rb.error.c_str());
        UPDRAFT_TRY_COMPARE(currentHandler(), idB, kConfirmMs);

        // removing B gives the type back to A, the handler before it
        const RunResult ub = Interpreter::uninstall(b, rb.installLog, hostOptions(dirB, m_dir.filePath("wb2")));
        REQUIRE_MESSAGE(ub.ok, ub.error.c_str());
        for (const std::string &w : ub.warnings) REQUIRE_MESSAGE(w.find("confirm") != std::string::npos, w.c_str());   // only "waiting for you"
        UPDRAFT_TRY_COMPARE(currentHandler(), idA, kConfirmMs);
        const RunResult ua = Interpreter::uninstall(a, ra.installLog, hostOptions(dirA, m_dir.filePath("wa2")));
        REQUIRE_MESSAGE(ua.ok, ua.error.c_str());
    }

    void cleanupTestCase()
    {
        for (const QString &app : m_apps) QProcess::execute(QString::fromLatin1(kLsregister), {"-u", app});
    }
};

UPDRAFT_CASE(TstNativeMac, defaultAppIsSetAndRestored)
