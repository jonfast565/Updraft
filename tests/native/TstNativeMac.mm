// Native macOS: RegisterFileAssoc /default against the real LaunchServices database.
// It changes which app opens a made-up file type (.updrafttest) on this Mac, then puts it back, so it only runs with
// UPDRAFT_NATIVE_TESTS=1. Two throwaway app bundles are built in a temporary folder and unregistered afterwards.
#include "support/Dir.h"
#include "support/Env.h"
#include "support/File.h"
#include "support/ListOps.h"
#include "support/Log.h"
#include "support/Process.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "support/Uuid.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/Target.h"

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <string>
#include <vector>

using namespace updraft::uds;

namespace
{

const char* kLsregister =
    "/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister";

const std::string kExt = std::string("updrafttest");

// A minimal app bundle that declares it opens .updrafttest files.
bool makeApp(const std::string& path, const std::string& bundleId)
{
    if (!::updraft::test::Dir().mkpath(path + "/Contents/MacOS"))
    {
        return false;
    }

    ::updraft::test::File exe(path + "/Contents/MacOS/app");

    if (!exe.open(::updraft::test::File::WriteOnly))
    {
        return false;
    }

    exe.write("#!/bin/sh\nexit 0\n");
    exe.close();
    exe.setPermissions(exe.permissions() | ::updraft::test::File::ExeOwner);

    const std::string plist = ::updraft::test::TextOps::args(std::string(R"(<?xml version="1.0" encoding="UTF-8"?>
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
)"),
                                                             { bundleId, kExt });
    ::updraft::test::File f(path + "/Contents/Info.plist");

    if (!f.open(::updraft::test::File::WriteOnly))
    {
        return false;
    }

    f.write(plist);
    return true;
}

std::string currentHandler()
{
    @autoreleasepool
    {
        UTType* type = [UTType typeWithFilenameExtension:[NSString stringWithUTF8String:kExt.c_str()]];
        NSURL* app = type ? [[NSWorkspace sharedWorkspace] URLForApplicationToOpenContentType:type] : nil;
        NSString* bid = app ? [NSBundle bundleWithURL:app].bundleIdentifier : nil;

        return bid ? std::string([bid UTF8String] ? [bid UTF8String] : "") : std::string();
    }
}

Program compileFor(const std::string& bundleId, const std::string& product)
{
    const std::string src = ::updraft::test::TextOps::args(
        std::string("Product \"%1\"\nName \"%1\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n"
                    "  RegisterFileAssoc \".%2\" \"$INSTDIR/Test.app\" /bundleid %3 /default\nSectionEnd\n"),
        { product, kExt, bundleId });
    CompileOptions options;
    options.target = *Target::parse("macos-arm64");
    const auto compiled = compileSource("native.uds", src, options);

    if (!compiled.ok())
    {
        ::updraft::test::Log::warning() << (compiled.diagnostics.empty() ? std::string()
                                                                         : compiled.diagnostics.front().toString());
        return {};
    }

    return *compiled.program;
}

RunOptions hostOptions(const std::string& instDir, const std::string& work)
{
    RunOptions options;
    options.system = SystemContext::host(); // the real system: no sandbox
    options.instDir = std::string(instDir);
    options.backupDir = std::string(work + "/backup");
    options.allowForeignTarget = true; // an x64 Mac runs the arm64-targeted script just as well here

    return options;
}

}

// macOS may ask the person at the Mac to confirm each change of default app: give them time to click.
constexpr int kConfirmMs = 120000;

class TstNativeMac
{
    // not under $TMPDIR: LaunchServices ignores apps in temporary folders ("in-temp-dir", launch-disabled)
    ::updraft::test::TempDir m_dir{ ::updraft::test::Dir::homePath() + "/Library/Caches/updraft-native-test-XXXXXX" };
    std::vector<std::string> m_apps;

public:
    void initTestCase()
    {
        if (::updraft::test::Env::get("UPDRAFT_NATIVE_TESTS") != "1")
        {
            UPDRAFT_SKIP("changes this Mac's default app for .updrafttest files; run with UPDRAFT_NATIVE_TESTS=1");
        }

        REQUIRE(m_dir.isValid());
        ::updraft::test::Log::warning(
            "macOS may ask up to three times to confirm the default app for .%s: confirm each to let the test pass",
            (kExt).c_str());
    }

    void defaultAppIsSetAndRestored()
    {
        const std::string tag = ::updraft::test::Uuid::createUuid().toString(::updraft::test::Uuid::Id128).substr(0, 8);
        const std::string idA = "com.updraft.nativetest.a" + tag;
        const std::string idB = "com.updraft.nativetest.b" + tag;
        const std::string dirA = m_dir.filePath("a");
        const std::string dirB = m_dir.filePath("b");

        REQUIRE(makeApp(dirA + "/Test.app", idA));
        REQUIRE(makeApp(dirB + "/Test.app", idB));
        ::updraft::test::ListOps::append(m_apps, { dirA + "/Test.app", dirB + "/Test.app" });

        const Program program = compileFor(idA, "nativea");
        const Program compiled = compileFor(idB, "nativeb");
        const RunResult ra = Interpreter::run(program, hostOptions(dirA, m_dir.filePath("wa")));

        REQUIRE_MESSAGE(ra.ok, ra.error.c_str());
        UPDRAFT_TRY_COMPARE(currentHandler(), idA, kConfirmMs);

        const RunResult rb = Interpreter::run(compiled, hostOptions(dirB, m_dir.filePath("wb")));

        REQUIRE_MESSAGE(rb.ok, rb.error.c_str());
        UPDRAFT_TRY_COMPARE(currentHandler(), idB, kConfirmMs);

        // removing B gives the type back to A, the handler before it
        const RunResult ub = Interpreter::uninstall(compiled, rb.installLog, hostOptions(dirB, m_dir.filePath("wb2")));

        REQUIRE_MESSAGE(ub.ok, ub.error.c_str());

        for (const std::string& w : ub.warnings)
        {
            REQUIRE_MESSAGE(w.find("confirm") != std::string::npos, w.c_str()); // only "waiting for you"
        }

        UPDRAFT_TRY_COMPARE(currentHandler(), idA, kConfirmMs);

        const RunResult ua = Interpreter::uninstall(program, ra.installLog, hostOptions(dirA, m_dir.filePath("wa2")));

        REQUIRE_MESSAGE(ua.ok, ua.error.c_str());
    }

    void cleanupTestCase()
    {
        for (const std::string& app : m_apps)
        {
            ::updraft::test::Process::execute(std::string(kLsregister), { "-u", app });
        }
    }
};

UPDRAFT_CASE(TstNativeMac, defaultAppIsSetAndRestored)
