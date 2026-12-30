#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/PackagedFiles.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/Target.h"

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::uds;
using Change = PackagedFiles::Change;

// Files of the system's packages stay as they are, whatever a script asks for. dpkg-query and rpm are shell scripts
// that answer from a list, as the real ones do.
class TstPackagedFiles
{
    ::updraft::test::TempDir m_dir;
    std::string root;

    void tool(const std::string& name, const std::string& body) const
    {
        const std::string path = root + "/tools/" + name;

        REQUIRE(updraft::test::writeFile(path, "#!/bin/sh\n" + body));
        REQUIRE(Files::setMode(path, 0755));
    }

    void file(const std::string& name, const std::string& text = "theirs") const
    {
        REQUIRE(updraft::test::writeFile(root + "/" + name, text));
    }

    std::string text(const std::string& name) const
    {
        return base::Fs::readFile(root + "/" + name, 4096).value_or("(none)");
    }

    // "pkg: /path" for each path, folders of packages, too
    void dpkg(const std::string& lines) const
    {
        file("status", "Package: x\n");
        file("lines", lines);
        tool("dpkg-query", "echo \"$1\" >> " + root + "/asked\n[ -e " + root +
                               "/broken ] && exit 2\n"
                               "[ \"$1\" = -W ] && { echo ' " +
                               root +
                               "/etc/their.conf 0123'; exit 0; }\n"
                               "shift 2; rc=0\nfor p; do p=$(printf %s \"$p\" | sed 's/\\\\\\(.\\)/\\1/g')\n"
                               "grep -F \": $p\" " +
                               root +
                               "/lines | while read -r l; do "
                               "[ \"${l#*: }\" = \"$p\" ] && echo \"$l\"; done; done\nexit 1\n");
    }

    void rpm(const std::string& lines) const
    {
        REQUIRE(Files::makePath(root + "/rpmdb"));
        file("lines", lines);
        tool("rpm", "echo \"$1\" >> " + root + "/asked\n[ -e " + root +
                        "/broken ] && { echo what; exit 1; }\n"
                        "[ \"$1\" = -q ] && { echo 'cn|" +
                        root + "/etc/their.conf'; echo '|" + root +
                        "/usr/theirs'; exit 0; }\n"
                        "shift 4; for p; do l=$(grep -F \": $p\" " +
                        root +
                        "/lines | while read -r l; do "
                        "[ \"${l#*: }\" = \"$p\" ] && echo \"package ${l%%: *}\"; done)\n"
                        "[ -n \"$l\" ] && echo \"$l\" || echo \"file $p is not owned by any package\"; done\nexit 3\n");
    }

    std::string owned(const std::string& paths) const
    {
        std::string all;

        std::string above;
        for (const std::string& part : base::Text::split(root, '/'))
        {
            above += part.empty() ? "" : "/" + part;
            all += above.empty() ? "" : "base-files: " + above + "\n";
        }

        for (const std::string& path : base::Text::split(paths, ' '))
        {
            all += "their-tool:arm64, other: " + root + "/" + path + "\n";
        }

        return all;
    }

    PackagedFiles checker(const std::string& os = "linux") const
    {
        PackagedFiles::Where where;
        where.tools = { root + "/tools" };
        where.dpkg = root + "/status";
        where.rpm = { root + "/rpmdb" };
        where.haikuHome = root + "/home";

        // the scripts need the system's own tools beside them
        for (const char* name : { "sed", "grep" })
        {
            const std::string link = root + "/tools/" + name;
            if (!Files::existsAny(link))
            {
                Files::makeSymlink(Files::existsAny(std::string("/usr/bin/") + name) ? std::string("/usr/bin/") + name
                                                                                     : std::string("/bin/") + name,
                                   link, nullptr);
            }
        }

        return { os, where };
    }

    RunResult run(const std::string& steps, PackagedFiles* packaged, const InstallLog* uninstall = nullptr)
    {
        CompileOptions compile;
#ifdef __APPLE__
        compile.target = *Target::parse("macos-arm64");
#elif defined(__HAIKU__)
        compile.target = *Target::parse("haiku-x64");
#else
        compile.target = *Target::parse("linux-x64");
#endif
        const auto compiled = compileSource("t.uds",
                                            "Product \"t\"\nName \"t\"\nVersion \"1.0.0\"\nInstallDir \"/unused\"\n"
                                            "Section \"s\"\n" +
                                                steps + "\nSectionEnd\n",
                                            compile);

        REQUIRE(compiled.ok());

        RunOptions options;
        options.system = SystemContext::sandbox(root + "/box");
        options.instDir = root + "/app";
        options.backupDir = root + "/backup";
        options.packaged = packaged;

        return uninstall ? Interpreter::uninstall(*compiled.program, *uninstall, options)
                         : Interpreter::run(*compiled.program, options);
    }

    void refuses(const std::string& step)
    {
        PackagedFiles packaged = checker();
        const RunResult result = run("FileWrite \"$INSTDIR/first.txt\" \"x\"\n" + step, &packaged);

        REQUIRE_MESSAGE(!result.ok, step);
        REQUIRE_MESSAGE(base::Text::contains(result.error, "system package their-tool"), (step + ": " + result.error));
        REQUIRE_MESSAGE(!Files::existsAny(root + "/app/first.txt"), step); // rolled back
        UPDRAFT_COMPARE(text("usr/theirs"), std::string("theirs"));
        UPDRAFT_COMPARE(text("etc/their.conf"), std::string("theirs"));
    }

    void refusesAll()
    {
        file("usr/theirs");
        file("usr/share/doc/a");
        file("etc/their.conf");

        const std::string at = root;

        refuses("FileWrite \"" + at + "/usr/theirs\" \"mine\"");
        refuses("Delete \"" + at + "/usr/theirs\"");
        refuses("Rename \"" + at + "/usr/theirs\" \"" + at + "/usr/moved\"");
        refuses("Chmod \"" + at + "/usr/theirs\" 700");
        refuses("RMDir /r \"" + at + "/usr/share\"");
        refuses("Rename \"" + at + "/usr/share\" \"" + at + "/usr/moved\"");
        refuses("Delete \"" + at + "/etc/their.conf\"");

        PackagedFiles packaged = checker();
        const RunResult result = run("FileWrite \"" + at + "/etc/their.conf\" \"mine\"\nFileWrite \"" + at +
                                         "/usr/mine\" \"mine\"\nDelete \"" + at + "/usr/mine\"",
                                     &packaged);

        REQUIRE_MESSAGE(result.ok, result.error);
        UPDRAFT_COMPARE(text("etc/their.conf"), std::string("mine")); // configuration is for people to change
    }

public:
    void init()
    {
        static int cases = 0;

        root = base::Fs::utf8(std::filesystem::canonical(base::Fs::path(m_dir.path()))) + "/" + std::to_string(++cases);
        REQUIRE(Files::makePath(root + "/tools"));
    }

    void aPackagesFilesStay()
    {
        dpkg(owned("usr etc usr/theirs usr/share usr/share/doc usr/share/doc/a etc/their.conf"));
        refusesAll();
    }

    void rpmsFilesStay()
    {
        rpm("their-tool: " + root + "/usr/theirs\ntheir-tool: " + root + "/usr/share/doc/a\ntheir-tool: " + root +
            "/etc/their.conf\n");
        refusesAll();
    }

    // No answer is no permission; without a package manager there is nobody to ask.
    void anUnknownAnswerRefuses()
    {
        file("usr/theirs");
        REQUIRE(checker().refusal(root + "/usr/theirs", Change::Edit).empty());
        dpkg(owned("usr usr/theirs"));
        file("broken");
        REQUIRE(base::Text::contains(checker().refusal(root + "/usr/theirs", Change::Edit), "cannot tell"));
        REQUIRE(base::Text::contains(checker().folderRefusal(root + "/usr"), "cannot tell"));
        REQUIRE(Files::removeFileOrLink(root + "/broken"));
        REQUIRE(!checker().refusal(root + "/usr/theirs", Change::Edit).empty());
        REQUIRE(PackagedFiles::none().refusal(root + "/usr/theirs", Change::Edit).empty());
        REQUIRE(checker("macos").refusal(root + "/usr/theirs", Change::Edit).empty());
        REQUIRE(Files::removeFileOrLink(root + "/tools/dpkg-query")); // the lists are here, the tool isn't
        REQUIRE(checker().refusal(root + "/usr/theirs", Change::Edit).empty());
    }

    // An update of a big program asks once, not once for each file.
    void aFolderIsAskedAboutOnce()
    {
        dpkg(owned("usr usr/theirs"));
        file("usr/a[1]*");
        file("usr/theirs");

        PackagedFiles packaged = checker();

        for (int i = 0; i < 20; ++i)
        {
            file("app/deep/" + std::to_string(i));
            REQUIRE(packaged.refusal(root + "/app/deep/" + std::to_string(i), Change::Edit).empty());
            REQUIRE(packaged.refusal(root + "/usr/a[1]*", Change::Remove).empty());
        }

        UPDRAFT_COMPARE(text("asked"), std::string("-S\n-S\n"));
        UPDRAFT_COMPARE(packaged.keeper(root + "/usr/theirs", Change::Edit), std::optional<std::string>("their-tool"));
        UPDRAFT_COMPARE(text("asked"), std::string("-S\n-S\n-W\n"));

        // by another way to the same folder
        REQUIRE(Files::makeSymlink(root + "/usr", root + "/bin", nullptr));
        REQUIRE(packaged.keeper(root + "/bin/theirs", Change::Edit).has_value());
    }

    // What a package has brought since the install is left there, and said.
    void uninstallingLeavesIt()
    {
        PackagedFiles nobody = PackagedFiles::none();
        const RunResult installed =
            run("FileWrite \"" + root + "/usr/theirs\" \"mine\"\nFileWrite \"$INSTDIR/mine\" \"x\"", &nobody);

        REQUIRE_MESSAGE(installed.ok, installed.error);
        dpkg(owned("usr usr/theirs"));

        PackagedFiles packaged = checker();

        const InstallLog log
        {
            {
                "file",
                root + "/usr/theirs",
                {},
                {}
            },
            {
                "file",
                root + "/app/mine",
                {},
                {}
            }
        };

        const RunResult gone = run("", &packaged, &log);

        REQUIRE_MESSAGE(gone.ok, gone.error);
        UPDRAFT_COMPARE(text("usr/theirs"), std::string("mine"));
        REQUIRE(!Files::existsAny(root + "/app/mine"));
        REQUIRE(base::Text::contains(base::Text::join(gone.warnings, "\n"), "their-tool"));
    }

    void haikuGoesByPath()
    {
        PackagedFiles haiku = checker("haiku");

        for (const char* path :
             { "/boot/system/bin/ls", "/boot/system", "/boot/system/packages/x.hpkg", "/boot/system/settingsx" })
        {
            REQUIRE_MESSAGE(!haiku.refusal(path, Change::Edit).empty(), path);
        }

        for (const char* path :
        {
            "/boot/system/non-packaged/bin/x", "/boot/system/settings/x", "/boot/apps/x", "/boot/system/var/log/x",
            "/boot/system/cache/x", "/boot/systems"
        })
        {
            REQUIRE_MESSAGE(haiku.refusal(path, Change::Remove).empty(), path);
        }

        REQUIRE(!haiku.refusal(root + "/home/config/apps/x", Change::Edit).empty());
        REQUIRE(haiku.refusal(root + "/home/config/settings/x", Change::Edit).empty());
        REQUIRE(!haiku.folderRefusal(root + "/home").empty()); // it has packages' files in it
        REQUIRE(haiku.folderRefusal(root + "/home/config/non-packaged/apps").empty());
    }

    void answersAreRead()
    {
        using Map = std::map<std::string, std::string>;
        using Set = std::set<std::string>;

        REQUIRE(
            PackagedFiles::readDpkg("diversion by dash from: /bin/sh\ndiversion by dash to: /bin/sh.distrib\n"
                                    "local diversion from: /x\ndash: /bin/sh\nlibc6:arm64, libc6:i386: /a b: /c\n") ==
            Map{ { "/bin/sh", "dash" }, { "/a b: /c", "libc6" } });
        REQUIRE(PackagedFiles::readDpkg("") == Map{});
        REQUIRE((!PackagedFiles::readDpkg("what") && !PackagedFiles::readDpkg(": /x")));
        REQUIRE(PackagedFiles::readRpm(
                    "file /x is not owned by any package\nerror: file /y: No such file or directory\n") ==
                std::string());
        REQUIRE(PackagedFiles::readRpm("file /x is not owned by any package\npackage curl\npackage tree\n") == "curl");
        REQUIRE((!PackagedFiles::readRpm("package ") && !PackagedFiles::readRpm("error: rpmdb damaged")));
        REQUIRE(PackagedFiles::readConffiles("\n /etc/a b 0123\n /etc/old 0123 obsolete\nx\n") ==
                Set{ "/etc/a b", "/etc/old" });
        REQUIRE(PackagedFiles::readRpmConfig("cn|/etc/a\n|/usr/c\nd|/usr/d\n") == Set{ "/etc/a" });
        UPDRAFT_COMPARE(PackagedFiles::escaped("/usr/bin/[a*?\\"), std::string("/usr/bin/\\[a\\*\\?\\\\"));
    }
};

UPDRAFT_CASE(TstPackagedFiles, answersAreRead)
#ifndef _WIN32
// Windows puts a drive before such paths
UPDRAFT_CASE(TstPackagedFiles, haikuGoesByPath)
UPDRAFT_CASE(TstPackagedFiles, aPackagesFilesStay)
UPDRAFT_CASE(TstPackagedFiles, rpmsFilesStay)
UPDRAFT_CASE(TstPackagedFiles, anUnknownAnswerRefuses)
UPDRAFT_CASE(TstPackagedFiles, aFolderIsAskedAboutOnce)
UPDRAFT_CASE(TstPackagedFiles, uninstallingLeavesIt)
#endif
