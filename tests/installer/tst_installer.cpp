// The Windows installer for Updraft itself (installer/updraft.uds.in). The real build only happens on Windows behind
// -DUPDRAFT_WINDOWS_INSTALLER=ON, but the script is plain UDS: here it is compiled for windows-x64 and run against the
// sandbox (file-backed registry / service records) so every OS' CI exercises it. Also checks the CMake flag guards.
#include "../support/TestUtil.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Registry.h"

#include "Test.h"
#include "ChildProcess.h"
#include "ContainerOps.h"
#include "Files.h"
#include "TextOps.h"
#include "Utility.h"
#include "updraft/base/Text.h"
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::uds;

namespace {
// The sandbox registry, opened the way the tests name it.
std::unique_ptr<RegistryStore> openRegistry(const std::string &root, std::string *err)
{
    std::string why;
    auto r = Registry::open(root, &why);
    if (err) *err = why;
    return r;
}
std::string data(const RegValue &v) { return v.data; }
} // namespace
using updraft::test::readAll;
using updraft::test::writeFile;

class TstInstaller {
    ::updraft::test::TempDir m_dir;
    std::string root, payload;

    Program compileFor(const std::string &platform, std::string *why = nullptr)
    {
        std::string src = readAll(INSTALLER_TEMPLATE);
        src = ::updraft::base::Text::replaceAll(src, "@UPDRAFT_VERSION@", "9.8.7");
        CompileOptions o;
        o.target = *Target::parse(platform);
        o.payloadDir = payload;
        const auto r = compileSource("updraft.uds", src, o);
        if (!r.ok()) {
            std::vector<std::string> l;
            for (const auto &d : r.diagnostics) ::updraft::test::ListOps::append(l, {d.toString()});
            if (why) *why = ::updraft::base::Text::join(l, std::string(1, '\n'));
            return Program{};
        }
        return *r.program;
    }

    RunOptions options(const std::string &sb)
    {
        RunOptions o;
        o.system = SystemContext::sandbox(sb);
        o.instDir = sb + "/Updraft";
        o.backupDir = sb + "/backup";
        o.payloadDir = payload;
        o.allowForeignTarget = true;
        return o;
    }

public:
    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = ::updraft::test::FileInfo(m_dir.path()).canonicalFilePath();
        payload = root + "/payload";
        for (const char *f : {"updraft.exe", "updraftctl.exe", "updraft-setup.exe", "Qt6Core.dll"})
            REQUIRE(writeFile(payload + "/bin/" + f, std::string("MZ fake ") + f));
        // the script runs `updraftd.exe prepare-state`: use the real daemon, so its checks run for real (POSIX side)
        REQUIRE(::updraft::test::File::copy(UPDRAFTD_EXE, payload + "/bin/updraftd.exe"));
#ifdef _WIN32
        // with the DLLs beside it, as in the real payload (no rpath on Windows); Qt's stay the fakes above
        namespace fs = std::filesystem;
        std::error_code ec;
        for (const auto &e : fs::directory_iterator(fs::path(UPDRAFTD_EXE).parent_path(), ec)) {
            const std::string name = ::updraft::base::Fs::utf8(e.path().filename());
            if (e.path().extension() != ".dll" || name.starts_with("Qt")) continue;
            REQUIRE(::updraft::test::File::copy(::updraft::base::Fs::utf8(e.path()), payload + "/bin/" + name));
        }
#endif
        REQUIRE(writeFile(payload + "/etc/agent.json.sample", "{\"scope\":\"system\"}"));
    }

    void scriptCompilesForEveryPlatform()
    {
        for (const char *p : {"windows-x64", "windows-arm64", "linux-x64", "macos-arm64"}) {
            std::string why;
            const Program prog = compileFor(p, &why);
            REQUIRE_MESSAGE(!prog.sections.empty(), (::updraft::test::TextOps::args(std::string("%1: %2"), {p, why})).c_str());
        }
    }

    void windowsInstallRegistersEverythingAndUninstallsCleanly()
    {
        const std::string sb = root + "/win";
        const Program p = compileFor("windows-x64");
        REQUIRE(!p.sections.empty());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(readAll(INSTALLER_TEMPLATE), "RequestExecutionLevel admin"), "installing a service and HKLM keys needs admin");

        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/Updraft/bin/updraftd.exe"));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/Updraft/etc/agent.json.sample"));

        std::string err;
        const auto reg = openRegistry(sb + "/sys", &err);
        REQUIRE(reg);
        RegValue v;
        REQUIRE(reg->get("HKLM\\Software\\Updraft", "Version", &v));
        UPDRAFT_COMPARE(v.data, std::string("9.8.7"));
        REQUIRE(reg->get("HKLM\\Software\\Updraft", "InstallDir", &v));
        REQUIRE(reg->get("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updraft", "DisplayName", &v));
        UPDRAFT_COMPARE(v.data, std::string("Updraft"));
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent", "ImagePath", &v));
        REQUIRE_MESSAGE(::updraft::base::Text::contains(data(v), "updraftd.exe --service --config"), v.data.c_str());
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent", "Start", &v));
        UPDRAFT_COMPARE(v.data, std::string("2"));   // automatic
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "Path", &v));
        UPDRAFT_COMPARE(v.type, std::string("expand"));
        REQUIRE_MESSAGE((::updraft::base::Text::contains(data(v), "Updraft") && data(v).ends_with("bin")), v.data.c_str());
        REQUIRE_MESSAGE(!reg->get("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", "Updraft", &v), "autostart is an opt-in component");
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/programdata/Updraft/agent.json"));   // the sandbox's ProgramData

        // uninstall removes the files, registry keys, shortcut and the service, and leaves the user's agent config alone
        const RunResult un = Interpreter::uninstall(p, r.installLog, options(sb));
        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        std::string err2;
        const auto reg2 = openRegistry(sb + "/sys", &err2);
        REQUIRE(!reg2->keyExists("HKLM\\Software\\Updraft"));
        RegValue pathAfter;
        REQUIRE_MESSAGE((!reg2->get("HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "Path", &pathAfter) || !::updraft::base::Text::contains(data(pathAfter), "Updraft")), "PATH entry must be removed on uninstall");
        REQUIRE(!reg2->keyExists("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent"));
        REQUIRE(!reg2->keyExists("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updraft"));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/Updraft/bin/updraft.exe"));
    }

    void failureAnywhereRollsTheWholeInstallBack()
    {
        const Program p = compileFor("windows-x64");
        int failures = 0;
        for (int fail = 0; fail < 40; ++fail) {
            const std::string sb = root + ::updraft::base::Text::qtArg(std::string("/wf%1"), std::to_string(fail));
            RunOptions o = options(sb);
            o.fault.failAtOp = fail;
            const RunResult r = Interpreter::run(p, o);
            if (r.ok) break;
            ++failures;
            REQUIRE_MESSAGE(r.rolledBack, (::updraft::base::Text::qtArg(::updraft::base::Text::qtArg(std::string("fail=%1: %2"), std::to_string(fail)), r.error)).c_str());
            std::string err;
            const auto reg = openRegistry(sb + "/sys", &err);
            REQUIRE(reg);
            REQUIRE_MESSAGE((!reg->keyExists("HKLM\\Software\\Updraft") && !reg->keyExists("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent")), (::updraft::base::Text::qtArg(std::string("registry not restored after failure at op %1"), std::to_string(fail))).c_str());
            REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(sb + "/Updraft/bin/updraft.exe"), "files must be gone");
        }
        REQUIRE_MESSAGE(failures >= 8, (std::to_string(failures)).c_str());
    }

    void existingAgentConfigIsKept()
    {
        const std::string sb = root + "/keep";
        const Program p = compileFor("windows-x64");
        // a sandbox's %ProgramData% is its own programdata folder
        REQUIRE(writeFile(sb + "/programdata/Updraft/agent.json", "{\"operator\":\"edited\"}"));
        const RunResult r = Interpreter::run(p, options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        UPDRAFT_COMPARE(readAll(sb + "/programdata/Updraft/agent.json"), std::string("{\"operator\":\"edited\"}"));
    }

    void foreignStateDirectoryAndConfigAreNotTrusted()
    {
#ifndef _WIN32
        // "another user" created ProgramData\Updraft first: open to everyone, with a config and a planted cache file
        const std::string sb = root + "/squat", pd = sb + "/programdata/Updraft";
        REQUIRE(writeFile(pd + "/agent.json", "{\"health_check\":[\"/tmp/evil\"]}"));
        REQUIRE(writeFile(pd + "/cache/acme-1.0.0-windows-x64.upkg.part", "planted"));
        ::updraft::test::File::setPermissions(pd, ::updraft::test::File::Permissions(0x7777));
        ::updraft::test::File::setPermissions(pd + "/agent.json", ::updraft::test::File::Permissions(0x6666));
        ::updraft::test::File::setPermissions(pd + "/cache/acme-1.0.0-windows-x64.upkg.part", ::updraft::test::File::Permissions(0x6666));
        const RunResult r = Interpreter::run(compileFor("windows-x64"), options(sb));
        REQUIRE_MESSAGE(r.ok, (r.error).c_str());
        UPDRAFT_COMPARE(readAll(pd + "/agent.json"), std::string("{\"scope\":\"system\"}"));          // fresh from the sample
        UPDRAFT_COMPARE(::updraft::test::FileInfo(pd).permissions() & (::updraft::test::File::WriteGroup | ::updraft::test::File::WriteOther | ::updraft::test::File::ReadOther), ::updraft::test::File::Permissions());
        UPDRAFT_COMPARE(::updraft::test::FileInfo(pd + "/agent.json").permissions() & (::updraft::test::File::ReadGroup | ::updraft::test::File::ReadOther), ::updraft::test::File::Permissions());
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(pd + "/cache/acme-1.0.0-windows-x64.upkg.part"), "planted files must leave the state directory");
        std::vector<std::string> aside = ::updraft::test::Dir(sb + "/programdata").entryList({"Updraft.quarantine-*"}, ::updraft::test::Dir::Dirs);
        UPDRAFT_COMPARE(aside.size(), 1);                                    // kept for the operator, not deleted
        UPDRAFT_COMPARE(::updraft::test::Dir(sb + "/programdata/" + aside.front()).entryList({"agent.json.untrusted-*"}, ::updraft::test::Dir::Files).size(), 1);
#endif
    }

    void cmakeFlagGuards()
    {
        // The installer target is opt-in and refuses to configure on non-Windows hosts or without the Windows backends.
        ::updraft::test::TempDir bd;
        ::updraft::test::Process p;
        p.start(CMAKE_COMMAND_PATH, {"-S", SOURCE_ROOT, "-B", bd.path(), "-G", "Ninja", "-DUPDRAFT_WINDOWS_INSTALLER=ON", "-DUPDRAFT_BUILD_TESTS=OFF"});
        REQUIRE(p.waitForFinished(120000));
        const std::string out = std::string(p.readAllStandardOutput() + p.readAllStandardError());
#ifdef _WIN32
        REQUIRE_MESSAGE(out.find("UPDRAFT_WINDOWS_SUPPORT=ON") != std::string::npos, (out).c_str());   // flag set without the backends
#else
        REQUIRE_MESSAGE((p.exitCode() != 0 && ::updraft::base::Text::contains(out, "UPDRAFT_WINDOWS_INSTALLER") && ::updraft::base::Text::contains(out, "Windows")), (out).c_str());   // (CMake re-wraps long messages: match words, not phrases)
#endif
    }
};

UPDRAFT_CASE(TstInstaller, scriptCompilesForEveryPlatform)
UPDRAFT_CASE(TstInstaller, windowsInstallRegistersEverythingAndUninstallsCleanly)
UPDRAFT_CASE(TstInstaller, failureAnywhereRollsTheWholeInstallBack)
UPDRAFT_CASE(TstInstaller, existingAgentConfigIsKept)
UPDRAFT_CASE(TstInstaller, foreignStateDirectoryAndConfigAreNotTrusted)
UPDRAFT_CASE(TstInstaller, cmakeFlagGuards)
