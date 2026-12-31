#include "AgentCommand.h"

#include "JobFollower.h"
#include "Request.h"
#include "Requests.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/ConsoleProgress.h"
#include "updraft/base/Json.h"
#include "updraft/base/LocalDateTime.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/ProgressText.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/ipc/Client.h"

#include <cstdio>
#include <iostream>

using namespace updraft;
using base::Json;

namespace
{

constexpr int kUsage = 2;
constexpr const char* kUsageText =
    "usage: updraftctl agent status|products|check|pause|resume|history [N]|jobs [N]|install PRODUCT VERSION [--wait]|rollback PRODUCT [VERSION] [--wait]|uninstall PRODUCT [--wait]|cancel JOB|work|stop|pause-work|resume-work JOB-OR-COMMAND-ID|approve PRODUCT [VERSION] [--tonight|--at TIME]|launch PRODUCT [VERSION]|skip PRODUCT [VERSION]|postpone-restart MINUTES\n";

}

std::string AgentCommand::padRight(std::string s, std::size_t width)
{
    const std::size_t n = base::Text::utf16Length(s);
    if (n < width)
    {
        s.append(width - n, ' ');
    }

    return s;
}

// "2026-12-19T10:00:00.000Z" in this machine's time, as yyyy-MM-dd HH:mm:ss ("" when it is not a time).
std::string AgentCommand::localTime(const std::string& iso)
{
    const auto otherIso = base::Time::parseIso(iso);

    if (!otherIso)
    {
        return {};
    }

    const base::LocalDateTime time = base::LocalTime::fromUtc(*otherIso);
    char buf[32];

    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d:%02d", time.year, time.month, time.day, time.hour,
                  time.minute, time.second);
    return buf;
}

void AgentCommand::printJobs(const Json& result)
{
    for (const Json& j : result["jobs"].array())
    {
        const std::string& state = j["state"].asString();
        const double f = state == "succeeded" ? 1.0 : j["progress"].asNumber();
        const double secs = j["seconds"].asNumber(-1);
        const std::string& from = j["from"].asString();

        std::cout << "#" << j["job"].asInt() << "  " << localTime(j["started"].asString()) << "  "
                  << j["product"].asString() << "  " << j["kind"].asString() << " "
                  << (from.empty() ? std::string() : from + " -> ") << j["version"].asString() << "  "
                  << padRight(state, 10) << "  "
                  << (secs >= 0 ? base::ProgressText::duration(secs) : std::string("running")) << "  "
                  << base::ProgressText::bar(f, 20) << "\n";
    }
}

// Qt's indented JSON, which this command always printed: like dump(4), but an empty array or object spans two lines.
void AgentCommand::printJson(const Json& value, int depth, bool top)
{
    if (value.isArray() || value.isObject())
    {
        printContainer(value, depth);
    }
    else
    {
        std::cout << value.dump();
    }

    if (top)
    {
        std::cout << "\n";
    }
}

void AgentCommand::printContainer(const Json& container, int depth)
{
    const std::string pad(std::size_t(depth) * 4, ' ');
    const std::string inner(std::size_t(depth + 1) * 4, ' ');
    const bool isArray = container.isArray();

    std::cout << (isArray ? "[\n" : "{\n");

    std::size_t i = 0;
    const std::size_t count = container.size();
    if (isArray)
    {
        for (const Json& value : container.array())
        {
            std::cout << inner;
            printJson(value, depth + 1, false);
            std::cout << (++i < count ? ",\n" : "\n");
        }
    }
    else
    {
        for (const auto& [key, value] : container.object())
        {
            std::cout << inner << Json(key).dump() << ": ";
            printJson(value, depth + 1, false);
            std::cout << (++i < count ? ",\n" : "\n");
        }
    }

    std::cout << pad << (isArray ? "]" : "}");
}

base::CommandLine AgentCommand::options()
{
    base::CommandLine line("updraftctl agent", "Control a running updraftd");

    line.add({ "user", "", "talk to the per-user agent (default: system agent, falling back to user)", "" })
        .add({ "socket", "name", "explicit IPC socket name/path", "" })
        .add({ "json", "", "print raw JSON", "" })
        .add(
        {
            "wait", "",
            "install/rollback/uninstall: follow the job with a progress bar until it ends (exit 1 if it fails)", ""
        })
        .add({ "tonight", "", "approve: install in the next maintenance window instead of now", "" })
        .add({ "at", "time", "approve: install at this date and time (local time), e.g. \"2026-12-20 02:00\"", "" })
        .positionals(0, 64, "SUBCOMMAND [ARGS]");
    return line;
}

std::vector<std::string> AgentCommand::socketNames(const base::CommandLine& line)
{
    using base::AppPaths;

    if (line.isSet("socket"))
    {
        return { line.value("socket") };
    }

    if (line.isSet("user"))
    {
        return { AppPaths::ipcSocketName(AppPaths::Scope::User) };
    }

    return { AppPaths::ipcSocketName(AppPaths::Scope::System), AppPaths::ipcSocketName(AppPaths::Scope::User) };
}

bool AgentCommand::connect(ipc::Client& client, const std::vector<std::string>& names)
{
    for (const std::string& name : names)
    {
        if (client.connect(name, 1500, nullptr))
        {
            return true;
        }
    }

    return false;
}

void AgentCommand::printResult(const Json& result, const base::CommandLine& line)
{
    const std::string& sub = line.positional()[0];

    if (sub == "jobs" && !line.isSet("json"))
    {
        printJobs(result);
        return;
    }

    if (line.isSet("json") || sub == "status" || sub == "products" || sub == "history" || sub == "work")
    {
        printJson(result);
    }
    else if (result["pending"].asBool())
    {
        std::cout << "ok: it takes effect at its next safe point\n";
    }
    else
    {
        std::cout << "ok\n";
    }
}

int AgentCommand::ask(ipc::Client& client, const Request& request, const base::CommandLine& line)
{
    const std::string& sub = line.positional()[0];

    // --wait: listen before asking, so not even the first progress event of the job is missed
    const bool wait = line.isSet("wait") && (sub == "install" || sub == "rollback" || sub == "uninstall");
    base::ConsoleProgress bar(wait ? base::ConsoleProgress::autoMode() : base::ConsoleProgress::Mode::Off);
    JobFollower follower(request.params, bar);

    if (wait)
    {
        const auto onEvent = [&](const std::string& name, const Json& event)
        {
            follower.onEvent(name, event);
        };

        client.onEvent(onEvent);
    }

    const ipc::Reply reply = client.call(request.method, request.params, 15000);

    if (reply.failed())
    {
        std::cerr << "error: " << reply.error << "\n";
        return JobFollower::kFail;
    }

    if (wait && !reply.result["pending"].asBool())
    {
        // a system package has no job to follow
        const auto isDone = [&]
        {
            return follower.done();
        };

        if (!follower.done() && client.wait(isDone) == ipc::Client::Wait::Closed)
        {
            follower.lost();
        }

        return follower.report();
    }

    printResult(reply.result.isObject() ? reply.result : Json::Object(), line);
    return JobFollower::kOk;
}

int AgentCommand::run(const std::vector<std::string>& args)
{
    base::CommandLine line = options();

    std::string why;
    if (!line.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

    if (line.helpRequested())
    {
        std::cout << line.helpText();
        return JobFollower::kOk;
    }

    const std::vector<std::string>& pos = line.positional();

    if (pos.empty() || pos.size() > 4)
    {
        std::cerr << "error: expected 1..4 argument(s)\n";
        return kUsage;
    }

    const auto req = Requests::of(pos, line);

    if (!req)
    {
        std::cerr << kUsageText;
        return kUsage;
    }

    const std::vector<std::string> candidates = socketNames(line);
    ipc::Client client;

    if (!connect(client, candidates))
    {
        std::cerr << "error: cannot reach an updraftd agent (tried " << base::Text::join(candidates, ", ") << ")\n";
        return JobFollower::kFail;
    }

    return ask(client, *req, line);
}
