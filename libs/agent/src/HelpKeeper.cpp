#include "updraft/agent/HelpKeeper.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/model/HelpState.h"

#include <algorithm>

namespace updraft::agent
{

using base::Json;
using base::Time;
using ipc::Reply;

HelpKeeper::HelpKeeper(Host host)
    : m_host(std::move(host))
{
    read(m_host.saved());
}

std::optional<Reply> HelpKeeper::handle(const std::string& method, const Json& p, const ipc::Peer& peer)
{
    if (method == "help")
    {
        return Reply::ok(list(peer));
    }

    if (method == "helpProblems")
    {
        return Reply::ok(showProblems());
    }

    if (method != "askForHelp")
    {
        return std::nullopt;
    }

    const std::string why = ask(p, peer);

    return why.empty() ? Reply::ok() : Reply::fail(why);
}

int HelpKeeper::left() const
{
    const auto since = m_host.now() - std::chrono::hours(24);

    const auto matches = [&](const Asked& a)
    {
        return Time::parseIso(a.request.at).value_or(since) > since;
    };

    const auto today = std::ranges::count_if(m_all, matches);

    return std::max(0, HelpRequest::kPerDay - int(today));
}

Json HelpKeeper::list(const ipc::Peer& peer) const
{
    Json all
    {
        Json::Array{}
    };

    for (auto a = m_all.rbegin(); a != m_all.rend(); ++a)
    {
        if (mine(*a, peer))
        {
            all.push(
                a->request.toJson().set("state", a->state.empty() ? "waiting" : a->state).set("changed", a->changed));
        }
    }

    return Json().set("requests", std::move(all)).set("left", left()).set("shared", account(peer).empty());
}

Json HelpKeeper::showProblems()
{
    m_shown.emplace_back(base::Crypto::toHex(base::Crypto::randomBytes(8)), m_host.problems());

    if (m_shown.size() > 8)
    {
        m_shown.pop_front();
    }

    Json lines
    {
        Json::Array{}
    };

    for (const auto& p : m_shown.back().second)
    {
        lines.push(Json().set("at", p.at).set("text", p.text));
    }

    return Json().set("token", m_shown.back().first).set("problems", std::move(lines));
}

std::string HelpKeeper::ask(const Json& p, const ipc::Peer& peer)
{
    HelpRequest request;
    request.subject = p["subject"].asString();
    request.note = base::Text::trimmed(p["note"].asString());

    if (const std::string& token = p["token"].asString(); !token.empty())
    {
        const auto matches = [&](const auto& s)
        {
            return s.first == token;
        };

        const auto it = std::ranges::find_if(m_shown, matches);

        if (it == m_shown.end())
        {
            return "problems-gone"; // nothing goes that was not shown
        }

        request.problems = it->second;
    }

    return send(std::move(request), peer);
}

std::string HelpKeeper::askForRights(const std::string& name, std::int64_t minutes, const std::string& reason,
                                     const ipc::Peer& peer)
{
    HelpRequest request;
    request.subject = HelpRequest::kRights;
    request.note = base::Text::trimmed(reason);
    request.account = name;
    request.minutes = minutes;

    return send(std::move(request), peer);
}

std::string HelpKeeper::send(HelpRequest r, const ipc::Peer& peer)
{
    r.id = base::Crypto::toHex(base::Crypto::randomBytes(12));
    r.at = Time::toIso(m_host.now());

    if (const std::string why = r.problem(); !why.empty())
    {
        return why;
    }

    if (left() == 0)
    {
        return "too-many";
    }

    m_host.send(r);
    m_all.push_back({ r, account(peer), {}, r.at });
    keep();

    const std::string name = ipc::Peer::nameOf(peer);

    m_host.record((name.empty() ? "somebody" : name) + " at this computer asked for " +
                  (r.forRights() ? "administrator rights" : "help"));
    m_host.changed();
    return {};
}

void HelpKeeper::answered(const Json& answer)
{
    if (!answer.contains("help"))
    {
        return;
    }

    const auto states = HelpState::read(answer["help"]);

    if (!states)
    {
        return;
    }

    m_seen = HelpState::seen(answer["help"]);

    bool news = false;

    for (const HelpState& s : *states)
    {
        const auto matches = [&](const Asked& one)
        {
            return one.request.id == s.id;
        };

        const auto found = std::ranges::find_if(m_all, matches);

        if (found == m_all.end() || found->state == HelpState::name(s.state))
        {
            continue;
        }

        found->state = HelpState::name(s.state);
        found->changed = s.at;
        news = true;
    }

    if (!news)
    {
        return;
    }

    keep();
    m_host.changed();
}

void HelpKeeper::forget()
{
    if (!m_all.empty() || !m_host.saved().empty())
    {
        m_host.save({});
    }

    m_all.clear();
}

void HelpKeeper::read(const std::string& saved)
{
    const auto all = Json::parse(saved);

    if (!all || !all->isArray())
    {
        return;
    }

    for (const Json& j : all->array())
    {
        if (auto request = HelpRequest::read(j["request"]))
        {
            m_all.push_back(
                { std::move(*request), j["who"].asString(), j["state"].asString(), j["changed"].asString() });
        }
    }
}

void HelpKeeper::keep()
{
    const auto old = m_host.now() - std::chrono::days(kKeptDays);

    const auto matches = [&](const Asked& a)
    {
        return Time::parseIso(a.changed).value_or(old) <= old;
    };

    std::erase_if(m_all, matches);

    if (m_all.size() > kKept)
    {
        m_all.erase(m_all.begin(), m_all.end() - std::ptrdiff_t(kKept));
    }

    Json all
    {
        Json::Array{}
    };

    for (const Asked& a : m_all)
    {
        all.push(Json()
                     .set("request", a.request.toJson())
                     .set("who", a.who)
                     .set("state", a.state)
                     .set("changed", a.changed));
    }

    m_host.save(all.dump());
}

} // namespace updraft::agent
