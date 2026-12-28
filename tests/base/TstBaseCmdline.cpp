#include "support/Test.h"
#include "updraft/base/CommandLine.h"

using updraft::base::CommandLine;

class TstBaseCmdline
{
    static CommandLine make()
    {
        CommandLine line("tool", "A tool");

        line.add({ "port", "port", "Port.", "8444" })
            .add({ "verbose", "", "Talk more.", "" })
            .add({ "name", "text", "A name.", "" });
        return line;
    }

    static bool run(CommandLine& c, std::vector<const char*> args, std::string* err)
    {
        args.insert(args.begin(), "tool");
        return c.parse(int(args.size()), args.data(), err);
    }

public:
    void parsesValuesFlagsAndDefaults()
    {
        CommandLine line = make();
        std::string err;

        REQUIRE(run(line, { "--port", "0", "--verbose", "--name=a=b" }, &err));
        UPDRAFT_COMPARE(line.value("port"), std::string("0"));
        REQUIRE(line.isSet("verbose"));
        UPDRAFT_COMPARE(line.value("name"), std::string("a=b"));

        CommandLine made = make();

        REQUIRE(run(made, {}, &err));
        UPDRAFT_COMPARE(made.value("port"), std::string("8444"));
        REQUIRE((!made.isSet("port") && !made.isSet("verbose")));
        UPDRAFT_COMPARE(made.value("name"), std::string());
        REQUIRE(run(made, { "--name", "--port" }, &err)); // a value may look like an option
        UPDRAFT_COMPARE(made.value("name"), std::string("--port"));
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
            CommandLine line = make();
            std::string err;

            REQUIRE(!run(line, args, &err));
            REQUIRE(!err.empty());
        }
    }

    void help()
    {
        CommandLine line = make();
        std::string err;

        REQUIRE(run(line, { "-h" }, &err));
        REQUIRE(line.helpRequested());

        const std::string text = line.helpText();

        REQUIRE(text.find("Usage: tool [options]") == 0);
        REQUIRE(text.find("--port <port>") != std::string::npos);
        REQUIRE(text.find("--verbose") != std::string::npos);
    }

    void version()
    {
        CommandLine line = make();
        std::string err;

        REQUIRE(
            !run(line, { "--version" }, &err)); // only a program that offers it: a command has to check its arguments
        line.sayVersion();
        REQUIRE(run(line, { "--version" }, &err));
        REQUIRE(line.versionRequested());
        REQUIRE(line.helpText().find("--version") != std::string::npos);

        CommandLine made = make();

        made.sayVersion();
        REQUIRE(run(made, { "--port", "1" }, &err));
        REQUIRE(!made.versionRequested());
    }

    void aliasesRepeatsAndPositionals()
    {
        CommandLine line("updraftctl compile", "Compile");

        line.add({ "platform", "os-arch", "Target.", "", { "p" } })
            .add({ "define", "name=value", "Define.", "", { "D" }, true })
            .add({ "dry-run", "", "Dry run.", "" })
            .positionals(1, 2, "SCRIPT [OUT]");

        std::string err;

        REQUIRE_MESSAGE(line.parse(std::vector<std::string>
        {
            "a.uds", "-p", "linux-x64", "-DX=1", "-D", "Y", "--define=Z=2", "out", "--dry-run"
        },
                                   &err),
                        err.c_str());
        UPDRAFT_COMPARE(line.value("platform"), std::string("linux-x64"));
        UPDRAFT_COMPARE(line.values("define"), (std::vector<std::string>{ "X=1", "Y", "Z=2" }));
        UPDRAFT_COMPARE(line.positional(), (std::vector<std::string>{ "a.uds", "out" }));
        REQUIRE(line.isSet("dry-run"));
        REQUIRE(line.parse(std::vector<std::string>{ "--", "-weird.uds" }, &err));
        UPDRAFT_COMPARE(line.positional(), std::vector<std::string>{ "-weird.uds" });
        REQUIRE(line.parse(std::vector<std::string>{ "-" }, &err)); // "-" (stdin) is an argument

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
            REQUIRE(!line.parse(bad, &err));
            REQUIRE(!err.empty());
        }

        REQUIRE(line.parse(std::vector<std::string>{ "a.uds", "-DX=1", "-DY" }, &err));
        line.set("define", { "Z" }); // in place of what was given
        line.set("platform", { "macos-arm64" });
        UPDRAFT_COMPARE(line.values("define"), std::vector<std::string>{ "Z" });
        UPDRAFT_COMPARE(line.value("platform"), std::string("macos-arm64"));

        const std::string text = line.helpText();

        REQUIRE(text.find("Usage: updraftctl compile [options] SCRIPT [OUT]") == 0);
        REQUIRE(text.find("-p, --platform <os-arch>") != std::string::npos);
    }
};

UPDRAFT_CASE(TstBaseCmdline, parsesValuesFlagsAndDefaults)
UPDRAFT_CASE(TstBaseCmdline, refusesWhole)
UPDRAFT_CASE(TstBaseCmdline, help)
UPDRAFT_CASE(TstBaseCmdline, version)
UPDRAFT_CASE(TstBaseCmdline, aliasesRepeatsAndPositionals)
