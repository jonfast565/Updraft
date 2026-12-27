#include "support/Dir.h"
#include "support/DirIterator.h"
#include "support/FileInfo.h"
#include "support/ListOps.h"
#include "support/Log.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/base/Text.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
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
    auto r = Registry::open(root, &why);

    if (err)
    {
        *err = why;
    }

    return r;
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
        CompileOptions o;
        o.target = *Target::parse(platform);
        const auto r = compileSource("t.uds", src, o);

        if (!r.ok())
        {
            std::vector<std::string> l;

            for (const auto& d : r.diagnostics)
            {
                ::updraft::test::ListOps::append(l, { d.toString() });
            }

            FAIL(("script did not compile:\n" + ::updraft::base::Text::join(l, std::string(1, '\n'))).c_str());
            return Program{};
        }

        return *r.program;
    }

    RunOptions options(const std::string& sb)
    {
        RunOptions o;
        o.system = SystemContext::sandbox(sb);
        o.instDir = sb + "/app";
        o.backupDir = sb + "/backup";
        o.allowForeignTarget = true; // scripts target other OSes than the host; the sandbox stands in for them
        return o;
    }

    // Everything the run could have touched except the backup area and the registry file (compared logically).
    static std::map<std::string, std::string> files(const std::string& sb)
    {
        auto s = updraft::test::snapshot(sb);

        for (auto it = s.begin(); it != s.end();)
        {
            if (it->first.starts_with("/backup") || it->first == "/sys/registry.json")
            {
                it = s.erase(it);
            }
            else
            {
                ++it;
            }
        }

        bool sysHasContent = false;

        for (auto it = s.cbegin(); it != s.cend(); ++it)
        {
            sysHasContent |= it->first.starts_with("/sys/");
        }

        if (!sysHasContent)
        {
            s.erase("/sys"); // only held the registry file
        }

        return s;
    }

    static bool registryEmpty(const std::string& sb)
    {
        std::string err;
        const auto reg = openRegistry(sb + "/sys", &err);
        RegValue v;
        return reg && !reg->keyExists("HKCU\\Software\\Acme") && !reg->keyExists("HKCU\\Software\\Classes\\.acme") &&
               !reg->keyExists("HKCU\\Software\\Classes\\acme.acme") &&
               !reg->get("HKCU\\Software\\RegisteredApplications", "Acme", &v) &&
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
        const RunResult r = Interpreter::run(compile(kWindows, "windows-x64"), options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        std::string err;
        const auto reg = openRegistry(sb + "/sys", &err);
        REQUIRE(reg);
        RegValue v;
        REQUIRE(reg->get("HKCU\\Software\\Acme", "InstallDir", &v));
        UPDRAFT_COMPARE(v.data, std::string("C:\\Acme"));
        REQUIRE(reg->get("HKCU\\Software\\Acme", "Level", &v));
        UPDRAFT_COMPARE(v.type, std::string("dword"));
        REQUIRE(reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "DisplayName", &v));
        // /modify: a Modify button runs the command (expanded); Repair stays off (no Repair for non-MSI programs)
        REQUIRE(reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "ModifyPath", &v));
        UPDRAFT_COMPARE(data(v), sb + "/app/setup.exe --modify " + sb + "/app");
        REQUIRE(!reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "NoModify", &v));
        REQUIRE(reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "NoRepair", &v));
        // file association: "<product>.<ext>" ProgId, Open with, Default Apps registration
        REQUIRE(reg->get("HKCU\\Software\\Classes\\.acme", "", &v));
        UPDRAFT_COMPARE(v.data, std::string("acme.acme"));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\.acme\\OpenWithProgids", "acme.acme", &v));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\acme.acme", "", &v));
        UPDRAFT_COMPARE(v.data, std::string("Acme document"));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\acme.acme\\shell\\open\\command", "", &v));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\acme.acme\\DefaultIcon", "", &v));
        REQUIRE_MESSAGE(data(v).ends_with("acme.exe,0"), v.data.c_str());
        REQUIRE(reg->get("HKCU\\Software\\acme\\Capabilities\\FileAssociations", ".acme", &v));
        UPDRAFT_COMPARE(v.data, std::string("acme.acme"));
        REQUIRE(reg->get("HKCU\\Software\\RegisteredApplications", "Acme", &v));
        UPDRAFT_COMPARE(v.data, std::string("Software\\acme\\Capabilities"));
        REQUIRE(r.followUps.empty()); // no /default: nothing for the user to finish
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Services\\AcmeSvc", "Start", &v));
        UPDRAFT_COMPARE(v.data, std::string("2"));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/home/Desktop/Acme.lnk"));
    }

    // The second run finds the entry the first one made; it still belongs to the product. One outside its folder may be
    // the user's.
    void upgradeKeepsOwningItsPathEntry()
    {
        const Program p =
            compile("Product \"envtest\"\nName \"E\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n"
                    "  EnvPathAppend system \"$INSTDIR\\bin\"\n  EnvPathAppend system \"C:\\Shared\"\nSectionEnd\n",
                    "windows-x64");
        const std::string sb = root + "/w-env-upgrade";
        const std::string key = "HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment";
        REQUIRE(Interpreter::run(p, options(sb)).ok);
        const RunResult again = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(again.ok, (again.error).c_str());
        const RunResult un = Interpreter::uninstall(p, again.installLog, options(sb));
        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        std::string err;
        RegValue v;
        REQUIRE(openRegistry(sb + "/sys", &err)->get(key, "Path", &v));
        UPDRAFT_COMPARE(v.data, std::string("C:\\Shared"));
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
        const Program p = compile(script, "windows-x64");
        const std::string sb = root + "/w-env";
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        std::string err;
        const auto reg = openRegistry(sb + "/sys", &err);
        RegValue v;
        REQUIRE(reg->get("HKCU\\Environment", "Path", &v));
        UPDRAFT_COMPARE(v.data, std::string("C:\\Tools\\Two;C:\\Tools\\One"));
        UPDRAFT_COMPARE(v.type, std::string("expand"));
        REQUIRE(reg->get("HKCU\\Environment", "EXAMPLE_HOME", &v));
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "Path", &v));

        // uninstall takes exactly its own entries out again
        const RunResult un = Interpreter::uninstall(p, r.installLog, options(sb));
        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        const auto reg2 = openRegistry(sb + "/sys", &err);
        REQUIRE(!reg2->get("HKCU\\Environment", "EXAMPLE_HOME", &v));
        REQUIRE((!reg2->get("HKCU\\Environment", "Path", &v) || data(v).empty()));

        // a failure at any op restores the environment keys
        for (int fail = 0; fail < 8; ++fail)
        {
            const std::string sb2 =
                root + ::updraft::base::Text::qtArg(std::string("/w-env-fail%1"), std::to_string(fail));
            RunOptions o = options(sb2);
            o.fault.failAtOp = fail;
            const RunResult f = Interpreter::run(p, o);

            if (f.ok)
            {
                break;
            }

            REQUIRE_MESSAGE(f.rolledBack, (f.error).c_str());
            const auto r3 = openRegistry(sb2 + "/sys", &err);
            REQUIRE_MESSAGE(
                (!r3->get("HKCU\\Environment", "Path", &v) && !r3->get("HKCU\\Environment", "EXAMPLE_HOME", &v)),
                (::updraft::base::Text::qtArg(std::string("fail=%1"), std::to_string(fail))).c_str());
        }
    }

    void windowsFailureAtEveryOpRollsBack()
    {
        const Program p = compile(kWindows, "windows-x64");
        for (int fail = 0; fail < 12; ++fail)
        {
            const std::string sb = root + ::updraft::base::Text::qtArg(std::string("/w-fail%1"), std::to_string(fail));
            const auto before = files(sb);
            RunOptions o = options(sb);
            o.fault.failAtOp = fail;
            const RunResult r = Interpreter::run(p, o);

            if (r.ok)
            {
                break; // past the last op
            }

            REQUIRE_MESSAGE(
                r.rolledBack,
                (::updraft::base::Text::qtArg(
                     ::updraft::base::Text::qtArg(std::string("fail=%1 %2"), std::to_string(fail)), r.error))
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
        const Program p = compile(kWindows, "windows-x64");
        const RunResult inst = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(inst.ok, (inst.error).c_str());
        const RunResult un = Interpreter::uninstall(p, inst.installLog, options(sb));
        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        REQUIRE(un.warnings.empty());
        REQUIRE_MESSAGE(registryEmpty(sb), (std::string(updraft::test::readAll(sb + "/sys/registry.json"))).c_str());
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/home/Desktop/Acme.lnk"));
    }

    void windowsCrashSweepRecovers()
    {
        const Program p = compile(kWindows, "windows-x64");
        for (int crash = 0; crash < 12; ++crash)
        {
            for (const bool before : { true, false })
            {
                const std::string sb =
                    root + ::updraft::base::Text::qtArg(
                               ::updraft::base::Text::qtArg(std::string("/w-crash%1%2"), std::to_string(crash)),
                               std::string((before) ? "1" : "0"));
                RunOptions o = options(sb);
                o.fault.crashAtOp = crash;
                o.fault.crashBeforeExecute = before;
                MemoryJournalSink sink;
                o.journalSink = &sink;

                const RunResult r = Interpreter::run(p, o);
                if (!r.crashed)
                {
                    break;
                }

                Journal j(sink, o.backupDir);
                const RollbackReport rep = j.rollback();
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
        const RunResult r = Interpreter::run(compile(bad, "windows-x64"), options(root + "/w-bad"));
        REQUIRE(!r.ok);
        REQUIRE(::updraft::base::Text::contains(r.error, "invalid registry key"));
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
        const Program p = compile(kLinux, "linux-x64");
        const std::string sb = root + "/l1";
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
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
        UPDRAFT_COMPARE(r.installLog.size() > 6, true);
        REQUIRE(!std::string(updraft::test::readAll(sb + "/home/Desktop/Acme.desktop")).empty());

        const RunResult un = Interpreter::uninstall(p, r.installLog, options(sb));
        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/sys/etc/systemd/system/acme-svc.service"));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/home/Desktop/Acme.desktop"));

        for (int fail = 0; fail < 10; ++fail)
        {
            const std::string s2 = root + ::updraft::base::Text::qtArg(std::string("/l-fail%1"), std::to_string(fail));
            const auto before = files(s2);
            RunOptions o = options(s2);
            o.fault.failAtOp = fail;
            const RunResult f = Interpreter::run(p, o);

            if (f.ok)
            {
                break;
            }

            REQUIRE_MESSAGE(f.rolledBack, (f.error).c_str());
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
        const Program p = compileText(header() + body, "windows-x64");
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        const std::string lnk = sb + "/home/startmenu/Acme/Acme Studio.lnk";
        REQUIRE(::updraft::test::FileInfo::exists(lnk));
        REQUIRE(::updraft::base::Text::contains(std::string(updraft::test::readAll(lnk)),
                                                "target=" + sb + "/app/acme.exe"));
        REQUIRE_MESSAGE(Interpreter::uninstall(p, r.installLog, options(sb)).ok, "uninstall");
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
        RegValue v;
        REQUIRE(openRegistry(sb + "/sys", &err)->get("HKCU\\Software\\Classes\\.cat", "", &v));
        UPDRAFT_COMPARE(v.data, std::string("App9livesapp.cat"));

        const std::string given =
            header() +
            "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /progid \"Acme.Document.2\"\nSectionEnd\n";
        const std::string sb2 = root + "/progid2";
        REQUIRE(Interpreter::run(compileText(given, "windows-x64"), options(sb2)).ok);
        REQUIRE(openRegistry(sb2 + "/sys", &err)
                    ->get("HKCU\\Software\\Classes\\Acme.Document.2\\shell\\open\\command", "", &v));

        const std::string bad =
            header() +
            "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /progid \"has space\"\nSectionEnd\n";
        const RunResult r = Interpreter::run(compileText(bad, "windows-x64"), options(root + "/progid3"));
        REQUIRE(!r.ok);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(r.error, "invalid ProgId"), (r.error).c_str());
    }

    void windowsDefaultOffersTheSettingsPage()
    {
        const std::string src =
            header() +
            "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /default\nSectionEnd\n";
        const RunResult r = Interpreter::run(compileText(src, "windows-x64"), options(root + "/def-user"));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        UPDRAFT_COMPARE(r.followUps, std::vector<std::string>
        {
            "default-apps ms-settings:defaultapps?registeredAppUser=Acme%20Studio"
        });
        // the name in the link is the RegisteredApplications value name Windows looks up
        std::string err;
        RegValue v;
        REQUIRE(openRegistry(root + "/def-user/sys", &err)
                    ->get("HKCU\\Software\\RegisteredApplications", "Acme Studio", &v));

        const std::string machine =
            header("admin") +
            "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /default /machine\nSectionEnd\n";
        const RunResult m = Interpreter::run(compileText(machine, "windows-x64"), options(root + "/def-machine"));
        REQUIRE_MESSAGE(m.ok, (m.error).c_str());
        UPDRAFT_COMPARE(m.followUps, std::vector<std::string>
        {
            "default-apps ms-settings:defaultapps?registeredAppMachine=Acme%20Studio"
        });
    }

    void windowsLeavesAnotherProgramsDefaultAlone()
    {
        const std::string sb = root + "/other-default";
        std::string err;

        {
            const auto reg = openRegistry(sb + "/sys", &err);
            REQUIRE(reg->set("HKCU\\Software\\Classes\\.acme", "", { "sz", "Other.Editor" }, nullptr));
        }

        const Program p = compileText(
            header() + "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\"\nSectionEnd\n",
            "windows-x64");
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        RegValue v;
        REQUIRE(openRegistry(sb + "/sys", &err)->get("HKCU\\Software\\Classes\\.acme", "", &v));
        UPDRAFT_COMPARE(v.data, std::string("Other.Editor"));
        REQUIRE(openRegistry(sb + "/sys", &err)
                    ->get("HKCU\\Software\\Classes\\.acme\\OpenWithProgids", "acme.acme", &v)); // but offered
        REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
        const auto after = openRegistry(sb + "/sys", &err);
        REQUIRE(after->get("HKCU\\Software\\Classes\\.acme", "", &v));
        UPDRAFT_COMPARE(v.data, std::string("Other.Editor"));
        REQUIRE(!after->get("HKCU\\Software\\Classes\\.acme\\OpenWithProgids", "acme.acme", &v));

        // ours, then taken over by another program after install: uninstall leaves the new owner's value
        const std::string sb2 = root + "/taken-over";
        const RunResult r2 = Interpreter::run(p, options(sb2));
        REQUIRE(r2.ok);
        REQUIRE(openRegistry(sb2 + "/sys", &err)
                    ->set("HKCU\\Software\\Classes\\.acme", "", { "sz", "Later.App" }, nullptr));
        REQUIRE(Interpreter::uninstall(p, r2.installLog, options(sb2)).ok);
        REQUIRE(openRegistry(sb2 + "/sys", &err)->get("HKCU\\Software\\Classes\\.acme", "", &v));
        UPDRAFT_COMPARE(v.data, std::string("Later.App"));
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

        const Program p = compileText(header("admin") + body, "windows-x64");
        const std::string sb = root + "/pol";
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        const std::string xmlFile = sb + "/programdata/acme/DefaultAssociations.xml";
        const std::string xml = std::string(updraft::test::readAll(xmlFile));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(
                            xml, "Identifier=\".acme\" ProgId=\"acme.acme\" ApplicationName=\"Acme Studio\""),
                        (xml).c_str());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(xml, "Identifier=\".acm2\" ProgId=\"acme.acm2\""),
                        "both extensions are in the one file");
        std::string err;
        RegValue v;
        REQUIRE(
            openRegistry(sb + "/sys", &err)
                ->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration", &v));
        UPDRAFT_COMPARE(
            v.data, ::updraft::base::Text::replaceAll(std::string(xmlFile), std::string(1, '/'), std::string(1, '\\')));
        REQUIRE(openRegistry(sb + "/sys", &err)
                    ->get("HKLM\\Software\\Classes\\acme.acme\\shell\\open\\command", "", &v)); // machine-wide ProgId
        REQUIRE(r.followUps.empty());

        REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
        REQUIRE(!::updraft::test::FileInfo::exists(xmlFile));
        REQUIRE(
            !openRegistry(sb + "/sys", &err)
                 ->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration", &v));

        // a failure anywhere leaves no policy behind
        for (int fail = 0; fail < 40; ++fail)
        {
            const std::string s2 =
                root + ::updraft::base::Text::qtArg(std::string("/pol-fail%1"), std::to_string(fail));
            RunOptions o = options(s2);
            o.fault.failAtOp = fail;
            const RunResult f = Interpreter::run(p, o);

            if (f.ok)
            {
                break;
            }

            REQUIRE_MESSAGE(f.rolledBack, (f.error).c_str());
            REQUIRE(!::updraft::test::FileInfo::exists(s2 + "/programdata/acme/DefaultAssociations.xml"));
            REQUIRE(!openRegistry(s2 + "/sys", &err)
                         ->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System",
                               "DefaultAssociationsConfiguration", &v));
        }

        // an IT department's own policy is never replaced
        const std::string sb3 = root + "/pol-foreign";
        REQUIRE(openRegistry(sb3 + "/sys", &err)
                    ->set("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration",
                          { "sz", "\\\\corp\\gpo\\assoc.xml" }, nullptr));
        const RunResult foreign = Interpreter::run(p, options(sb3));
        REQUIRE(!foreign.ok);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(foreign.error, "already configured"), (foreign.error).c_str());
        REQUIRE(
            openRegistry(sb3 + "/sys", &err)
                ->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration", &v));
        UPDRAFT_COMPARE(v.data, std::string("\\\\corp\\gpo\\assoc.xml"));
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

        const Program p = compileText(header() + "Section \"s\" S /required\nSectionEnd\n", "windows-x64");
        REQUIRE(Interpreter::uninstall(p, oldLog, options(sb)).ok);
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
        const Program p = compileText(
            header() +
                "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR/acme\" /desc \"Acme document\" /default\nSectionEnd\n",
            "linux-x64");
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        std::string text = std::string(updraft::test::readAll(list));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(text, "application/x-acme=acme.acme.desktop;"), (text).c_str());
        REQUIRE_MESSAGE((::updraft::base::Text::contains(text, "text/plain=gedit.desktop;") &&
                         ::updraft::base::Text::contains(text, "[Added Associations]")),
                        "other entries are kept");
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(text, "old-editor"), (text).c_str());
        REQUIRE(::updraft::base::Text::contains(
            std::string(updraft::test::readAll(sb + "/home/.local/share/applications/acme.acme.desktop")),
            "MimeType=application/x-acme;"));

        REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
        text = std::string(updraft::test::readAll(list));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(text, "application/x-acme=old-editor.desktop;"),
                        (text).c_str());
        REQUIRE_MESSAGE(::updraft::test::FileInfo::exists(list), "the user's list is edited, never deleted");

        // the user picked another app after installing: uninstall leaves their choice
        const std::string sb2 = root + "/mimeapps2";
        const RunResult r2 = Interpreter::run(p, options(sb2));
        REQUIRE(r2.ok);
        const std::string list2 = sb2 + "/home/.config/mimeapps.list";
        REQUIRE(::updraft::base::Text::contains(std::string(updraft::test::readAll(list2)),
                                                "application/x-acme=acme.acme.desktop;"));
        REQUIRE(updraft::test::writeFile(list2, "[Default Applications]\napplication/x-acme=chosen.desktop;\n"));
        REQUIRE(Interpreter::uninstall(p, r2.installLog, options(sb2)).ok);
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
            RunOptions o = options(s3);
            o.fault.failAtOp = fail;
            const RunResult f = Interpreter::run(p, o);

            if (f.ok)
            {
                break;
            }

            REQUIRE_MESSAGE(f.rolledBack, (f.error).c_str());
            UPDRAFT_COMPARE(files(s3), before);
        }
    }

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
        const Program p = compileText(
            header() + "Section \"s\" S /required\n"
                       "  RegisterFileAssoc \".acme\" \"$INSTDIR/Acme.app\" /bundleid com.acme.studio /default\n"
                       "  CreateShortcut \"$SMPROGRAMS/Acme Studio.app\" \"$INSTDIR/Acme.app\"\n"
                       "SectionEnd\n",
            "macos-arm64");
        const RunResult r = Interpreter::run(p, options(sb));
#ifdef _WIN32
        // a macOS menu entry is a symlink to the bundle, and Windows refuses symlinks by design (Files::makeSymlink)
        REQUIRE(!r.ok);
        UPDRAFT_COMPARE(r.error, std::string("CreateShortcut: symlinks are not supported on this platform"));
        UPDRAFT_SKIP("a macOS menu entry is a symlink, which Windows refuses");
#endif
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        std::string ls = std::string(updraft::test::readAll(sb + "/sys/launchservices.json"));
        REQUIRE_MESSAGE((::updraft::base::Text::contains(ls, "\"com.acme.studio\"") &&
                         ::updraft::base::Text::contains(ls, sb + "/app/Acme.app")),
                        (ls).c_str());
        // an app in the Applications menu is a link to the bundle, not a shell script
        const ::updraft::test::FileInfo link(sb + "/home/startmenu/Acme Studio.app");
        REQUIRE(link.isSymLink());
        UPDRAFT_COMPARE(link.symLinkTarget(), sb + "/app/Acme.app");

        REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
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
            RunOptions o = options(s2);
            o.fault.failAtOp = fail;
            const RunResult f = Interpreter::run(p, o);

            if (f.ok)
            {
                break;
            }

            REQUIRE_MESSAGE(f.rolledBack, (f.error).c_str());
            REQUIRE(::updraft::base::Text::contains(
                std::string(updraft::test::readAll(s2 + "/sys/launchservices.json")), "\"com.example.viewer\""));
        }
    }

    void rulesAndTasksOnLinuxAreRecordedAndUnitsWritten()
    {
        const Program p = compile(kRulesLinux, "linux-x64");
        const std::string sb = root + "/fw-l1";
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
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

        for (const auto& e : r.installLog)
        {
            ::updraft::test::ListOps::append(kinds, { e.kind });
        }

        REQUIRE(((std::ranges::find(kinds, "firewall") != kinds.end()) &&
                 (std::ranges::find(kinds, "task") != kinds.end())));

        const RunResult un = Interpreter::uninstall(p, r.installLog, options(sb));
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
            const Program p = compile(c.first, c.second);
            int fail = 0;

            for (;; ++fail)
            {
                const std::string sb =
                    root +
                    ::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("/fw-sweep-%1-%2"), c.second),
                                                 std::to_string(fail));
                const auto before = files(sb);
                RunOptions o = options(sb);
                o.fault.failAtOp = fail;
                const RunResult f = Interpreter::run(p, o);

                if (f.ok)
                {
                    break;
                }

                REQUIRE_MESSAGE(f.rolledBack, (f.error).c_str());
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
            const Program p = compile(kRulesMac, "macos-arm64");
            const RunResult r = Interpreter::run(p, options(sb));
            REQUIRE_MESSAGE(r.ok, (r.error).c_str());
            const std::string plist =
                std::string(updraft::test::readAll(sb + "/home/Library/LaunchAgents/com.acme.update.plist"));
            REQUIRE_MESSAGE((::updraft::base::Text::contains(plist, "<key>StartCalendarInterval</key>") &&
                             ::updraft::base::Text::contains(plist, "<integer>15</integer>")),
                            (plist).c_str());
            UPDRAFT_COMPARE(findByName(sb, "firewall-acme-fw.json").size(), 1);
            REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
            REQUIRE(findByName(sb, "firewall-*.json").empty());
        }

        {
            const std::string sb = root + "/fw-w1";
            const Program p = compile(kRulesWindows, "windows-x64");
            const RunResult r = Interpreter::run(p, options(sb));
            REQUIRE_MESSAGE(r.ok, (r.error).c_str());
            UPDRAFT_COMPARE(findByName(sb, "firewall-AcmeWeb.json").size(), 1);
            UPDRAFT_COMPARE(findByName(sb, "task-AcmeUpdate.json").size(), 1);
            REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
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

        FirewallRule r
        {
            "AcmeWeb",
            "C:/Acme/acme.exe",
            443,
            "tcp"
        };

        std::string note;
        const auto add = SystemRules::firewallAdd("windows", r, &note);
        UPDRAFT_COMPARE(add.size(), std::size_t(1));
        REQUIRE((has(add[0], "name=AcmeWeb") && has(add[0], "localport=443") && has(add[0], "protocol=TCP")));
        UPDRAFT_COMPARE(SystemRules::firewallRemove("windows", r)[0].back(), std::string("name=AcmeWeb"));
        REQUIRE((SystemRules::firewallAdd("macos", { "n", "", 80, "tcp" }, &note).empty() &&
                 note.find("program") != std::string::npos));
        REQUIRE((SystemRules::firewallAdd("linux", { "n", "/bin/x", 0, "tcp" }, &note).empty() &&
                 note.find("port") != std::string::npos));
        TaskDef t;
        t.name = "AcmeUpdate";
        t.command = "C:/Acme/acme.exe";
        t.args = "--update";
        t.trigger = "daily";
        t.at = "04:30";
        t.user = false;
        const auto cmd = SystemRules::windowsTaskCreate(t)[0];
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

            RunOptions o = options(sb);
            o.presetVars["EVIL"] = ::updraft::base::Text::replaceAll(std::string(evil), "$",
                                                                     "$$"); // as SetupSession passes a user's answer
            return Interpreter::run(*cr.program, o);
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
        RunResult r = run("macos", "macos-arm64", "CreateShortcut \"$DESKTOP/A\" \"$INSTDIR/$EVIL\" \"--x $EVIL\"",
                          meta, root + "/inj5");
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        const std::string sh = std::string(updraft::test::readAll(root + "/inj5/home/Desktop/A.command"));
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(sh, "exec '" + root + "/inj5/app/a b\"$(touch /tmp/pwned)`id`%h'"),
            (sh).c_str());
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(sh, "exec \""), (sh).c_str());
        r = run("linux", "linux-x64", "ServiceInstall \"svc\" \"$INSTDIR/$EVIL --flag\"", "a%h$HOME", root + "/inj6");
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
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
        const RunResult r = Interpreter::run(compile(kMac, "macos-arm64"), options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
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
        const Program p = compileText(
            header() +
                "Section \"s\" S /required\n  ${If} ${IsHaiku}\n    ServiceInstall \"acmed\" \"$\\\"$INSTDIR/a b/acmed$\\\" --port 80\"\n  ${EndIf}\n"
                "  ServiceInstall.linux \"never\" \"x\"\n  CreateShortcut \"$SMPROGRAMS/Acme tool\" \"$INSTDIR/acme\" \"--new\"\n"
                "  FirewallAllow \"web\" /port 80\nSectionEnd\n",
            "haiku-x64");
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        UPDRAFT_COMPARE(updraft::test::readAll(sb + "/sys/boot/system/settings/launch/acmed"),
                        "service acmed {\n\tlaunch \"/bin/env\" \"HOME=/boot/home\" \"" + sb +
                            "/app/a b/acmed\" \"--port\" \"80\"\n}\n");
        REQUIRE(::updraft::base::Text::contains(updraft::test::readAll(sb + "/home/startmenu/Acme tool"),
                                                "exec '" + sb + "/app/acme' '--new'"));
        REQUIRE(!::updraft::test::FileInfo(sb + "/sys/boot/system/settings/launch/never").exists());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(::updraft::base::Text::join(r.warnings, "\n"), "no firewall"),
                        ::updraft::base::Text::join(r.warnings, "\n").c_str());
        REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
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

        RunOptions o = options(root + "/w-real");
        o.system.sysRoot.clear(); // pretend to be the real system
        const RunResult r = Interpreter::run(compile(kWindows, "windows-x64"), o);
        REQUIRE(!r.ok);
        REQUIRE_MESSAGE((::updraft::base::Text::contains(r.error, "UPDRAFT_WINDOWS_SUPPORT") ||
                         ::updraft::base::Text::contains(r.error, "registry is not available")),
                        (r.error).c_str());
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
        RunOptions o = options(root + "/w-paths");
        o.system = SystemContext::host();
        o.instDir = dir.path() + "/my app";
        const RunResult r = Interpreter::run(
            compile(
                "Product \"p\"\nVersion 1.0.0\nInstallDir \"/unused\"\nSection \"s\"\n"
                "  WriteRegStr HKCU \"Software\\UpdraftTestOfPaths\" \"Run\" '\"$INSTDIR\\bin\\app.exe\" --url http://a/b'\nSectionEnd\n",
                "windows-x64"),
            o);
        RegValue v;
        const bool there = reg->get(key, "Run", &v);
        std::string why;
        reg->removeTree(key, &why);
        REQUIRE_MESSAGE((r.ok && there), r.error.c_str());
        UPDRAFT_COMPARE(data(v), "\"" + ::updraft::base::Text::replaceAll(o.instDir, "/", "\\") +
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
            RunOptions o = options(sb.path());
            o.instDir.clear();
            std::string err;
            UPDRAFT_COMPARE(Interpreter::defaultInstallDir(user, o, &err), sb.path() + "/appdir-user/Acme");
            UPDRAFT_COMPARE(Interpreter::defaultInstallDir(admin, o, &err), sb.path() + "/appdir-admin/Acme");
        }

        const Program over = compile(
            "Product \"p\"\nVersion 1.0.0\nInstallDir \"$APPDIR/Acme\"\nInstallDir.macos \"/Applications/Special\"\nSection \"s\"\nSectionEnd\n",
            "macos-arm64");
        ::updraft::test::TempDir sb;
        RunOptions o = options(sb.path());
        o.instDir.clear();
        std::string err;
        UPDRAFT_COMPARE(Interpreter::defaultInstallDir(over, o, &err), std::string("/Applications/Special"));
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
