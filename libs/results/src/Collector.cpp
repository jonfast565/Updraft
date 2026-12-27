#include "updraft/results/Collector.h"

#include "updraft/base/Url.h"
#include "updraft/rollout/Evidence.h"

#include <algorithm>
#include <utility>

namespace updraft::results
{

using base::Json;

// One machine's output on its way from the server to the store.
struct Collector::Fetch
{
    std::size_t row;
    // the path without its "after"
    std::string key;
    std::string path;
    std::int64_t after = 0;
    std::string sealed;  // how opening it went, "" when it is not encrypted
    bool looked = false; // at what was signed, because the output is clear text
    TextStore::Writer out;
    TextStore::Writer err;

    Fetch(std::size_t r, std::string k, std::string p, TextStore& s)
        : row(r),
          key(std::move(k)),
          path(std::move(p)),
          out(s),
          err(s)
    {}
};

std::string Collector::keyOf(const Row& r)
{
    return r.command + "/" + r.machine;
}

std::string Collector::escape(const std::string& s)
{
    return base::Url::percentEncode(s);
}

Collector::Collector(Get get, Request request, Automatic automatic)
    : m_get(std::move(get)),
      m_request(std::move(request)),
      m_isAutomatic(std::move(automatic))
{
    if (!m_request.plan)
    {
        return;
    }

    for (const std::string& id : m_request.plan->commandIds())
    {
        if (std::ranges::find(m_request.commands, id) == m_request.commands.end())
        {
            m_request.commands.push_back(id);
        }
    }
}

Collector::~Collector() = default;

void Collector::ask(std::string path, Reply done, bool first)
{
    m_tasks.insert(first ? m_tasks.begin() : m_tasks.end(), Task
    {
        std::move(path),
        std::move(done)
    });
}

// Sends what may be sent. A Get may answer before it returns, so the state is settled before each call.
void Collector::next()
{
    const std::weak_ptr<bool> alive = m_alive;
    while (m_inFlight < kParallel && !m_tasks.empty())
    {
        Task task = std::move(m_tasks.front());
        m_tasks.pop_front();
        ++m_inFlight;
        m_get(task.path,
              [this, alive, done = std::move(task.done)](int status, const Json& body)
              {
                  if (alive.expired())
                  {
                      return;
                  }

                  --m_inFlight;

                  if (status == 401 || status == 403)
                  {
                      m_refused = true;
                      m_problem = "the fleet server refused the token";
                      m_tasks.clear();
                  }
                  else if (status != 200 && status != 404)
                  {
                      failed(status);
                  }

                  done(status, body);

                  if (!alive.expired())
                  {
                      next();
                  }
              });

        if (alive.expired())
        {
            return;
        }
    }

    if (m_inFlight > 0 || !m_tasks.empty() || !m_then)
    {
        return;
    }

    const auto then = std::move(m_then);
    m_then = nullptr;
    then();
}

// One missing answer would show machines as silent, or not at all, so the whole round is worth nothing.
void Collector::failed(int status)
{
    m_failed = true;
    m_problem = status == 0 ? "can't reach the fleet server; the figures are the last ones known"
                            : "the fleet server answered with an error (" + std::to_string(status) +
                                  "); the figures are the last ones known";
}

void Collector::poll()
{
    if (m_busy || m_refused)
    {
        return;
    }

    m_busy = true;
    m_failed = false;
    m_problem.clear();
    m_sources = {};
    m_sources.plan = m_request.plan;
    m_sources.commands.reserve(m_request.commands.size());
    const auto done = [this](int status, const Json& b)
    {
        if (status == 200)
        {
            m_sources.machines = b["machines"];
        }
        else
        {
            failed(status);
        }
    };

    ask("/admin/machines", done);
    const auto onCommands = [this](int status, const Json& b)
    {
        if (status == 200)
        {
            m_sources.list = b["commands"];
        }
        else
        {
            failed(status);
        }
    };

    ask("/admin/commands", onCommands);

    if (m_request.plan)
    {
        const auto onRollout = [this](int status, const Json& b)
        {
            if (status == 200)
            {
                m_sources.rollout = b;
            }
        };

        ask(rollout::Evidence::path(*m_request.plan), onRollout);
    }

    for (std::size_t i = 0; i < m_request.commands.size(); ++i)
    {
        m_sources.commands.emplace_back(m_request.commands[i], Json());
        auto onMachines = [this, i](int status, const Json& b)
        {
            if (status == 200)
            {
                m_sources.commands[i].second = b; // 404: the server does not have it, which is an answer
            }
        };

        ask("/admin/commands/" + escape(m_request.commands[i]) + "/machines", std::move(onMachines));
    }

    m_then = [this]
    {
        askInstalls();
    };

    next();
}

// The product and the version, from the command's own answer or, with an older server, from the list.
std::pair<std::string, std::string> Collector::installOf(const std::string& id, const Json& answer) const
{
    std::pair<std::string, std::string> install;

    if (answer["action"].asString() == "install")
    {
        install = { answer["subject"].asString(), answer["version"].asString() };
    }

    for (const Json& command : m_sources.list.array())
    {
        if (install.first.empty() && command["id"].asString() == id && command["action"].asString() == "install")
        {
            install = { command["product"].asString(), command["version"].asString() };
        }
    }

    return install;
}

// Machines that send no install logs still report how an install of that version went.
void Collector::askInstalls()
{
    for (const auto& [id, answer] : m_sources.commands)
    {
        const auto [product, version] = installOf(id, answer);

        if (product.empty() || version.empty())
        {
            continue;
        }

        auto done = [this, id = id](int status, const Json& b)
        {
            if (status == 200)
            {
                m_sources.installs[id] = b;
            }
        };

        ask("/admin/rollout?product=" + escape(product) + "&version=" + escape(version) + "&after=0", std::move(done));
    }

    m_then = [this]
    {
        outcomes();
    };

    next();
}

void Collector::outcomes()
{
    if (!m_failed && !m_refused)
    {
        readReport(); // half an answer would show machines as silent that are not
    }

    for (const auto& [id, answer] : m_sources.commands)
    {
        if (m_isAutomatic && answer["automatic"].asBool(false))
        {
            m_marked.insert(id);
        }
    }

    m_sources = {};
    const bool wanted = !m_failed && !m_refused && m_request.output;

    if (wanted)
    {
        askWhoApproved();
    }

    m_then = [this, wanted]
    {
        if (wanted && !m_refused)
        {
            outputs();
        }

        m_then = [this]
        {
            over();
        };

        next();
    };

    next();
}

void Collector::readReport()
{
    m_report = Report::read(m_sources);

    const auto isKnown = [](const Push& push)
    {
        return push.known;
    };

    const bool none = !m_request.plan && std::ranges::none_of(m_report.pushes, isKnown);
    if (none && !m_report.pushes.empty())
    {
        m_refused = true;
        m_problem = m_report.pushes[0].removed
                        ? "the fleet server removed that command and its results"
                        : "the fleet server does not have that command (it keeps the newest 500)";
    }

    m_wanted.clear();

    for (std::size_t i = 0; i < m_report.rows.size(); ++i)
    {
        fillIn(i);
    }

    changed();
}

// The output of a row that is here already, or that it is still to come.
void Collector::fillIn(std::size_t index)
{
    Row& row = m_report.rows[index];
    const auto it = m_got.find(keyOf(row));

    if (it == m_got.end() && row.hasText())
    {
        // nobody may take it for what the machine printed until it is here
        m_wanted[index] = row.text;
        row.text = m_request.output ? Row::Text::Fetching : Row::Text::NotFetched;
    }

    if (it == m_got.end() || row.text == Row::Text::None)
    {
        return;
    }

    row.text = it->second.text;
    row.part = it->second.part;
    row.out = it->second.out;
    row.err = it->second.err;
}

void Collector::askWhoApproved()
{
    for (const std::string& id : m_marked)
    {
        if (!m_automatic.count(id))
        {
            askWhoApproved(id);
        }
    }
}

// The server's mark is only the reason to look. Without an answer nothing is decided, and the next round asks again.
void Collector::askWhoApproved(const std::string& command)
{
    ask("/admin/commands/" + escape(command) + "/envelope",
        [this, command](int status, const Json& b)
        {
            if (status == 200 || status == 404)
            {
                m_automatic[command] = status == 200 && m_isAutomatic(command, b);
            }
        });
}

void Collector::over()
{
    m_busy = false;

    if (std::exchange(m_openAgain, false) && !m_refused)
    {
        openAgain();
        return poll();
    }

    ++m_rounds;

    if (onRound)
    {
        onRound();
    }
}

void Collector::outputs()
{
    for (std::size_t i = 0; i < m_report.rows.size(); ++i)
    {
        Row& row = m_report.rows[i];

        if (m_got.count(keyOf(row)))
        {
            continue;
        }

        const bool isOfPolicy = row.command.empty();

        if (isOfPolicy && row.settled)
        {
            findLog(i);
        }

        if (isOfPolicy || row.text != Row::Text::Fetching)
        {
            continue;
        }

        const auto known = m_automatic.find(row.command); // looked at because of the server's mark

        if (m_marked.count(row.command) && known == m_automatic.end())
        {
            row.text = Row::Text::NotFetched;
            continue;
        }

        const bool automatic = known != m_automatic.end() && known->second;
        auto fetch = std::make_shared<Fetch>(i, keyOf(row), outputPath(row, automatic), *m_texts);
        page(fetch);
    }
}

// An install the policy caused has a log id of the agent's own: the newest log of that product and version.
void Collector::findLog(std::size_t row)
{
    const std::string machine = m_report.rows[row].machine;
    ask("/admin/machines/" + escape(machine) + "/installs",
        [this, row, machine](int status, const Json& b)
        {
            if (status != 200 || !m_request.plan->version)
            {
                return;
            }

            for (const Json& l : b["installs"].array())
            {
                if (l["product"].asString() != m_request.plan->version->product ||
                    l["version"].asString() != m_request.plan->version->version)
                {
                    continue;
                }

                Row& one = m_report.rows[row];
                one.log = l["log"].asString();
                one.stored = l["output_bytes"].asInt(0);
                one.text = Row::Text::Fetching;
                m_wanted[row] = l["truncated"].asBool(false) ? Row::Text::Truncated : Row::Text::Complete;
                page(std::make_shared<Fetch>(row, keyOf(one),
                                             "/admin/machines/" + escape(machine) + "/installs/" + escape(one.log) +
                                                 "/output?after=",
                                             *m_texts));
                return;
            }
        });
}

void Collector::page(const std::shared_ptr<Fetch>& f)
{
    auto done = [this, f](int status, const Json& b)
    {
        if (status != 200)
        {
            failed(status);
            finished(f, false, false, false);
            return;
        }

        f->sealed = b["sealed"].asString();

        if (f->sealed == "unproven" && m_isAutomatic && !std::exchange(f->looked, true))
        {
            return look(f);
        }

        for (const Json& c : b["chunks"].array())
        {
            if (c["stream"].asString() == "sealed")
            {
                f->sealed = "no-key";
                continue;
            } // nothing opened it on the way

            if (c["stream"].asString() != "file")
            {
                (c["stream"].asString() == "err" ? f->err : f->out)
                    .add(c["data"].asString()); // collected files are not text
            }
        }

        const std::int64_t after = b["next"].asInt(f->after);
        if (b["more"].asBool(false) && after > f->after)
        {
            f->after = after;
            page(f);
            return;
        }

        const auto gone = [&b](const char* k)
        {
            return b[k].size() > 0 || b[k].asBool(false);
        };

        finished(f, true, b["truncated"].asBool(false), gone("removed") || gone("output_removed"));
    };

    ask(f->path + std::to_string(f->after), std::move(done),
        f->after > 0); // go on with an open text before starting another: at most kParallel are open
}

// Clear text of something that may be a script: what was signed decides how it is read, from where it stopped.
void Collector::look(const std::shared_ptr<Fetch>& f)
{
    const Row& one = m_report.rows[f->row];

    if (const auto known = m_automatic.find(one.command); known != m_automatic.end())
    {
        // another machine's output led to it
        if (known->second)
        {
            f->path = outputPath(one, true);
        }

        return page(f);
    }

    auto done = [this, f](int status, const Json& b)
    {
        if (status != 200 && status != 404)
        {
            failed(status);
            finished(f, false, false, false);
            return;
        }

        const Row& row = m_report.rows[f->row];
        const bool automatic = m_automatic[row.command] = status == 200 && m_isAutomatic(row.command, b);
        if (automatic)
        {
            f->path = outputPath(row, true);
        }

        page(f);
    };

    ask("/admin/commands/" + escape(one.command) + "/envelope", std::move(done), true);
}

std::string Collector::outputPath(const Row& r, bool automatic)
{
    return (automatic ? "/admin/automation/runs/" : "/admin/commands/") + escape(r.command) +
           "/output?machine=" + escape(r.machine) + "&after=";
}

Row::Text Collector::sealedText(const std::string& note, bool nothing, bool truncated)
{
    if (note == "opened")
    {
        return nothing ? Row::Text::Empty : truncated ? Row::Text::Truncated : Row::Text::Complete;
    }

    if (note == "server")
    {
        return truncated ? Row::Text::ServerPart : Row::Text::ServerOpened;
    }

    if (note == "server-part")
    {
        return Row::Text::ServerPart;
    }

    if (note == "unproven")
    {
        return Row::Text::Unproven;
    }

    if (note == "unchecked")
    {
        return Row::Text::Unchecked;
    }

    if (note == "missing")
    {
        return Row::Text::Incomplete;
    }

    return note == "forged" ? Row::Text::Forged : Row::Text::Sealed;
}

// Also for whoever signed a command: this computer may know more accounts by now. During a round it is done after it.
void Collector::openAgain()
{
    if (m_busy)
    {
        m_openAgain = true;
        return;
    }

    const auto matches = [](const auto& a)
    {
        return !a.second;
    };

    std::erase_if(m_automatic, matches);
    const auto has = [](const auto& g)
    {
        return g.second.text == Row::Text::Sealed || g.second.text == Row::Text::Unchecked ||
               g.second.text == Row::Text::Unproven;
    };

    std::erase_if(m_got, has);
}

void Collector::finished(const std::shared_ptr<Fetch>& f, bool ok, bool truncated, bool removed)
{
    Row& row = m_report.rows[f->row];
    ok = ok && f->out.finish(&row.out) && f->err.finish(&row.err);

    if (!ok)
    {
        row.text = Row::Text::NotFetched;
        row.out.clear();
        row.err.clear();
        changed();
        return;
    } // the next round tries again

    row.text = m_wanted[f->row];
    const bool nothing = row.out.empty() && row.err.empty();
    const bool byServer = f->sealed.starts_with("server");
    const bool doubt = f->sealed == "unproven" || f->sealed == "forged" ||
                       f->sealed == "unchecked"; // whatever else the server says of it
    row.part = doubt && f->sealed != "forged" && (removed || truncated);

    if (doubt)
    {
        row.text = sealedText(f->sealed, nothing, truncated);
    }
    else if (removed)
    {
        row.text = nothing ? Row::Text::Removed : byServer ? Row::Text::ServerPart : Row::Text::Incomplete;
    }
    else if (!f->sealed.empty())
    {
        row.text = sealedText(f->sealed, nothing, truncated);
    }
    else if (nothing && row.stored > 0)
    {
        row.text = Row::Text::Removed; // it was there a moment ago
    }
    else if (nothing && row.printed <= 0)
    {
        row.text = Row::Text::Empty;
    }
    else if (truncated)
    {
        row.text = Row::Text::Truncated;
    }

    m_got[f->key] = { row.text, row.part, row.out, row.err };
    changed();
}

} // namespace updraft::results
