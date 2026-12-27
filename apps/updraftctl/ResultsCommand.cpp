#include "ResultsCommand.h"
#include "FleetProfile.h"
#include "Fleet.h"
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

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <memory>
#include <set>

using namespace updraft;
using base::CommandLine;
using base::Json;
using results::Collector;
using results::Report;
using results::ResultFile;

namespace
{

constexpr int kFail = 1, kUsage = 2;
const char* const kGroupOutput = "group-output"; // push: --group already names host groups

// The admin API on an event loop of its own, so that a few requests can be under way at once.
class AdminLoop
{
public:
    AdminLoop(std::string server, std::string token)
        : m_client(m_loop),
          m_server(std::move(server)),
          m_token(std::move(token))
    {
        m_server.resize(std::min(m_server.size(), m_server.find_first_of("?#")));

        while (!m_server.empty() && m_server.back() == '/')
        {
            m_server.pop_back();
        }
    }

    ~AdminLoop()
    {
        for (const auto& c : m_calls)
        {
            c->abort();
        }
    }

    io::EventLoop& loop() { return m_loop; }

    Collector::Get get()
    {
        return [this](const std::string& path, Collector::Reply done)
        {
            io::HttpRequest r;
            r.method = "GET";
            r.url = m_server + path;
            r.timeoutMs = 30000;
            r.setHeader("Authorization", "Bearer " + m_token); // redirects are not followed: the token stays here

            struct State
            {
                int status = 0;
                std::string body;
                std::weak_ptr<io::HttpCall> call;
            };

            auto st = std::make_shared<State>();
            io::HttpClient::Handlers h;
            h.onResponse = [st](const io::HttpResponse& resp)
            {
                st->status = resp.status;
                return true;
            };

            h.onData = [st](std::string_view chunk)
            {
                st->body.append(chunk);
                return true;
            };

            h.onDone = [this, st, done = std::move(done)](const base::Error* e)
            {
                m_loop.post(
                    [this, st, done, failed = e != nullptr]
                    {
                        if (const auto c = st->call.lock())
                        {
                            m_calls.erase(c);
                        }

                        done(failed ? 0 : st->status, Json::parse(st->body).value_or(Json()));
                    });
            };

            const auto call = m_client.send(r, std::move(h));
            st->call = call;
            m_calls.insert(call);
        };
    }

private:
    io::EventLoop m_loop;
    io::CurlHttpClient m_client;
    std::string m_server, m_token;
    std::set<std::shared_ptr<io::HttpCall>> m_calls;
};

// One run: rounds until everything is in (with --wait), then the report.
class Runner
{
public:
    Runner(const CommandLine& p, Collector::Request request, const char* groupOption,
           std::shared_ptr<sealed_script::PageReader> reader)
        : m_p(p),
          m_groupOption(groupOption),
          m_admin(p.value("server"), FleetCommand::tokenFor(p.value("server"), p.value("token-file"))),
          m_collector(
              [get = m_admin.get(), reader](const std::string& path, Collector::Reply done)
              {
                  get(path,
                      [path, reader, done = std::move(done)](int status, const Json& body)
                      {
                          done(status, reader->read(path, body));
                      });
              },
              std::move(request),
              [reader](const std::string& command, const Json& envelope)
              {
                  return reader->automatic(command, envelope);
              })
    {}

    int run(int ring)
    {
        const bool wait = m_p.isSet("wait");

        if (wait && m_p.isSet("timeout"))
        {
            m_deadline = Clock::now() + std::chrono::seconds(*ResultsCommand::seconds(m_p.value("timeout")));
        }

        m_collector.onRound = [this, wait]
        {
            const Report& r = m_collector.report();
            const bool nobody = r.rows.empty() && !r.pushes.empty() &&
                                std::all_of(r.pushes.begin(), r.pushes.end(),
                                            [](const results::Push& p)
                                            {
                                                return p.expired;
                                            });
            if (m_collector.refused() || !wait || (m_collector.problem().empty() && (r.complete() || nobody)))
            {
                m_admin.loop().stop();
                return;
            }

            say();

            if (m_deadline && Clock::now() >= *m_deadline)
            {
                m_timedOut = true;
                m_admin.loop().stop();
                return;
            }

            m_admin.loop().after(std::chrono::seconds(kEverySeconds),
                                 [this]
                                 {
                                     m_collector.poll();
                                 });
        };

        m_collector.poll();
        m_admin.loop().run();

        if (m_collector.refused() || (m_collector.report().pushes.empty() && !m_collector.problem().empty()))
        {
            std::cerr << "error: " << m_collector.problem() << "\n";
            return kFail;
        }

        const int rc = write(ring);
        if (rc != 0)
        {
            return rc;
        }

        if (m_timedOut)
        {
            std::cerr << "stopped waiting: " << m_collector.report().summary().progress() << "\n";
            return Report::kTimedOut;
        }

        return m_collector.report().exitCode(ring);
    }

private:
    using Clock = std::chrono::steady_clock;
    static constexpr int kEverySeconds = 2;

    void say()
    {
        const std::string now =
            m_collector.problem().empty() ? m_collector.report().summary().progress() : m_collector.problem();

        if (now != m_said)
        {
            std::cerr << now << "\n";
        }

        m_said = now;
    }

    int write(int ring) const
    {
        ResultFile::Options o;
        o.format = *ResultFile::formatFromName(m_p.isSet("format") ? m_p.value("format") : "text");
        o.grouped = m_p.isSet(m_groupOption);
        o.raw = m_p.isSet("raw");

        o.ignore =
        {
            m_p.isSet("ignore-blanks"), m_p.isSet("ignore-names"), results::IgnoreRules::parse(m_p.value("ignore"))
        };

        const Report& r = m_collector.report();

        for (std::size_t i = 0; ring >= 0 && i < r.rows.size(); ++i)
        {
            if (r.rows[i].ring == ring)
            {
                o.which.push_back(i);
            }
        }

        if (ring >= 0 && o.which.empty())
        {
            std::cerr << "error: that ring has no machines to show\n";
            return kFail;
        }

        if (!m_p.isSet("out"))
        {
            ResultFile::write(r, *m_collector.texts(), o,
                              [](std::string_view s)
                              {
                                  return std::fwrite(s.data(), 1, s.size(), stdout) == s.size();
                              });
            std::fflush(stdout);
            return 0;
        }

        std::string why;
        if (!ResultFile::save(m_p.value("out"), r, *m_collector.texts(), o, &why))
        {
            std::cerr << "error: --out: " << why << "\n";
            return kFail;
        }

        std::cerr << "saved to " << m_p.value("out") << ", readable only by you: output can hold secrets\n";
        return 0;
    }

    const CommandLine& m_p;
    const char* m_groupOption;
    AdminLoop m_admin;
    Collector m_collector;
    std::optional<Clock::time_point> m_deadline;
    std::string m_said;
    bool m_timedOut = false;
};

const char* const kUsageText =
    "usage: updraftctl fleet results --server URL --token-file FILE COMMAND... [--wait [--timeout T]] [--format text|csv|json] [--group] [--out FILE]\n"
    "       updraftctl fleet results --token-file FILE --rollout ID [--ring N] ...     (a staged rollout as a whole, or one ring)\n"
    "exit code: 0 all succeeded, 3 some failed, 4 some did not run or never answered, 5 stopped waiting, 1 and 2 as elsewhere\n";

} // namespace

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
    return Runner(p, { { command }, std::nullopt, true }, kGroupOutput, std::move(reader)).run(-1);
}

int ResultsCommand::run(const std::vector<std::string>& args)
{
    CommandLine p("updraftctl fleet results", "What a push came to on every machine");
    p.add({ "server", "url", "Fleet server base URL (a rollout knows its own)", "" })
        .add(
            {
                "token-file", "file",
                "File with the admin token, - = standard input (or UPDRAFT_FLEET_TOKEN; without one, your sign-in from fleet login)",
                ""
            })
        .add(
            {
                "key", "file",
                "the approval key that opens the output of an encrypted script (or UPDRAFT_APPROVAL_KEY, or the saved one: updraftctl key)",
                ""
            })
        .add({ "rollout", "id", "a staged rollout as a whole", "" })
        .add({ "ring", "n", "with --rollout: only this ring (from 1)", "" })
        .add({ "dir", "folder", "with --rollout: where the plans are (default: the console's folder)", "" });
    TrustOption::add(&p);
    addOptions(&p, "");
    p.positionals(0, 100, "COMMAND...");
    std::string why;
    const auto usage = [](const std::string& e)
    {
        std::cerr << "error: " << e << "\n" << kUsageText;
        return kUsage;
    };

    if (!p.parse(args, &why))
    {
        return usage(why);
    }

    if (p.helpRequested())
    {
        std::cout << kUsageText << "\n" << p.helpText();
        return 0;
    }

    if (p.positional().empty() == !p.isSet("rollout"))
    {
        return usage("name the commands, or a rollout with --rollout ID");
    }

    if (const std::string bad = badOptions(p); !bad.empty())
    {
        return usage(bad);
    }

    Collector::Request request
    {
        p.positional(),
        std::nullopt,
        true
    };

    int ring = -1;

    if (p.isSet("rollout"))
    {
        const publish::PlanStore store(p.isSet("dir") ? base::Fs::absolutePath(p.value("dir"))
                                                      : publish::PlanStore::defaultDir());
        request.plan = store.load(p.value("rollout"), &why);

        if (!request.plan)
        {
            std::cerr << "error: " << why << "\n";
            return kFail;
        }

        if (!request.plan->started())
        {
            std::cerr << "error: no ring of that rollout is approved yet\n";
            return kFail;
        }

        ring = p.isSet("ring") ? std::atoi(p.value("ring").c_str()) - 1 : -1;

        if (p.isSet("ring") && (ring < 0 || std::size_t(ring) >= request.plan->approvedRings.size()))
        {
            return usage("--ring must be an approved ring, from 1");
        }

        if (!p.isSet("server"))
        { // the plan names the server whose answers it is judged by
            std::vector<std::string> with = args;
            with.insert(with.end(), { "--server", request.plan->server });
            return run(with);
        }
    }

    FleetProfile::fill(&p);

    const auto u = base::Url::parse(p.value("server"));
    if (!u || (u->scheme() != "https" && u->scheme() != "http"))
    {
        return usage("--server must be an http(s) URL");
    }

    auto reader = SealedCommand::reader(p, &why);

    if (!reader)
    {
        return usage(why);
    }

    return Runner(p, std::move(request), "group", std::move(reader)).run(ring);
}
