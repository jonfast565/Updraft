#include "AgentCommand.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Progress.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/ipc/Client.h"

#include <charconv>
#include <cstdio>
#include <functional>
#include <iostream>
#include <algorithm>
#include <map>

using namespace updraft;
using base::Json;

namespace
{

constexpr int kOk = 0, kFail = 1, kUsage = 2;
constexpr const char* kUsageText =
    "usage: updraftctl agent status|products|check|pause|resume|history [N]|jobs [N]|install PRODUCT VERSION [--wait]|rollback PRODUCT [VERSION] [--wait]|uninstall PRODUCT [--wait]|cancel JOB|work|stop|pause-work|resume-work JOB-OR-COMMAND-ID|approve PRODUCT [VERSION] [--tonight|--at TIME]|launch PRODUCT [VERSION]|skip PRODUCT [VERSION]|postpone-restart MINUTES\n";

// A whole decimal number, else 0 (as QString::toInt).
int toInt(const std::string& s)
{
    int v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc() && r.ptr == s.data() + s.size() ? v : 0;
}

// The request one sub-command makes: an IPC method and its parameters.
struct Request
{
    std::string method;
    Json params = Json::Object();
};

class Requests
{
public:
    // nullopt: the sub-command or its arguments are wrong.
    static std::optional<Request> of(const std::vector<std::string>& pos, const base::CommandLine& p)
    {
        const auto it = table().find(pos[0]);

        if (it == table().end())
        {
            return std::nullopt;
        }

        return it->second(pos, p);
    }

private:
    using Make = std::function<std::optional<Request>(const std::vector<std::string>&, const base::CommandLine&)>;

    static Make plain(const char* method)
    {
        return [method](const auto&, const auto&)
        {
            return Request
            {
                method
            };
        };
    }

    static Make limited(const char* method)
    {
        return [method](const std::vector<std::string>& pos, const auto&)
        {
            Request r
            {
                method
            };

            if (pos.size() > 1)
            {
                r.params.set("limit", toInt(pos[1]));
            }

            return std::optional<Request>(r);
        };
    }

    // PRODUCT [VERSION]
    static Make product(const char* method)
    {
        return [method](const std::vector<std::string>& pos, const auto&) -> std::optional<Request>
        {
            if (pos.size() < 2)
            {
                return std::nullopt;
            }

            Request r
            {
                method
            };

            r.params.set("product", pos[1]);

            if (pos.size() > 2)
            {
                r.params.set("version", pos[2]);
            }

            return r;
        };
    }

    // JOB (an install job number, as jobs lists it) or the id of the signed command whose work it is
    static Make work(const char* method)
    {
        return [method](const std::vector<std::string>& pos, const auto&) -> std::optional<Request>
        {
            if (pos.size() != 2)
            {
                return std::nullopt;
            }

            Request r
            {
                method
            };

            const bool number = std::all_of(pos[1].begin(), pos[1].end(),
                                            [](char c)
                                            {
                                                return c >= '0' && c <= '9';
                                            });
            if (number)
            {
                r.params.set("job", toInt(pos[1]));
            }
            else
            {
                r.params.set("command", pos[1]);
            }

            return r;
        };
    }

    static const std::map<std::string, Make>& table()
    {
        static const std::map<std::string, Make> kTable
        {
            {
                "status",
                plain("status")
            },
            {
                "products",
                plain("listProducts")
            },
            {
                "check",
                plain("checkNow")
            },
            {
                "pause",
                plain("pause")
            },
            {
                "resume",
                plain("resume")
            },
            {
                "history",
                limited("history")
            },
            {
                "jobs",
                limited("jobs")
            },
            {
                "install",
                [](const std::vector<std::string>& pos, const auto&) -> std::optional<Request>
                {
                    if (pos.size() != 3)
                    {
                        return std::nullopt;
                    }

                    Request r
                    {
                        "install"
                    };

                    r.params.set("product", pos[1]).set("version", pos[2]);
                    return r;
                }
            },
            {
                "rollback",
                product("rollback")
            },
            {
                "uninstall",
                product("uninstall")
            },
            {
                "cancel",
                [](const std::vector<std::string>& pos, const auto&) -> std::optional<Request>
                {
                    if (pos.size() != 2)
                    {
                        return std::nullopt;
                    }

                    Request r
                    {
                        "cancel"
                    };

                    r.params.set("job", toInt(pos[1]));
                    return r;
                }
            },
            {
                "work",
                plain("work")
            },
            {
                "stop",
                work("stopWork")
            },
            {
                "pause-work",
                work("pauseWork")
            },
            {
                "resume-work",
                work("resumeWork")
            },
            {
                "approve",
                [](const std::vector<std::string>& pos, const base::CommandLine& p) -> std::optional<Request>
                {
                    auto r = product("approve")(pos, p);

                    if (r)
                    {
                        r->params.set("when", p.isSet("at")        ? p.value("at")
                                              : p.isSet("tonight") ? std::string("window")
                                                                   : std::string("now"));
                    }

                    return r;
                }
            },
            {
                "launch",
                product("launchInstaller")
            },
            {
                "skip",
                product("skip")
            },
            {
                "postpone-restart",
                [](const std::vector<std::string>& pos, const auto&) -> std::optional<Request>
                {
                    if (pos.size() != 2)
                    {
                        return std::nullopt;
                    }

                    Request r
                    {
                        "postponeRestart"
                    };

                    r.params.set("minutes", toInt(pos[1]));
                    return r;
                }
            },
        };

        return kTable;
    }
};

// --wait: the job's progress events drawn as a bar until its jobFinished arrives.
class JobFollower
{
public:
    JobFollower(const Json& params, base::ConsoleProgress& bar)
        : m_params(params),
          m_bar(bar)
    {}

    void onEvent(const std::string& name, const Json& e)
    {
        if (!ours(e))
        {
            return;
        }

        m_job = int(e["job"].asInt());

        if (name == "jobProgress")
        {
            std::string stage = e["detail"].asString();

            if (const std::string& t = e["item"].asString(); !t.empty())
            {
                stage += " · " + t;
            }

            m_bar.update(e["progress"].asNumber(), stage);
        }
        else if (name == "jobFinished")
        {
            m_finished = e;
            m_result = e["ok"].asBool() ? kOk : kFail;

            if (m_result == kOk)
            {
                m_bar.finish();
            }
        }
    }

    bool done() const { return m_result >= 0; }

    void lost()
    {
        m_result = kFail;
        m_finished = Json().set("error", "the agent went away");
    }

    int report() const
    {
        const std::string took = base::ProgressText::duration(m_finished["seconds"].asNumber(-1));
        if (m_result == kOk)
        {
            std::cout << m_finished["kind"].asString() << " " << m_finished["product"].asString() << " "
                      << m_finished["version"].asString() << ": done in " << took << "\n";
        }
        else
        {
            std::cerr << "error: " << m_finished["error"].asString() << "\n";
        }

        return m_result;
    }

private:
    // Until the job number is known, a job is ours when it is for the product (and version) asked for.
    bool ours(const Json& e) const
    {
        if (m_job >= 0)
        {
            return e["job"].asInt() == m_job;
        }

        const std::string& v = m_params["version"].asString();
        return e["product"].asString() == m_params["product"].asString() && (v.empty() || e["version"].asString() == v);
    }

    const Json& m_params;
    base::ConsoleProgress& m_bar;
    int m_result = -1, m_job = -1;
    Json m_finished = Json::Object();
};

std::string padRight(std::string s, std::size_t width)
{
    const std::size_t n = base::Text::utf16Length(s);
    if (n < width)
    {
        s.append(width - n, ' ');
    }

    return s;
}

// "2026-12-19T10:00:00.000Z" in this machine's time, as yyyy-MM-dd HH:mm:ss ("" when it is not a time).
std::string localTime(const std::string& iso)
{
    const auto t = base::Time::parseIso(iso);

    if (!t)
    {
        return {};
    }

    const base::LocalDateTime l = base::LocalTime::fromUtc(*t);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d:%02d", l.year, l.month, l.day, l.hour, l.minute, l.second);
    return buf;
}

void printJobs(const Json& result)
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
void printJson(const Json& j, int depth = 0, bool top = true)
{
    const std::string pad(std::size_t(depth) * 4, ' '), inner(std::size_t(depth + 1) * 4, ' ');
    if (j.isArray() || j.isObject())
    {
        const bool arr = j.isArray();
        std::cout << (arr ? "[\n" : "{\n");

        std::size_t i = 0;
        const std::size_t n = j.size();
        if (arr)
        {
            for (const Json& v : j.array())
            {
                std::cout << inner;
                printJson(v, depth + 1, false);
                std::cout << (++i < n ? ",\n" : "\n");
            }
        }
        else
        {
            for (const auto& [k, v] : j.object())
            {
                std::cout << inner << Json(k).dump() << ": ";
                printJson(v, depth + 1, false);
                std::cout << (++i < n ? ",\n" : "\n");
            }
        }

        std::cout << pad << (arr ? "]" : "}");
    }
    else
    {
        std::cout << j.dump();
    }

    if (top)
    {
        std::cout << "\n";
    }
}

} // namespace

int AgentCommand::run(const std::vector<std::string>& args)
{
    base::CommandLine p("updraftctl agent", "Control a running updraftd");
    p.add({ "user", "", "talk to the per-user agent (default: system agent, falling back to user)", "" })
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

    std::string why;
    if (!p.parse(args, &why))
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

    if (p.helpRequested())
    {
        std::cout << p.helpText();
        return kOk;
    }

    const std::vector<std::string>& pos = p.positional();

    if (pos.empty() || pos.size() > 4)
    {
        std::cerr << "error: expected 1..4 argument(s)\n";
        return kUsage;
    }

    const auto req = Requests::of(pos, p);

    if (!req)
    {
        std::cerr << kUsageText;
        return kUsage;
    }

    const std::string& sub = pos[0];

    using base::AppPaths;
    std::vector<std::string> candidates;

    if (p.isSet("socket"))
    {
        candidates = { p.value("socket") };
    }
    else if (p.isSet("user"))
    {
        candidates = { AppPaths::ipcSocketName(AppPaths::Scope::User) };
    }
    else
    {
        candidates =
        {
            AppPaths::ipcSocketName(AppPaths::Scope::System), AppPaths::ipcSocketName(AppPaths::Scope::User)
        };
    }

    ipc::Client client;
    bool connected = false;

    for (const std::string& name : candidates)
    {
        if (client.connect(name, 1500, nullptr))
        {
            connected = true;
            break;
        }
    }

    if (!connected)
    {
        std::cerr << "error: cannot reach an updraftd agent (tried " << base::Text::join(candidates, ", ") << ")\n";
        return kFail;
    }

    // --wait: listen before asking, so not even the first progress event of the job is missed
    const bool wait = p.isSet("wait") && (sub == "install" || sub == "rollback" || sub == "uninstall");
    base::ConsoleProgress bar(wait ? base::ConsoleProgress::autoMode() : base::ConsoleProgress::Mode::Off);
    JobFollower follower(req->params, bar);

    if (wait)
    {
        client.onEvent(
            [&](const std::string& name, const Json& e)
            {
                follower.onEvent(name, e);
            });
    }

    const ipc::Reply reply = client.call(req->method, req->params, 15000);

    if (reply.failed())
    {
        std::cerr << "error: " << reply.error << "\n";
        return kFail;
    }

    if (wait && !reply.result["pending"].asBool())
    { // a system package has no job to follow
        if (!follower.done() && client.wait(
                                    [&]
                                    {
                                        return follower.done();
                                    }) == ipc::Client::Wait::Closed)
        {
            follower.lost();
        }

        return follower.report();
    }

    const Json result = reply.result.isObject() ? reply.result : Json::Object();

    if (sub == "jobs" && !p.isSet("json"))
    {
        printJobs(result);
        return kOk;
    }

    if (p.isSet("json") || sub == "status" || sub == "products" || sub == "history" || sub == "work")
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

    return kOk;
}
