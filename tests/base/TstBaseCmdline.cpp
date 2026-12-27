#include "support/Test.h"
#include "updraft/base/CommandLine.h"

using updraft::base::CommandLine;

class TstBaseCmdline
{
    static CommandLine make()
    {
        CommandLine c("tool", "A tool");
        c.add({ "port", "port", "Port.", "8444" })
            .add({ "verbose", "", "Talk more.", "" })
            .add({ "name", "text", "A name.", "" });
        return c;
    }

    static bool run(CommandLine& c, std::vector<const char*> args, std::string* err)
    {
        args.insert(args.begin(), "tool");
        return c.parse(int(args.size()), args.data(), err);
    }

public:
    void parsesValuesFlagsAndDefaults()
    {
        CommandLine c = make();
        std::string err;
        REQUIRE(run(c, { "--port", "0", "--verbose", "--name=a=b" }, &err));
        UPDRAFT_COMPARE(c.value("port"), std::string("0"));
        REQUIRE(c.isSet("verbose"));
        UPDRAFT_COMPARE(c.value("name"), std::string("a=b"));
        CommandLine d = make();
        REQUIRE(run(d, {}, &err));
        UPDRAFT_COMPARE(d.value("port"), std::string("8444"));
        REQUIRE((!d.isSet("port") && !d.isSet("verbose")));
        UPDRAFT_COMPARE(d.value("name"), std::string());
        REQUIRE(run(d, { "--name", "--port" }, &err)); // a value may look like an option
        UPDRAFT_COMPARE(d.value("name"), std::string("--port"));
    }

    void refusesWhole()
    {
        const std::vector<std::vector<const char*>> bad =
        {
            { "--nope" },
            { "--port" },
            { "--verbose=1" },
            { "stray" },
            { "-p", "1" },
            { "--port", "1", "--port=2" },
            { "--", "x" },
            { "--=x" }
        };

        for (const auto& args : bad)
        {
            CommandLine c = make();
            std::string err;
            REQUIRE(!run(c, args, &err));
            REQUIRE(!err.empty());
        }
    }

    void help()
    {
        CommandLine c = make();
        std::string err;
        REQUIRE(run(c, { "-h" }, &err));
        REQUIRE(c.helpRequested());
        const std::string text = c.helpText();
        REQUIRE(text.find("Usage: tool [options]") == 0);
        REQUIRE(text.find("--port <port>") != std::string::npos);
        REQUIRE(text.find("--verbose") != std::string::npos);
    }

    void version()
    {
        CommandLine c = make();
        std::string err;
        REQUIRE(!run(c, { "--version" }, &err)); // only a program that offers it: a command has to check its arguments
        c.sayVersion();
        REQUIRE(run(c, { "--version" }, &err));
        REQUIRE(c.versionRequested());
        REQUIRE(c.helpText().find("--version") != std::string::npos);
        CommandLine d = make();
        d.sayVersion();
        REQUIRE(run(d, { "--port", "1" }, &err));
        REQUIRE(!d.versionRequested());
    }

    void aliasesRepeatsAndPositionals()
    {
        CommandLine c("updraftctl compile", "Compile");
        c.add({ "platform", "os-arch", "Target.", "", { "p" } })
            .add({ "define", "name=value", "Define.", "", { "D" }, true })
            .add({ "dry-run", "", "Dry run.", "" })
            .positionals(1, 2, "SCRIPT [OUT]");
        std::string err;
        REQUIRE_MESSAGE(c.parse(std::vector<std::string>
        {
            "a.uds", "-p", "linux-x64", "-DX=1", "-D", "Y", "--define=Z=2", "out", "--dry-run"
        },
                                &err),
                        err.c_str());
        UPDRAFT_COMPARE(c.value("platform"), std::string("linux-x64"));
        UPDRAFT_COMPARE(c.values("define"), (std::vector<std::string>{ "X=1", "Y", "Z=2" }));
        UPDRAFT_COMPARE(c.positional(), (std::vector<std::string>{ "a.uds", "out" }));
        REQUIRE(c.isSet("dry-run"));
        REQUIRE(c.parse(std::vector<std::string>{ "--", "-weird.uds" }, &err));
        UPDRAFT_COMPARE(c.positional(), std::vector<std::string>{ "-weird.uds" });
        REQUIRE(c.parse(std::vector<std::string>{ "-" }, &err)); // "-" (stdin) is an argument

        for (const std::vector<std::string>& bad : std::vector<std::vector<std::string>>
        {
            {},
            { "a", "b", "c" },
            { "a", "-p", "x", "-p", "y" },
            { "a", "-q" },
            { "a", "-p" },
            { "a", "--dry-run=1" }
        })
        {
            REQUIRE(!c.parse(bad, &err));
            REQUIRE(!err.empty());
        }

        REQUIRE(c.parse(std::vector<std::string>{ "a.uds", "-DX=1", "-DY" }, &err));
        c.set("define", { "Z" }); // in place of what was given
        c.set("platform", { "macos-arm64" });
        UPDRAFT_COMPARE(c.values("define"), std::vector<std::string>{ "Z" });
        UPDRAFT_COMPARE(c.value("platform"), std::string("macos-arm64"));
        const std::string text = c.helpText();
        REQUIRE(text.find("Usage: updraftctl compile [options] SCRIPT [OUT]") == 0);
        REQUIRE(text.find("-p, --platform <os-arch>") != std::string::npos);
    }
};

UPDRAFT_CASE(TstBaseCmdline, parsesValuesFlagsAndDefaults)
UPDRAFT_CASE(TstBaseCmdline, refusesWhole)
UPDRAFT_CASE(TstBaseCmdline, help)
UPDRAFT_CASE(TstBaseCmdline, version)
UPDRAFT_CASE(TstBaseCmdline, aliasesRepeatsAndPositionals)
