// The Windows installer for Updraft itself (installer/updraft.uds.in). The real build only happens on Windows behind
// -DUPDRAFT_WINDOWS_INSTALLER=ON, but the script is plain UDS: here it is compiled for windows-x64 and run against the
// sandbox (file-backed registry / service records) so every OS' CI exercises it. Also checks the CMake flag guards.
#include "support/Bytes.h"
#include "support/DeadlineTimer.h"
#include "support/Dir.h"
#include "support/ElapsedTimer.h"
#include "support/Env.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/ListOps.h"
#include "support/Log.h"
#include "support/MacAppImage.h"
#include "support/Process.h"
#include "support/Random.h"
#include "support/Regex.h"
#include "support/RegexMatch.h"
#include "support/RegexMatchIterator.h"
#include "support/Sys.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "support/Uuid.h"
#include "updraft/base/Text.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegistryStore.h"
#include "updraft/uds/RegValue.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/Target.h"

#include <algorithm>
#include <filesystem>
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

}

using updraft::test::readAll;
using updraft::test::writeFile;

class TstInstaller
{
    // Another folder of files for one test: the next one has the usual one back, also when this one failed.
    class OtherPayload
    {
    public:
        explicit OtherPayload(std::string& payload)
            : m_payload(payload),
              m_usual(payload)
        {}

        ~OtherPayload() { m_payload = m_usual; }

        OtherPayload(const OtherPayload&) = delete;
        OtherPayload& operator=(const OtherPayload&) = delete;

    private:
        std::string& m_payload;
        std::string m_usual;
    };

    ::updraft::test::TempDir m_dir;
    std::string root;
    std::string payload;

    Program compileFor(const std::string& platform, std::string* why = nullptr,
                       const std::string& script = INSTALLER_TEMPLATE)
    {
        std::string src = readAll(script);
        src = ::updraft::base::Text::replaceAll(src, "@UPDRAFT_VERSION@", "9.8.7");
        src = ::updraft::base::Text::replaceAll(src, "@UPDRAFT_NEEDS_GLIBC@", "2.41");
        src = ::updraft::base::Text::replaceAll(src, "@UPDRAFT_NEEDS_MACOS@", "11.0");
        CompileOptions options;
        options.target = *Target::parse(platform);
        options.payloadDir = payload;
        const auto compiled = compileSource("updraft.uds", src, options);

        if (!compiled.ok())
        {
            std::vector<std::string> list;

            for (const auto& d : compiled.diagnostics)
            {
                ::updraft::test::ListOps::append(list, { d.toString() });
            }

            if (why)
            {
                *why = ::updraft::base::Text::join(list, std::string(1, '\n'));
            }

            return Program{};
        }

        return *compiled.program;
    }

    RunOptions options(const std::string& sb)
    {
        RunOptions runOptions;
        runOptions.system = SystemContext::sandbox(sb);
        runOptions.instDir = sb + "/Updraft";
        runOptions.backupDir = sb + "/backup";
        runOptions.payloadDir = payload;
        runOptions.allowForeignTarget = true;

        return runOptions;
    }

    // What a script finds out about the Windows of a sandbox.
    static void describe(const std::string& sb, const std::string& version, const std::string& kind)
    {
        REQUIRE(writeFile(sb + "/sys/prereqs.json", R"({"os":{"version":")" + version + R"("}})"));

        std::string why;
        const auto registry = openRegistry(sb + "/sys", &why);

        REQUIRE_MESSAGE(registry, why);
        REQUIRE(registry->set("HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "InstallationType",
                              { "sz", kind }, &why));
    }

public:
    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = ::updraft::test::FileInfo(m_dir.path()).canonicalFilePath();
        payload = root + "/payload";

        for (const char* f : { "updraft.exe", "updraftctl.exe", "updraft-setup.exe", "Qt6Core.dll" })
        {
            REQUIRE(writeFile(payload + "/bin/" + f, std::string("MZ fake ") + f));
        }

        // the script runs `updraftd.exe prepare-state`: use the real daemon, so its checks run for real (POSIX side)
        REQUIRE(::updraft::test::File::copy(UPDRAFTD_EXE, payload + "/bin/updraftd.exe"));

#ifdef _WIN32
        // with the DLLs beside it, as in the real payload (no rpath on Windows); Qt's stay the fakes above
        namespace fs = std::filesystem;

        std::error_code ec;
        for (const auto& e : fs::directory_iterator(fs::path(UPDRAFTD_EXE).parent_path(), ec))
        {
            const std::string name = ::updraft::base::Fs::utf8(e.path().filename());

            if (e.path().extension() != ".dll" || name.starts_with("Qt"))
            {
                continue;
            }

            REQUIRE(::updraft::test::File::copy(::updraft::base::Fs::utf8(e.path()), payload + "/bin/" + name));
        }
#endif

        REQUIRE(writeFile(payload + "/etc/agent.json.sample", "{\"scope\":\"system\"}"));
    }

    // The fleet server's service: quoted command, its settings file in ProgramData, LocalService; uninstall removes it.
    void fleetServerInstallsAsLocalService()
    {
        const std::string sb = root + "/Program Files Server";
        std::string why;
        const Program program = compileFor("windows-x64", &why, INSTALLER_DIR "/updraft-fleet-server.uds.in");

        REQUIRE_MESSAGE(!program.sections.empty(), why.c_str());

        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        std::string err;
        auto reg = openRegistry(sb + "/sys", &err);

        REQUIRE(reg);

        const std::string key = "HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftFleetServer";
        RegValue value;

        REQUIRE(reg->get(key, "ImagePath", &value));

        const bool quoted = data(value).starts_with('"') &&
                            ::updraft::base::Text::contains(data(value), "updraftfleetd.exe\" --service --config \"") &&
                            data(value).ends_with("Updraft Fleet Server\\server.json\"");

        REQUIRE_MESSAGE(quoted, value.data.c_str());
        REQUIRE(reg->get(key, "ObjectName", &value));
        UPDRAFT_COMPARE(value.data, std::string("NT AUTHORITY\\LocalService"));
        REQUIRE(reg->get("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updraft-fleet-server",
                         "UninstallString", &value));

        const RunResult un = Interpreter::uninstall(program, result.installLog, options(sb));

        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        reg = openRegistry(sb + "/sys", &err);
        REQUIRE(!reg->keyExists(key));
        REQUIRE(!reg->keyExists("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updraft-fleet-server"));
    }

    void fleetConsoleInstallsAndUninstalls()
    {
        const std::string sb = root + "/Program Files Console";
        std::string why;
        const Program program = compileFor("windows-x64", &why, INSTALLER_DIR "/updraft-fleet.uds.in");

        REQUIRE_MESSAGE(!program.sections.empty(), why.c_str());
        describe(sb, "10.0.26100", "Client");

        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        std::string err;
        auto reg = openRegistry(sb + "/sys", &err);

        REQUIRE(reg);

        RegValue value;

        REQUIRE(reg->get("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updraft-fleet", "DisplayName",
                         &value));
        UPDRAFT_COMPARE(value.data, std::string("Updraft Fleet"));

        const RunResult un = Interpreter::uninstall(program, result.installLog, options(sb));

        REQUIRE_MESSAGE(un.ok, (un.error).c_str());
        reg = openRegistry(sb + "/sys", &err);
        REQUIRE(!reg->keyExists("HKLM\\Software\\Updraft Fleet"));
        REQUIRE(!reg->keyExists("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updraft-fleet"));
    }

    // Not on a computer that can't show it: not chosen, not silently, and nothing is touched.
    void fleetConsoleNeedsADesktop()
    {
        struct Computer
        {
            const char* build;
            const char* kind;
            const char* why;
        };

        int number = 0;
        for (const Computer& computer :
             {
                 Computer
                 {
                     "10.0.17134",
                     "Client",
                     "10.0.17763"
                 },
                 Computer
                 {
                     "10.0.20348",
                     "Server Core",
                     "desktop"
                 },
                 Computer
                 {
                     "10.0.20348",
                     "Nano Server",
                     "desktop"
                 }
             })
        {
            const std::string sb = root + "/needs" + std::to_string(number++);

            describe(sb, computer.build, computer.kind);

            std::string why;
            const Program program = compileFor("windows-x64", &why, INSTALLER_DIR "/updraft-fleet.uds.in");
            const RunResult result = Interpreter::run(program, options(sb));

            REQUIRE(!result.ok);
            REQUIRE_MESSAGE(::updraft::base::Text::contains(result.error, computer.why), result.error);
            REQUIRE(!::updraft::test::FileInfo::exists(sb + "/Updraft/bin"));
        }
    }

    // Windows Installer keeps its own record of its files, so the .exe does not install over an .msi of the same
    // product.
    void refusesToInstallOverAnMsi()
    {
        const std::pair<const char*, const char*> products[] =
        {
            {
                INSTALLER_TEMPLATE,
                "Software\\Updraft"
            },
            {
                INSTALLER_DIR "/updraft-fleet.uds.in",
                "Software\\Updraft Fleet"
            },
            {
                INSTALLER_DIR "/updraft-fleet-server.uds.in",
                "Software\\Updraft Fleet Server"
            }
        };

        int n = 0;
        for (const auto& [script, key] : products)
        {
            const std::string sb = root + "/msi" + std::to_string(n++);

            describe(sb, "10.0.26100", "Client");

            std::string err;
            auto reg = openRegistry(sb + "/sys", &err);

            REQUIRE_MESSAGE(reg, err.c_str());
            REQUIRE_MESSAGE(reg->set(std::string("HKLM\\") + key, "InstalledBy", { "sz", "msi" }, &err), err.c_str());
            reg.reset();

            const Program program = compileFor("windows-x64", &err, script);

            REQUIRE_MESSAGE(!program.sections.empty(), err.c_str());

            const RunResult result = Interpreter::run(program, options(sb));

            REQUIRE(!result.ok);
            REQUIRE_MESSAGE(::updraft::base::Text::contains(result.error, ".msi"), result.error.c_str());
            REQUIRE(!::updraft::test::FileInfo::exists(sb + "/Updraft/bin"));
        }
    }

    void scriptCompilesForEveryPlatform()
    {
        for (const char* p : { "windows-x64", "windows-arm64", "linux-x64", "macos-arm64" })
        {
            std::string why;
            const Program prog = compileFor(p, &why);

            REQUIRE_MESSAGE(!prog.sections.empty(),
                            (::updraft::test::TextOps::args(std::string("%1: %2"), { p, why })).c_str());
        }
    }

    // The package agents update themselves with: programs and libraries, and nothing around them.
    void theAgentsOwnPackageHoldsProgramsOnly()
    {
        const std::string sb = root + "/own";
        const OtherPayload other(payload);

        payload = root + "/own-payload";
        REQUIRE(
            (writeFile(payload + "/bin/updraftd", "new") && writeFile(payload + "/lib/libupdraft_agent.so", "new")));

        for (const char* platform : { "linux-x64", "macos-arm64" })
        {
            std::string why;
            const Program program = compileFor(platform, &why, INSTALLER_DIR "/updraft-agent.uds.in");

            REQUIRE_MESSAGE(!program.sections.empty(), why);
            REQUIRE(writeFile(sb + "/Updraft/bin/updraftd", "old"));

            const RunResult result = Interpreter::run(program, options(sb));

            REQUIRE_MESSAGE(result.ok, result.error);
            UPDRAFT_COMPARE(readAll(sb + "/Updraft/bin/updraftd"), std::string("new"));
            UPDRAFT_COMPARE(readAll(sb + "/Updraft/lib/libupdraft_agent.so"), std::string("new"));
        }
    }

    // Updraft's other programs for Linux: files where the agent looks for them, and for the server a unit that is no
    // root's.
    void theOtherProgramsForLinux()
    {
        const OtherPayload other(payload);

        payload = root + "/parts-payload";

        for (const char* f :
             { "bin/program", "lib/library.so", "plugins/platforms/libqxcb.so", "fleet-server/version", "version" })
        {
            REQUIRE(writeFile(payload + "/" + f, "9.8.7"));
        }

        for (const char* name : { "updraft-window", "updraft-fleet", "updraft-fleet-server" })
        {
            const std::string sb = root + "/" + name;

            REQUIRE(writeFile(sb + "/sys/prereqs.json", R"({"commands":{"ldd --version":"ldd (GNU libc) 2.41"}})"));
            REQUIRE(::updraft::base::Fs::makeDirs(sb + "/sys/usr/share/wayland-sessions"));

            std::string why;
            const Program program =
                compileFor("linux-x64", &why, std::string(INSTALLER_DIR "/") + name + "-linux.uds.in");

            REQUIRE_MESSAGE(!program.sections.empty(), why);

            const RunResult result = Interpreter::run(program, options(sb));

            REQUIRE_MESSAGE(result.ok, result.error);
            UPDRAFT_COMPARE(readAll(sb + "/Updraft/version"), std::string("9.8.7"));
            REQUIRE(::updraft::test::FileInfo::exists(sb + "/Updraft/lib/library.so"));
        }

        const std::string unit =
            readAll(root + "/updraft-fleet-server/sys/etc/systemd/system/updraft-fleet-server.service");
        for (const char* line :
        {
            "DynamicUser=yes\n", "StateDirectory=updraft-fleet-server\n",
            "\"--config\" \"/var/lib/private/updraft-fleet-server/server.json\""
        })
        {
            REQUIRE_MESSAGE(unit.find(line) != std::string::npos, unit);
        }
    }

#ifndef _WIN32 // its programs are shell scripts here, which Windows can't start
    // One file for Linux: what an installed agent expects, Updraft Fleet only where it is chosen, and nothing left
    // later.
    void updraftSetupForLinux()
    {
        const OtherPayload other(payload);

        payload = root + "/setup-payload";

        for (const char* f :
        {
            "agent/bin/updraftd", "agent/lib/a.so", "window/bin/updraft", "window/bin/updraft-setup",
            "window/bin/updraft.png", "window/lib/w.so", "window/plugins/p.so", "window/version",
            "fleet/bin/updraft-fleet", "fleet/bin/updraft-fleet.png", "fleet/lib/f.so", "fleet/plugins/p.so",
            "fleet/fleet-server/version", "fleet/version"
        })
        {
            REQUIRE(writeFile(payload + "/" + f, "#!/bin/sh\nexit 0\n"));
        }

        std::filesystem::permissions(payload + "/agent/bin/updraftd", std::filesystem::perms::owner_all);

        std::string why;
        const Program program = compileFor("linux-x64", &why, INSTALLER_DIR "/updraft-setup-linux.uds.in");

        REQUIRE_MESSAGE(!program.sections.empty(), why);

        const auto exists = [](const std::string& path)
        {
            return ::updraft::test::FileInfo::exists(path);
        };

        const auto computer = [&](const std::string& name, bool desktop)
        {
            const std::string sb = root + "/setup-" + name;

            REQUIRE(
                writeFile(sb + "/sys/prereqs.json",
                          R"({"commands":{"ldd --version":"ldd (GNU libc) 2.41","curl --version":"curl 8.14.1"}})"));
            REQUIRE((!desktop || ::updraft::base::Fs::makeDirs(sb + "/sys/usr/share/wayland-sessions")));
            return sb;
        };

        const auto with = [&](const std::string& sb, bool fleet)
        {
            RunOptions chosen = options(sb);
            chosen.selectionGiven = true;
            chosen.selectedSections = { "SEC_CORE" };

            if (fleet)
            {
                chosen.selectedSections.push_back("SEC_FLEET");
            }

            return chosen;
        };

        const std::string server = computer("server", false); // no desktop: the agent alone
        const std::string fleetOf = options(server).system.appDirAdmin.substr(server.size()) + "/updraft-fleet";
        RunResult result = Interpreter::run(program, with(server, false));

        REQUIRE_MESSAGE(result.ok, result.error);
        REQUIRE((exists(server + "/Updraft/bin/updraftd") && exists(server + "/Updraft/window/bin/updraft-setup") &&
                 !exists(server + fleetOf)));
        result = Interpreter::run(program, with(computer("refused", false), true));
        REQUIRE_MESSAGE((!result.ok && ::updraft::base::Text::contains(result.error, "desktop")), result.error);

        const std::string bare = computer("bare", false);

        REQUIRE(writeFile(bare + "/sys/prereqs.json", R"({"commands":{"ldd --version":"ldd (GNU libc) 2.41"}})"));
        result = Interpreter::run(program, with(bare, false));
        REQUIRE_MESSAGE((!result.ok && ::updraft::base::Text::contains(result.error, "curl")), result.error);
        REQUIRE(!exists(bare + "/Updraft"));

        const std::string desk = computer("desk", true);

        result = Interpreter::run(program, with(desk, true));
        REQUIRE_MESSAGE(result.ok, result.error);
        REQUIRE((exists(desk + fleetOf + "/bin/updraft-fleet") && exists(desk + fleetOf + "/version")));

        for (const std::string& newer :
        {
            std::string("/Updraft/window/lib/new.so"), std::string("/Updraft/bin/updraftctl"), fleetOf + "/lib/new.so"
        })
        {
            REQUIRE(writeFile(desk + newer, "from an update"));
        }

        const RunResult gone = Interpreter::uninstall(program, result.installLog, options(desk));

        REQUIRE_MESSAGE(gone.ok, gone.error);
        REQUIRE((!exists(desk + "/Updraft") && !exists(desk + fleetOf)));

        for (int fail = 0; fail < 40; ++fail)
        {
            const std::string sb = computer("fault" + std::to_string(fail), true);
            RunOptions runOptions = with(sb, true);
            runOptions.fault.failAtOp = fail;

            result = Interpreter::run(program, runOptions);

            if (result.ok)
            {
                REQUIRE(fail >= 12);
                break;
            }

            REQUIRE_MESSAGE(result.rolledBack, result.error);
            REQUIRE_MESSAGE((!exists(sb + "/Updraft/bin") && !exists(sb + fleetOf)), fail);
        }
    }
#endif

#ifdef __APPLE__
    // The same for a Mac: the apps come out of their disk images into the Applications folder, and go again.
    void updraftSetupForAMac()
    {
        const OtherPayload other(payload);

        payload = root + "/mac-payload";
        REQUIRE(writeFile(payload + "/agent/bin/updraftd", "#!/bin/sh\nexit 0\n"));
        REQUIRE(writeFile(payload + "/agent/lib/a.dylib", "a"));
        std::filesystem::permissions(payload + "/agent/bin/updraftd", std::filesystem::perms::owner_all);

        std::string why = ::updraft::test::MacAppImage::make("Updraft.app", "com.updraft.agent-ui", "9.8.7",
                                                             payload + "/updraft.dmg");

        REQUIRE_MESSAGE(why.empty(), why);
        why = ::updraft::test::MacAppImage::make("Updraft Fleet.app", "com.updraft.fleet", "9.8.7",
                                                 payload + "/updraft-fleet.dmg");
        REQUIRE_MESSAGE(why.empty(), why);

        const Program program = compileFor("macos-arm64", &why, INSTALLER_DIR "/updraft-setup-mac.uds.in");

        REQUIRE_MESSAGE(!program.sections.empty(), why);

        const auto with = [&](const std::string& sb, bool fleet)
        {
            RunOptions chosen = options(sb);
            chosen.selectionGiven = true;
            chosen.selectedSections = { "SEC_CORE" };

            if (fleet)
            {
                chosen.selectedSections.push_back("SEC_FLEET");
            }

            return chosen;
        };

        const auto apps = [](const std::string& sb)
        {
            std::vector<std::string> found;

            for (const auto& entry : std::filesystem::recursive_directory_iterator(sb))
            {
                if (entry.path().extension() == ".app")
                {
                    found.push_back(entry.path().filename().string());
                }
            }

            std::ranges::sort(found);
            return ::updraft::base::Text::join(found, ",");
        };

        RunResult result = Interpreter::run(program, with(root + "/mac-one", false));

        REQUIRE_MESSAGE(result.ok, result.error);
        UPDRAFT_COMPARE(apps(root + "/mac-one"), std::string("Updraft.app"));

        const std::string both = root + "/mac-both";

        result = Interpreter::run(program, with(both, true));
        REQUIRE_MESSAGE(result.ok, result.error);
        UPDRAFT_COMPARE(apps(both), std::string("Updraft Fleet.app,Updraft.app"));
        REQUIRE(::updraft::test::FileInfo::exists(both + "/Updraft/bin/updraftd"));
        REQUIRE(writeFile(both + "/Updraft/lib/new.dylib", "from an update"));

        const RunResult gone = Interpreter::uninstall(program, result.installLog, options(both));

        REQUIRE_MESSAGE(gone.ok, gone.error);
        UPDRAFT_COMPARE(apps(both), std::string());
        REQUIRE(!::updraft::test::FileInfo::exists(both + "/Updraft"));

        for (int fail = 0; fail < 40; ++fail)
        {
            const std::string sb = root + "/mac-fault" + std::to_string(fail);
            RunOptions runOptions = with(sb, true);
            runOptions.fault.failAtOp = fail;

            result = Interpreter::run(program, runOptions);

            if (result.ok)
            {
                REQUIRE(fail >= 5);
                break;
            }

            REQUIRE_MESSAGE(result.rolledBack, result.error);
            REQUIRE_MESSAGE((!std::filesystem::exists(sb) || apps(sb).empty()), fail);
        }
    }
#endif

    // While the agent updates itself, updraft-swap starts the service: once everything is in place, and only then.
    void anUpdateByTheAgentLeavesTheServiceStopped()
    {
        const Program program = compileFor("windows-x64");

        const auto steps = [&](const char* mode)
        {
            RunOptions runOptions = options(root + "/mode-" + mode);
            runOptions.mode = mode;
            const RunResult result = Interpreter::run(program, runOptions);

            REQUIRE_MESSAGE(result.ok, result.error);
            return result.opsExecuted;
        };

        UPDRAFT_COMPARE(steps("install") - steps("upgrade"), 1);
    }

    void windowsInstallRegistersEverythingAndUninstallsCleanly()
    {
        const std::string sb = root + "/Program Files"; // a space, as on a real machine: commands must quote paths
        const Program program = compileFor("windows-x64");

        REQUIRE(!program.sections.empty());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(readAll(INSTALLER_TEMPLATE), "RequestExecutionLevel admin"),
                        "installing a service and HKLM keys needs admin");

        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/Updraft/bin/updraftd.exe"));
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/Updraft/etc/agent.json.sample"));

        std::string err;
        const auto reg = openRegistry(sb + "/sys", &err);

        REQUIRE(reg);

        RegValue value;

        REQUIRE(reg->get("HKLM\\Software\\Updraft", "Version", &value));
        UPDRAFT_COMPARE(value.data, std::string("9.8.7"));
        REQUIRE(reg->get("HKLM\\Software\\Updraft", "InstallDir", &value));
        REQUIRE(
            reg->get("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updraft", "DisplayName", &value));
        UPDRAFT_COMPARE(value.data, std::string("Updraft"));
        REQUIRE(reg->get("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updraft", "UninstallString",
                         &value));

        const bool quotedSilent =
            data(value).starts_with('"') && data(value).ends_with(" /S") &&
            ::updraft::base::Text::contains(data(value), "updraft-setup-static.exe\" --uninstall \"");

        REQUIRE_MESSAGE(quotedSilent, value.data.c_str());
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent", "ImagePath", &value));

        // the program quoted, as its path has a space; the config path quoted too
        REQUIRE_MESSAGE(data(value).starts_with('"'), value.data.c_str());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(data(value), "updraftd.exe\" --service --config \""),
                        value.data.c_str());
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent", "Start", &value));
        UPDRAFT_COMPARE(value.data, std::string("2")); // automatic
        REQUIRE(reg->get("HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "Path", &value));
        UPDRAFT_COMPARE(value.type, std::string("expand"));
        REQUIRE_MESSAGE((::updraft::base::Text::contains(data(value), "Updraft") && data(value).ends_with("bin")),
                        value.data.c_str());
        REQUIRE_MESSAGE(!reg->get("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", "Updraft", &value),
                        "autostart is an opt-in component");
        REQUIRE(::updraft::test::FileInfo::exists(sb + "/programdata/Updraft/agent.json")); // the sandbox's ProgramData

        // uninstall removes the files, registry keys, shortcut and the service, and leaves the user's agent config
        // alone
        const RunResult un = Interpreter::uninstall(program, result.installLog, options(sb));

        REQUIRE_MESSAGE(un.ok, (un.error).c_str());

        std::string err2;
        const auto reg2 = openRegistry(sb + "/sys", &err2);

        REQUIRE(!reg2->keyExists("HKLM\\Software\\Updraft"));

        RegValue pathAfter;

        REQUIRE_MESSAGE(
            (!reg2->get("HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", "Path", &pathAfter) ||
             !::updraft::base::Text::contains(data(pathAfter), "Updraft")),
            "PATH entry must be removed on uninstall");
        REQUIRE(!reg2->keyExists("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent"));
        REQUIRE(!reg2->keyExists("HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\updraft"));
        REQUIRE(!::updraft::test::FileInfo::exists(sb + "/Updraft/bin/updraft.exe"));
    }

    void failureAnywhereRollsTheWholeInstallBack()
    {
        const Program program = compileFor("windows-x64");

        REQUIRE(!program.sections.empty());

        int failures = 0;

        for (int fail = 0; fail < 40; ++fail)
        {
            const std::string sb = root + ::updraft::base::Text::qtArg(std::string("/wf%1"), std::to_string(fail));
            RunOptions runOptions = options(sb);
            runOptions.fault.failAtOp = fail;
            const RunResult result = Interpreter::run(program, runOptions);

            if (result.ok)
            {
                break;
            }

            ++failures;
            REQUIRE_MESSAGE(
                result.rolledBack,
                (::updraft::base::Text::qtArg(
                     ::updraft::base::Text::qtArg(std::string("fail=%1: %2"), std::to_string(fail)), result.error))
                    .c_str());

            std::string err;
            const auto reg = openRegistry(sb + "/sys", &err);

            REQUIRE(reg);
            REQUIRE_MESSAGE((!reg->keyExists("HKLM\\Software\\Updraft") &&
                             !reg->keyExists("HKLM\\SYSTEM\\CurrentControlSet\\Services\\UpdraftAgent")),
                            (::updraft::base::Text::qtArg(std::string("registry not restored after failure at op %1"),
                                                          std::to_string(fail)))
                                .c_str());
            REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(sb + "/Updraft/bin/updraft.exe"), "files must be gone");
        }

        REQUIRE_MESSAGE(failures >= 8, (std::to_string(failures)).c_str());
    }

    void existingAgentConfigIsKept()
    {
        const std::string sb = root + "/keep";
        const Program program = compileFor("windows-x64");

        // a sandbox's %ProgramData% is its own programdata folder
        REQUIRE(writeFile(sb + "/programdata/Updraft/agent.json", "{\"operator\":\"edited\"}"));

        const RunResult result = Interpreter::run(program, options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        UPDRAFT_COMPARE(readAll(sb + "/programdata/Updraft/agent.json"), std::string("{\"operator\":\"edited\"}"));
    }

    void foreignStateDirectoryAndConfigAreNotTrusted()
    {
#ifndef _WIN32
        // "another user" created ProgramData\Updraft first: open to everyone, with a config and a planted cache file
        const std::string sb = root + "/squat";
        const std::string pd = sb + "/programdata/Updraft";

        REQUIRE(writeFile(pd + "/agent.json", "{\"health_check\":[\"/tmp/evil\"]}"));
        REQUIRE(writeFile(pd + "/cache/acme-1.0.0-windows-x64.upkg.part", "planted"));
        ::updraft::test::File::setPermissions(pd, ::updraft::test::File::Permissions(0x7777));
        ::updraft::test::File::setPermissions(pd + "/agent.json", ::updraft::test::File::Permissions(0x6666));
        ::updraft::test::File::setPermissions(pd + "/cache/acme-1.0.0-windows-x64.upkg.part",
                                              ::updraft::test::File::Permissions(0x6666));

        const RunResult result = Interpreter::run(compileFor("windows-x64"), options(sb));

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());
        UPDRAFT_COMPARE(readAll(pd + "/agent.json"), std::string("{\"scope\":\"system\"}")); // fresh from the sample
        UPDRAFT_COMPARE(::updraft::test::FileInfo(pd).permissions() &
                            (::updraft::test::File::WriteGroup | ::updraft::test::File::WriteOther |
                             ::updraft::test::File::ReadOther),
                        ::updraft::test::File::Permissions());
        UPDRAFT_COMPARE(::updraft::test::FileInfo(pd + "/agent.json").permissions() &
                            (::updraft::test::File::ReadGroup | ::updraft::test::File::ReadOther),
                        ::updraft::test::File::Permissions());
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(pd + "/cache/acme-1.0.0-windows-x64.upkg.part"),
                        "planted files must leave the state directory");

        std::vector<std::string> aside =
            ::updraft::test::Dir(sb + "/programdata").entryList({ "Updraft.quarantine-*" }, ::updraft::test::Dir::Dirs);

        UPDRAFT_COMPARE(aside.size(), 1); // kept for the operator, not deleted
        UPDRAFT_COMPARE(::updraft::test::Dir(sb + "/programdata/" + aside.front())
                            .entryList({ "agent.json.untrusted-*" }, ::updraft::test::Dir::Files)
                            .size(),
                        1);
#endif
    }

    void cmakeFlagGuards()
    {
        // The installer target is opt-in and refuses to configure on non-Windows hosts or without the Windows backends.
        ::updraft::test::TempDir bd;
        ::updraft::test::Process p;

        p.start(CMAKE_COMMAND_PATH,
        {
            "-S", SOURCE_ROOT, "-B", bd.path(), "-G", "Ninja", "-DUPDRAFT_WINDOWS_INSTALLER=ON",
            "-DUPDRAFT_BUILD_TESTS=OFF"
        });
        REQUIRE(p.waitForFinished(120000));

        const std::string out = std::string(p.readAllStandardOutput() + p.readAllStandardError());

#ifdef _WIN32
        REQUIRE_MESSAGE(out.find("UPDRAFT_WINDOWS_SUPPORT=ON") != std::string::npos,
                        (out).c_str()); // flag set without the backends
#else
        REQUIRE_MESSAGE((p.exitCode() != 0 && ::updraft::base::Text::contains(out, "UPDRAFT_WINDOWS_INSTALLER") &&
                         ::updraft::base::Text::contains(out, "Windows")),
                        (out).c_str()); // (CMake re-wraps long messages: match words, not phrases)
#endif
    }
};

UPDRAFT_CASE(TstInstaller, scriptCompilesForEveryPlatform)
UPDRAFT_CASE(TstInstaller, refusesToInstallOverAnMsi)
UPDRAFT_CASE(TstInstaller, theAgentsOwnPackageHoldsProgramsOnly)
UPDRAFT_CASE(TstInstaller, theOtherProgramsForLinux)
UPDRAFT_CASE(TstInstaller, anUpdateByTheAgentLeavesTheServiceStopped)
UPDRAFT_CASE(TstInstaller, fleetServerInstallsAsLocalService)
UPDRAFT_CASE(TstInstaller, fleetConsoleInstallsAndUninstalls)
UPDRAFT_CASE(TstInstaller, fleetConsoleNeedsADesktop)
UPDRAFT_CASE(TstInstaller, windowsInstallRegistersEverythingAndUninstallsCleanly)
#ifndef _WIN32
UPDRAFT_CASE(TstInstaller, updraftSetupForLinux)
#endif
#ifdef __APPLE__
UPDRAFT_CASE(TstInstaller, updraftSetupForAMac)
#endif
UPDRAFT_CASE(TstInstaller, failureAnywhereRollsTheWholeInstallBack)
UPDRAFT_CASE(TstInstaller, existingAgentConfigIsKept)
UPDRAFT_CASE(TstInstaller, foreignStateDirectoryAndConfigAreNotTrusted)
UPDRAFT_CASE(TstInstaller, cmakeFlagGuards)
