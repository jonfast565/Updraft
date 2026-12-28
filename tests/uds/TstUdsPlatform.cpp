#include "support/Dir.h"
#include "support/DirIterator.h"
#include "support/FileInfo.h"
#include "support/ListOps.h"
#include "support/Log.h"
#include "support/MacAppImage.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/mac_apps/CodeSign.h"
#include "updraft/mac_apps/DiskImage.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/FirewallRule.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/MemoryJournalSink.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegistryStore.h"
#include "updraft/uds/RegValue.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/SystemRules.h"
#include "updraft/uds/Target.h"
#include "updraft/uds/TaskDef.h"

#include <map>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::uds;

namespace
{

// The sandbox registry, opened the way the tests name it.
std::unique_ptr<RegistryStore> openRegistry(const std::string& root, std::string* err)
{
    std::string why;
    auto registry = Registry::open(root, &why);

    if (err)
    {
        *err = why;
    }

    return registry;
}

std::string data(const RegValue& v)
{
    return v.data;
}

const char* kWindows = R"(
Product "acme"
Name "Acme"
Version "1.0.0"
Section "Core" CORE /required
  WriteRegStr HKCU "Software\Acme" "InstallDir" "C:\Acme"
  WriteRegDWORD HKCU "Software\Acme" "Level" "7"
  ReadRegStr $0 HKCU "Software\Acme" "InstallDir"
  StrCmp $0 "C:\Acme" ok bad
  bad:
  Abort "registry read-back failed"
  ok:
  CreateShortcut "$DESKTOP/Acme.lnk" "$INSTDIR/acme.exe" "--fast" /desc "Acme app"
  AddUninstallEntry "acme" "Acme" "1.0" "Acme Inc" "$INSTDIR/uninstall.exe" /modify "$INSTDIR/setup.exe --modify $INSTDIR"
  RegisterFileAssoc ".acme" "$INSTDIR/acme.exe" /desc "Acme document"
  ServiceInstall "AcmeSvc" "$INSTDIR/svc.exe" /start auto
SectionEnd
)";

const char* kLinux = R"(
Product "acme"
Name "Acme"
Version "1.0.0"
Section "Core" CORE /required
  CreateShortcut "$DESKTOP/Acme" "$INSTDIR/acme"  /desc "Acme app"
  AddUninstallEntry "acme" "Acme" "1.0" "Acme Inc" "$INSTDIR/uninstall"
  RegisterFileAssoc ".acme" "$INSTDIR/acme" /desc "Acme document"
  ServiceInstall "acme-svc" "$INSTDIR/svc --daemon" /start auto
  ServiceInstall "acme-user" "$INSTDIR/svc" /user
  CheckDiskSpace $1 "$INSTDIR"
  RebootRequired
SectionEnd
)";

const char* kMac = R"(
Product "acme"
Name "Acme"
Version "1.0.0"
Section "Core" CORE /required
  CreateShortcut "$DESKTOP/Acme" "$INSTDIR/acme"
  AddUninstallEntry "acme" "Acme" "1.0" "Acme Inc" "$INSTDIR/uninstall"
  ServiceInstall "com.acme.svc" "$INSTDIR/svc --daemon" /start auto
SectionEnd
)";

const char* kRulesLinux = R"(
Product "acme"
Name "Acme"
Version "1.0.0"
Section "Core" CORE /required
  FirewallAllow "acme-web" /port 8080 /proto udp
  ScheduledTask "acme-update" "$INSTDIR/acme" /args "--update --quiet" /trigger daily /at 04:30 /user
  ScheduledTask "acme-boot" "$INSTDIR/acme"  /trigger boot
SectionEnd
)";

const char* kRulesMac = R"(
Product "acme"
Name "Acme"
Version "1.0.0"
Section "Core" CORE /required
  FirewallAllow "acme-fw" "$INSTDIR/acme"
  ScheduledTask "com.acme.update" "$INSTDIR/acme" /args "--update" /trigger daily /at 02:15 /user
SectionEnd
)";

const char* kRulesWindows = R"(
Product "acme"
Name "Acme"
Version "1.0.0"
Section "Core" CORE /required
  FirewallAllow "AcmeWeb" "$INSTDIR/acme.exe" /port 443
  ScheduledTask "AcmeUpdate" "$INSTDIR/acme.exe" /args "--update" /trigger logon
SectionEnd
)";

std::vector<std::string> findByName(const std::string& root, const std::string& pattern)
{
    std::vector<std::string> out;

    ::updraft::test::DirIterator it(root, { pattern }, ::updraft::test::Dir::Files,
                                    ::updraft::test::DirIterator::Subdirectories);
    while (it.hasNext())
    {
        ::updraft::test::ListOps::append(out, { it.next() });
    }

    return out;
}

}

class TstUdsPlatform
{
    ::updraft::test::TempDir m_dir;
    std::string root;

    Program compile(const char* src, const std::string& platform)
    {
        CompileOptions options;
        options.target = *Target::parse(platform);
        const auto compiled = compileSource("t.uds", src, options);

        if (!compiled.ok())
        {
            std::vector<std::string> list;

            for (const auto& d : compiled.diagnostics)
            {
                ::updraft::test::ListOps::append(list, { d.toString() });
            }

            FAIL(("script did not compile:\n" + ::updraft::base::Text::join(list, std::string(1, '\n'))).c_str());
            return Program{};
        }

        return *compiled.program;
    }

    RunOptions options(const std::string& sb)
    {
        RunOptions runOptions;
        runOptions.system = SystemContext::sandbox(sb);
        runOptions.instDir = sb + "/app";
        runOptions.backupDir = sb + "/backup";
        runOptions.allowForeignTarget = true; // scripts target other OSes than the host; the sandbox stands in for them

        return runOptions;
    }

    // Everything the run could have touched except the backup area and the registry file (compared logically).
    static std::map<std::string, std::string> files(const std::string& sb)
    {
        auto snapshot = updraft::test::snapshot(sb);

        for (auto it = snapshot.begin(); it != snapshot.end();)
        {
            if (it->first.starts_with("/backup") || it->first == "/sys/registry.json")
            {
                it = snapshot.erase(it);
            }
            else
            {
                ++it;
            }
        }

        bool sysHasContent = false;

        for (auto it = snapshot.cbegin(); it != snapshot.cend(); ++it)
        {
            sysHasContent |= it->first.starts_with("/sys/");
        }

        if (!sysHasContent)
        {
            snapshot.erase("/sys"); // only held the registry file
        }

        return snapshot;
    }

    static bool registryEmpty(const std::string& sb)
    {
        std::string err;
        const auto reg = openRegistry(sb + "/sys", &err);
        RegValue value;

        return reg && !reg->keyExists("HKCU\\Software\\Acme") && !reg->keyExists("HKCU\\Software\\Classes\\.acme") &&
               !reg->keyExists("HKCU\\Software\\Classes\\acme.acme") &&
               !reg->get("HKCU\\Software\\RegisteredApplications", "Acme", &value) &&
               !reg->keyExists("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme") &&
               !reg->keyExists("HKLM\\SYSTEM\\CurrentControlSet\\Services\\AcmeSvc");
    }

    Program compileText(const std::string& src, const std::string& platform) { return compile(src.c_str(), platform); }

    static std::string header(const char* level = "user")
    {
        return std::string("Product \"acme\"\nName \"Acme Studio\"\nVersion \"1.0.0\"\nRequestExecutionLevel ") +
               level + "\n";
    }

public:
    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = ::updraft::test::FileInfo(m_dir.path()).canonicalFilePath();
        REQUIRE(Interpreter::missingImplementations().empty());
    }

    void windowsInstallWritesRegistryAndFiles()
    {
        const std::string sb = root + "/w1";
        const RunResult result = Interpreter::run(compile(kWindows, "windows-x64"), options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        std::string err;
        const auto reg = openRegistry(sb + "/sys", &err);

        REQUIRE(reg);

        RegValue value;

        REQUIRE(reg->get("HKCU\\Software\\Acme", "InstallDir", &value));
        UPDRAFT_COMPARE(value.data, std::string("C:\\Acme"));
        REQUIRE(reg->get("HKCU\\Software\\Acme", "Level", &value));
        UPDRAFT_COMPARE(value.type, std::string("dword"));
        REQUIRE(reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "DisplayName", &value));

        // /modify: a Modify button runs the command (expanded); Repair stays off (no Repair for non-MSI programs)
        REQUIRE(reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "ModifyPath", &value));
        UPDRAFT_COMPARE(data(value), sb + "/app/setup.exe --modify " + sb + "/app");
        REQUIRE(!reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "NoModify", &value));
        REQUIRE(reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "NoRepair", &value));

        // file association: "<product>.<ext>" ProgId, Open with, Default Apps registration
        REQUIRE(reg->get("HKCU\\Software\\Classes\\.acme", "", &value));
        UPDRAFT_COMPARE(value.data, std::string("acme.acme"));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\.acme\\OpenWithProgids", "acme.acme", &value));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\acme.acme", "", &value));
        UPDRAFT_COMPARE(value.data, std::string("Acme document"));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\acme.acme\\shell\\open\\command", "", &value));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\acme.acme\\DefaultIcon", "", &value));
        REQUIRE_MESSAGE(data(value).ends_with("acme.exe,0"), value.data.c_str());
        REQUIRE(reg->get("HKCU\\Software\\acme\\Capabilities\\FileAssociations", ".acme", &value));
        UPDRAFT_COMPARE(value.data, std::string("acme.acme"));
        REQUIRE(reg->get("HKCU\\Software\\RegisteredApplications", "Acme", &value));
        UPDRAFT_COMPARE(value.data, std::string("Software\\acme\\Capabilities"));
        REQUIRE(result.followUps.empty()); // no /default: nothing for the user to finish
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Services\\AcmeSvc", "Start", &value));
        UPDRAFT_COMPARE(value.data, std::string("2"));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/home/Desktop/Acme.lnk"));
    }

    // The second run finds the entry the first one made; it still belongs to the product. One outside its folder may be
    // the user's.
    void upgradeKeepsOwningItsPathEntry()
    {
        const Program program =
            compile("Product \"envtest\"\nName \"E\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n"
                    "  EnvPathAppend system \"$INSTDIR\\bin\"\n  EnvPathAppend system \"C:\\Shared\"\nSectionEnd\n",
                    "windows-x64");
        const std::string sb = root + "/w-env-upgrade";
        const std::string key = "HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment";

        REQUIRE(Interpreter::run(program, options(sb)).ok);

        const RunResult again = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(again.ok, (again.error).c_str());

        const RunResult un = Interpreter::uninstall(program, again.installLog, options(sb));

        REQUIRE_MESSAGE(un.ok, (un.error).c_str());

        std::string err;
        RegValue value;

        REQUIRE(openRegistry(sb + "/sys", &err)->get(key, "Path", &value));
        UPDRAFT_COMPARE(value.data, std::string("C:\\Shared"));
    }

    void windowsEnvironmentGoesThroughTheRegistry()
    {
        static const char* script =
            "Product \"envtest\"\nName \"E\"\nVersion \"1.0.0\"\n"
            "Section \"s\" S /required\n"
            "  EnvPathAppend user \"C:\\Tools\\One\"\n"
            "  EnvPathAppend user \"c:\\tools\\one\"\n" // same directory, different case: no duplicate
            "  EnvPathPrepend user \"C:\\Tools\\Two\"\n"
            "  EnvSet user \"EXAMPLE_HOME\" \"C:\\Example\"\n"
            "  EnvPathAppend system \"C:\\Sys\\Bin\"\n"
            "SectionEnd\n";
        const Program program = compile(script, "windows-x64");
        const std::string sb = root + "/w-env";
        const RunResult runResult = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(runResult.ok, (runResult.error).c_str());

        std::string err;
        const auto reg = openRegistry(sb + "/sys", &err);
        RegValue value;

        REQUIRE(reg->get("HKCU\\Environment", "Path", &value));
        UPDRAFT_COMPARE(value.data, std::string("C:\\Tools\\Two;C:\\Tools\\One"));
        UPDRAFT_COMPARE(value.type, std::string("expand"));
        REQUIRE(reg->get("HKCU\\Environment", "EXAMPLE_HOME", &value));
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "Path", &value));

        // uninstall takes exactly its own entries out again
        const RunResult un = Interpreter::uninstall(program, runResult.installLog, options(sb));

        REQUIRE_MESSAGE(un.ok, (un.error).c_str());

        const auto reg2 = openRegistry(sb + "/sys", &err);

        REQUIRE(!reg2->get("HKCU\\Environment", "EXAMPLE_HOME", &value));
        REQUIRE((!reg2->get("HKCU\\Environment", "Path", &value) || data(value).empty()));

        // a failure at any op restores the environment keys
        for (int fail = 0; fail < 8; ++fail)
        {
            const std::string sb2 =
                root + ::updraft::base::Text::qtArg(std::string("/w-env-fail%1"), std::to_string(fail));
            RunOptions runOptions = options(sb2);
            runOptions.fault.failAtOp = fail;
            const RunResult result = Interpreter::run(program, runOptions);

            if (result.ok)
            {
                break;
            }

            REQUIRE_MESSAGE(result.rolledBack, (result.error).c_str());

            const auto r3 = openRegistry(sb2 + "/sys", &err);

            REQUIRE_MESSAGE((!r3->get("HKCU\\Environment", "Path", &value) &&
                             !r3->get("HKCU\\Environment", "EXAMPLE_HOME", &value)),
                            (::updraft::base::Text::qtArg(std::string("fail=%1"), std::to_string(fail))).c_str());
        }
    }

    void windowsFailureAtEveryOpRollsBack()
    {
        const Program program = compile(kWindows, "windows-x64");
        for (int fail = 0; fail < 12; ++fail)
        {
            const std::string sb = root + ::updraft::base::Text::qtArg(std::string("/w-fail%1"), std::to_string(fail));
            const auto before = files(sb);
            RunOptions runOptions = options(sb);
            runOptions.fault.failAtOp = fail;
            const RunResult result = Interpreter::run(program, runOptions);

            if (result.ok)
            {
                break; // past the last op
            }

            REQUIRE_MESSAGE(
                result.rolledBack,
                (::updraft::base::Text::qtArg(
                     ::updraft::base::Text::qtArg(std::string("fail=%1 %2"), std::to_string(fail)), result.error))
                    .c_str());
            REQUIRE_MESSAGE(registryEmpty(sb),
                            (::updraft::base::Text::qtArg(std::string("registry not restored after failure at op %1"),
                                                          std::to_string(fail)))
                                .c_str());
            UPDRAFT_COMPARE(files(sb), before);
        }
    }

    void windowsUninstallRemovesEverything()
    {
        const std::string sb = root + "/w-un";
        const Program program = compile(kWindows, "windows-x64");
        const RunResult inst = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(inst.ok, (inst.error).c_str());

        const RunResult un = Interpreter::uninstall(program, inst.installLog, options(sb));

        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        REQUIRE(un.warnings.empty());
        REQUIRE_MESSAGE(registryEmpty(sb), (std::string(updraft::test::readAll(sb + "/sys/registry.json"))).c_str());
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/home/Desktop/Acme.lnk"));
    }

    void windowsCrashSweepRecovers()
    {
        const Program program = compile(kWindows, "windows-x64");
        for (int crash = 0; crash < 12; ++crash)
        {
            for (const bool before : { true, false })
            {
                const std::string sb =
                    root + ::updraft::base::Text::qtArg(
                               ::updraft::base::Text::qtArg(std::string("/w-crash%1%2"), std::to_string(crash)),
                               std::string((before) ? "1" : "0"));
                RunOptions runOptions = options(sb);
                runOptions.fault.crashAtOp = crash;
                runOptions.fault.crashBeforeExecute = before;
                MemoryJournalSink sink;
                runOptions.journalSink = &sink;

                const RunResult result = Interpreter::run(program, runOptions);
                if (!result.crashed)
                {
                    break;
                }

                Journal journal(sink, runOptions.backupDir);
                const RollbackReport rep = journal.rollback();

                REQUIRE_MESSAGE(rep.ok, (::updraft::base::Text::join(rep.warnings, ";")).c_str());
                REQUIRE_MESSAGE(registryEmpty(sb), (::updraft::base::Text::qtArg(
                                                        ::updraft::base::Text::qtArg(std::string("op %1 before=%2"),
                                                                                     std::to_string(crash)),
                                                        std::string((before) ? "1" : "0")))
                                                       .c_str());
            }
        }
    }

    void registryRefusesBadInput()
    {
        const char* bad =
            "Product \"a\"\nName \"a\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n  WriteRegStr HKXX \"a\" \"b\" \"c\"\nSectionEnd\n";
        const RunResult result = Interpreter::run(compile(bad, "windows-x64"), options(root + "/w-bad"));

        REQUIRE(!result.ok);
        REQUIRE(::updraft::base::Text::contains(result.error, "invalid registry key"));

        const char* dword =
            "Product \"a\"\nName \"a\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n  WriteRegDWORD HKCU \"a\" \"b\" \"notanumber\"\nSectionEnd\n";

        REQUIRE(!Interpreter::run(compile(dword, "windows-x64"), options(root + "/w-bad2")).ok);

        const char* root_ =
            "Product \"a\"\nName \"a\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n  DeleteRegKey HKCU \"\"\nSectionEnd\n";

        REQUIRE(Interpreter::run(compile(root_, "windows-x64"), options(root + "/w-bad3")).error.find("hive root") !=
                std::string::npos);
    }

    void linuxArtifactsAndSweep()
    {
        const Program program = compile(kLinux, "linux-x64");
        const std::string sb = root + "/l1";
        const RunResult runResult = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(runResult.ok, (runResult.error).c_str());
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/home/Desktop/Acme.desktop"));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/sys/etc/systemd/system/acme-svc.service"));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/home/.config/systemd/user/acme-user.service"));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/home/.local/share/updraft/installed/acme.json"));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/home/.local/share/applications/acme.acme.desktop"));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/home/.local/share/mime/packages/acme.acme.xml"));
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(sb + "/home/.config/mimeapps.list"),
                        "no /default: the user's default apps are left alone");
        REQUIRE(::updraft::base::Text::contains(
            std::string(updraft::test::readAll(sb + "/sys/etc/systemd/system/acme-svc.service")), "ExecStart="));
        UPDRAFT_COMPARE(runResult.installLog.size() > 6, true);
        REQUIRE(!std::string(updraft::test::readAll(sb + "/home/Desktop/Acme.desktop")).empty());

        const RunResult un = Interpreter::uninstall(program, runResult.installLog, options(sb));

        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/sys/etc/systemd/system/acme-svc.service"));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/home/Desktop/Acme.desktop"));

        for (int fail = 0; fail < 10; ++fail)
        {
            const std::string s2 = root + ::updraft::base::Text::qtArg(std::string("/l-fail%1"), std::to_string(fail));
            const auto before = files(s2);
            RunOptions runOptions = options(s2);
            runOptions.fault.failAtOp = fail;
            const RunResult result = Interpreter::run(program, runOptions);

            if (result.ok)
            {
                break;
            }

            REQUIRE_MESSAGE(result.rolledBack, (result.error).c_str());
            UPDRAFT_COMPARE(files(s2), before);
        }
    }

    void windowsStartMenuFolderPerUserAndAllUsers()
    {
        const std::string body =
            "Section \"s\" S /required\n"
            "  CreateShortcut \"$SMPROGRAMS\\Acme\\Acme Studio.lnk\" \"$INSTDIR\\acme.exe\" /desc \"Acme\"\n"
            "SectionEnd\n";

        // a per-user install: this user's Start Menu, in a folder of its own that uninstall removes again
        const std::string sb = root + "/sm-user";
        const Program program = compileText(header() + body, "windows-x64");
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        const std::string lnk = sb + "/home/startmenu/Acme/Acme Studio.lnk";

        REQUIRE(::updraft::test::FileInfo::exists(lnk));
        REQUIRE(::updraft::base::Text::contains(std::string(updraft::test::readAll(lnk)),
                                                "target=" + sb + "/app/acme.exe"));
        REQUIRE_MESSAGE(Interpreter::uninstall(program, result.installLog, options(sb)).ok, "uninstall");
        REQUIRE(!::updraft::test::FileInfo::exists(lnk));
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(sb + "/home/startmenu/Acme"),
                        "the program's Start Menu folder goes with it");

        // an admin install: every user's Start Menu
        const std::string sb2 = root + "/sm-admin";
        const RunResult r2 = Interpreter::run(compileText(header("admin") + body, "windows-x64"), options(sb2));

        REQUIRE_MESSAGE(r2.ok, (r2.error).c_str());
        REQUIRE(::updraft::test::FileInfo::exists(sb2 + "/programdata/startmenu/Acme/Acme Studio.lnk"));
        REQUIRE(!::updraft::test::FileInfo::exists(sb2 + "/home/startmenu/Acme"));
    }

    void windowsProgIdIsSafeAndOverridable()
    {
        // product ids may start with a digit or hold dots and dashes; a ProgId may not
        const std::string odd = "Product \"9-lives.app\"\nName \"Nine\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n"
                                "  RegisterFileAssoc \".cat\" \"$INSTDIR\\nine.exe \\\"%1\\\"\"\nSectionEnd\n";
        const std::string sb = root + "/progid1";

        REQUIRE_MESSAGE(Interpreter::run(compileText(odd, "windows-x64"), options(sb)).ok, "odd product id");

        std::string err;
        RegValue value;

        REQUIRE(openRegistry(sb + "/sys", &err)->get("HKCU\\Software\\Classes\\.cat", "", &value));
        UPDRAFT_COMPARE(value.data, std::string("App9livesapp.cat"));

        const std::string given =
            header() +
            "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /progid \"Acme.Document.2\"\nSectionEnd\n";
        const std::string sb2 = root + "/progid2";

        REQUIRE(Interpreter::run(compileText(given, "windows-x64"), options(sb2)).ok);
        REQUIRE(openRegistry(sb2 + "/sys", &err)
                    ->get("HKCU\\Software\\Classes\\Acme.Document.2\\shell\\open\\command", "", &value));

        const std::string bad =
            header() +
            "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /progid \"has space\"\nSectionEnd\n";
        const RunResult result = Interpreter::run(compileText(bad, "windows-x64"), options(root + "/progid3"));

        REQUIRE(!result.ok);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(result.error, "invalid ProgId"), (result.error).c_str());
    }

    void windowsDefaultOffersTheSettingsPage()
    {
        const std::string src =
            header() +
            "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /default\nSectionEnd\n";
        const RunResult result = Interpreter::run(compileText(src, "windows-x64"), options(root + "/def-user"));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        UPDRAFT_COMPARE(result.followUps, std::vector<std::string>
        {
            "default-apps ms-settings:defaultapps?registeredAppUser=Acme%20Studio"
        });

        // the name in the link is the RegisteredApplications value name Windows looks up
        std::string err;
        RegValue value;

        REQUIRE(openRegistry(root + "/def-user/sys", &err)
                    ->get("HKCU\\Software\\RegisteredApplications", "Acme Studio", &value));

        const std::string machine =
            header("admin") +
            "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /default /machine\nSectionEnd\n";
        const RunResult runResult =
            Interpreter::run(compileText(machine, "windows-x64"), options(root + "/def-machine"));

        REQUIRE_MESSAGE(runResult.ok, (runResult.error).c_str());
        UPDRAFT_COMPARE(
            runResult.followUps,
            std::vector<std::string>{ "default-apps ms-settings:defaultapps?registeredAppMachine=Acme%20Studio" });
    }

    void windowsLeavesAnotherProgramsDefaultAlone()
    {
        const std::string sb = root + "/other-default";
        std::string err;

        {
            const auto reg = openRegistry(sb + "/sys", &err);

            REQUIRE(reg->set("HKCU\\Software\\Classes\\.acme", "", { "sz", "Other.Editor" }, nullptr));
        }

        const Program program = compileText(
            header() + "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\"\nSectionEnd\n",
            "windows-x64");
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        RegValue value;

        REQUIRE(openRegistry(sb + "/sys", &err)->get("HKCU\\Software\\Classes\\.acme", "", &value));
        UPDRAFT_COMPARE(value.data, std::string("Other.Editor"));
        REQUIRE(openRegistry(sb + "/sys", &err)
                    ->get("HKCU\\Software\\Classes\\.acme\\OpenWithProgids", "acme.acme", &value)); // but offered
        REQUIRE(Interpreter::uninstall(program, result.installLog, options(sb)).ok);

        const auto after = openRegistry(sb + "/sys", &err);

        REQUIRE(after->get("HKCU\\Software\\Classes\\.acme", "", &value));
        UPDRAFT_COMPARE(value.data, std::string("Other.Editor"));
        REQUIRE(!after->get("HKCU\\Software\\Classes\\.acme\\OpenWithProgids", "acme.acme", &value));

        // ours, then taken over by another program after install: uninstall leaves the new owner's value
        const std::string sb2 = root + "/taken-over";
        const RunResult r2 = Interpreter::run(program, options(sb2));

        REQUIRE(r2.ok);
        REQUIRE(openRegistry(sb2 + "/sys", &err)
                    ->set("HKCU\\Software\\Classes\\.acme", "", { "sz", "Later.App" }, nullptr));
        REQUIRE(Interpreter::uninstall(program, r2.installLog, options(sb2)).ok);
        REQUIRE(openRegistry(sb2 + "/sys", &err)->get("HKCU\\Software\\Classes\\.acme", "", &value));
        UPDRAFT_COMPARE(value.data, std::string("Later.App"));
    }

    void windowsPolicyModeWritesAndRemovesTheAssociationsFile()
    {
        const std::string body = "Section \"s\" S /required\n"
                                 "  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /policy\n"
                                 "  RegisterFileAssoc \".acm2\" \"$INSTDIR\\acme.exe\" /policy\n"
                                 "SectionEnd\n";

        // a per-user installer may not set machine policy
        const RunResult user =
            Interpreter::run(compileText(header() + body, "windows-x64"), options(root + "/pol-user"));

        REQUIRE(!user.ok);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(user.error, "RequestExecutionLevel admin"),
                        (user.error).c_str());

        const Program program = compileText(header("admin") + body, "windows-x64");
        const std::string sb = root + "/pol";
        const RunResult runResult = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(runResult.ok, (runResult.error).c_str());

        const std::string xmlFile = sb + "/programdata/acme/DefaultAssociations.xml";
        const std::string xml = std::string(updraft::test::readAll(xmlFile));

        REQUIRE_MESSAGE(::updraft::base::Text::contains(
                            xml, "Identifier=\".acme\" ProgId=\"acme.acme\" ApplicationName=\"Acme Studio\""),
                        (xml).c_str());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(xml, "Identifier=\".acm2\" ProgId=\"acme.acm2\""),
                        "both extensions are in the one file");

        std::string err;
        RegValue value;

        REQUIRE(openRegistry(sb + "/sys", &err)
                    ->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration",
                          &value));
        UPDRAFT_COMPARE(value.data, ::updraft::base::Text::replaceAll(std::string(xmlFile), std::string(1, '/'),
                                                                      std::string(1, '\\')));
        REQUIRE(
            openRegistry(sb + "/sys", &err)
                ->get("HKLM\\Software\\Classes\\acme.acme\\shell\\open\\command", "", &value)); // machine-wide ProgId
        REQUIRE(runResult.followUps.empty());

        REQUIRE(Interpreter::uninstall(program, runResult.installLog, options(sb)).ok);
        REQUIRE(!::updraft::test::FileInfo::exists(xmlFile));
        REQUIRE(!openRegistry(sb + "/sys", &err)
                     ->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration",
                           &value));

        // a failure anywhere leaves no policy behind
        for (int fail = 0; fail < 40; ++fail)
        {
            const std::string s2 =
                root + ::updraft::base::Text::qtArg(std::string("/pol-fail%1"), std::to_string(fail));
            RunOptions runOptions = options(s2);
            runOptions.fault.failAtOp = fail;
            const RunResult result = Interpreter::run(program, runOptions);

            if (result.ok)
            {
                break;
            }

            REQUIRE_MESSAGE(result.rolledBack, (result.error).c_str());
            REQUIRE(!::updraft::test::FileInfo::exists(s2 + "/programdata/acme/DefaultAssociations.xml"));
            REQUIRE(!openRegistry(s2 + "/sys", &err)
                         ->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System",
                               "DefaultAssociationsConfiguration", &value));
        }

        // a file that is there but can't be read keeps what is in it
        const std::string unread = root + "/pol-unread";
        const std::string kept = unread + "/programdata/acme/DefaultAssociations.xml";

        std::filesystem::create_directories(kept); // a folder in its place: no account can read it as a file

        const RunResult blocked = Interpreter::run(program, options(unread));

        REQUIRE(!blocked.ok);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(blocked.error, "it is not replaced"), (blocked.error).c_str());

        // an IT department's own policy is never replaced
        const std::string sb3 = root + "/pol-foreign";

        REQUIRE(openRegistry(sb3 + "/sys", &err)
                    ->set("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration",
                          { "sz", "\\\\corp\\gpo\\assoc.xml" }, nullptr));

        const RunResult foreign = Interpreter::run(program, options(sb3));

        REQUIRE(!foreign.ok);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(foreign.error, "already configured"), (foreign.error).c_str());
        REQUIRE(openRegistry(sb3 + "/sys", &err)
                    ->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration",
                          &value));
        UPDRAFT_COMPARE(value.data, std::string("\\\\corp\\gpo\\assoc.xml"));
    }

    void oldProgIdsAreStillRemovedOnUninstall()
    {
        // packages built before the ProgId change logged "UpdraftACMEFile" keys; uninstall replays the log it was given
        const std::string sb = root + "/old-progid";
        std::string err;

        {
            const auto reg = openRegistry(sb + "/sys", &err);

            REQUIRE(reg->set("HKCU\\Software\\Classes\\.acme", "", { "sz", "UpdraftACMEFile" }, nullptr));
            REQUIRE(reg->set("HKCU\\Software\\Classes\\UpdraftACMEFile", "", { "sz", "Acme document" }, nullptr));
            REQUIRE(reg->set("HKCU\\Software\\Classes\\UpdraftACMEFile\\shell\\open\\command", "", { "sz", "acme.exe" },
                             nullptr));
        }

        const InstallLog oldLog
        {
            {
                "reg",
                "HKCU\\Software\\Classes\\.acme",
                "",
                ""
            },
            {
                "reg",
                "HKCU\\Software\\Classes\\UpdraftACMEFile",
                "",
                ""
            },
            {
                "reg",
                "HKCU\\Software\\Classes\\UpdraftACMEFile\\shell\\open\\command",
                "",
                ""
            }
        };

        const Program program = compileText(header() + "Section \"s\" S /required\nSectionEnd\n", "windows-x64");

        REQUIRE(Interpreter::uninstall(program, oldLog, options(sb)).ok);

        const auto reg = openRegistry(sb + "/sys", &err);

        REQUIRE(!reg->keyExists("HKCU\\Software\\Classes\\.acme"));
        REQUIRE(!reg->keyExists("HKCU\\Software\\Classes\\UpdraftACMEFile\\shell\\open\\command"));
    }

    void linuxDefaultGoesInMimeappsAndIsRestored()
    {
        const std::string sb = root + "/mimeapps";
        const std::string list = sb + "/home/.config/mimeapps.list";

        REQUIRE(updraft::test::writeFile(
            list,
            "[Added Associations]\ntext/plain=gedit.desktop;\n\n[Default Applications]\napplication/x-acme=old-editor.desktop;\ntext/plain=gedit.desktop;\n"));

        const Program program = compileText(
            header() +
                "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR/acme\" /desc \"Acme document\" /default\nSectionEnd\n",
            "linux-x64");
        const RunResult runResult = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(runResult.ok, (runResult.error).c_str());

        std::string text = std::string(updraft::test::readAll(list));

        REQUIRE_MESSAGE(::updraft::base::Text::contains(text, "application/x-acme=acme.acme.desktop;"), (text).c_str());
        REQUIRE_MESSAGE((::updraft::base::Text::contains(text, "text/plain=gedit.desktop;") &&
                         ::updraft::base::Text::contains(text, "[Added Associations]")),
                        "other entries are kept");
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(text, "old-editor"), (text).c_str());
        REQUIRE(::updraft::base::Text::contains(
            std::string(updraft::test::readAll(sb + "/home/.local/share/applications/acme.acme.desktop")),
            "MimeType=application/x-acme;"));

        REQUIRE(Interpreter::uninstall(program, runResult.installLog, options(sb)).ok);
        text = std::string(updraft::test::readAll(list));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(text, "application/x-acme=old-editor.desktop;"),
                        (text).c_str());
        REQUIRE_MESSAGE(::updraft::test::FileInfo::exists(list), "the user's list is edited, never deleted");

        // the user picked another app after installing: uninstall leaves their choice
        const std::string sb2 = root + "/mimeapps2";
        const RunResult r2 = Interpreter::run(program, options(sb2));

        REQUIRE(r2.ok);

        const std::string list2 = sb2 + "/home/.config/mimeapps.list";

        REQUIRE(::updraft::base::Text::contains(std::string(updraft::test::readAll(list2)),
                                                "application/x-acme=acme.acme.desktop;"));
        REQUIRE(updraft::test::writeFile(list2, "[Default Applications]\napplication/x-acme=chosen.desktop;\n"));
        REQUIRE(Interpreter::uninstall(program, r2.installLog, options(sb2)).ok);
        REQUIRE(::updraft::base::Text::contains(std::string(updraft::test::readAll(list2)),
                                                "application/x-acme=chosen.desktop;"));

        // a failure at any op puts the list back exactly as it was
        for (int fail = 0; fail < 10; ++fail)
        {
            const std::string s3 =
                root + ::updraft::base::Text::qtArg(std::string("/mimeapps-fail%1"), std::to_string(fail));

            REQUIRE(updraft::test::writeFile(s3 + "/home/.config/mimeapps.list",
                                             "[Default Applications]\napplication/x-acme=old-editor.desktop;\n"));

            const auto before = files(s3);
            RunOptions runOptions = options(s3);
            runOptions.fault.failAtOp = fail;
            const RunResult result = Interpreter::run(program, runOptions);

            if (result.ok)
            {
                break;
            }

            REQUIRE_MESSAGE(result.rolledBack, (result.error).c_str());
            UPDRAFT_COMPARE(files(s3), before);
        }
    }

#ifdef __APPLE__
    // An application with a link in it, signed by nobody in particular, on a disk image
    std::string imageOf(const std::string& name, const std::string& id, const std::string& version)
    {
        std::string image = "image-" + id + version + ".dmg";
        const std::string why = updraft::test::MacAppImage::make(name, id, version, root + "/images/" + image);

        REQUIRE_MESSAGE(why.empty(), why);
        return image;
    }

    void macApplicationFromAnImage()
    {
        const std::string sb = root + "/mac-app";
        const std::string app = sb + "/apps/Acme.app";

        const auto run = [&](const std::string& image, const std::string& after)
        {
            const std::string text = header() + "Section \"s\" S /required\n  MacApplication \"" + image + "\" \"" +
                                     sb + "/apps\"\n" + after + "SectionEnd\n";
            RunOptions runOptions = options(sb);
            runOptions.payloadDir = root + "/images";

            return Interpreter::run(compileText(text, "macos-arm64"), runOptions);
        };

        const auto text = [&]
        {
            return std::string(updraft::test::readAll(app + "/Contents/Resources/link.txt"));
        };

        const std::string one = imageOf("Acme.app", "com.acme.studio", "1.0.0");
        const std::string two = imageOf("Acme.app", "com.acme.studio", "2.0.0");
        const std::string other = imageOf("Acme.app", "com.other.thing", "1.0.0");
        const std::string fail = "  Abort \"stop here\"\n";

        REQUIRE(!run(one, fail).ok);
        REQUIRE(!updraft::uds::Files::existsAny(sb + "/apps")); // the folder went, too

        RunResult result = run(one, "");

        REQUIRE_MESSAGE(result.ok, result.error);
        UPDRAFT_COMPARE(text(), std::string("1.0.0"));
        REQUIRE(updraft::uds::Files::isLink(app + "/Contents/Resources/link.txt"));
        REQUIRE(!run(two, fail).ok);
        UPDRAFT_COMPARE(text(), std::string("1.0.0")); // back as it was

        const RunResult foreign = run(other, "");

        REQUIRE_MESSAGE(::updraft::base::Text::contains(foreign.error, "something else called Acme.app"),
                        foreign.error);
        REQUIRE(::updraft::base::Text::contains(run("../" + one, "").error, "is not in the package"));
        result = run(two, "");
        REQUIRE_MESSAGE(result.ok, result.error);
        UPDRAFT_COMPARE(text(), std::string("2.0.0"));
        UPDRAFT_COMPARE(::updraft::mac_apps::CodeSign::unchanged(app), std::string());

        const RunResult gone =
            Interpreter::uninstall(compileText(header(), "macos-arm64"), result.installLog, options(sb));

        REQUIRE_MESSAGE(gone.ok, gone.error);
        REQUIRE(!updraft::uds::Files::existsAny(app));
    }
#endif

    void macAssociationNeedsBundleAndSetsAndRestoresTheDefault()
    {
        const std::string noId =
            header() + "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR/Acme.app\"\nSectionEnd\n";
        const RunResult bad = Interpreter::run(compileText(noId, "macos-arm64"), options(root + "/mac-noid"));

        REQUIRE(!bad.ok);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(bad.error, "/bundleid"), (bad.error).c_str());

        const std::string sb = root + "/mac-assoc";

        REQUIRE(updraft::test::writeFile(sb + "/sys/launchservices.json",
                                         R"({"defaults":{".acme":"com.example.viewer"}})"));

        const Program program = compileText(
            header() + "Section \"s\" S /required\n"
                       "  RegisterFileAssoc \".acme\" \"$INSTDIR/Acme.app\" /bundleid com.acme.studio /default\n"
                       "  CreateShortcut \"$SMPROGRAMS/Acme Studio.app\" \"$INSTDIR/Acme.app\"\n"
                       "SectionEnd\n",
            "macos-arm64");
        const RunResult runResult = Interpreter::run(program, options(sb));

#ifdef _WIN32
        // a macOS menu entry is a symlink to the bundle, and Windows refuses symlinks by design (Files::makeSymlink)
        REQUIRE(!runResult.ok);
        UPDRAFT_COMPARE(runResult.error, std::string("CreateShortcut: symlinks are not supported on this platform"));
        UPDRAFT_SKIP("a macOS menu entry is a symlink, which Windows refuses");
#endif
        REQUIRE_MESSAGE(runResult.ok, (runResult.error).c_str());

        std::string ls = std::string(updraft::test::readAll(sb + "/sys/launchservices.json"));

        REQUIRE_MESSAGE((::updraft::base::Text::contains(ls, "\"com.acme.studio\"") &&
                         ::updraft::base::Text::contains(ls, sb + "/app/Acme.app")),
                        (ls).c_str());

        // an app in the Applications menu is a link to the bundle, not a shell script
        const ::updraft::test::FileInfo link(sb + "/home/startmenu/Acme Studio.app");

        REQUIRE(link.isSymLink());
        UPDRAFT_COMPARE(link.symLinkTarget(), sb + "/app/Acme.app");

        REQUIRE(Interpreter::uninstall(program, runResult.installLog, options(sb)).ok);
        ls = std::string(updraft::test::readAll(sb + "/sys/launchservices.json"));
        REQUIRE_MESSAGE((::updraft::base::Text::contains(ls, "\"com.example.viewer\"") &&
                         !::updraft::base::Text::contains(ls, "\"com.acme.studio\"")),
                        (ls).c_str());
        REQUIRE(!::updraft::test::FileInfo(sb + "/home/startmenu/Acme Studio.app").isSymLink());

        // rollback restores the previous handler
        for (int fail = 0; fail < 4; ++fail)
        {
            const std::string s2 =
                root + ::updraft::base::Text::qtArg(std::string("/mac-fail%1"), std::to_string(fail));

            REQUIRE(updraft::test::writeFile(s2 + "/sys/launchservices.json",
                                             R"({"defaults":{".acme":"com.example.viewer"}})"));

            RunOptions runOptions = options(s2);
            runOptions.fault.failAtOp = fail;
            const RunResult result = Interpreter::run(program, runOptions);

            if (result.ok)
            {
                break;
            }

            REQUIRE_MESSAGE(result.rolledBack, (result.error).c_str());
            REQUIRE(::updraft::base::Text::contains(
                std::string(updraft::test::readAll(s2 + "/sys/launchservices.json")), "\"com.example.viewer\""));
        }
    }

    void rulesAndTasksOnLinuxAreRecordedAndUnitsWritten()
    {
        const Program program = compile(kRulesLinux, "linux-x64");
        const std::string sb = root + "/fw-l1";
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        UPDRAFT_COMPARE(findByName(sb, "firewall-acme-web.json").size(), 1);

        const std::string svc = sb + "/home/.config/systemd/user/acme-update.service";

        REQUIRE(::updraft::base::Text::contains(std::string(updraft::test::readAll(svc)),
                                                "ExecStart=\"" + sb + "/app/acme\" \"--update\" \"--quiet\""));

        const std::string timer =
            std::string(updraft::test::readAll(sb + "/home/.config/systemd/user/acme-update.timer"));

        REQUIRE_MESSAGE(::updraft::base::Text::contains(timer, "OnCalendar=*-*-* 04:30:00"), (timer).c_str());
        REQUIRE(::updraft::base::Text::contains(
            std::string(updraft::test::readAll(sb + "/sys/etc/systemd/system/acme-boot.timer")), "OnBootSec=1min"));

        std::vector<std::string> kinds;

        for (const auto& e : result.installLog)
        {
            ::updraft::test::ListOps::append(kinds, { e.kind });
        }

        REQUIRE(((std::ranges::find(kinds, "firewall") != kinds.end()) &&
                 (std::ranges::find(kinds, "task") != kinds.end())));

        const RunResult un = Interpreter::uninstall(program, result.installLog, options(sb));

        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        REQUIRE(findByName(sb, "firewall-*.json").empty());
        REQUIRE(findByName(sb, "task-*.json").empty());
        REQUIRE(!::updraft::test::FileInfo::exists(svc));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/sys/etc/systemd/system/acme-boot.timer"));
    }

    void rulesAndTasksRollBackAtEveryOp()
    {
        for (const auto& c :
        {
            std::make_pair(kRulesLinux, "linux-x64"), std::make_pair(kRulesMac, "macos-arm64"),
            std::make_pair(kRulesWindows, "windows-x64")
        })
        {
            const Program program = compile(c.first, c.second);
            int fail = 0;

            for (;; ++fail)
            {
                const std::string sb =
                    root +
                    ::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("/fw-sweep-%1-%2"), c.second),
                                                 std::to_string(fail));
                const auto before = files(sb);
                RunOptions runOptions = options(sb);
                runOptions.fault.failAtOp = fail;
                const RunResult result = Interpreter::run(program, runOptions);

                if (result.ok)
                {
                    break;
                }

                REQUIRE_MESSAGE(result.rolledBack, (result.error).c_str());
                UPDRAFT_COMPARE(files(sb), before);
                REQUIRE(fail < 20);
            }

            REQUIRE(fail >= 2); // the sweep really exercised failures
        }
    }

    void rulesAndTasksOnMacAndWindows()
    {
        {
            const std::string sb = root + "/fw-m1";
            const Program program = compile(kRulesMac, "macos-arm64");
            const RunResult result = Interpreter::run(program, options(sb));

            REQUIRE_MESSAGE(result.ok, (result.error).c_str());

            const std::string plist =
                std::string(updraft::test::readAll(sb + "/home/Library/LaunchAgents/com.acme.update.plist"));

            REQUIRE_MESSAGE((::updraft::base::Text::contains(plist, "<key>StartCalendarInterval</key>") &&
                             ::updraft::base::Text::contains(plist, "<integer>15</integer>")),
                            (plist).c_str());
            UPDRAFT_COMPARE(findByName(sb, "firewall-acme-fw.json").size(), 1);
            REQUIRE(Interpreter::uninstall(program, result.installLog, options(sb)).ok);
            REQUIRE(findByName(sb, "firewall-*.json").empty());
        }

        {
            const std::string sb = root + "/fw-w1";
            const Program program = compile(kRulesWindows, "windows-x64");
            const RunResult result = Interpreter::run(program, options(sb));

            REQUIRE_MESSAGE(result.ok, (result.error).c_str());
            UPDRAFT_COMPARE(findByName(sb, "firewall-AcmeWeb.json").size(), 1);
            UPDRAFT_COMPARE(findByName(sb, "task-AcmeUpdate.json").size(), 1);
            REQUIRE(Interpreter::uninstall(program, result.installLog, options(sb)).ok);
            REQUIRE(findByName(sb, "task-*.json").empty());
        }
    }

    void rulesRefuseBadArguments()
    {
        const auto fails = [&](const char* op)
        {
            const std::string src =
                std::string("Product \"a\"\nName \"a\"\nVersion 1.0.0\nSection \"S\"\n") + op + "\nSectionEnd\n";
            CompileOptions co;
            co.target = *Target::parse("linux-x64");
            const auto cr = compileSource("t.uds", src, co);

            if (!cr.ok())
            {
                return true;
            }

            return !Interpreter::run(*cr.program, options(root + "/fw-bad")).ok;
        };

        REQUIRE(fails("FirewallAllow \"x\"")); // neither program nor port
        REQUIRE(fails("FirewallAllow \"x\" /port 70000"));
        REQUIRE(fails("FirewallAllow \"x\" /port 80 /proto icmp"));
        REQUIRE(fails("ScheduledTask \"t\" \"/bin/true\" /trigger weekly"));
        REQUIRE(fails("ScheduledTask \"t\" \"/bin/true\" /trigger daily /at 25:00"));
        REQUIRE(fails("FirewallAllow \"bad name\" /port 80"));
    }

    void commandGeneratorsProduceTheNativeCommandLines()
    {
        using C = SystemRules::Command;

        const auto has = [](const C& c, const std::string& w)
        {
            return std::ranges::find(c, w) != c.end();
        };

        FirewallRule rule
        {
            "AcmeWeb",
            "C:/Acme/acme.exe",
            443,
            "tcp"
        };

        std::string note;
        const auto add = SystemRules::firewallAdd("windows", rule, &note);

        UPDRAFT_COMPARE(add.size(), std::size_t(1));
        REQUIRE((has(add[0], "name=AcmeWeb") && has(add[0], "localport=443") && has(add[0], "protocol=TCP")));
        UPDRAFT_COMPARE(SystemRules::firewallRemove("windows", rule)[0].back(), std::string("name=AcmeWeb"));
        REQUIRE((SystemRules::firewallAdd("macos", { "n", "", 80, "tcp" }, &note).empty() &&
                 note.find("program") != std::string::npos));
        REQUIRE((SystemRules::firewallAdd("linux", { "n", "/bin/x", 0, "tcp" }, &note).empty() &&
                 note.find("port") != std::string::npos));

        TaskDef def;
        def.name = "AcmeUpdate";
        def.command = "C:/Acme/acme.exe";
        def.args = "--update";
        def.trigger = "daily";
        def.at = "04:30";
        def.user = false;
        const auto cmd = SystemRules::windowsTaskCreate(def)[0];

        REQUIRE((has(cmd, "DAILY") && has(cmd, "04:30") && has(cmd, "SYSTEM") && has(cmd, "/F")));
        REQUIRE((SystemRules::validTime("00:00") && SystemRules::validTime("23:59") &&
                 !SystemRules::validTime("24:00") && !SystemRules::validTime("4:30")));
    }

    // security: values from the user must not change the structure of generated files

    void userValuesCannotInjectIntoGeneratedFiles()
    {
        const auto run = [&](const char* os, const char* target, const std::string& body, const std::string& evil,
                             const std::string& sb)
        {
            const std::string src = std::string("Product \"a\"\nName \"a\"\nVersion 1.0.0\nVar EVIL\nSection \"S\"\n") +
                                    body + "\nSectionEnd\n";
            CompileOptions co;
            co.target = *Target::parse(target);
            const auto cr = compileSource("t.uds", src, co);

            if (!cr.ok())
            {
                ::updraft::test::Log::warning()
                    << os << (cr.diagnostics.empty() ? std::string() : cr.diagnostics.front().toString());
                return RunResult{};
            }

            RunOptions runOptions = options(sb);
            runOptions.presetVars["EVIL"] =
                ::updraft::base::Text::replaceAll(std::string(evil), "$",
                                                  "$$"); // as SetupSession passes a user's answer

            return Interpreter::run(*cr.program, runOptions);
        };

        const std::string nl = "x\nExecStartPre=/tmp/evil";

        // a line break in anything that lands in a unit, .desktop or shell file is refused (and rolled back)
        REQUIRE(!run("linux", "linux-x64", "ServiceInstall \"svc\" \"$INSTDIR/$EVIL\"", nl, root + "/inj1").ok);
        REQUIRE(
            !run("linux", "linux-x64", "ScheduledTask \"t\" \"$INSTDIR/$EVIL\" /trigger boot", nl, root + "/inj2").ok);
        REQUIRE(!run("linux", "linux-x64", "CreateShortcut \"$DESKTOP/A\" \"$INSTDIR/a\" \"$EVIL\"", nl, root + "/inj3")
                     .ok);
        REQUIRE(!run("linux", "linux-x64", "RegisterFileAssoc \".acm\" \"$INSTDIR/$EVIL\"", nl, root + "/inj4").ok);
        REQUIRE(!::updraft::test::FileInfo::exists(root + "/inj1/sys/etc/systemd/system/svc.service"));

        // without a line break, shell and systemd metacharacters stay inert data
        const std::string meta = "a b\"$(touch /tmp/pwned)`id`%h";
        RunResult result = run("macos", "macos-arm64", "CreateShortcut \"$DESKTOP/A\" \"$INSTDIR/$EVIL\" \"--x $EVIL\"",
                               meta, root + "/inj5");

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        const std::string sh = std::string(updraft::test::readAll(root + "/inj5/home/Desktop/A.command"));

        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(sh, "exec '" + root + "/inj5/app/a b\"$(touch /tmp/pwned)`id`%h'"),
            (sh).c_str());
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(sh, "exec \""), (sh).c_str());
        result =
            run("linux", "linux-x64", "ServiceInstall \"svc\" \"$INSTDIR/$EVIL --flag\"", "a%h$HOME", root + "/inj6");
        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        const std::string unit = std::string(updraft::test::readAll(root + "/inj6/sys/etc/systemd/system/svc.service"));

        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(unit, "ExecStart=\"" + root + "/inj6/app/a%%h$$HOME\" \"--flag\"\n"),
            (unit).c_str());

        // a trailing line break used to pass the name checks (PCRE's $ matches before a final \n)
        REQUIRE(!SystemRules::validTime("04:30\n"));
        REQUIRE(!run("linux", "linux-x64", "ScheduledTask \"$EVIL\" \"/bin/true\" /trigger boot", "t\n", root + "/inj7")
                     .ok);
        UPDRAFT_COMPARE(SystemRules::systemdArg("a\"b\\c$d%e"), std::string("\"a\\\"b\\\\c$$d%%e\""));
        UPDRAFT_COMPARE(SystemRules::shellArg("it's"), std::string("'it'\\''s'"));
        REQUIRE((SystemRules::hasControlChars("a\rb") && !SystemRules::hasControlChars("a b")));
    }

    void macOsServiceIsAPlist()
    {
        const std::string sb = root + "/m1";
        const RunResult result = Interpreter::run(compile(kMac, "macos-arm64"), options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        const std::string plist =
            std::string(updraft::test::readAll(sb + "/sys/Library/LaunchDaemons/com.acme.svc.plist"));

        REQUIRE(::updraft::base::Text::contains(plist, "<key>Label</key>"));
        REQUIRE(::updraft::base::Text::contains(plist, "<string>--daemon</string>"));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/home/Desktop/Acme.command"));
        REQUIRE(::updraft::test::FileInfo(sb + "/home/Desktop/Acme.command").isExecutable());
    }

    void haikuGetsJobsLinksAndNoTasks()
    {
        const std::string sb = root + "/haiku";
        const Program program = compileText(
            header() +
                "Section \"s\" S /required\n  ${If} ${IsHaiku}\n    ServiceInstall \"acmed\" \"$\\\"$INSTDIR/a b/acmed$\\\" --port 80\"\n  ${EndIf}\n"
                "  ServiceInstall.linux \"never\" \"x\"\n  CreateShortcut \"$SMPROGRAMS/Acme tool\" \"$INSTDIR/acme\" \"--new\"\n"
                "  FirewallAllow \"web\" /port 80\nSectionEnd\n",
            "haiku-x64");
        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        UPDRAFT_COMPARE(updraft::test::readAll(sb + "/sys/boot/system/settings/launch/acmed"),
                        "service acmed {\n\tlaunch \"/bin/env\" \"HOME=/boot/home\" \"" + sb +
                            "/app/a b/acmed\" \"--port\" \"80\"\n}\n");
        REQUIRE(::updraft::base::Text::contains(updraft::test::readAll(sb + "/home/startmenu/Acme tool"),
                                                "exec '" + sb + "/app/acme' '--new'"));
        REQUIRE(!::updraft::test::FileInfo(sb + "/sys/boot/system/settings/launch/never").exists());
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(::updraft::base::Text::join(result.warnings, "\n"), "no firewall"),
            ::updraft::base::Text::join(result.warnings, "\n").c_str());
        REQUIRE(Interpreter::uninstall(program, result.installLog, options(sb)).ok);
        REQUIRE(!::updraft::test::FileInfo(sb + "/sys/boot/system/settings/launch/acmed").exists());

        const RunResult task = Interpreter::run(
            compileText(
                header() +
                    "Section \"s\" S /required\n  ScheduledTask \"t\" \"$INSTDIR/x\" /trigger boot\nSectionEnd\n",
                "haiku-x64"),
            options(root + "/haiku-task"));

        REQUIRE((!task.ok && ::updraft::base::Text::contains(task.error, "no scheduled tasks")));
    }

    void windowsOpsNeedNativeSupportOutsideSandbox()
    {
        if (updraft::uds::Registry::open({}, nullptr))
        {
            UPDRAFT_SKIP("native Windows support is compiled in");
        }

        RunOptions runOptions = options(root + "/w-real");

        runOptions.system.sysRoot.clear(); // pretend to be the real system

        const RunResult result = Interpreter::run(compile(kWindows, "windows-x64"), runOptions);

        REQUIRE(!result.ok);
        REQUIRE_MESSAGE((::updraft::base::Text::contains(result.error, "UPDRAFT_WINDOWS_SUPPORT") ||
                         ::updraft::base::Text::contains(result.error, "registry is not available")),
                        (result.error).c_str());
    }

    // Windows skips a command to run at login whose path has slashes, without a word.
    void installFolderHasBackslashesInTheRealRegistry()
    {
#ifndef _WIN32
        UPDRAFT_SKIP("needs a real registry");
#endif

        const auto reg = updraft::uds::Registry::open({}, nullptr);

        if (!reg)
        {
            UPDRAFT_SKIP("no native Windows support is compiled in");
        }

        const std::string key = "HKCU\\Software\\UpdraftTestOfPaths";
        ::updraft::test::TempDir dir;
        RunOptions runOptions = options(root + "/w-paths");
        runOptions.system = SystemContext::host();
        runOptions.instDir = dir.path() + "/my app";
        const RunResult result = Interpreter::run(
            compile(
                "Product \"p\"\nVersion 1.0.0\nInstallDir \"/unused\"\nSection \"s\"\n"
                "  WriteRegStr HKCU \"Software\\UpdraftTestOfPaths\" \"Run\" '\"$INSTDIR\\bin\\app.exe\" --url http://a/b'\nSectionEnd\n",
                "windows-x64"),
            runOptions);
        RegValue value;
        const bool there = reg->get(key, "Run", &value);
        std::string why;

        reg->removeTree(key, &why);
        REQUIRE_MESSAGE((result.ok && there), result.error.c_str());
        UPDRAFT_COMPARE(data(value), "\"" + ::updraft::base::Text::replaceAll(runOptions.instDir, "/", "\\") +
                                         "\\bin\\app.exe\" --url http://a/b");
    }

    // $APPDIR: the standard place for applications, by who installs; per-OS InstallDir lines still win
    void appDirFollowsTheExecutionLevel()
    {
        for (const std::string& platform : { "windows-x64", "macos-arm64", "linux-x64" })
        {
            const Program user = compile(
                "Product \"p\"\nVersion 1.0.0\nInstallDir \"$APPDIR/Acme\"\nSection \"s\"\nSectionEnd\n", platform);
            const Program admin = compile(
                "Product \"p\"\nVersion 1.0.0\nRequestExecutionLevel admin\nInstallDir \"$APPDIR/Acme\"\nSection \"s\"\nSectionEnd\n",
                platform);

            UPDRAFT_COMPARE(user.requiredFormat(), 3);

            ::updraft::test::TempDir sb;
            RunOptions runOptions = options(sb.path());

            runOptions.instDir.clear();

            std::string err;

            UPDRAFT_COMPARE(Interpreter::defaultInstallDir(user, runOptions, &err), sb.path() + "/appdir-user/Acme");
            UPDRAFT_COMPARE(Interpreter::defaultInstallDir(admin, runOptions, &err), sb.path() + "/appdir-admin/Acme");
        }

        const Program over = compile(
            "Product \"p\"\nVersion 1.0.0\nInstallDir \"$APPDIR/Acme\"\nInstallDir.macos \"/Applications/Special\"\nSection \"s\"\nSectionEnd\n",
            "macos-arm64");
        ::updraft::test::TempDir sb;
        RunOptions runOptions = options(sb.path());

        runOptions.instDir.clear();

        std::string err;

        UPDRAFT_COMPARE(Interpreter::defaultInstallDir(over, runOptions, &err), std::string("/Applications/Special"));

        // a script without it stays readable by a format-2 setup
        UPDRAFT_COMPARE(
            compile("Product \"p\"\nVersion 1.0.0\nInstallDir \"$HOME/x\"\nSection \"s\"\nSectionEnd\n", "linux-x64")
                .requiredFormat(),
            1);
    }
};

UPDRAFT_CASE(TstUdsPlatform, windowsInstallWritesRegistryAndFiles)
UPDRAFT_CASE(TstUdsPlatform, upgradeKeepsOwningItsPathEntry)
UPDRAFT_CASE(TstUdsPlatform, windowsEnvironmentGoesThroughTheRegistry)
UPDRAFT_CASE(TstUdsPlatform, windowsFailureAtEveryOpRollsBack)
UPDRAFT_CASE(TstUdsPlatform, windowsUninstallRemovesEverything)
UPDRAFT_CASE(TstUdsPlatform, windowsCrashSweepRecovers)
UPDRAFT_CASE(TstUdsPlatform, registryRefusesBadInput)
UPDRAFT_CASE(TstUdsPlatform, linuxArtifactsAndSweep)
UPDRAFT_CASE(TstUdsPlatform, windowsStartMenuFolderPerUserAndAllUsers)
UPDRAFT_CASE(TstUdsPlatform, windowsProgIdIsSafeAndOverridable)
UPDRAFT_CASE(TstUdsPlatform, windowsDefaultOffersTheSettingsPage)
UPDRAFT_CASE(TstUdsPlatform, windowsLeavesAnotherProgramsDefaultAlone)
UPDRAFT_CASE(TstUdsPlatform, windowsPolicyModeWritesAndRemovesTheAssociationsFile)
UPDRAFT_CASE(TstUdsPlatform, oldProgIdsAreStillRemovedOnUninstall)
UPDRAFT_CASE(TstUdsPlatform, linuxDefaultGoesInMimeappsAndIsRestored)
#ifdef __APPLE__
UPDRAFT_CASE(TstUdsPlatform, macApplicationFromAnImage)
#endif
UPDRAFT_CASE(TstUdsPlatform, macAssociationNeedsBundleAndSetsAndRestoresTheDefault)
UPDRAFT_CASE(TstUdsPlatform, rulesAndTasksOnLinuxAreRecordedAndUnitsWritten)
UPDRAFT_CASE(TstUdsPlatform, rulesAndTasksRollBackAtEveryOp)
UPDRAFT_CASE(TstUdsPlatform, rulesAndTasksOnMacAndWindows)
UPDRAFT_CASE(TstUdsPlatform, rulesRefuseBadArguments)
UPDRAFT_CASE(TstUdsPlatform, commandGeneratorsProduceTheNativeCommandLines)
UPDRAFT_CASE(TstUdsPlatform, userValuesCannotInjectIntoGeneratedFiles)
UPDRAFT_CASE(TstUdsPlatform, macOsServiceIsAPlist)
UPDRAFT_CASE(TstUdsPlatform, haikuGetsJobsLinksAndNoTasks)
UPDRAFT_CASE(TstUdsPlatform, windowsOpsNeedNativeSupportOutsideSandbox)
UPDRAFT_CASE(TstUdsPlatform, installFolderHasBackslashesInTheRealRegistry)
UPDRAFT_CASE(TstUdsPlatform, appDirFollowsTheExecutionLevel)
