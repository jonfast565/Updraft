#include "updraft/base/CommandLine.h"

#include <QCommandLineParser>
#include <QRandomGenerator>
#include "Test.h"
#include <QtCore>

using updraft::base::CommandLine;

class TstBaseCmdline : public QObject {
    static CommandLine make()
    {
        CommandLine c("tool", "A tool");
        c.add({"port", "port", "Port.", "8444"}).add({"verbose", "", "Talk more.", ""}).add({"name", "text", "A name.", ""});
        return c;
    }
    static bool run(CommandLine &c, std::vector<const char *> args, std::string *err)
    {
        args.insert(args.begin(), "tool");
        return c.parse(int(args.size()), args.data(), err);
    }

public:
    void parsesValuesFlagsAndDefaults()
    {
        CommandLine c = make();
        std::string err;
        REQUIRE(run(c, {"--port", "0", "--verbose", "--name=a=b"}, &err));
        UPDRAFT_COMPARE(c.value("port"), std::string("0"));
        REQUIRE(c.isSet("verbose"));
        UPDRAFT_COMPARE(c.value("name"), std::string("a=b"));
        CommandLine d = make();
        REQUIRE(run(d, {}, &err));
        UPDRAFT_COMPARE(d.value("port"), std::string("8444"));
        REQUIRE((!d.isSet("port") && !d.isSet("verbose")));
        UPDRAFT_COMPARE(d.value("name"), std::string());
        REQUIRE(run(d, {"--name", "--port"}, &err));   // a value may look like an option
        UPDRAFT_COMPARE(d.value("name"), std::string("--port"));
    }

    void refusesWhole()
    {
        const std::vector<std::vector<const char *>> bad = {{"--nope"}, {"--port"}, {"--verbose=1"}, {"stray"}, {"-p", "1"},
                                                            {"--port", "1", "--port=2"}, {"--", "x"}, {"--=x"}};
        for (const auto &args : bad) {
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
        REQUIRE(run(c, {"-h"}, &err));
        REQUIRE(c.helpRequested());
        const std::string text = c.helpText();
        REQUIRE(text.find("Usage: tool [options]") == 0);
        REQUIRE(text.find("--port <port>") != std::string::npos);
        REQUIRE(text.find("--verbose") != std::string::npos);
    }

    void aliasesRepeatsAndPositionals()
    {
        CommandLine c("updraftctl compile", "Compile");
        c.add({"platform", "os-arch", "Target.", "", {"p"}})
            .add({"define", "name=value", "Define.", "", {"D"}, true})
            .add({"dry-run", "", "Dry run.", ""})
            .positionals(1, 2, "SCRIPT [OUT]");
        std::string err;
        REQUIRE_MESSAGE(c.parse(std::vector<std::string>{"a.uds", "-p", "linux-x64", "-DX=1", "-D", "Y", "--define=Z=2", "out", "--dry-run"}, &err), err.c_str());
        UPDRAFT_COMPARE(c.value("platform"), std::string("linux-x64"));
        UPDRAFT_COMPARE(c.values("define"), (std::vector<std::string>{"X=1", "Y", "Z=2"}));
        UPDRAFT_COMPARE(c.positional(), (std::vector<std::string>{"a.uds", "out"}));
        REQUIRE(c.isSet("dry-run"));
        REQUIRE(c.parse(std::vector<std::string>{"--", "-weird.uds"}, &err));
        UPDRAFT_COMPARE(c.positional(), std::vector<std::string>{"-weird.uds"});
        REQUIRE(c.parse(std::vector<std::string>{"-"}, &err));   // "-" (stdin) is an argument
        for (const std::vector<std::string> &bad : std::vector<std::vector<std::string>>{
                 {}, {"a", "b", "c"}, {"a", "-p", "x", "-p", "y"}, {"a", "-q"}, {"a", "-p"}, {"a", "--dry-run=1"}}) {
            REQUIRE(!c.parse(bad, &err));
            REQUIRE(!err.empty());
        }
        const std::string text = c.helpText();
        REQUIRE(text.find("Usage: updraftctl compile [options] SCRIPT [OUT]") == 0);
        REQUIRE(text.find("-p, --platform <os-arch>") != std::string::npos);
    }

    // Against QCommandLineParser, which updraftctl used: wherever both accept a command line they read it the same, and
    // what this parser accepts Qt accepts too. The inputs are a valid line, mutated at random.
    void agreesWithQt()
    {
        const std::vector<std::string> pool = {"a.uds", "out", "-p", "linux-x64", "-plinux-x64", "-D", "X=1", "-DY", "--define", "Z=2",
                                               "--define=W", "--platform=macos-arm64", "--dry-run", "--", "-", "--nope", "-q", "=", ""};
        QRandomGenerator rng(1234);
        int bothAccepted = 0;
        for (int round = 0; round < 4000; ++round) {
            std::vector<std::string> args = {"a.uds", "-p", "linux-x64", "-DX=1", "--dry-run"};
            for (int m = int(rng.bounded(4)); m >= 0; --m) {
                const auto at = std::size_t(rng.bounded(int(args.size()) + 1));
                switch (rng.bounded(3)) {
                case 0: args.insert(args.begin() + std::ptrdiff_t(at), pool[rng.bounded(int(pool.size()))]); break;
                case 1: if (at < args.size()) args.erase(args.begin() + std::ptrdiff_t(at)); break;
                default: if (at < args.size()) args[at] = pool[rng.bounded(int(pool.size()))]; break;
                }
            }
            CommandLine ours("t", "");
            ours.add({"platform", "os-arch", "", "", {"p"}}).add({"define", "nv", "", "", {"D"}, true}).add({"dry-run", "", "", ""}).positionals(0, 9, "");
            QCommandLineParser qt;
            qt.addOptions({{{"p", "platform"}, "", "os-arch"}, {{"D", "define"}, "", "nv"}, {"dry-run", ""}});
            QStringList qargs{"t"};
            for (const auto &a : args) qargs << QString::fromStdString(a);
            std::string err;
            const bool o = ours.parse(args, &err), q = qt.parse(qargs);
            if (!o) continue;   // stricter is allowed (e.g. a non-repeatable option given twice)
            REQUIRE_MESSAGE(q, qPrintable(qargs.join(' ')));
            ++bothAccepted;
            UPDRAFT_COMPARE(QString::fromStdString(ours.value("platform")), qt.value("platform"));
            QStringList defs;
            for (const auto &d : ours.values("define")) defs << QString::fromStdString(d);
            UPDRAFT_COMPARE(defs, qt.values("define"));
            UPDRAFT_COMPARE(ours.isSet("dry-run"), qt.isSet("dry-run"));
            QStringList pos;
            for (const auto &p : ours.positional()) pos << QString::fromStdString(p);
            UPDRAFT_COMPARE(pos, qt.positionalArguments());
        }
        REQUIRE(bothAccepted > 500);
    }
};

UPDRAFT_CASE(TstBaseCmdline, parsesValuesFlagsAndDefaults)
UPDRAFT_CASE(TstBaseCmdline, refusesWhole)
UPDRAFT_CASE(TstBaseCmdline, help)
UPDRAFT_CASE(TstBaseCmdline, aliasesRepeatsAndPositionals)
UPDRAFT_CASE(TstBaseCmdline, agreesWithQt)
