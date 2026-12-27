#include "updraft/agent/OwnRights.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"

#include <utility>

namespace updraft::agent
{

using base::Json;
using ipc::Reply;
using Is = AccountReport::Is;

OwnRights::OwnRights(io::Scheduler& scheduler, const AgentConfig::SelfServe& config, Host host, HelpKeeper* help)
    : m_config(config),
      m_host(std::move(host)),
      m_help(help),
      m_accounts(
          scheduler, std::chrono::minutes(1),
          [this]
          {
              m_host.changed();
          },
          m_host.accounts)
{}

bool OwnRights::offered() const
{
    return m_host.terms && (m_host.terms->any() || (m_host.can && (m_help || !m_config.admin.empty())));
}

void OwnRights::changed()
{
    m_accounts.forget();
    m_host.changed();
}

std::optional<Reply> OwnRights::handle(const std::string& method, const Json& p, const ipc::Peer& peer)
{
    const auto done = [](const std::string& why)
    {
        return why.empty() ? Reply::ok() : Reply::fail(why);
    };

    if (method != "rights" && method != "becomeAdmin" && method != "endRights" && method != "askForRights")
    {
        return std::nullopt;
    }

    if (!offered())
    {
        return Reply::fail("off");
    }

    if (method == "rights")
    {
        return Reply::ok(view(peer));
    }

    if (method == "becomeAdmin")
    {
        return done(become(p, peer));
    }

    if (method == "askForRights")
    {
        return done(ask(p, peer));
    }

    const std::string account = m_host.account(peer); // ending is always possible, whatever is switched off by now
    return done(!account.empty() && m_host.terms->endNow(account) ? "" : "no-rights");
}

int OwnRights::may(const std::string& account) const
{
    const auto it = m_config.admin.find(account);
    return m_host.can && it != m_config.admin.end() ? it->second : 0;
}

std::string OwnRights::refusal(const std::string& account) const
{
    if (account.empty())
    {
        return "not-local";
    }

    if (!m_accounts.last())
    {
        return {}; // not looked yet: it is looked at again before anything is done
    }

    const AccountReport& now = *m_accounts.last();

    if (!now.reason.empty())
    {
        return now.reason;
    }

    const auto* a = now.find(account);

    if (!a)
    {
        return "not-local";
    }

    if (a->fixed != AccountReport::Fixed::No)
    {
        return "system-account";
    }

    return a->admin == Is::Unknown ? "admin-unknown" : "";
}

Json OwnRights::view(const ipc::Peer& peer)
{
    const std::string account = m_host.account(peer), no = refusal(account);
    m_accounts.refresh(base::Time::now());
    const auto* a = m_accounts.last() ? m_accounts.last()->find(account) : nullptr;
    const AdminTerm* t = account.empty() ? nullptr : m_host.terms->of(account);
    const bool admin = a && a->admin == Is::Yes;
    Json o = Json()
                 .set("account", account)
                 .set("known", m_accounts.last().has_value())
                 .set("admin", admin)
                 .set("why_not", no)
                 .set("may", no.empty() ? may(account) : 0)
                 .set("ask", no.empty() && m_host.can && m_help != nullptr)
                 .set("doing", !account.empty() && m_doing == account);

    if (const auto r = m_results.find(account); r != m_results.end())
    {
        o.set("result", r->second);
    }

    if (t)
    {
        o.set("state", AdminTerm::name(t->state))
            .set("left_s", std::int64_t(m_host.terms->left(*t).count()))
            .set("minutes", t->minutes)
            .set("trouble", t->trouble);
    }

    return o;
}

std::string OwnRights::become(const Json& p, const ipc::Peer& peer)
{
    const std::string account = m_host.account(peer), reason = base::Text::trimmed(p["reason"].asString());
    const std::int64_t minutes = p["minutes"].integer().value_or(0);

    if (const std::string why = refusal(account); !why.empty())
    {
        return why;
    }

    if (may(account) == 0)
    {
        return "not-listed";
    }

    if (minutes < fleet::AccountChange::kLeastMinutes || minutes > may(account))
    {
        return "too-long";
    }

    if (reason.empty())
    {
        return "reason";
    }

    if (!m_doing.empty())
    {
        return "busy";
    }

    m_doing = account;
    m_results.erase(account);
    return m_host.terms->give({ account, int(minutes), "ahead", {}, reason }, {},
                              [this, account](const AdminTerms::Outcome& o)
                              {
                                  m_doing.clear();

                                  if (o.outcome != "applied" || !o.code.empty())
                                  {
                                      m_results[account] = o.code.empty() ? "failed" : o.code;
                                  }

                                  changed();
                              });
}

std::string OwnRights::ask(const Json& p, const ipc::Peer& peer)
{
    const std::string account = m_host.account(peer);

    if (!m_host.can || !m_help)
    {
        return "off";
    }

    if (const std::string why = refusal(account); !why.empty())
    {
        return why;
    }

    if (const auto* a = m_accounts.last() ? m_accounts.last()->find(account) : nullptr;
        a && a->admin == Is::Yes && !m_host.terms->of(account))
    {
        return "unchanged";
    }

    return m_help->askForRights(account, p["minutes"].integer().value_or(0), p["reason"].asString(), peer);
}

} // namespace updraft::agent
