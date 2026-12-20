#include "updraft/core/QtText.h"
#include "../support/TestUtil.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/SystemRules.h"

#include <QDirIterator>

#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

using namespace updraft;
using namespace updraft::uds;

namespace {

// The sandbox registry, opened the way the tests name it.
std::unique_ptr<RegistryStore> openRegistry(const QString &root, QString *err)
{
    std::string why;
    auto r = Registry::open(root.toStdString(), &why);
    if (err) *err = QString::fromStdString(why);
    return r;
}
QString data(const RegValue &v) { return QString::fromStdString(v.data); }

const char *kWindows = R"(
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

const char *kLinux = R"(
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

const char *kMac = R"(
Product "acme"
Name "Acme"
Version "1.0.0"
Section "Core" CORE /required
  CreateShortcut "$DESKTOP/Acme" "$INSTDIR/acme"
  AddUninstallEntry "acme" "Acme" "1.0" "Acme Inc" "$INSTDIR/uninstall"
  ServiceInstall "com.acme.svc" "$INSTDIR/svc --daemon" /start auto
SectionEnd
)";

const char *kRulesLinux = R"(
Product "acme"
Name "Acme"
Version "1.0.0"
Section "Core" CORE /required
  FirewallAllow "acme-web" /port 8080 /proto udp
  ScheduledTask "acme-update" "$INSTDIR/acme" /args "--update --quiet" /trigger daily /at 04:30 /user
  ScheduledTask "acme-boot" "$INSTDIR/acme"  /trigger boot
SectionEnd
)";

const char *kRulesMac = R"(
Product "acme"
Name "Acme"
Version "1.0.0"
Section "Core" CORE /required
  FirewallAllow "acme-fw" "$INSTDIR/acme"
  ScheduledTask "com.acme.update" "$INSTDIR/acme" /args "--update" /trigger daily /at 02:15 /user
SectionEnd
)";

const char *kRulesWindows = R"(
Product "acme"
Name "Acme"
Version "1.0.0"
Section "Core" CORE /required
  FirewallAllow "AcmeWeb" "$INSTDIR/acme.exe" /port 443
  ScheduledTask "AcmeUpdate" "$INSTDIR/acme.exe" /args "--update" /trigger logon
SectionEnd
)";

QStringList findByName(const QString &root, const QString &pattern)
{
    QStringList out;
    QDirIterator it(root, {pattern}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) out << it.next();
    return out;
}

} // namespace

class TstUdsPlatform : public QObject {
    QTemporaryDir m_dir;
    QString root;

    Program compile(const char *src, const QString &platform)
    {
        CompileOptions o;
        o.target = *Target::parse(platform.toStdString());
        const auto r = compileSource("t.uds", src, o);
        if (!r.ok()) {
            QStringList l;
            for (const auto &d : r.diagnostics) l << QString::fromStdString(d.toString());
            FAIL(qPrintable("script did not compile:\n" + l.join('\n')));
            return Program{};
        }
        return *r.program;
    }

    RunOptions options(const QString &sb)
    {
        RunOptions o;
        o.system = SystemContext::sandbox(sb.toStdString());
        o.instDir = updraft::test::u8(sb + "/app");
        o.backupDir = updraft::test::u8(sb + "/backup");
        o.allowForeignTarget = true;   // scripts target other OSes than the host; the sandbox stands in for them
        return o;
    }

    // Everything the run could have touched except the backup area and the registry file (compared logically).
    static QMap<QString, QString> files(const QString &sb)
    {
        auto s = updraft::test::snapshot(sb);
        for (auto it = s.begin(); it != s.end();) {
            if (it.key().startsWith("/backup") || it.key() == "/sys/registry.json") it = s.erase(it); else ++it;
        }
        bool sysHasContent = false;
        for (auto it = s.cbegin(); it != s.cend(); ++it) sysHasContent |= it.key().startsWith("/sys/");
        if (!sysHasContent) s.remove("/sys");   // only held the registry file
        return s;
    }

    static bool registryEmpty(const QString &sb)
    {
        QString err;
        const auto reg = openRegistry(sb + "/sys", &err);
        RegValue v;
        return reg && !reg->keyExists("HKCU\\Software\\Acme") && !reg->keyExists("HKCU\\Software\\Classes\\.acme") &&
               !reg->keyExists("HKCU\\Software\\Classes\\acme.acme") && !reg->get("HKCU\\Software\\RegisteredApplications", "Acme", &v) &&
               !reg->keyExists("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme") &&
               !reg->keyExists("HKLM\\SYSTEM\\CurrentControlSet\\Services\\AcmeSvc");
    }

    Program compileText(const QByteArray &src, const QString &platform) { return compile(src.constData(), platform); }

    static QByteArray header(const char *level = "user")
    {
        return QByteArray("Product \"acme\"\nName \"Acme Studio\"\nVersion \"1.0.0\"\nRequestExecutionLevel ") + level + "\n";
    }

public:
    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = QFileInfo(m_dir.path()).canonicalFilePath();
        REQUIRE(Interpreter::missingImplementations().empty());
    }

    void windowsInstallWritesRegistryAndFiles()
    {
        const QString sb = root + "/w1";
        const RunResult r = Interpreter::run(compile(kWindows, "windows-x64"), options(sb));
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        QString err;
        const auto reg = openRegistry(sb + "/sys", &err);
        REQUIRE(reg);
        RegValue v;
        REQUIRE(reg->get("HKCU\\Software\\Acme", "InstallDir", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("C:\\Acme"));
        REQUIRE(reg->get("HKCU\\Software\\Acme", "Level", &v));
        UPDRAFT_COMPARE(v.type, QStringLiteral("dword"));
        REQUIRE(reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "DisplayName", &v));
        // /modify: a Modify button runs the command (expanded); Repair stays off (no Repair for non-MSI programs)
        REQUIRE(reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "ModifyPath", &v));
        REQUIRE_MESSAGE((data(v).contains("/setup.exe --modify /") && !data(v).contains('$')), v.data.c_str());
        REQUIRE(!reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "NoModify", &v));
        REQUIRE(reg->get("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\acme", "NoRepair", &v));
        // file association: "<product>.<ext>" ProgId, Open with, Default Apps registration
        REQUIRE(reg->get("HKCU\\Software\\Classes\\.acme", "", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("acme.acme"));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\.acme\\OpenWithProgids", "acme.acme", &v));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\acme.acme", "", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("Acme document"));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\acme.acme\\shell\\open\\command", "", &v));
        REQUIRE(reg->get("HKCU\\Software\\Classes\\acme.acme\\DefaultIcon", "", &v));
        REQUIRE_MESSAGE(data(v).endsWith("acme.exe,0"), v.data.c_str());
        REQUIRE(reg->get("HKCU\\Software\\acme\\Capabilities\\FileAssociations", ".acme", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("acme.acme"));
        REQUIRE(reg->get("HKCU\\Software\\RegisteredApplications", "Acme", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("Software\\acme\\Capabilities"));
        REQUIRE(r.followUps.empty());   // no /default: nothing for the user to finish
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Services\\AcmeSvc", "Start", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("2"));
        REQUIRE(QFileInfo::exists(sb + "/home/Desktop/Acme.lnk"));
    }

    void windowsEnvironmentGoesThroughTheRegistry()
    {
        static const char *script = "Product \"envtest\"\nName \"E\"\nVersion \"1.0.0\"\n"
            "Section \"s\" S /required\n"
            "  EnvPathAppend user \"C:\\Tools\\One\"\n"
            "  EnvPathAppend user \"c:\\tools\\one\"\n"        // same directory, different case: no duplicate
            "  EnvPathPrepend user \"C:\\Tools\\Two\"\n"
            "  EnvSet user \"EXAMPLE_HOME\" \"C:\\Example\"\n"
            "  EnvPathAppend system \"C:\\Sys\\Bin\"\n"
            "SectionEnd\n";
        const Program p = compile(script, "windows-x64");
        const QString sb = root + "/w-env";
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        QString err;
        const auto reg = openRegistry(sb + "/sys", &err);
        RegValue v;
        REQUIRE(reg->get("HKCU\\Environment", "Path", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("C:\\Tools\\Two;C:\\Tools\\One"));
        UPDRAFT_COMPARE(v.type, QStringLiteral("expand"));
        REQUIRE(reg->get("HKCU\\Environment", "EXAMPLE_HOME", &v));
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "Path", &v));

        // uninstall takes exactly its own entries out again
        const RunResult un = Interpreter::uninstall(p, r.installLog, options(sb));
        REQUIRE_MESSAGE(un.ok, qPrintable(updraft::test::q(un.error)));
        const auto reg2 = openRegistry(sb + "/sys", &err);
        REQUIRE(!reg2->get("HKCU\\Environment", "EXAMPLE_HOME", &v));
        REQUIRE((!reg2->get("HKCU\\Environment", "Path", &v) || data(v).isEmpty()));

        // a failure at any op restores the environment keys
        for (int fail = 0; fail < 8; ++fail) {
            const QString sb2 = root + QString("/w-env-fail%1").arg(fail);
            RunOptions o = options(sb2);
            o.fault.failAtOp = fail;
            const RunResult f = Interpreter::run(p, o);
            if (f.ok) break;
            REQUIRE_MESSAGE(f.rolledBack, qPrintable(updraft::test::q(f.error)));
            const auto r3 = openRegistry(sb2 + "/sys", &err);
            REQUIRE_MESSAGE((!r3->get("HKCU\\Environment", "Path", &v) && !r3->get("HKCU\\Environment", "EXAMPLE_HOME", &v)), qPrintable(QString("fail=%1").arg(fail)));
        }
    }

    void windowsFailureAtEveryOpRollsBack()
    {
        const Program p = compile(kWindows, "windows-x64");
        for (int fail = 0; fail < 12; ++fail) {
            const QString sb = root + QString("/w-fail%1").arg(fail);
            const auto before = files(sb);
            RunOptions o = options(sb);
            o.fault.failAtOp = fail;
            const RunResult r = Interpreter::run(p, o);
            if (r.ok) break;   // past the last op
            REQUIRE_MESSAGE(r.rolledBack, qPrintable(QString("fail=%1 %2").arg(fail).arg(r.error)));
            REQUIRE_MESSAGE(registryEmpty(sb), qPrintable(QString("registry not restored after failure at op %1").arg(fail)));
            UPDRAFT_COMPARE(files(sb), before);
        }
    }

    void windowsUninstallRemovesEverything()
    {
        const QString sb = root + "/w-un";
        const Program p = compile(kWindows, "windows-x64");
        const RunResult inst = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(inst.ok, qPrintable(updraft::test::q(inst.error)));
        const RunResult un = Interpreter::uninstall(p, inst.installLog, options(sb));
        REQUIRE_MESSAGE(un.ok, qPrintable(updraft::test::q(un.error)));
        REQUIRE(un.warnings.empty());
        REQUIRE_MESSAGE(registryEmpty(sb), qPrintable(QString::fromUtf8(updraft::test::readAll(sb + "/sys/registry.json"))));
        REQUIRE(!QFileInfo::exists(sb + "/home/Desktop/Acme.lnk"));
    }

    void windowsCrashSweepRecovers()
    {
        const Program p = compile(kWindows, "windows-x64");
        for (int crash = 0; crash < 12; ++crash) {
            for (const bool before : {true, false}) {
                const QString sb = root + QString("/w-crash%1%2").arg(crash).arg(before);
                RunOptions o = options(sb);
                o.fault.crashAtOp = crash;
                o.fault.crashBeforeExecute = before;
                MemoryJournalSink sink;
                o.journalSink = &sink;
                const RunResult r = Interpreter::run(p, o);
                if (!r.crashed) break;
                Journal j(sink, o.backupDir);
                const RollbackReport rep = j.rollback();
                REQUIRE_MESSAGE(rep.ok, qPrintable(updraft::test::q(rep.warnings).join(";")));
                REQUIRE_MESSAGE(registryEmpty(sb), qPrintable(QString("op %1 before=%2").arg(crash).arg(before)));
            }
        }
    }

    void registryRefusesBadInput()
    {
        const char *bad = "Product \"a\"\nName \"a\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n  WriteRegStr HKXX \"a\" \"b\" \"c\"\nSectionEnd\n";
        const RunResult r = Interpreter::run(compile(bad, "windows-x64"), options(root + "/w-bad"));
        REQUIRE(!r.ok);
        REQUIRE(updraft::test::q(r.error).contains("invalid registry key"));
        const char *dword = "Product \"a\"\nName \"a\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n  WriteRegDWORD HKCU \"a\" \"b\" \"notanumber\"\nSectionEnd\n";
        REQUIRE(!Interpreter::run(compile(dword, "windows-x64"), options(root + "/w-bad2")).ok);
        const char *root_ = "Product \"a\"\nName \"a\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n  DeleteRegKey HKCU \"\"\nSectionEnd\n";
        REQUIRE(Interpreter::run(compile(root_, "windows-x64"), options(root + "/w-bad3")).error.find("hive root") != std::string::npos);
    }

    void linuxArtifactsAndSweep()
    {
        const Program p = compile(kLinux, "linux-x64");
        const QString sb = root + "/l1";
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        REQUIRE(QFileInfo::exists(sb + "/home/Desktop/Acme.desktop"));
        REQUIRE(QFileInfo::exists(sb + "/sys/etc/systemd/system/acme-svc.service"));
        REQUIRE(QFileInfo::exists(sb + "/home/.config/systemd/user/acme-user.service"));
        REQUIRE(QFileInfo::exists(sb + "/home/.local/share/updraft/installed/acme.json"));
        REQUIRE(QFileInfo::exists(sb + "/home/.local/share/applications/acme.acme.desktop"));
        REQUIRE(QFileInfo::exists(sb + "/home/.local/share/mime/packages/acme.acme.xml"));
        REQUIRE_MESSAGE(!QFileInfo::exists(sb + "/home/.config/mimeapps.list"), "no /default: the user's default apps are left alone");
        REQUIRE(QString::fromUtf8(updraft::test::readAll(sb + "/sys/etc/systemd/system/acme-svc.service")).contains("ExecStart="));
        UPDRAFT_COMPARE(r.installLog.size() > 6, true);
        REQUIRE(!QString::fromUtf8(updraft::test::readAll(sb + "/home/Desktop/Acme.desktop")).isEmpty());

        const RunResult un = Interpreter::uninstall(p, r.installLog, options(sb));
        REQUIRE_MESSAGE(un.ok, qPrintable(updraft::test::q(un.error)));
        REQUIRE(!QFileInfo::exists(sb + "/sys/etc/systemd/system/acme-svc.service"));
        REQUIRE(!QFileInfo::exists(sb + "/home/Desktop/Acme.desktop"));

        for (int fail = 0; fail < 10; ++fail) {
            const QString s2 = root + QString("/l-fail%1").arg(fail);
            const auto before = files(s2);
            RunOptions o = options(s2);
            o.fault.failAtOp = fail;
            const RunResult f = Interpreter::run(p, o);
            if (f.ok) break;
            REQUIRE_MESSAGE(f.rolledBack, qPrintable(updraft::test::q(f.error)));
            UPDRAFT_COMPARE(files(s2), before);
        }
    }

    // ---------- Start Menu, file associations and default apps ----------

    void windowsStartMenuFolderPerUserAndAllUsers()
    {
        const QByteArray body = "Section \"s\" S /required\n"
                                "  CreateShortcut \"$SMPROGRAMS\\Acme\\Acme Studio.lnk\" \"$INSTDIR\\acme.exe\" /desc \"Acme\"\n"
                                "SectionEnd\n";
        // a per-user install: this user's Start Menu, in a folder of its own that uninstall removes again
        const QString sb = root + "/sm-user";
        const Program p = compileText(header() + body, "windows-x64");
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        const QString lnk = sb + "/home/startmenu/Acme/Acme Studio.lnk";
        REQUIRE(QFileInfo::exists(lnk));
        REQUIRE(QString::fromUtf8(updraft::test::readAll(lnk)).contains("target=" + sb + "/app/acme.exe"));
        REQUIRE_MESSAGE(Interpreter::uninstall(p, r.installLog, options(sb)).ok, "uninstall");
        REQUIRE(!QFileInfo::exists(lnk));
        REQUIRE_MESSAGE(!QFileInfo::exists(sb + "/home/startmenu/Acme"), "the program's Start Menu folder goes with it");

        // an admin install: every user's Start Menu
        const QString sb2 = root + "/sm-admin";
        const RunResult r2 = Interpreter::run(compileText(header("admin") + body, "windows-x64"), options(sb2));
        REQUIRE_MESSAGE(r2.ok, qPrintable(updraft::test::q(r2.error)));
        REQUIRE(QFileInfo::exists(sb2 + "/programdata/startmenu/Acme/Acme Studio.lnk"));
        REQUIRE(!QFileInfo::exists(sb2 + "/home/startmenu/Acme"));
    }

    void windowsProgIdIsSafeAndOverridable()
    {
        // product ids may start with a digit or hold dots and dashes; a ProgId may not
        const QByteArray odd = "Product \"9-lives.app\"\nName \"Nine\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n"
                               "  RegisterFileAssoc \".cat\" \"$INSTDIR\\nine.exe \\\"%1\\\"\"\nSectionEnd\n";
        const QString sb = root + "/progid1";
        REQUIRE_MESSAGE(Interpreter::run(compileText(odd, "windows-x64"), options(sb)).ok, "odd product id");
        QString err;
        RegValue v;
        REQUIRE(openRegistry(sb + "/sys", &err)->get("HKCU\\Software\\Classes\\.cat", "", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("App9livesapp.cat"));

        const QByteArray given = header() + "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /progid \"Acme.Document.2\"\nSectionEnd\n";
        const QString sb2 = root + "/progid2";
        REQUIRE(Interpreter::run(compileText(given, "windows-x64"), options(sb2)).ok);
        REQUIRE(openRegistry(sb2 + "/sys", &err)->get("HKCU\\Software\\Classes\\Acme.Document.2\\shell\\open\\command", "", &v));

        const QByteArray bad = header() + "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /progid \"has space\"\nSectionEnd\n";
        const RunResult r = Interpreter::run(compileText(bad, "windows-x64"), options(root + "/progid3"));
        REQUIRE(!r.ok);
        REQUIRE_MESSAGE(updraft::test::q(r.error).contains("invalid ProgId"), qPrintable(updraft::test::q(r.error)));
    }

    void windowsDefaultOffersTheSettingsPage()
    {
        const QByteArray src = header() + "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /default\nSectionEnd\n";
        const RunResult r = Interpreter::run(compileText(src, "windows-x64"), options(root + "/def-user"));
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        UPDRAFT_COMPARE(updraft::test::q(r.followUps), QStringList{"default-apps ms-settings:defaultapps?registeredAppUser=Acme%20Studio"});
        // the name in the link is the RegisteredApplications value name Windows looks up
        QString err;
        RegValue v;
        REQUIRE(openRegistry(root + "/def-user/sys", &err)->get("HKCU\\Software\\RegisteredApplications", "Acme Studio", &v));

        const QByteArray machine = header("admin") + "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /default /machine\nSectionEnd\n";
        const RunResult m = Interpreter::run(compileText(machine, "windows-x64"), options(root + "/def-machine"));
        REQUIRE_MESSAGE(m.ok, qPrintable(updraft::test::q(m.error)));
        UPDRAFT_COMPARE(updraft::test::q(m.followUps), QStringList{"default-apps ms-settings:defaultapps?registeredAppMachine=Acme%20Studio"});
    }

    void windowsLeavesAnotherProgramsDefaultAlone()
    {
        const QString sb = root + "/other-default";
        QString err;
        {
            const auto reg = openRegistry(sb + "/sys", &err);
            REQUIRE(reg->set("HKCU\\Software\\Classes\\.acme", "", {"sz", "Other.Editor"}, nullptr));
        }
        const Program p = compileText(header() + "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\"\nSectionEnd\n", "windows-x64");
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        RegValue v;
        REQUIRE(openRegistry(sb + "/sys", &err)->get("HKCU\\Software\\Classes\\.acme", "", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("Other.Editor"));
        REQUIRE(openRegistry(sb + "/sys", &err)->get("HKCU\\Software\\Classes\\.acme\\OpenWithProgids", "acme.acme", &v));   // but offered
        REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
        const auto after = openRegistry(sb + "/sys", &err);
        REQUIRE(after->get("HKCU\\Software\\Classes\\.acme", "", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("Other.Editor"));
        REQUIRE(!after->get("HKCU\\Software\\Classes\\.acme\\OpenWithProgids", "acme.acme", &v));

        // ours, then taken over by another program after install: uninstall leaves the new owner's value
        const QString sb2 = root + "/taken-over";
        const RunResult r2 = Interpreter::run(p, options(sb2));
        REQUIRE(r2.ok);
        REQUIRE(openRegistry(sb2 + "/sys", &err)->set("HKCU\\Software\\Classes\\.acme", "", {"sz", "Later.App"}, nullptr));
        REQUIRE(Interpreter::uninstall(p, r2.installLog, options(sb2)).ok);
        REQUIRE(openRegistry(sb2 + "/sys", &err)->get("HKCU\\Software\\Classes\\.acme", "", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("Later.App"));
    }

    void windowsPolicyModeWritesAndRemovesTheAssociationsFile()
    {
        const QByteArray body = "Section \"s\" S /required\n"
                                "  RegisterFileAssoc \".acme\" \"$INSTDIR\\acme.exe\" /policy\n"
                                "  RegisterFileAssoc \".acm2\" \"$INSTDIR\\acme.exe\" /policy\n"
                                "SectionEnd\n";
        // a per-user installer may not set machine policy
        const RunResult user = Interpreter::run(compileText(header() + body, "windows-x64"), options(root + "/pol-user"));
        REQUIRE(!user.ok);
        REQUIRE_MESSAGE(updraft::test::q(user.error).contains("RequestExecutionLevel admin"), qPrintable(updraft::test::q(user.error)));

        const Program p = compileText(header("admin") + body, "windows-x64");
        const QString sb = root + "/pol";
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        const QString xmlFile = sb + "/programdata/acme/DefaultAssociations.xml";
        const QString xml = QString::fromUtf8(updraft::test::readAll(xmlFile));
        REQUIRE_MESSAGE(xml.contains("Identifier=\".acme\" ProgId=\"acme.acme\" ApplicationName=\"Acme Studio\""), qPrintable(xml));
        REQUIRE_MESSAGE(xml.contains("Identifier=\".acm2\" ProgId=\"acme.acm2\""), "both extensions are in the one file");
        QString err;
        RegValue v;
        REQUIRE(openRegistry(sb + "/sys", &err)->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration", &v));
        UPDRAFT_COMPARE(v.data, QString(xmlFile).replace('/', '\\'));
        REQUIRE(openRegistry(sb + "/sys", &err)->get("HKLM\\Software\\Classes\\acme.acme\\shell\\open\\command", "", &v));   // machine-wide ProgId
        REQUIRE(r.followUps.empty());

        REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
        REQUIRE(!QFileInfo::exists(xmlFile));
        REQUIRE(!openRegistry(sb + "/sys", &err)->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration", &v));

        // a failure anywhere leaves no policy behind
        for (int fail = 0; fail < 40; ++fail) {
            const QString s2 = root + QString("/pol-fail%1").arg(fail);
            RunOptions o = options(s2);
            o.fault.failAtOp = fail;
            const RunResult f = Interpreter::run(p, o);
            if (f.ok) break;
            REQUIRE_MESSAGE(f.rolledBack, qPrintable(updraft::test::q(f.error)));
            REQUIRE(!QFileInfo::exists(s2 + "/programdata/acme/DefaultAssociations.xml"));
            REQUIRE(!openRegistry(s2 + "/sys", &err)->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration", &v));
        }

        // an IT department's own policy is never replaced
        const QString sb3 = root + "/pol-foreign";
        REQUIRE(openRegistry(sb3 + "/sys", &err)->set("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration", {"sz", "\\\\corp\\gpo\\assoc.xml"}, nullptr));
        const RunResult foreign = Interpreter::run(p, options(sb3));
        REQUIRE(!foreign.ok);
        REQUIRE_MESSAGE(updraft::test::q(foreign.error).contains("already configured"), qPrintable(updraft::test::q(foreign.error)));
        REQUIRE(openRegistry(sb3 + "/sys", &err)->get("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System", "DefaultAssociationsConfiguration", &v));
        UPDRAFT_COMPARE(v.data, QStringLiteral("\\\\corp\\gpo\\assoc.xml"));
    }

    void oldProgIdsAreStillRemovedOnUninstall()
    {
        // packages built before the ProgId change logged "UpdraftACMEFile" keys; uninstall replays the log it was given
        const QString sb = root + "/old-progid";
        QString err;
        {
            const auto reg = openRegistry(sb + "/sys", &err);
            REQUIRE(reg->set("HKCU\\Software\\Classes\\.acme", "", {"sz", "UpdraftACMEFile"}, nullptr));
            REQUIRE(reg->set("HKCU\\Software\\Classes\\UpdraftACMEFile", "", {"sz", "Acme document"}, nullptr));
            REQUIRE(reg->set("HKCU\\Software\\Classes\\UpdraftACMEFile\\shell\\open\\command", "", {"sz", "acme.exe"}, nullptr));
        }
        const InstallLog oldLog{{"reg", "HKCU\\Software\\Classes\\.acme", ""},
                                            {"reg", "HKCU\\Software\\Classes\\UpdraftACMEFile", ""},
                                            {"reg", "HKCU\\Software\\Classes\\UpdraftACMEFile\\shell\\open\\command", ""}};
        const Program p = compileText(header() + "Section \"s\" S /required\nSectionEnd\n", "windows-x64");
        REQUIRE(Interpreter::uninstall(p, oldLog, options(sb)).ok);
        const auto reg = openRegistry(sb + "/sys", &err);
        REQUIRE(!reg->keyExists("HKCU\\Software\\Classes\\.acme"));
        REQUIRE(!reg->keyExists("HKCU\\Software\\Classes\\UpdraftACMEFile\\shell\\open\\command"));
    }

    void linuxDefaultGoesInMimeappsAndIsRestored()
    {
        const QString sb = root + "/mimeapps";
        const QString list = sb + "/home/.config/mimeapps.list";
        REQUIRE(updraft::test::writeFile(list, "[Added Associations]\ntext/plain=gedit.desktop;\n\n[Default Applications]\napplication/x-acme=old-editor.desktop;\ntext/plain=gedit.desktop;\n"));
        const Program p = compileText(header() + "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR/acme\" /desc \"Acme document\" /default\nSectionEnd\n", "linux-x64");
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        QString text = QString::fromUtf8(updraft::test::readAll(list));
        REQUIRE_MESSAGE(text.contains("application/x-acme=acme.acme.desktop;"), qPrintable(text));
        REQUIRE_MESSAGE((text.contains("text/plain=gedit.desktop;") && text.contains("[Added Associations]")), "other entries are kept");
        REQUIRE_MESSAGE(!text.contains("old-editor"), qPrintable(text));
        REQUIRE(QString::fromUtf8(updraft::test::readAll(sb + "/home/.local/share/applications/acme.acme.desktop")).contains("MimeType=application/x-acme;"));

        REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
        text = QString::fromUtf8(updraft::test::readAll(list));
        REQUIRE_MESSAGE(text.contains("application/x-acme=old-editor.desktop;"), qPrintable(text));
        REQUIRE_MESSAGE(QFileInfo::exists(list), "the user's list is edited, never deleted");

        // the user picked another app after installing: uninstall leaves their choice
        const QString sb2 = root + "/mimeapps2";
        const RunResult r2 = Interpreter::run(p, options(sb2));
        REQUIRE(r2.ok);
        const QString list2 = sb2 + "/home/.config/mimeapps.list";
        REQUIRE(QString::fromUtf8(updraft::test::readAll(list2)).contains("application/x-acme=acme.acme.desktop;"));
        REQUIRE(updraft::test::writeFile(list2, "[Default Applications]\napplication/x-acme=chosen.desktop;\n"));
        REQUIRE(Interpreter::uninstall(p, r2.installLog, options(sb2)).ok);
        REQUIRE(QString::fromUtf8(updraft::test::readAll(list2)).contains("application/x-acme=chosen.desktop;"));

        // a failure at any op puts the list back exactly as it was
        for (int fail = 0; fail < 10; ++fail) {
            const QString s3 = root + QString("/mimeapps-fail%1").arg(fail);
            REQUIRE(updraft::test::writeFile(s3 + "/home/.config/mimeapps.list", "[Default Applications]\napplication/x-acme=old-editor.desktop;\n"));
            const auto before = files(s3);
            RunOptions o = options(s3);
            o.fault.failAtOp = fail;
            const RunResult f = Interpreter::run(p, o);
            if (f.ok) break;
            REQUIRE_MESSAGE(f.rolledBack, qPrintable(updraft::test::q(f.error)));
            UPDRAFT_COMPARE(files(s3), before);
        }
    }

    void macAssociationNeedsBundleAndSetsAndRestoresTheDefault()
    {
        const QByteArray noId = header() + "Section \"s\" S /required\n  RegisterFileAssoc \".acme\" \"$INSTDIR/Acme.app\"\nSectionEnd\n";
        const RunResult bad = Interpreter::run(compileText(noId, "macos-arm64"), options(root + "/mac-noid"));
        REQUIRE(!bad.ok);
        REQUIRE_MESSAGE(updraft::test::q(bad.error).contains("/bundleid"), qPrintable(updraft::test::q(bad.error)));

        const QString sb = root + "/mac-assoc";
        REQUIRE(updraft::test::writeFile(sb + "/sys/launchservices.json", R"({"defaults":{".acme":"com.example.viewer"}})"));
        const Program p = compileText(header() + "Section \"s\" S /required\n"
                                                 "  RegisterFileAssoc \".acme\" \"$INSTDIR/Acme.app\" /bundleid com.acme.studio /default\n"
                                                 "  CreateShortcut \"$SMPROGRAMS/Acme Studio.app\" \"$INSTDIR/Acme.app\"\n"
                                                 "SectionEnd\n", "macos-arm64");
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        QString ls = QString::fromUtf8(updraft::test::readAll(sb + "/sys/launchservices.json"));
        REQUIRE_MESSAGE((ls.contains("\"com.acme.studio\"") && ls.contains(sb + "/app/Acme.app")), qPrintable(ls));
        // an app in the Applications menu is a link to the bundle, not a shell script
        const QFileInfo link(sb + "/home/startmenu/Acme Studio.app");
        REQUIRE(link.isSymLink());
        UPDRAFT_COMPARE(link.symLinkTarget(), sb + "/app/Acme.app");

        REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
        ls = QString::fromUtf8(updraft::test::readAll(sb + "/sys/launchservices.json"));
        REQUIRE_MESSAGE((ls.contains("\"com.example.viewer\"") && !ls.contains("\"com.acme.studio\"")), qPrintable(ls));
        REQUIRE(!QFileInfo(sb + "/home/startmenu/Acme Studio.app").isSymLink());

        // rollback restores the previous handler
        for (int fail = 0; fail < 4; ++fail) {
            const QString s2 = root + QString("/mac-fail%1").arg(fail);
            REQUIRE(updraft::test::writeFile(s2 + "/sys/launchservices.json", R"({"defaults":{".acme":"com.example.viewer"}})"));
            RunOptions o = options(s2);
            o.fault.failAtOp = fail;
            const RunResult f = Interpreter::run(p, o);
            if (f.ok) break;
            REQUIRE_MESSAGE(f.rolledBack, qPrintable(updraft::test::q(f.error)));
            REQUIRE(QString::fromUtf8(updraft::test::readAll(s2 + "/sys/launchservices.json")).contains("\"com.example.viewer\""));
        }
    }

    // ---------- firewall rules and scheduled tasks ----------
    void rulesAndTasksOnLinuxAreRecordedAndUnitsWritten()
    {
        const Program p = compile(kRulesLinux, "linux-x64");
        const QString sb = root + "/fw-l1";
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        UPDRAFT_COMPARE(findByName(sb, "firewall-acme-web.json").size(), 1);
        const QString svc = sb + "/home/.config/systemd/user/acme-update.service";
        REQUIRE(QString::fromUtf8(updraft::test::readAll(svc)).contains("ExecStart=\"" + sb + "/app/acme\" \"--update\" \"--quiet\""));
        const QString timer = QString::fromUtf8(updraft::test::readAll(sb + "/home/.config/systemd/user/acme-update.timer"));
        REQUIRE_MESSAGE(timer.contains("OnCalendar=*-*-* 04:30:00"), qPrintable(timer));
        REQUIRE(QString::fromUtf8(updraft::test::readAll(sb + "/sys/etc/systemd/system/acme-boot.timer")).contains("OnBootSec=1min"));
        QStringList kinds;
        for (const auto &e : r.installLog) kinds << QString::fromStdString(e.kind);
        REQUIRE((kinds.contains("firewall") && kinds.contains("task")));

        const RunResult un = Interpreter::uninstall(p, r.installLog, options(sb));
        REQUIRE_MESSAGE(un.ok, qPrintable(updraft::test::q(un.error)));
        REQUIRE(findByName(sb, "firewall-*.json").isEmpty());
        REQUIRE(findByName(sb, "task-*.json").isEmpty());
        REQUIRE(!QFileInfo::exists(svc));
        REQUIRE(!QFileInfo::exists(sb + "/sys/etc/systemd/system/acme-boot.timer"));
    }

    void rulesAndTasksRollBackAtEveryOp()
    {
        for (const auto &c : {std::make_pair(kRulesLinux, "linux-x64"), std::make_pair(kRulesMac, "macos-arm64"), std::make_pair(kRulesWindows, "windows-x64")}) {
            const Program p = compile(c.first, c.second);
            int fail = 0;
            for (;; ++fail) {
                const QString sb = root + QString("/fw-sweep-%1-%2").arg(c.second).arg(fail);
                const auto before = files(sb);
                RunOptions o = options(sb);
                o.fault.failAtOp = fail;
                const RunResult f = Interpreter::run(p, o);
                if (f.ok) break;
                REQUIRE_MESSAGE(f.rolledBack, qPrintable(updraft::test::q(f.error)));
                UPDRAFT_COMPARE(files(sb), before);
                REQUIRE(fail < 20);
            }
            REQUIRE(fail >= 2);   // the sweep really exercised failures
        }
    }

    void rulesAndTasksOnMacAndWindows()
    {
        {
            const QString sb = root + "/fw-m1";
            const Program p = compile(kRulesMac, "macos-arm64");
            const RunResult r = Interpreter::run(p, options(sb));
            REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
            const QString plist = QString::fromUtf8(updraft::test::readAll(sb + "/home/Library/LaunchAgents/com.acme.update.plist"));
            REQUIRE_MESSAGE((plist.contains("<key>StartCalendarInterval</key>") && plist.contains("<integer>15</integer>")), qPrintable(plist));
            UPDRAFT_COMPARE(findByName(sb, "firewall-acme-fw.json").size(), 1);
            REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
            REQUIRE(findByName(sb, "firewall-*.json").isEmpty());
        }
        {
            const QString sb = root + "/fw-w1";
            const Program p = compile(kRulesWindows, "windows-x64");
            const RunResult r = Interpreter::run(p, options(sb));
            REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
            UPDRAFT_COMPARE(findByName(sb, "firewall-AcmeWeb.json").size(), 1);
            UPDRAFT_COMPARE(findByName(sb, "task-AcmeUpdate.json").size(), 1);
            REQUIRE(Interpreter::uninstall(p, r.installLog, options(sb)).ok);
            REQUIRE(findByName(sb, "task-*.json").isEmpty());
        }
    }

    void rulesRejectBadArguments()
    {
        const auto fails = [&](const char *op) {
            const QByteArray src = QByteArray("Product \"a\"\nName \"a\"\nVersion 1.0.0\nSection \"S\"\n") + op + "\nSectionEnd\n";
            CompileOptions co;
            co.target = *Target::parse("linux-x64");
            const auto cr = compileSource("t.uds", src, co);
            if (!cr.ok()) return true;
            return !Interpreter::run(*cr.program, options(root + "/fw-bad")).ok;
        };
        REQUIRE(fails("FirewallAllow \"x\""));                                  // neither program nor port
        REQUIRE(fails("FirewallAllow \"x\" /port 70000"));
        REQUIRE(fails("FirewallAllow \"x\" /port 80 /proto icmp"));
        REQUIRE(fails("ScheduledTask \"t\" \"/bin/true\" /trigger weekly"));
        REQUIRE(fails("ScheduledTask \"t\" \"/bin/true\" /trigger daily /at 25:00"));
        REQUIRE(fails("FirewallAllow \"bad name\" /port 80"));
    }

    void commandGeneratorsProduceTheNativeCommandLines()
    {
        using C = SystemRules::Command;
        const auto has = [](const C &c, const std::string &w) { return std::find(c.begin(), c.end(), w) != c.end(); };
        FirewallRule r{"AcmeWeb", "C:/Acme/acme.exe", 443, "tcp"};
        std::string note;
        const auto add = SystemRules::firewallAdd("windows", r, &note);
        UPDRAFT_COMPARE(add.size(), std::size_t(1));
        REQUIRE((has(add[0], "name=AcmeWeb") && has(add[0], "localport=443") && has(add[0], "protocol=TCP")));
        UPDRAFT_COMPARE(SystemRules::firewallRemove("windows", r)[0].back(), std::string("name=AcmeWeb"));
        REQUIRE((SystemRules::firewallAdd("macos", {"n", "", 80, "tcp"}, &note).empty() && note.find("program") != std::string::npos));
        REQUIRE((SystemRules::firewallAdd("linux", {"n", "/bin/x", 0, "tcp"}, &note).empty() && note.find("port") != std::string::npos));
        TaskDef t;
        t.name = "AcmeUpdate"; t.command = "C:/Acme/acme.exe"; t.args = "--update"; t.trigger = "daily"; t.at = "04:30"; t.user = false;
        const auto cmd = SystemRules::windowsTaskCreate(t)[0];
        REQUIRE((has(cmd, "DAILY") && has(cmd, "04:30") && has(cmd, "SYSTEM") && has(cmd, "/F")));
        REQUIRE((SystemRules::validTime("00:00") && SystemRules::validTime("23:59") && !SystemRules::validTime("24:00") && !SystemRules::validTime("4:30")));
    }

    // ---------- security: values from the user must not change the structure of generated files ----------
    void userValuesCannotInjectIntoGeneratedFiles()
    {
        const auto run = [&](const char *os, const char *target, const QByteArray &body, const QString &evil, const QString &sb) {
            const QByteArray src = QByteArray("Product \"a\"\nName \"a\"\nVersion 1.0.0\nVar EVIL\nSection \"S\"\n") + body + "\nSectionEnd\n";
            CompileOptions co;
            co.target = *Target::parse(target);
            const auto cr = compileSource("t.uds", src.toStdString(), co);
            if (!cr.ok()) { qWarning() << os << (cr.diagnostics.empty() ? QString() : QString::fromStdString(cr.diagnostics.front().toString())); return RunResult{}; }
            RunOptions o = options(sb);
            o.presetVars["EVIL"] = QString(evil).replace("$", "$$").toStdString();   // as SetupSession passes a user's answer
            return Interpreter::run(*cr.program, o);
        };
        const QString nl = "x\nExecStartPre=/tmp/evil";
        // a line break in anything that lands in a unit, .desktop or shell file is refused (and rolled back)
        REQUIRE(!run("linux", "linux-x64", "ServiceInstall \"svc\" \"$INSTDIR/$EVIL\"", nl, root + "/inj1").ok);
        REQUIRE(!run("linux", "linux-x64", "ScheduledTask \"t\" \"$INSTDIR/$EVIL\" /trigger boot", nl, root + "/inj2").ok);
        REQUIRE(!run("linux", "linux-x64", "CreateShortcut \"$DESKTOP/A\" \"$INSTDIR/a\" \"$EVIL\"", nl, root + "/inj3").ok);
        REQUIRE(!run("linux", "linux-x64", "RegisterFileAssoc \".acm\" \"$INSTDIR/$EVIL\"", nl, root + "/inj4").ok);
        REQUIRE(!QFileInfo::exists(root + "/inj1/sys/etc/systemd/system/svc.service"));
        // without a line break, shell and systemd metacharacters stay inert data
        const QString meta = "a b\"$(touch /tmp/pwned)`id`%h";
        RunResult r = run("macos", "macos-arm64", "CreateShortcut \"$DESKTOP/A\" \"$INSTDIR/$EVIL\" \"--x $EVIL\"", meta, root + "/inj5");
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        const QString sh = QString::fromUtf8(updraft::test::readAll(root + "/inj5/home/Desktop/A.command"));
        REQUIRE_MESSAGE(sh.contains("exec '" + root + "/inj5/app/a b\"$(touch /tmp/pwned)`id`%h'"), qPrintable(sh));
        REQUIRE_MESSAGE(!sh.contains("exec \""), qPrintable(sh));
        r = run("linux", "linux-x64", "ServiceInstall \"svc\" \"$INSTDIR/$EVIL --flag\"", "a%h$HOME", root + "/inj6");
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        const QString unit = QString::fromUtf8(updraft::test::readAll(root + "/inj6/sys/etc/systemd/system/svc.service"));
        REQUIRE_MESSAGE(unit.contains("ExecStart=\"" + root + "/inj6/app/a%%h$$HOME\" \"--flag\"\n"), qPrintable(unit));
        // a trailing line break used to pass the name checks (PCRE's $ matches before a final \n)
        REQUIRE(!SystemRules::validTime("04:30\n"));
        REQUIRE(!run("linux", "linux-x64", "ScheduledTask \"$EVIL\" \"/bin/true\" /trigger boot", "t\n", root + "/inj7").ok);
        UPDRAFT_COMPARE(SystemRules::systemdArg("a\"b\\c$d%e"), std::string("\"a\\\"b\\\\c$$d%%e\""));
        UPDRAFT_COMPARE(SystemRules::shellArg("it's"), std::string("'it'\\''s'"));
        REQUIRE((SystemRules::hasControlChars("a\rb") && !SystemRules::hasControlChars("a b")));
    }

    void macOsServiceIsAPlist()
    {
        const QString sb = root + "/m1";
        const RunResult r = Interpreter::run(compile(kMac, "macos-arm64"), options(sb));
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        const QString plist = QString::fromUtf8(updraft::test::readAll(sb + "/sys/Library/LaunchDaemons/com.acme.svc.plist"));
        REQUIRE(plist.contains("<key>Label</key>"));
        REQUIRE(plist.contains("<string>--daemon</string>"));
        REQUIRE(QFileInfo::exists(sb + "/home/Desktop/Acme.command"));
        REQUIRE(QFileInfo(sb + "/home/Desktop/Acme.command").isExecutable());
    }

    void windowsOpsNeedNativeSupportOutsideSandbox()
    {
        if (updraft::uds::Registry::open({}, nullptr)) UPDRAFT_SKIP("native Windows support is compiled in");
        RunOptions o = options(root + "/w-real");
        o.system.sysRoot.clear();   // pretend to be the real system
        const RunResult r = Interpreter::run(compile(kWindows, "windows-x64"), o);
        REQUIRE(!r.ok);
        REQUIRE_MESSAGE((updraft::test::q(r.error).contains("UPDRAFT_WINDOWS_SUPPORT") || updraft::test::q(r.error).contains("registry is not available")), qPrintable(updraft::test::q(r.error)));
    }

    // $APPDIR: the standard place for applications, by who installs; per-OS InstallDir lines still win
    void appDirFollowsTheExecutionLevel()
    {
        for (const QString &platform : {"windows-x64", "macos-arm64", "linux-x64"}) {
            const Program user = compile("Product \"p\"\nVersion 1.0.0\nInstallDir \"$APPDIR/Acme\"\nSection \"s\"\nSectionEnd\n", platform);
            const Program admin = compile("Product \"p\"\nVersion 1.0.0\nRequestExecutionLevel admin\nInstallDir \"$APPDIR/Acme\"\nSection \"s\"\nSectionEnd\n", platform);
            UPDRAFT_COMPARE(user.requiredFormat(), 3);
            QTemporaryDir sb;
            RunOptions o = options(sb.path());
            o.instDir.clear();
            std::string err;
            UPDRAFT_COMPARE(updraft::test::q(Interpreter::defaultInstallDir(user, o, &err)), sb.path() + "/appdir-user/Acme");
            UPDRAFT_COMPARE(updraft::test::q(Interpreter::defaultInstallDir(admin, o, &err)), sb.path() + "/appdir-admin/Acme");
        }
        const Program over = compile("Product \"p\"\nVersion 1.0.0\nInstallDir \"$APPDIR/Acme\"\nInstallDir.macos \"/Applications/Special\"\nSection \"s\"\nSectionEnd\n", "macos-arm64");
        QTemporaryDir sb;
        RunOptions o = options(sb.path());
        o.instDir.clear();
        std::string err;
        UPDRAFT_COMPARE(Interpreter::defaultInstallDir(over, o, &err), std::string("/Applications/Special"));
        // a script without it stays readable by a format-2 setup
        UPDRAFT_COMPARE(compile("Product \"p\"\nVersion 1.0.0\nInstallDir \"$HOME/x\"\nSection \"s\"\nSectionEnd\n", "linux-x64").requiredFormat(), 1);
    }
};

UPDRAFT_CASE(TstUdsPlatform, windowsInstallWritesRegistryAndFiles)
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
UPDRAFT_CASE(TstUdsPlatform, rulesRejectBadArguments)
UPDRAFT_CASE(TstUdsPlatform, commandGeneratorsProduceTheNativeCommandLines)
UPDRAFT_CASE(TstUdsPlatform, userValuesCannotInjectIntoGeneratedFiles)
UPDRAFT_CASE(TstUdsPlatform, macOsServiceIsAPlist)
UPDRAFT_CASE(TstUdsPlatform, windowsOpsNeedNativeSupportOutsideSandbox)
UPDRAFT_CASE(TstUdsPlatform, appDirFollowsTheExecutionLevel)
