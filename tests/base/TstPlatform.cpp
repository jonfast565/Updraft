// Where things are on this system: a program started with another environment has to find the same folders.
#include "support/Env.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/AppFolders.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Platform.h"

#include <map>
#include <string>
#ifndef _WIN32
#include <unistd.h>
#endif

using updraft::base::AppFolders;
using updraft::base::AppPaths;
using updraft::base::Os;
using updraft::base::Platform;
using updraft::test::Env;

class TstPlatform
{
    // Puts a variable back as it was.
    class Kept
    {
    public:
        explicit Kept(std::string name)
            : m_name(std::move(name)),
              m_was(Env::get(m_name)),
              m_set(Env::isSet(m_name))
        {}

        ~Kept() { m_set ? Env::set(m_name, m_was) : Env::unset(m_name); }

        Kept(const Kept&) = delete;
        Kept& operator=(const Kept&) = delete;

    private:
        std::string m_name;
        std::string m_was;
        bool m_set;
    };

public:
    void homeAndTempFollowTheEnvironment()
    {
#ifndef _WIN32
        const Kept home("HOME");
        const Kept temp("TMPDIR");

        for (const auto& [set, want] :
        {
            std::pair{ "/Users/a", "/Users/a" },
            std::pair{ "/home/b/", "/home/b" },
            std::pair{ "/x//y/./z/../w", "/x/y/w" },
            std::pair{ "/", "/" }
        })
        {
            Env::set("HOME", set);
            UPDRAFT_COMPARE(Platform::homeDir(), std::string(want));
        }

        for (const auto& [set, want] :
        {
            std::pair{ "/usr/share/", "/usr/share" },
            std::pair{ "/tmp", "/tmp" },
            std::pair{ "/no-such//b/../c/", "/no-such/c" },
            std::pair{ "/", "/" }
        })
        {
            Env::set("TMPDIR", set);
            UPDRAFT_COMPARE(Platform::tempDir(), std::string(want));
        }

        Env::unset("TMPDIR");
#ifdef __APPLE__
        REQUIRE_MESSAGE(Platform::tempDir().starts_with("/var/folders/"), Platform::tempDir()); // the user's own
#else
        UPDRAFT_COMPARE(Platform::tempDir(), std::string("/tmp"));
#endif
#endif
        REQUIRE((!Platform::homeDir().empty() && !Platform::tempDir().empty()));
    }

    // The fleet knows a machine by it: another value makes every machine a new one.
    void theMachinesNameInReportsIsAHashOfItsId()
    {
        const std::string raw = Platform::rawMachineId().empty() ? Platform::hostName() : Platform::rawMachineId();

        UPDRAFT_COMPARE(Platform::machineId(), updraft::base::Crypto::sha256Hex(raw).substr(0, 32));
        REQUIRE(!Platform::hostName().empty());
        REQUIRE(!Platform::localeName().empty());
        REQUIRE(Platform::currentPlatformId().ends_with(Platform::archName(Platform::currentArch())));
    }

    // Every system's folders are worked out here, on any system.
    void eachSystemHasItsOwnFolders()
    {
        struct Row
        {
            Os os;
            const char* state;
            const char* cache;
            const char* logs;
            const char* config;
            const char* socket;
            const char* userState;
            const char* userCache;
            const char* userConfig;
            const char* userSocket;
        };

        static constexpr Row kRows[] =
        {
            {
                Os::MacOS,
                "/Library/Application Support/Updraft",
                "/Library/Application Support/Updraft/cache",
                "/Library/Logs/Updraft",
                "/Library/Application Support/Updraft/agent.json",
                "/var/run/updraft.sock",
                "/account/Library/Application Support/Updraft",
                "/account/Library/Caches",
                "/account/Library/Application Support/Updraft/agent.json",
                "/account/Library/Application Support/Updraft/updraft.sock"
            },
            {
                Os::Linux,
                "/var/lib/updraft",
                "/var/cache/updraft",
                "/var/log/updraft",
                "/etc/updraft/agent.json",
                "/run/updraft.sock",
                "/home/a/.local/share/Updraft",
                "/home/a/.cache",
                "/xdg/config/Updraft/agent.json",
                "/run/user/501/updraft.sock"
            },
            {
                Os::Haiku,
                "/boot/system/var/updraft",
                "/boot/system/cache/updraft",
                "/boot/system/var/log/updraft",
                "/boot/system/settings/updraft/agent.json",
                "/boot/system/var/updraft/updraft.sock",
                "/home/a/config/settings/Updraft",
                "/home/a/config/cache",
                "/home/a/config/settings/Updraft/agent.json",
                "/home/a/config/settings/Updraft/updraft.sock"
            },
            {
                Os::Windows,
                "D:/Data/Updraft",
                "D:/Data/Updraft/cache",
                "D:/Data/Updraft/logs",
                "D:/Data/Updraft/agent.json",
                "updraft-system",
                "C:/Users/a/AppData/Local/Updraft",
                "C:/Users/a/AppData/Local/cache",
                "C:/Users/a/AppData/Local/Updraft/agent.json",
                "updraft-user-a"
            }
        };

        const std::map<std::string, std::string> set
        {
            {
                "HOME",
                "/home/a"
            },
            {
                "XDG_CONFIG_HOME",
                "/xdg/config"
            },
            {
                "XDG_CACHE_HOME",
                "not/absolute"
            },
            {
                "ProgramData",
                R"(D:\Data)"
            },
            {
                "LOCALAPPDATA",
                R"(C:\Users\a\AppData\Local)"
            },
            {
                "USERNAME",
                "a"
            }
        };

        const auto variable = [&set](const std::string& name)
        {
            const auto found = set.find(name);

            return found == set.end() ? std::string() : found->second;
        };

        const auto isFolder = [](const std::string& path)
        {
            return path == "/run/user/501";
        };

        for (const Row& row : kRows)
        {
            const auto folders = AppFolders::forSystem(row.os, { variable, "/account", 501, isFolder });

            UPDRAFT_COMPARE(folders->systemState(), std::string(row.state));
            UPDRAFT_COMPARE(folders->systemCache(), std::string(row.cache));
            UPDRAFT_COMPARE(folders->systemLogs(), std::string(row.logs));
            UPDRAFT_COMPARE(folders->systemConfig(), std::string(row.config));
            UPDRAFT_COMPARE(folders->systemSocket(), std::string(row.socket));
            UPDRAFT_COMPARE(folders->userState(), std::string(row.userState));
            UPDRAFT_COMPARE(folders->userCache(), std::string(row.userCache));
            UPDRAFT_COMPARE(folders->userConfig(), std::string(row.userConfig));
            UPDRAFT_COMPARE(folders->userSocket(), std::string(row.userSocket));
        }
    }

    // Without $HOME and without a folder in /run.
    void foldersOfAnAccountWithoutAnEnvironment()
    {
        const auto nothing = [](const std::string&)
        {
            return std::string();
        };

        const auto noFolder = [](const std::string&)
        {
            return false;
        };

        const auto folders = AppFolders::forSystem(Os::Linux, { nothing, "/srv/agent", 7, noFolder });
        const auto lost = AppFolders::forSystem(Os::Linux, { nothing, {}, 7, noFolder });

        UPDRAFT_COMPARE(folders->userSocket(), std::string("/srv/agent/.local/share/Updraft/updraft.sock"));
        UPDRAFT_COMPARE(lost->userConfig(), std::string("//.config/Updraft/agent.json"));
    }

    void foldersOfASystemAgentAndOfAPersons()
    {
        constexpr auto kSystem = AppPaths::Scope::System;
        constexpr auto kUser = AppPaths::Scope::User;
        const std::string user = AppPaths::stateDir(kUser);

        UPDRAFT_COMPARE(AppPaths::databaseFile(kUser), user + "/state.db");
        UPDRAFT_COMPARE(AppPaths::logDir(kUser), user + "/logs");
        REQUIRE((user.ends_with("/Updraft") && AppPaths::cacheDir(kUser).ends_with("/Updraft")));

#ifdef __APPLE__
        const std::string system = "/Library/Application Support/Updraft";

        UPDRAFT_COMPARE(AppPaths::stateDir(kSystem), system);
        UPDRAFT_COMPARE(AppPaths::cacheDir(kSystem), system + "/cache");
        UPDRAFT_COMPARE(AppPaths::logDir(kSystem), std::string("/Library/Logs/Updraft"));
        UPDRAFT_COMPARE(AppPaths::ipcSocketName(kSystem), std::string("/var/run/updraft.sock"));
        UPDRAFT_COMPARE(AppPaths::ipcSocketName(kUser), user + "/updraft.sock");
        REQUIRE(AppPaths::cacheDir(kUser).ends_with("/Library/Caches/Updraft"));

        const Kept home("HOME"); // a service started with another HOME still finds its files

        Env::set("HOME", "/nonexistent-home");
        UPDRAFT_COMPARE(AppPaths::stateDir(kUser), user);
#elif defined(__linux__)
        UPDRAFT_COMPARE(AppPaths::stateDir(kSystem), std::string("/var/lib/updraft"));
        UPDRAFT_COMPARE(AppPaths::cacheDir(kSystem), std::string("/var/cache/updraft"));
        UPDRAFT_COMPARE(AppPaths::logDir(kSystem), std::string("/var/log/updraft"));
        UPDRAFT_COMPARE(AppPaths::ipcSocketName(kSystem), std::string("/run/updraft.sock"));
#elif defined(_WIN32)
        UPDRAFT_COMPARE(AppPaths::ipcSocketName(kSystem), std::string("updraft-system"));
        UPDRAFT_COMPARE(AppPaths::cacheDir(kSystem), AppPaths::stateDir(kSystem) + "/cache");
        UPDRAFT_COMPARE(AppPaths::logDir(kSystem), AppPaths::stateDir(kSystem) + "/logs");
#endif
    }

    // The socket goes into a folder of the person's own, never to a name in /tmp that somebody else can take first.
    void theSocketOfAPerson()
    {
#ifdef __linux__
        const Kept runtime("XDG_RUNTIME_DIR");
        const updraft::test::TempDir dir; // private to this user, as it has to be

        Env::set("XDG_RUNTIME_DIR", dir.path());
        UPDRAFT_COMPARE(AppPaths::ipcSocketName(AppPaths::Scope::User), dir.path() + "/updraft.sock");
        Env::unset("XDG_RUNTIME_DIR");

        const std::string run = "/run/user/" + std::to_string(::getuid());
        const std::string name = AppPaths::ipcSocketName(AppPaths::Scope::User);

        REQUIRE_MESSAGE(
            (name == run + "/updraft.sock" || name == AppPaths::stateDir(AppPaths::Scope::User) + "/updraft.sock"),
            name);
#endif
    }
};

UPDRAFT_CASE(TstPlatform, homeAndTempFollowTheEnvironment)
UPDRAFT_CASE(TstPlatform, theMachinesNameInReportsIsAHashOfItsId)
UPDRAFT_CASE(TstPlatform, foldersOfASystemAgentAndOfAPersons)
UPDRAFT_CASE(TstPlatform, eachSystemHasItsOwnFolders)
UPDRAFT_CASE(TstPlatform, foldersOfAnAccountWithoutAnEnvironment)
UPDRAFT_CASE(TstPlatform, theSocketOfAPerson)
