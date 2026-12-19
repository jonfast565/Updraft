// The Windows installer for Updraft itself (installer/updraft.uds.in). The real build only happens on Windows behind
// -DUPDRAFT_WINDOWS_INSTALLER=ON, but the script is plain UDS: here it is compiled for windows-x64 and run against the
// sandbox (file-backed registry / service records) so every OS' CI exercises it. Also checks the CMake flag guards.
#include "../support/TestUtil.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Registry.h"

#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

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
} // namespace
using updraft::test::readAll;
using updraft::test::writeFile;

class TstInstaller : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString root, payload;

    Program compileFor(const QString &platform, QString *why = nullptr)
    {
        QByteArray src = readAll(INSTALLER_TEMPLATE);
        src.replace("@UPDRAFT_VERSION@", "9.8.7");
        CompileOptions o;
        o.target = *Target::parse(platform.toStdString());
        o.payloadDir = updraft::test::u8(payload.toStdString());
        const auto r = compileSource("updraft.uds", src.toStdString(), o);
        if (!r.ok()) {
            QStringList l;
            for (const auto &d : r.diagnostics) l << QString::fromStdString(d.toString());
            if (why) *why = l.join('\n');
            return Program{};
        }
        return *r.program;
    }

    RunOptions options(const QString &sb)
    {
        RunOptions o;
        o.system = SystemContext::sandbox(sb.toStdString());
        o.instDir = updraft::test::u8(sb + "/Updraft");
        o.backupDir = updraft::test::u8(sb + "/backup");
        o.payloadDir = updraft::test::u8(payload);
        o.allowForeignTarget = true;
        return o;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        root = QFileInfo(m_dir.path()).canonicalFilePath();
        payload = root + "/payload";
        for (const char *f : {"updraft.exe", "updraftctl.exe", "updraft-setup.exe", "Qt6Core.dll"})
            QVERIFY(writeFile(payload + "/bin/" + f, QByteArray("MZ fake ") + f));
        // the script runs `updraftd.exe prepare-state`: use the real daemon, so its checks run for real (POSIX side)
        QVERIFY(QFile::copy(UPDRAFTD_EXE, payload + "/bin/updraftd.exe"));
        QVERIFY(writeFile(payload + "/etc/agent.json.sample", "{\"scope\":\"system\"}"));
    }

    void scriptCompilesForEveryPlatform()
    {
        for (const char *p : {"windows-x64", "windows-arm64", "linux-x64", "macos-arm64"}) {
            QString why;
            const Program prog = compileFor(p, &why);
            QVERIFY2(!prog.sections.empty(), qPrintable(QString("%1: %2").arg(p, why)));
        }
    }

    void windowsInstallRegistersEverythingAndUninstallsCleanly()
    {
        const QString sb = root + "/win";
        const Program p = compileFor("windows-x64");
        QVERIFY(!p.sections.empty());
        QVERIFY2(readAll(INSTALLER_TEMPLATE).contains("RequestExecutionLevel admin"), "installing a service and HKLM keys needs admin");

        const RunResult r = Interpreter::run(p, options(sb));
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QVERIFY(QFileInfo::exists(sb + "/Updraft/bin/updraftd.exe"));
        QVERIFY(QFileInfo::exists(sb + "/Updraft/etc/agent.json.sample"));

        QString err;
        const auto reg = openRegistry(sb + "/sys", &err);
        QVERIFY(reg);
        RegValue v;
        QVERIFY(reg->get("HKLM\\Software\\Updraft", "Version", &v));
        QCOMPARE(v.data, QStringLiteral("9.8.7"));
        QVERIFY(reg->get("HKLM\\Software\\Updraft", "InstallDir", &v));
        QVERIFY(reg->get("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updraft", "DisplayName", &v));
        QCOMPARE(v.data, QStringLiteral("Updraft"));
        QVERIFY(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent", "ImagePath", &v));
        QVERIFY2(data(v).contains("updraftd.exe --service --config"), v.data.c_str());
        QVERIFY(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent", "Start", &v));
        QCOMPARE(v.data, QStringLiteral("2"));   // automatic
        QVERIFY(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "Path", &v));
        QCOMPARE(v.type, QStringLiteral("expand"));
        QVERIFY2(data(v).contains("Updraft") && data(v).endsWith("bin"), v.data.c_str());
        QVERIFY2(!reg->get("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", "Updraft", &v), "autostart is an opt-in component");
        QVERIFY(QFileInfo::exists(sb + "/sys/ProgramData/Updraft/agent.json") || QFileInfo::exists(sb + "/Updraft/data/Updraft/agent.json"));

        // uninstall removes the files, registry keys, shortcut and the service, and leaves the user's agent config alone
        const RunResult un = Interpreter::uninstall(p, r.installLog, options(sb));
        QVERIFY2(un.ok, qPrintable(updraft::test::q(un.error)));
        QString err2;
        const auto reg2 = openRegistry(sb + "/sys", &err2);
        QVERIFY(!reg2->keyExists("HKLM\\Software\\Updraft"));
        RegValue pathAfter;
        QVERIFY2(!reg2->get("HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "Path", &pathAfter) || !data(pathAfter).contains("Updraft"), "PATH entry must be removed on uninstall");
        QVERIFY(!reg2->keyExists("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent"));
        QVERIFY(!reg2->keyExists("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updraft"));
        QVERIFY(!QFileInfo::exists(sb + "/Updraft/bin/updraft.exe"));
    }

    void failureAnywhereRollsTheWholeInstallBack()
    {
        const Program p = compileFor("windows-x64");
        int failures = 0;
        for (int fail = 0; fail < 40; ++fail) {
            const QString sb = root + QString("/wf%1").arg(fail);
            RunOptions o = options(sb);
            o.fault.failAtOp = fail;
            const RunResult r = Interpreter::run(p, o);
            if (r.ok) break;
            ++failures;
            QVERIFY2(r.rolledBack, qPrintable(QString("fail=%1: %2").arg(fail).arg(r.error)));
            QString err;
            const auto reg = openRegistry(sb + "/sys", &err);
            QVERIFY(reg);
            QVERIFY2(!reg->keyExists("HKLM\\Software\\Updraft") && !reg->keyExists("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent"),
                     qPrintable(QString("registry not restored after failure at op %1").arg(fail)));
            QVERIFY2(!QFileInfo::exists(sb + "/Updraft/bin/updraft.exe"), "files must be gone");
        }
        QVERIFY2(failures >= 8, qPrintable(QString::number(failures)));
    }

    void existingAgentConfigIsKept()
    {
        const QString sb = root + "/keep";
        const Program p = compileFor("windows-x64");
        const QString cfgDir = sb + "/Updraft/data/Updraft";   // ProgramData falls back to $INSTDIR\data when the variable is unset
        QVERIFY(writeFile(cfgDir + "/agent.json", "{\"operator\":\"edited\"}"));
        // run with ProgramData pointing at the sandbox so both branches are covered deterministically
        qputenv("ProgramData", (sb + "/PD").toUtf8());
        QVERIFY(writeFile(sb + "/PD/Updraft/agent.json", "{\"operator\":\"edited\"}"));
        const RunResult r = Interpreter::run(p, options(sb));
        qunsetenv("ProgramData");
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QCOMPARE(readAll(sb + "/PD/Updraft/agent.json"), QByteArray("{\"operator\":\"edited\"}"));
    }

    void foreignStateDirectoryAndConfigAreNotTrusted()
    {
#ifndef Q_OS_WIN
        // "another user" created ProgramData\Updraft first: open to everyone, with a config and a planted cache file
        const QString sb = root + "/squat", pd = sb + "/PD/Updraft";
        QVERIFY(writeFile(pd + "/agent.json", "{\"health_check\":[\"/tmp/evil\"]}"));
        QVERIFY(writeFile(pd + "/cache/acme-1.0.0-windows-x64.upkg.part", "planted"));
        QFile::setPermissions(pd, QFile::Permissions(0x7777));
        QFile::setPermissions(pd + "/agent.json", QFile::Permissions(0x6666));
        QFile::setPermissions(pd + "/cache/acme-1.0.0-windows-x64.upkg.part", QFile::Permissions(0x6666));
        qputenv("ProgramData", (sb + "/PD").toUtf8());
        const RunResult r = Interpreter::run(compileFor("windows-x64"), options(sb));
        qunsetenv("ProgramData");
        QVERIFY2(r.ok, qPrintable(updraft::test::q(r.error)));
        QCOMPARE(readAll(pd + "/agent.json"), QByteArray("{\"scope\":\"system\"}"));          // fresh from the sample
        QCOMPARE(QFileInfo(pd).permissions() & (QFile::WriteGroup | QFile::WriteOther | QFile::ReadOther), QFile::Permissions());
        QCOMPARE(QFileInfo(pd + "/agent.json").permissions() & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
        QVERIFY2(!QFileInfo::exists(pd + "/cache/acme-1.0.0-windows-x64.upkg.part"), "planted files must leave the state directory");
        QStringList aside = QDir(sb + "/PD").entryList({"Updraft.quarantine-*"}, QDir::Dirs);
        QCOMPARE(aside.size(), 1);                                    // kept for the operator, not deleted
        QCOMPARE(QDir(sb + "/PD/" + aside.first()).entryList({"agent.json.untrusted-*"}, QDir::Files).size(), 1);
#endif
    }

    void cmakeFlagGuards()
    {
        // The installer target is opt-in and refuses to configure on non-Windows hosts or without the Windows backends.
        QTemporaryDir bd;
        QProcess p;
        p.start(CMAKE_COMMAND_PATH, {"-S", SOURCE_ROOT, "-B", bd.path(), "-G", "Ninja", "-DUPDRAFT_WINDOWS_INSTALLER=ON", "-DUPDRAFT_BUILD_TESTS=OFF"});
        QVERIFY(p.waitForFinished(120000));
        const QString out = QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError());
#ifdef Q_OS_WIN
        QVERIFY2(out.contains("UPDRAFT_WINDOWS_SUPPORT=ON"), qPrintable(out));   // flag set without the backends
#else
        QVERIFY2(p.exitCode() != 0 && out.contains("UPDRAFT_WINDOWS_INSTALLER") && out.contains("Windows"), qPrintable(out));   // (CMake re-wraps long messages: match words, not phrases)
#endif
    }
};

QTEST_GUILESS_MAIN(TstInstaller)
#include "tst_installer.moc"
