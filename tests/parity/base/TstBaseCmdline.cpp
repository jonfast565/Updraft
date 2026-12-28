#include "support/Test.h"
#include "updraft/base/CommandLine.h"

#include <QCommandLineParser>
#include <QRandomGenerator>
#include <QtCore>
#include <QObject>
#include <QString>
#include <QStringList>

using updraft::base::CommandLine;

class TstBaseCmdline : public QObject
{
public:
    // Against QCommandLineParser, which updraftctl used: wherever both accept a command line they read it the same, and
    // what this parser accepts Qt accepts too. The inputs are a valid line, mutated at random.
    void agreesWithQt()
    {
        const std::vector<std::string> pool =
        {
            "a.uds", "out", "-p", "linux-x64", "-plinux-x64", "-D", "X=1", "-DY", "--define", "Z=2", "--define=W",
            "--platform=macos-arm64", "--dry-run", "--", "-", "--nope", "-q", "=", ""
        };

        QRandomGenerator rng(1234);
        int bothAccepted = 0;

        for (int round = 0; round < 4000; ++round)
        {
            std::vector<std::string> args = { "a.uds", "-p", "linux-x64", "-DX=1", "--dry-run" };

            for (int m = int(rng.bounded(4)); m >= 0; --m)
            {
                const auto at = std::size_t(rng.bounded(int(args.size()) + 1));
                switch (rng.bounded(3))
                {
                case 0:
                    args.insert(args.begin() + std::ptrdiff_t(at), pool[rng.bounded(int(pool.size()))]);
                    break;
                case 1:
                    if (at < args.size())
                    {
                        args.erase(args.begin() + std::ptrdiff_t(at));
                    }

                    break;
                default:
                    if (at < args.size())
                    {
                        args[at] = pool[rng.bounded(int(pool.size()))];
                    }

                    break;
                }
            }

            CommandLine ours("t", "");

            ours.add({ "platform", "os-arch", "", "", { "p" } })
                .add({ "define", "nv", "", "", { "D" }, true })
                .add({ "dry-run", "", "", "" })
                .positionals(0, 9, "");

            QCommandLineParser qt;

            qt.addOptions(
                { { { "p", "platform" }, "", "os-arch" }, { { "D", "define" }, "", "nv" }, { "dry-run", "" } });

            QStringList qargs{ "t" };

            for (const auto& a : args)
            {
                qargs << QString::fromStdString(a);
            }

            std::string err;
            const bool currentOurs = ours.parse(args, &err);
            const bool parsed = qt.parse(qargs);

            if (!currentOurs)
            {
                continue; // stricter is allowed (e.g. a non-repeatable option given twice)
            }

            REQUIRE_MESSAGE(parsed, qPrintable(qargs.join(' ')));
            ++bothAccepted;
            UPDRAFT_COMPARE(QString::fromStdString(ours.value("platform")), qt.value("platform"));

            QStringList defs;

            for (const auto& d : ours.values("define"))
            {
                defs << QString::fromStdString(d);
            }

            UPDRAFT_COMPARE(defs, qt.values("define"));
            UPDRAFT_COMPARE(ours.isSet("dry-run"), qt.isSet("dry-run"));

            QStringList pos;

            for (const auto& p : ours.positional())
            {
                pos << QString::fromStdString(p);
            }

            UPDRAFT_COMPARE(pos, qt.positionalArguments());
        }

        REQUIRE(bothAccepted > 500);
    }
};

UPDRAFT_CASE(TstBaseCmdline, agreesWithQt)
