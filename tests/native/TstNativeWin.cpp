// Native Windows: a Start Menu shortcut and a file association written by the real backends (IShellLink, registry),
// read back through the Windows APIs, then uninstalled. Per-user only (HKCU, this user's Start Menu), with a made-up
// extension, and everything is removed at the end. Built only with UPDRAFT_WINDOWS_SUPPORT=ON.
// Not yet compiled or run: written for the GitHub Actions Windows runner.
#include "Win.h"
#include "support/Dir.h"
#include "support/File.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TextOps.h"
#include "support/Uuid.h"
#include "updraft/base/Text.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/Target.h"

#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::uds;

class TstNativeWin
{
    test::TempDir m_dir;
    std::string tag;
    std::string ext;
    std::string product;

public:
    TstNativeWin()
    {
        REQUIRE(m_dir.isValid());
        REQUIRE(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
        tag = test::Uuid::createUuid().toString(test::Uuid::Id128).substr(0, 8);
        ext = ".updrafttest" + tag.substr(0, 4); // made up, so no real program's association is touched
        product = "UpdraftNative" + tag;
    }

    ~TstNativeWin() { CoUninitialize(); }

    void shortcutAndAssociationRoundTrip()
    {
        const std::string inst = test::Dir::toNativeSeparators(m_dir.filePath("app"));

        // (named placeholders: a %1 placeholder would clash with the one Windows substitutes with the file)
        std::string src =
            "Product \"PRODUCT\"\nName \"Updraft Native Test\"\nVersion \"1.0.0\"\nRequestExecutionLevel user\n"
            "Section \"s\" S /required\n"
            "  CreateShortcut \"$SMPROGRAMS\\PRODUCT\\Updraft Native Test.lnk\" \"$INSTDIR\\tool.exe\" \"--open\" /icon \"$INSTDIR\\tool.exe\" /desc \"Native test\"\n"
            "  RegisterFileAssoc \"EXT\" '\"$INSTDIR\\tool.exe\" \"%1\"' /desc \"Updraft test document\" /default\n"
            "SectionEnd\n";
        src = base::Text::replaceAll(base::Text::replaceAll(src, "PRODUCT", product), "EXT", ext);
        CompileOptions co;
        co.target = *Target::parse("windows-x64");
        const auto compiled = compileSource("native.uds", src, co);

        REQUIRE_MESSAGE(
            compiled.ok(),
            (compiled.diagnostics.empty() ? std::string() : compiled.diagnostics.front().toString()).c_str());

        RunOptions options;
        options.system = SystemContext::host();
        options.instDir = inst;
        options.backupDir = m_dir.filePath("backup");
        options.allowForeignTarget = true; // an arm64 runner runs the x64-targeted script the same way
        const RunResult result = Interpreter::run(*compiled.program, options);

        REQUIRE_MESSAGE(result.ok, result.error.c_str());

        // the shortcut is a real .lnk in this user's Start Menu, in its own folder
        const std::string folder = options.system.startMenuPrograms + "/" + product;
        const std::string lnk = folder + "/Updraft Native Test.lnk";

        REQUIRE(test::File::exists(lnk));

        Win::Link link;

        REQUIRE(Win::readShortcut(lnk, &link));
        UPDRAFT_COMPARE(base::Text::lower(test::Dir::fromNativeSeparators(link.target)),
                        base::Text::lower(test::Dir::fromNativeSeparators(inst + "\\tool.exe")));
        UPDRAFT_COMPARE(link.args, std::string("--open"));
        REQUIRE(base::Text::lower(test::Dir::fromNativeSeparators(link.icon)).ends_with("tool.exe"));

        // Windows resolves the extension to our ProgId and command; "Open with" and Default Apps list it
        const std::string progId = product + "." + ext.substr(1);

        UPDRAFT_COMPARE(Win::assocString(ASSOCSTR_PROGID, ext), progId);

        const std::string command = Win::assocString(ASSOCSTR_COMMAND, ext);

        REQUIRE_MESSAGE(test::TextOps::containsIgnoreCase(command, "tool.exe"), command.c_str());

        bool found = false;

        Win::regString(HKEY_CURRENT_USER, "Software\\Classes\\" + ext + "\\OpenWithProgids", progId, &found);
        REQUIRE(found);
        UPDRAFT_COMPARE(Win::regString(HKEY_CURRENT_USER, "Software\\RegisteredApplications", "Updraft Native Test"),
                        "Software\\" + product + "\\Capabilities");
        UPDRAFT_COMPARE(
            Win::regString(HKEY_CURRENT_USER, "Software\\" + product + "\\Capabilities\\FileAssociations", ext),
            progId);
        REQUIRE((result.followUps ==
                 std::vector<std::string>
                 {
                     "default-apps ms-settings:defaultapps?registeredAppUser=Updraft%20Native%20Test"
                 }));

        // uninstall leaves nothing behind
        options.backupDir = m_dir.filePath("backup2");

        const RunResult runResult = Interpreter::uninstall(*compiled.program, result.installLog, options);

        REQUIRE_MESSAGE(runResult.ok, runResult.error.c_str());
        REQUIRE(!test::File::exists(lnk));
        REQUIRE(!test::File::exists(folder));
        REQUIRE(!Win::regKeyExists(HKEY_CURRENT_USER, "Software\\Classes\\" + ext));
        REQUIRE(!Win::regKeyExists(HKEY_CURRENT_USER, "Software\\Classes\\" + progId));
        REQUIRE(!Win::regKeyExists(HKEY_CURRENT_USER, "Software\\" + product));
        Win::regString(HKEY_CURRENT_USER, "Software\\RegisteredApplications", "Updraft Native Test", &found);
        REQUIRE(!found);
    }
};

UPDRAFT_CASE(TstNativeWin, shortcutAndAssociationRoundTrip)
