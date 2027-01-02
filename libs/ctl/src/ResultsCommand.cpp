#include "ResultsCommand.h"

#include "FleetProfile.h"
#include "ResultsCommandRunner.h"
#include "SealedCommand.h"
#include "TrustOption.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/publish/PlanStore.h"
#include "updraft/results/Collector.h"
#include "updraft/results/ResultFile.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>

using namespace updraft;
using base::CommandLine;
using results::Collector;
using results::ResultFile;

namespace
{

constexpr int kUsage = 2;
const char* const kGroupOutput = "group-output"; // push: --group already names host groups
const char* const kUsageText =
    "usage: updraftctl fleet results --server URL COMMAND... [--wait [--timeout T]] [--format text|csv|json] [--group] [--out FILE]\n"
    "       updraftctl fleet results --rollout ID [--ring N] ...     (a staged rollout as a whole, or one ring)\n"
    "exit code: 0 all succeeded, 3 some failed, 4 some did not run or never answered, 5 stopped waiting, 1 and 2 as elsewhere\n";

}

std::optional<int> ResultsCommand::seconds(const std::string& text)
{
    if (text.empty())
    {
        return std::nullopt;
    }

    const std::size_t at = std::string("smh").find(text.back());
    static const int unit[] = { 1, 60, 3600 };
    std::int64_t n = 0;

    if (!base::Text::toInt64(at == std::string::npos ? text : text.substr(0, text.size() - 1), &n) || n < 1 ||
        n > 30 * 24 * 3600)
    {
        return std::nullopt;
    }

    return int(n * (at == std::string::npos ? 60 : unit[at]));
}

void ResultsCommand::addOptions(CommandLine* p, const std::string& prefix)
{
    p->add(
    {
        "wait", "",
        prefix + "wait until every machine has finished or can't answer any more, then print the combined results", ""
    })
        .add(
        {
            "timeout", "time",
            prefix + "with --wait: stop waiting after this long (90s, 20m, 2h; a bare number is minutes)", ""
        })
        .add({ "format", "name", prefix + "text (default), csv or json", "" })
        .add(
        {
            prefix.empty() ? "group" : kGroupOutput, "",
            prefix + "text: machines with the same output together, largest group first", ""
        })
        .add(
        {
            "ignore-blanks", "", prefix + "grouped: white space at the end of lines and of the output does not count",
            ""
        })
        .add({ "ignore-names", "", prefix + "grouped: the machine's name and id do not count", "" })
        .add(
        {
            "ignore", "list",
            prefix + "grouped: values that differ per machine, by what comes before them (\"serial=*, pid *\")", ""
        })
        .add({ "raw", "", prefix + "text and csv: keep the machines' terminal control sequences", "" })
        .add({ "out", "file", prefix + "save to this file, readable only by you, instead of printing", "" });
}

std::string ResultsCommand::badOptions(const CommandLine& p)
{
    if (p.isSet("format") && !ResultFile::formatFromName(p.value("format")))
    {
        return "--format must be text, csv or json";
    }

    if (p.isSet("timeout") && !seconds(p.value("timeout")))
    {
        return "--timeout must be a time such as 90s, 20m or 2h";
    }

    return {};
}

int ResultsCommand::afterPush(const CommandLine& p, const std::string& command,
                              std::shared_ptr<sealed_script::PageReader> reader)
{
    return ResultsCommandRunner(p, { { command }, std::nullopt, true }, kGroupOutput, std::move(reader)).run(-1);
}

int ResultsCommand::beside(const CommandLine& p, const std::string& command,
                           std::shared_ptr<sealed_script::PageReader> reader)
{
    ResultsCommandRunner runner(p, { { command }, std::nullopt, true }, kGroupOutput, std::move(reader));

    runner.sayBeside();
    return runner.run(-1);
}

int ResultsCommand::usage(const std::string& why)
{
    std::cerr << "error: " << why << "\n" << kUsageText;
    return kUsage;
}

CommandLine ResultsCommand::options()
{
    CommandLine line("updraftctl fleet results", "What a push came to on every machine");

    line.add({ "server", "url", "Fleet server base URL (a rollout knows its own)", "" })
        .add(
            {
                "key", "file",
                "the approval key that opens the output of an encrypted script (or UPDRAFT_APPROVAL_KEY, or the saved one: updraftctl key)",
                ""
            })
        .add({ "rollout", "id", "a staged rollout as a whole", "" })
        .add({ "ring", "n", "with --rollout: only this ring (from 1)", "" })
        .add({ "dir", "folder", "with --rollout: where the plans are (default: the console's folder)", "" });
    TrustOption::add(&line);
    addOptions(&line, "");
    line.positionals(0, 100, "COMMAND...");
    return line;
}

std::optional<int> ResultsCommand::readArguments(const std::vector<std::string>& args, CommandLine* line)
{
    std::string why;
    if (!line->parse(args, &why))
    {
        return usage(why);
    }

    if (line->helpRequested())
    {
        std::cout << kUsageText << "\n" << line->helpText();
        return 0;
    }

    if (line->positional().empty() == !line->isSet("rollout"))
    {
        return usage("name the commands, or a rollout with --rollout ID");
    }

    if (const std::string bad = badOptions(*line); !bad.empty())
    {
        return usage(bad);
    }

    return std::nullopt;
}

std::optional<int> ResultsCommand::readRollout(const std::vector<std::string>& args, const CommandLine& line,
                                               Collector::Request* request, int* ring)
{
    if (!line.isSet("rollout"))
    {
        return std::nullopt;
    }

    std::string why;
    const publish::PlanStore store(line.isSet("dir") ? base::Fs::absolutePath(line.value("dir"))
                                                     : publish::PlanStore::defaultDir());

    request->plan = store.load(line.value("rollout"), &why);

    if (!request->plan)
    {
        std::cerr << "error: " << why << "\n";
        return ResultsCommandRunner::kFail;
    }

    if (!request->plan->started())
    {
        std::cerr << "error: no ring of that rollout is approved yet\n";
        return ResultsCommandRunner::kFail;
    }

    *ring = line.isSet("ring") ? std::atoi(line.value("ring").c_str()) - 1 : -1;
    if (line.isSet("ring") && (*ring < 0 || std::size_t(*ring) >= request->plan->approvedRings.size()))
    {
        return usage("--ring must be an approved ring, from 1");
    }

    if (!line.isSet("server"))
    {
        // the plan names the server whose answers it is judged by
        std::vector<std::string> with = args;

        with.insert(with.end(), { "--server", request->plan->server });
        return run(with);
    }

    return std::nullopt;
}

int ResultsCommand::run(const std::vector<std::string>& args)
{
    CommandLine line = options();

    if (const auto code = readArguments(args, &line))
    {
        return *code;
    }

    Collector::Request request
    {
        line.positional(),
        std::nullopt,
        true
    };

    int ring = -1;

    if (const auto code = readRollout(args, line, &request, &ring))
    {
        return *code;
    }

    FleetProfile::fill(&line);

    std::string why;

    const auto url = base::Url::parse(line.value("server"));
    if (!url || (url->scheme() != "https" && url->scheme() != "http"))
    {
        return usage("--server must be an http(s) URL");
    }

    auto reader = SealedCommand::reader(line, &why);

    if (!reader)
    {
        return usage(why);
    }

    return ResultsCommandRunner(line, std::move(request), "group", std::move(reader)).run(ring);
}
