// updraftctl macapp / dmg / pkg on this Mac: the bundle's layout and signature, an install run from the bundled
// package, the disk image's contents and the Installer package's payload and script. Nothing is installed for real
// (installing a .pkg needs an administrator).
#include "CustomPageSupport.h"
#include "Ran.h"
#include "support/Dir.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/Process.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "support/TestUtil.h"
#include "updraft/base/Text.h"

#include <string>
#include <vector>

namespace
{

Ran run(const std::string& program, const std::vector<std::string>& args, int timeoutMs = 300000)
{
    ::updraft::test::Process p;

    p.setProcessChannelMode(::updraft::test::Process::MergedChannels);
    p.start(program, args);

    Ran result;

    if (!p.waitForFinished(timeoutMs))
    {
        p.kill();
        result.out = std::string("timed out");
        return result;
    }

    result.code = p.exitStatus() == ::updraft::test::Process::NormalExit ? p.exitCode() : -1;
    result.out = std::string(p.readAll());
    return result;
}

}

class TstMacPackaging
{
    ::updraft::test::TempDir m_tmp;
    std::string root;
    std::string pkg;
    std::string app;

public:
    void initTestCase()
    {
        REQUIRE(m_tmp.isValid());
        root = m_tmp.path();

        const std::string payload = root + "/payload";

        REQUIRE(::updraft::test::Dir().mkpath(payload + "/art"));
        REQUIRE(::updraft::test::File::copy(std::string(SETUP_TEST_DATA "/icon.png"),
                                            payload + "/art/icon.png")); // 256 px, one colour
        REQUIRE(updraft::test::writeFile(payload + "/readme.txt", "hello"));

        const std::string script = R"(Product "acme"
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

        std::string err;

        REQUIRE_MESSAGE(buildScriptPackage(script, pkg, &err, payload), err.c_str());
        app = root + "/Acme Studio Setup.app";
    }

    void macappIsSignedAndSelfContained()
    {
        const Ran result = run(UPDRAFTCTL_EXE,
        {
            "macapp", pkg, "-o", app, "--stub", UPDRAFT_SETUP_EXE, "--deploy-tool", MACDEPLOYQT_EXE
        });

        REQUIRE_MESSAGE(result.code == 0, (result.out).c_str());

        const std::string text = app + "/Contents";

        for (const char* f :
        {
            "/Info.plist", "/MacOS/Setup", "/Resources/setup.upkg", "/Resources/AppIcon.icns",
            "/Frameworks/QtCore.framework", "/Frameworks/libupdraft_setup.dylib"
        })
        {
            REQUIRE_MESSAGE(::updraft::test::FileInfo::exists(text + f), f);
        }

        UPDRAFT_COMPARE(updraft::test::readAll(text + "/Resources/setup.upkg"), updraft::test::readAll(pkg));
        UPDRAFT_COMPARE(
            ::updraft::base::Text::trimmed(
                run("/usr/bin/plutil", { "-extract", "CFBundleIdentifier", "raw", text + "/Info.plist" }).out),
            std::string("com.example.acme.setup"));
        UPDRAFT_COMPARE(
            ::updraft::base::Text::trimmed(
                run("/usr/bin/plutil", { "-extract", "CFBundleShortVersionString", "raw", text + "/Info.plist" }).out),
            std::string("2.1.0"));
        UPDRAFT_COMPARE(
            ::updraft::base::Text::trimmed(
                run("/usr/bin/plutil", { "-extract", "CFBundleIconFile", "raw", text + "/Info.plist" }).out),
            std::string("AppIcon"));

        // strict validation (which an installer with the package appended to its executable cannot pass)
        const Ran otherResult = run("/usr/bin/codesign", { "--verify", "--deep", "--strict", "--verbose=2", app });

        REQUIRE_MESSAGE(otherResult.code == 0, (otherResult.out).c_str());

        // nothing from the build machine: the executable looks for libraries only inside the bundle
        const Ran nextResult = run("/usr/bin/otool", { "-l", text + "/MacOS/Setup" });

        REQUIRE_MESSAGE((!::updraft::base::Text::contains(nextResult.out, std::string(BUILD_DIR)) &&
                         ::updraft::base::Text::contains(nextResult.out, "@executable_path/../Frameworks")),
                        (nextResult.out).c_str());

        // the app installs from the package it carries
        const Ran thirdResult = run(text + "/MacOS/Setup",
        {
            "/S", "--sandbox", root + "/sb", "--dir", root + "/sb/inst", "--set", "COLOR=green"
        });

        REQUIRE_MESSAGE(thirdResult.code == 0, (thirdResult.out).c_str());
        UPDRAFT_COMPARE(updraft::test::readAll(root + "/sb/inst/readme.txt"), std::string("hello"));
        UPDRAFT_COMPARE(updraft::test::readAll(root + "/sb/inst/color.txt"), std::string("green"));

        // the package is inside the signature: a changed package breaks it
        const std::string copy = root + "/tampered.app";

        UPDRAFT_COMPARE(run("/usr/bin/ditto", { app, copy }).code, 0);

        ::updraft::test::File f(copy + "/Contents/Resources/setup.upkg");

        REQUIRE(f.open(::updraft::test::File::Append));
        f.write("x");
        f.close();
        REQUIRE(run("/usr/bin/codesign", { "--verify", "--deep", "--strict", copy }).code != 0);
    }

    void macappNeedsABundleId()
    {
        std::string err;

        REQUIRE(buildScriptPackage("Product \"x\"\nName \"X\"\nVersion 1.0.0\nSection \"s\"\nSectionEnd\n",
                                   root + "/x.upkg", &err));

        const Ran result = run(UPDRAFTCTL_EXE,
        {
            "macapp", root + "/x.upkg", "-o", root + "/X.app", "--stub", UPDRAFT_SETUP_EXE, "--no-deploy"
        });

        UPDRAFT_COMPARE(result.code, 2);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(result.out, "MacBundleId"), (result.out).c_str());
        REQUIRE(!::updraft::test::FileInfo::exists(root + "/X.app"));
    }

    void dmgHoldsTheAppAndAnApplicationsLink()
    {
        REQUIRE(::updraft::test::FileInfo::exists(app));

        const std::string dmg = root + "/Acme.dmg";
        const Ran result = run(UPDRAFTCTL_EXE, { "dmg", app, "-o", dmg, "--volname", "Acme Studio" });

        REQUIRE_MESSAGE(result.code == 0, (result.out).c_str());

        const Ran otherResult = run("/usr/bin/hdiutil", { "verify", dmg });

        REQUIRE_MESSAGE(otherResult.code == 0, (otherResult.out).c_str());

        const std::string mnt = root + "/mnt";

        REQUIRE(::updraft::test::Dir().mkpath(mnt));

        const Ran nextResult =
            run("/usr/bin/hdiutil", { "attach", "-nobrowse", "-readonly", "-noautoopen", "-mountpoint", mnt, dmg });

        REQUIRE_MESSAGE(nextResult.code == 0, (nextResult.out).c_str());

        const bool hasApp =
            ::updraft::test::FileInfo(mnt + "/Acme Studio Setup.app/Contents/MacOS/Setup").isExecutable();
        const std::string link = ::updraft::test::FileInfo(mnt + "/Applications").symLinkTarget();
        const Ran sig = run("/usr/bin/codesign", { "--verify", "--deep", "--strict", mnt + "/Acme Studio Setup.app" });

        run("/usr/bin/hdiutil", { "detach", mnt, "-force" });
        REQUIRE(hasApp);
        UPDRAFT_COMPARE(link, std::string("/Applications"));
        REQUIRE_MESSAGE(sig.code == 0, (sig.out).c_str());
    }

    void pkgCopiesTheAppAndRunsItSilently()
    {
        REQUIRE(::updraft::test::FileInfo::exists(app));

        const std::string out = root + "/Acme.pkg";

        REQUIRE(updraft::test::writeFile(root + "/agent.json", R"({"policy_repo":"acme/policy"})"));
        REQUIRE(run(UPDRAFTCTL_EXE, { "pkg", app, "-o", out, "--agent-config", root + "/agent.json" }).code !=
                0); // no agent starts with it
        REQUIRE(updraft::test::writeFile(
            root + "/agent.json", R"({"policy_repo":"acme/policy","root_certificate":")" +
                                      updraft::base::Crypto::toBase64(updraft::test::TestFleet().root.front().der()) +
                                      R"("})"));

        const Ran result = run(UPDRAFTCTL_EXE,
        {
            "pkg", app, "-o", out, "--set", "COLOR=it's red", "--sections", "MAIN", "--agent-config",
            root + "/agent.json"
        });

        REQUIRE_MESSAGE(result.code == 0, (result.out).c_str());

        const std::string text = root + "/expanded";
        const Ran otherResult = run("/usr/sbin/pkgutil", { "--expand-full", out, text });

        REQUIRE_MESSAGE(otherResult.code == 0, (otherResult.out).c_str());
        REQUIRE(::updraft::test::FileInfo(text + "/Distribution").isFile());

        const std::string payloadApp =
            text + "/component.pkg/Payload/Library/Application Support/Updraft/Setup/Acme Studio Setup.app";

        REQUIRE(::updraft::test::FileInfo(payloadApp + "/Contents/Resources/setup.upkg").isFile());
        UPDRAFT_COMPARE(run("/usr/bin/codesign", { "--verify", "--deep", "--strict", payloadApp }).code, 0);

        const std::string post = text + "/component.pkg/Scripts/postinstall";
        const std::string script = std::string(updraft::test::readAll(post));

        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(
                script,
                "/Contents/MacOS/Setup\" /S --log \"/Library/Logs/Updraft/com.example.acme.setup-setup.log\" --set 'COLOR=it'\\''s red' --sections 'MAIN'"),
            (script).c_str());

        // fleet enrollment: staged next to the app, copied only when the machine has no agent config yet
        REQUIRE(::updraft::test::FileInfo(payloadApp + ".agent.json").isFile());
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(script, "if [ ! -e \"/Library/Application Support/Updraft/agent.json\" ]"),
            (script).c_str());
        REQUIRE(::updraft::test::FileInfo(post).isExecutable());
        UPDRAFT_COMPARE(run("/bin/sh", { "-n", post }).code, 0); // the shell accepts it

        // the quoting survives the shell: the value reaches the setup program as one argument
        const Ran echo = run("/bin/sh", { "-c", "printf '%s\\n' 'COLOR=it'\\''s red'" });

        UPDRAFT_COMPARE(::updraft::base::Text::trimmed(echo.out), std::string("COLOR=it's red"));
    }
};

UPDRAFT_CASE(TstMacPackaging, macappIsSignedAndSelfContained)
UPDRAFT_CASE(TstMacPackaging, macappNeedsABundleId)
UPDRAFT_CASE(TstMacPackaging, dmgHoldsTheAppAndAnApplicationsLink)
UPDRAFT_CASE(TstMacPackaging, pkgCopiesTheAppAndRunsItSilently)
