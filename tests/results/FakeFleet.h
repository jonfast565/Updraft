// +--------------------------------------------------------------------------------------------------+
// | File:        FakeFleet.h                                                                         |
// | Description: A fleet server's answers without a server: machines, commands and their results.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A fleet server's answers without a server: machines, commands and their results, handed to a results::Collector.
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/results/Collector.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <deque>
#include <map>
#include <string>

namespace updraft::test
{

class FakeFleet
{
public:
    using Json = base::Json;

    struct Machine
    {
        std::string id;
        std::string name;
        std::string presence = "Online";
        std::vector<std::string> groups;
        std::string product;
        std::string installed;
    };

    struct Result
    {
        Json fields;
        std::string out;
        std::string err;
    };

    struct Command
    {
        std::string action = "run-script";
        std::string subject;
        std::string version;
        Json targets;
        bool expired = false;
        std::map<std::string, Result> results;
    };

    std::vector<Machine> machines;
    std::map<std::string, Command> commands;
    std::map<std::string, Json> extra;  // path -> answer, for the rest
    std::map<std::string, int> failing; // path -> the status it answers with
    int status = 200;                   // anything else: every request gets it
    int requests = 0;
    int open = 0;
    int mostOpen = 0;
    std::size_t pageBytes = 64 * 1024;

    static std::string id(int n)
    {
        char b[20];

        std::snprintf(b, sizeof b, "%016x", unsigned(n) + 0xa0000000u);
        return b;
    }

    static base::TimePoint at(int seconds)
    {
        return *base::Time::parseIso("2026-12-20T10:00:00Z") + std::chrono::seconds(seconds);
    }

    void addMachines(int n)
    {
        for (int i = 0; i < n; ++i)
        {
            char b[16];

            std::snprintf(b, sizeof b, "web%03d", i + 1);
            machines.push_back({ id(i), b, "Online", {}, {}, {} });
        }
    }

    Command& all(const std::string& cmd)
    {
        commands[cmd].targets = Json().set("all", true);
        return commands[cmd];
    }

    // A finished script on machine `n`.
    void done(const std::string& cmd, int n, int exitCode, const std::string& out, const std::string& err = {},
              int seconds = 5)
    {
        Result result;

        result.fields.set("outcome", exitCode == 0 ? "applied" : "failed")
            .set("code", exitCode == 0 ? "" : "exit")
            .set("final", true)
            .set("exit_code", exitCode)
            .set("timed_out", false)
            .set("bytes", std::int64_t(out.size() + err.size()))
            .set("truncated", false)
            .set("checks", Json(Json::Array{}))
            .set("started", base::Time::toIso(at(0)))
            .set("received", base::Time::toIso(at(seconds)));
        result.out = out;
        result.err = err;
        commands[cmd].results[id(n)] = std::move(result);
    }

    void state(const std::string& cmd, int n, const std::string& outcome, const std::string& code, bool final)
    {
        Result result;

        result.fields.set("outcome", outcome)
            .set("code", code)
            .set("final", final)
            .set("received", base::Time::toIso(at(1)));
        commands[cmd].results[id(n)] = std::move(result);
    }

    results::Collector::Get get()
    {
        return [this](const std::string& path, results::Collector::Reply done)
        {
            ++requests;
            mostOpen = std::max(mostOpen, ++open);

            auto answerLater = [this, path, done = std::move(done)]
            {
                --open;

                const auto bad = failing.find(path);
                if (bad != failing.end())
                {
                    done(bad->second, Json());
                }
                else if (status != 200)
                {
                    done(status, Json());
                }
                else
                {
                    const Json json = answer(path);

                    done(json.isNull() ? 404 : 200, json);
                }
            };

            m_waiting.push_back(std::move(answerLater));
        };
    }

    // Answers until nobody asks any more.
    void run()
    {
        while (!m_waiting.empty())
        {
            const auto moved = std::move(m_waiting.front());

            m_waiting.pop_front();
            moved();
        }
    }

    void round(results::Collector& c)
    {
        c.poll();
        run();
    }

    Json answer(const std::string& path) const
    {
        if (const auto it = extra.find(path); it != extra.end())
        {
            return it->second;
        }

        if (path == "/admin/machines")
        {
            return machineList();
        }

        if (path == "/admin/commands")
        {
            return Json().set("commands", Json(Json::Array{}));
        }

        const std::string rest = path.substr(std::string("/admin/commands/").size());
        const std::string cmd = rest.substr(0, rest.find('/'));
        const auto it = commands.find(cmd);

        if (path.rfind("/admin/commands/", 0) != 0 || it == commands.end())
        {
            return {};
        }

        return rest.find("/output?") == std::string::npos ? results(it->second) : output(it->second, rest);
    }

    Json machineList() const
    {
        Json list = Json::Array{};

        for (const Machine& m : machines)
        {
            Json json;
            Json groups = Json::Array{};
            Json products = Json::Array{};

            for (const std::string& g : m.groups)
            {
                groups.push(g);
            }

            if (!m.product.empty())
            {
                products.push(Json().set("product", m.product).set("installed", m.installed).set("channel", "stable"));
            }

            list.push(json.set("id", m.id)
                          .set("label", m.name)
                          .set("presence", m.presence)
                          .set("host_groups", std::move(groups))
                          .set("products", std::move(products)));
        }

        return Json().set("machines", std::move(list));
    }

private:
    static Json results(const Command& c)
    {
        Json list = Json::Array{};

        for (const auto& [m, r] : c.results)
        {
            Json fields = r.fields;

            fields.set("machine", m);

            if (!fields.contains("output_bytes"))
            {
                fields.set("output_bytes", std::int64_t(r.out.size() + r.err.size()));
            }

            list.push(std::move(fields));
        }

        Json out;

        return out.set("machines", std::move(list))
            .set("action", c.action)
            .set("subject", c.subject)
            .set("version", c.version)
            .set("sent", "2026-12-20T09:59:00Z")
            .set("expires", "2026-12-21T09:59:00Z")
            .set("expired", c.expired)
            .set("targets", c.targets);
    }

    Json output(const Command& c, const std::string& rest) const
    {
        const auto value = [&](const std::string& k)
        {
            const std::size_t at = rest.find(k + "=") + k.size() + 1;

            return rest.substr(at, rest.find('&', at) - at);
        };

        const auto it = c.results.find(value("machine"));

        if (it == c.results.end())
        {
            return Json().set("chunks", Json(Json::Array{})).set("next", 0).set("final", false);
        }

        const std::size_t page = std::size_t(std::stoll(value("after"))); // one page per `after`
        const std::string all = it->second.out;
        Json chunks = Json::Array{};
        const std::size_t from = page * pageBytes;

        if (from < all.size())
        {
            chunks.push(Json()
                            .set("seq", std::int64_t(page + 1))
                            .set("stream", "out")
                            .set("data", all.substr(from, pageBytes)));
        }

        const bool more = from + pageBytes < all.size();

        if (!more && !it->second.err.empty())
        {
            chunks.push(Json().set("seq", std::int64_t(page + 2)).set("stream", "err").set("data", it->second.err));
        }

        Json out;

        return out.set("chunks", std::move(chunks))
            .set("next", std::int64_t(page + 1))
            .set("more", more)
            .set("final", true)
            .set("truncated", it->second.fields["truncated"].asBool(false));
    }

    std::deque<std::function<void()>> m_waiting;
};

} // namespace updraft::test
