#include "support/Test.h"
#include "updraft/base/PathBuilder.h"

#include <string>
#include <vector>

using updraft::base::PathBuilder;
using updraft::base::PathStyle;

class TstBasePathBuilder
{
    struct Sample
    {
        PathStyle style;
        std::string top;
        std::string folder;
        std::string file;
        std::string script;
    };

    // The same file, "Apps/My Tool/read.me", on each system.
    static std::vector<Sample> samples()
    {
        return
        {
            { PathStyle::Posix, "/", "/Apps/My Tool", "/Apps/My Tool/read.me", "/Apps/My Tool/read.me" },
            {
                PathStyle::Windows, "C:", "C:\\Apps\\My Tool", "C:\\Apps\\My Tool\\read.me", "C:/Apps/My Tool/read.me"
            },
            {
                PathStyle::Classic, "Macintosh HD", "Macintosh HD:Apps:My Tool", "Macintosh HD:Apps:My Tool:read.me",
                "/Macintosh HD/Apps/My Tool/read.me"
            },
            {
                PathStyle::RiscOs, "SDFS::RISCOSpi.$", "SDFS::RISCOSpi.$.Apps.My\xA0Tool",
                "SDFS::RISCOSpi.$.Apps.My\xA0Tool.read/me", "/SDFS::RISCOSpi.$/Apps/My Tool/read.me"
            }
        };
    }

    static bool absolute(PathStyle style, const char* path) { return PathBuilder::of(style).absolute(path); }

    static bool named(PathStyle style, const std::string& name)
    {
        return PathBuilder::of(style).problemOf(name).empty();
    }

public:
    void buildsAndTakesApart()
    {
        for (const Sample& s : samples())
        {
            const PathBuilder& paths = PathBuilder::of(s.style);

            REQUIRE(paths.style() == s.style);
            UPDRAFT_COMPARE(paths.build(s.top, { "Apps", "My Tool", "read.me" }), s.file);
            UPDRAFT_COMPARE(paths.join(s.folder, "read.me"), s.file);
            UPDRAFT_COMPARE(paths.folderOf(s.file), s.folder);
            UPDRAFT_COMPARE(paths.nameOf(s.file), std::string("read.me"));
            UPDRAFT_COMPARE(paths.nameOf(s.folder), std::string("My Tool"));
            REQUIRE((paths.absolute(s.file) && paths.absolute(s.folder)));
        }
    }

    void scriptsWriteThemOneWay()
    {
        for (const Sample& s : samples())
        {
            const PathBuilder& paths = PathBuilder::of(s.style);

            UPDRAFT_COMPARE(paths.toScript(paths.fromScript(s.script)), s.script);
        }

        // Scripts are UTF-8, where the hard space has two bytes.
        UPDRAFT_COMPARE(PathBuilder::of(PathStyle::RiscOs).fromScript("/SDFS::RISCOSpi.$/My Tool/read.me"),
                        std::string("SDFS::RISCOSpi.$.My\xC2\xA0Tool.read/me"));
        UPDRAFT_COMPARE(PathBuilder::of(PathStyle::Windows).fromScript("C:/a/b.txt"), std::string("C:\\a\\b.txt"));
        UPDRAFT_COMPARE(PathBuilder::of(PathStyle::Classic).fromScript("/Disk/a/b"), std::string("Disk:a:b"));
    }

    void everySystemHasOne()
    {
        const std::vector<std::pair<std::string, PathStyle>> all =
        {
            {
                "linux-x64",
                PathStyle::Posix
            },
            {
                "linux-arm64",
                PathStyle::Posix
            },
            {
                "macos-arm64",
                PathStyle::Posix
            },
            {
                "macosx-ppc",
                PathStyle::Posix
            },
            {
                "haiku-x64",
                PathStyle::Posix
            },
            {
                "windows-x64",
                PathStyle::Windows
            },
            {
                "windowsnt-x86",
                PathStyle::Windows
            },
            {
                "windows9x-x86",
                PathStyle::Windows
            },
            {
                "macos9-ppc",
                PathStyle::Classic
            },
            {
                "macos9-m68k",
                PathStyle::Classic
            },
            {
                "riscos-arm",
                PathStyle::RiscOs
            }
        };

        for (const auto& [platform, style] : all)
        {
            const PathBuilder* paths = PathBuilder::forPlatform(platform);

            REQUIRE_MESSAGE((paths && paths->style() == style), platform);
            REQUIRE(PathBuilder::named(paths->name()) == paths);
        }

        REQUIRE(
            (!PathBuilder::forPlatform("amiga-m68k") && !PathBuilder::forPlatform("") && !PathBuilder::named("dos")));
    }

    void fullPathsOfRiscOs()
    {
        const PathBuilder& paths = PathBuilder::of(PathStyle::RiscOs);

        for (const char* good :
        {
            "SDFS::RISCOSpi.$.Apps", "ADFS::4.$", "Resources:$.Apps", "Net#fs::Disc.$.a/txt",
            "ADFS::HardDisc4.$.!Boot.Choices", "SDFS::Pi.$.Logs.*/log"
        })
        {
            REQUIRE_MESSAGE(absolute(PathStyle::RiscOs, good), good);
        }

        for (const char* bad :
             {
                 "", "$", "$.Apps", "Apps.a", "/a/b", ":4.$.a", "SDFS::.$.a", "SDFS::Pi.a", "SDFS::Pi.$a",
                 "SDFS::Pi.$..a", "SDFS::Pi.$.", "SDFS::Pi.$.a.^", "SDFS::Pi.$.@", "SDFS::Pi.$.a.$.b",
                 "SDFS::Pi.$.<Obey$Dir>", "SDFS::Pi.$.a b", "SDFS::Pi/x.$.a", "C:\\a"
             })
        {
            REQUIRE_MESSAGE(!absolute(PathStyle::RiscOs, bad), bad);
        }

        UPDRAFT_COMPARE(paths.folderOf("SDFS::Pi.$.a"), std::string("SDFS::Pi.$"));
        UPDRAFT_COMPARE(paths.folderOf("SDFS::Pi.$"), std::string());
        UPDRAFT_COMPARE(paths.nameOf("SDFS::Pi.$"), std::string());
        UPDRAFT_COMPARE(paths.nameOf("config/jsn"), std::string("config.jsn"));
    }

    void topsOfTheOthers()
    {
        UPDRAFT_COMPARE(PathBuilder::of(PathStyle::Posix).folderOf("/a"), std::string("/"));
        UPDRAFT_COMPARE(PathBuilder::of(PathStyle::Windows).folderOf("C:\\a"), std::string("C:\\"));
        UPDRAFT_COMPARE(PathBuilder::of(PathStyle::Classic).folderOf("Disk:a"), std::string("Disk"));
        UPDRAFT_COMPARE(PathBuilder::of(PathStyle::Windows).build("\\\\server", { "share" }),
                        std::string("\\\\server\\share"));
        REQUIRE((!absolute(PathStyle::Posix, "/a/../b") && !absolute(PathStyle::Windows, "C:\\a\\..\\b") &&
                 !absolute(PathStyle::Classic, "Disk::a") && !absolute(PathStyle::Classic, "Disk:a:..")));
    }

    void namesASystemRefuses()
    {
        const std::string longName(256, 'a');
        for (const Sample& s : samples())
        {
            REQUIRE((named(s.style, "read.me") && !named(s.style, longName)));
        }

        for (const char* bad :
        {
            "", "a^b", "a$", "a#b", "a*b", "a:b", "a/b", "a|b", "<a>", "a%b", "a@b",
            "a\xA0"
            "b"
        })
        {
            REQUIRE_MESSAGE(!named(PathStyle::RiscOs, bad), bad);
        }

        for (const char* bad : { "", "nul", "COM1.txt", "a.", "a ", " a", "a?", "\x01" })
        {
            REQUIRE_MESSAGE(!named(PathStyle::Windows, bad), bad);
        }

        REQUIRE(
            (!named(PathStyle::Posix, "a/b") && !named(PathStyle::Posix, "..") && !named(PathStyle::Classic, "a:b")));
        REQUIRE((named(PathStyle::RiscOs, "!Boot") && named(PathStyle::Windows, "com10.txt")));
        REQUIRE((named(PathStyle::Classic, std::string(31, 'a')) && !named(PathStyle::Classic, std::string(32, 'a'))));
    }
};

UPDRAFT_CASE(TstBasePathBuilder, buildsAndTakesApart)
UPDRAFT_CASE(TstBasePathBuilder, scriptsWriteThemOneWay)
UPDRAFT_CASE(TstBasePathBuilder, everySystemHasOne)
UPDRAFT_CASE(TstBasePathBuilder, fullPathsOfRiscOs)
UPDRAFT_CASE(TstBasePathBuilder, topsOfTheOthers)
UPDRAFT_CASE(TstBasePathBuilder, namesASystemRefuses)
