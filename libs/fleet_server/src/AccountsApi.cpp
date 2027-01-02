#include "AccountsApi.h"

#include "Asked.h"
#include "Replies.h"
#include "updraft/accounts/AccessKey.h"

#include "updraft/accounts/EndpointTable.h"
#include "updraft/accounts/Roles.h"
#include "updraft/base/Time.h"

#include <chrono>

using namespace updraft::accounts;
using updraft::base::Json;

namespace
{

constexpr std::size_t kMaxBody = 64 * 1024;
constexpr std::int64_t kTouchEvery = 60;

} // namespace

AccountsApi::AccountsApi(updraft::db::Database& db, Options o, SignInMethod::Exclusive exclusive)
    : m_opt(
          [&]
          {
              if (!o.now)
              {
                  o.now = []
                  {
                      return std::int64_t(std::chrono::duration_cast<std::chrono::seconds>(
                                              updraft::base::Time::now().time_since_epoch())
                                              .count());
                  };
              }

              return std::move(o);
          }()),
      m_store(db),
      m_keys(db),
      m_admin(m_store, m_opt.events, m_opt.now),
      m_guard(m_opt.clock),
      m_clients(
      {
          m_store,
          m_admin,
          [this]
          {
              return m_sso.get();
          },
          [this](const Account& a)
          {
              return m_callers.passwordAllowed(a);
          },
          [this](const Account& a)
          {
              return m_callers.owedBy(a);
          },
          m_opt.now
      }),
      m_parts{ m_opt, m_store, m_keys, m_admin, m_guard, m_clients, m_password, m_sso },
      m_callers(m_parts),
      m_signIns(m_parts, m_callers),
      m_own(m_parts, m_callers, m_signIns),
      m_accessKeys(m_parts, m_callers, m_signIns),
      m_people(m_parts, m_callers),
      m_password(std::make_unique<PasswordSignIn>(m_store, m_guard, exclusive, m_opt.now, m_opt.passwordCost))
{
    if (m_opt.sso)
    {
        m_sso =
            std::make_unique<SsoSignIn>(*m_opt.sso, m_opt.fetch, m_store, m_admin, exclusive, m_opt.now, m_opt.clock);
    }
}

bool AccountsApi::start(std::string* err)
{
    return m_store.createTables(err);
}

const std::map<std::string, AccountsApi::Handler>& AccountsApi::handlers()
{
    using A = AccountsApi;
    using P = AccountAdminApi;

    static const std::map<std::string, Handler> h =
    {
        {
            "GET /admin/sign-in",
            &A::pass<&A::m_signIns, &SignIns::signInOptions>
        },
        {
            "POST /admin/session",
            &A::pass<&A::m_signIns, &SignIns::signIn>
        },
        {
            "POST /admin/session/code",
            &A::pass<&A::m_signIns, &SignIns::signInCode>
        },
        {
            "POST /admin/session/sso/start",
            &A::pass<&A::m_signIns, &SignIns::ssoStart>
        },
        {
            "POST /admin/session/sso/finish",
            &A::pass<&A::m_signIns, &SignIns::ssoFinish>
        },
        {
            "POST /admin/session/renew",
            &A::pass<&A::m_signIns, &SignIns::renew>
        },
        {
            "DELETE /admin/session",
            &A::pass<&A::m_signIns, &SignIns::signOut>
        },
        {
            "GET /admin/session",
            &A::pass<&A::m_signIns, &SignIns::whoAmI>
        },
        {
            "POST /admin/session/password",
            &A::pass<&A::m_own, &OwnAccountApi::changePassword>
        },
        {
            "POST /admin/session/confirm",
            &A::pass<&A::m_own, &OwnAccountApi::confirm>
        },
        {
            "POST /admin/session/two-factor",
            &A::pass<&A::m_own, &OwnAccountApi::beginSecondFactor>
        },
        {
            "POST /admin/session/two-factor/confirm",
            &A::pass<&A::m_own, &OwnAccountApi::confirmSecondFactor>
        },
        {
            "POST /admin/session/two-factor/remove",
            &A::pass<&A::m_own, &OwnAccountApi::removeSecondFactor>
        },
        {
            "POST /admin/session/two-factor/recovery-codes",
            &A::pass<&A::m_own, &OwnAccountApi::freshRecoveryCodes>
        },
        {
            "PUT /admin/session/operator-key",
            &A::pass<&A::m_own, &OwnAccountApi::setOwnKey>
        },
        {
            "GET /admin/access-keys",
            &A::pass<&A::m_accessKeys, &AccessKeysApi::accessKeys>
        },
        {
            "POST /admin/access-keys",
            &A::pass<&A::m_accessKeys, &AccessKeysApi::makeAccessKey>
        },
        {
            "DELETE /admin/access-keys/*",
            &A::pass<&A::m_accessKeys, &AccessKeysApi::endAccessKey>
        },
        {
            "GET /admin/session/all",
            &A::pass<&A::m_own, &OwnAccountApi::ownSessions>
        },
        {
            "DELETE /admin/session/all/*",
            &A::pass<&A::m_own, &OwnAccountApi::endOwnSession>
        },
        {
            "GET /admin/accounts",
            &A::pass<&A::m_people, &P::listAccounts>
        },
        {
            "POST /admin/accounts",
            &A::pass<&A::m_people, &P::createAccount>
        },
        {
            "PUT /admin/accounts/*",
            &A::pass<&A::m_people, &P::changeAccount>
        },
        {
            "POST /admin/accounts/*/password",
            &A::pass<&A::m_people, &P::resetPassword>
        },
        {
            "POST /admin/accounts/*/reset-two-factor",
            &A::pass<&A::m_people, &P::resetSecondFactor>
        },
        {
            "POST /admin/accounts/*/link",
            &A::pass<&A::m_people, &P::linkAccount>
        },
        {
            "GET /admin/accounts/*/sessions",
            &A::pass<&A::m_people, &P::accountSessions>
        },
        {
            "DELETE /admin/accounts/*/sessions/*",
            &A::pass<&A::m_people, &P::endAccountSession>
        },
        {
            "GET /admin/settings",
            &A::pass<&A::m_people, &P::settings>
        },
        {
            "PUT /admin/settings",
            &A::pass<&A::m_people, &P::changeSettings>
        },
    };

    return h;
}

void AccountsApi::record(const std::string& kind, const Request& r, const std::string& subject,
                         const std::string& detail) const
{
    m_admin.record(kind, { m_callers.whoIs(r).label(), r.client.address }, subject, detail);
}

bool AccountsApi::admit(const ResponderPtr& s, const Request& r, const Caller& c)
{
    m_signIns.countRefused();

    for (const char* own :
    {
        "/admin/session", "/admin/accounts", "/admin/settings", "/admin/access-keys"
    }) // before anything reads it; commands and rules may be larger
    {
        if (r.path.starts_with(own) && r.body.size() > kMaxBody)
        {
            return Replies::refuse(s, 413, "request too large"), false;
        }
    }

    const auto match = EndpointTable::find(r.method, r.path);
    const bool open = match.endpoint && match.endpoint->access == Access::Open;

    if (c.kind == Caller::Kind::Nobody && !open && m_opt.refused)
    {
        m_opt.refused(r, false, "not signed in, or a wrong token");
    }

    if (c.kind == Caller::Kind::Nobody && !open)
    {
        const bool key = Asked::bearer(r).starts_with(AccessKey::kPrefix);

        return Replies::refuse(
                   s, 401,
                   key ? "This access key does not work here. Outside of /mcp only one that may run commands "
                         "does, for what a build step needs."
                       : "sign in first (or the session has ended)"),
               false;
    }

    if (!match.endpoint)
    {
        return match.pathKnown ? Replies::refuse(s, 405, "method not allowed") : Replies::refuse(s, 404, "not found"),
               false;
    }

    if (!allowed(s, r, *match.endpoint, c))
    {
        return false;
    }

    // the console's own polling says so in a header: it does not keep an unattended session alive
    const bool person = c.kind == Caller::Kind::Person && r.header("x-updraft-background").empty() &&
                        match.endpoint->access != Access::Renewal;
    if (person && m_opt.now() - c.session.lastUsed >= kTouchEvery)
    {
        m_store.touch(c.session.id, m_opt.now());
    }

    const auto own = handlers().find(std::string(match.endpoint->method) + " " + std::string(match.endpoint->pattern));

    if (own == handlers().end())
    {
        return true;
    }

    own->second(*this, s, r, c);
    return false;
}

// What a program may do with somebody's key: what the key is for, and never more than its owner may do now. It has no
// way to accounts, sign-in settings or keys, so one that leaked can't become a lasting way in.
std::string AccountsApi::programProblem(const Endpoint& e, const Caller& c)
{
    const auto needs = KeyScopes::of(e);
    const std::string what = c.client ? "connection" : "access key";

    if (!needs || handlers().contains(std::string(e.method) + " " + std::string(e.pattern)))
    {
        return "Only a person can do this, not an access key or a connected program.";
    }

    if (!c.owes.empty())
    {
        return "The owner of this " + what + " has to sign in and settle something first.";
    }

    if (!c.key.may(*needs) && !(KeyScopes::goesWithRun(e) && c.key.may(KeyScope::Run)))
    {
        return "This " + what + " was not made for that: it needs '" + KeyScopes::name(*needs) + "'.";
    }

    const Role role = e.access == Access::Viewer     ? Role::Viewer
                      : e.access == Access::Operator ? Role::Operator
                                                     : Role::Admin;

    return Roles::covers(c.role(), role)
               ? std::string()
               : std::string("This needs the ") + Roles::name(role) + " role; the owner of this " + what + " is " +
                     Roles::name(c.role()) + ".";
}

bool AccountsApi::programAllowed(const ResponderPtr& s, const Request& r, const Endpoint& e, const Caller& c) const
{
    const std::string why = programProblem(e, c);

    if (why.empty())
    {
        return true;
    }

    if (m_opt.refused)
    {
        m_opt.refused(r, true, why);
    }

    Replies::refuse(s, 403, why);
    return false;
}

bool AccountsApi::openAllowed(const ResponderPtr& responder, const Request& request) const
{
    // Browsers put an Origin on what a page sends; our programs never do. Without this, any page open on the
    // server's machine could guess passwords from loopback, or at least use up its tries.
    if (request.method != "GET" && !request.header("origin").empty())
    {
        return Replies::refuse(responder, 403, "Sign in with the console or updraftctl, not from a web page."), false;
    }

    if (request.method == "GET" || safeChannel(request))
    {
        return true;
    }

    return Replies::refuse(
               responder, 403,
               "Signing in needs https (or this very machine): a password must not cross the network in the clear."),
           false;
}

bool AccountsApi::roleAllowed(const ResponderPtr& responder, const Request& request, const Endpoint& endpoint,
                              const Caller& caller) const
{
    if (caller.kind != Caller::Kind::Person)
    {
        return Replies::refuse(responder, 403, "This needs a person's account."), false;
    }

    const Role needs = endpoint.access == Access::Viewer     ? Role::Viewer
                       : endpoint.access == Access::Operator ? Role::Operator
                                                             : Role::Admin;

    if (Roles::covers(caller.role(), needs))
    {
        return endpoint.access != Access::Approving || m_callers.sure(responder, caller);
    }

    if (m_opt.refused)
    {
        m_opt.refused(request, true, std::string("needs the ") + Roles::name(needs) + " role");
    }

    Replies::refuse(responder, 403,
                    std::string("This needs the ") + Roles::name(needs) + " role; yours is " +
                        Roles::name(caller.role()) + ".",
                    Json().set("needs", Roles::name(needs)));
    return false;
}

bool AccountsApi::allowed(const ResponderPtr& responder, const Request& request, const Endpoint& endpoint,
                          const Caller& caller) const
{
    if (caller.kind == Caller::Kind::Program)
    {
        return programAllowed(responder, request, endpoint, caller);
    }

    if (endpoint.access == Access::Open)
    {
        return openAllowed(responder, request);
    }

    if (endpoint.access == Access::Renewal)
    {
        return true;
    }

    if (endpoint.access == Access::Automatic)
    {
        return Replies::refuse(
                   responder, 403,
                   "Only an access key made for that can do this. A person approves a command with a key of their own."),
               false;
    }

    if (caller.kind == Caller::Kind::Lapsed)
    {
        return Replies::refuse(responder, 401, "the company sign-in is due for renewal", Json().set("renew", true)),
               false;
    }

    if (endpoint.access == Access::SignedIn)
    {
        return true;
    }

    const bool needsPerson = endpoint.access >= Access::OwnAccount && endpoint.access <= Access::OwnAccountFull;
    if (needsPerson && caller.kind != Caller::Kind::Person)
    {
        return Replies::refuse(responder, 403, "This needs a person's account. Sign in with a user name."), false;
    }

    if (endpoint.access == Access::OwnAccount)
    {
        return true;
    }

    if (!caller.owes.empty())
    {
        return Replies::refuse(responder, 403,
                               caller.owes == "password" ? "Choose a new password first."
                                                         : "Set up a second factor first.",
                               Json().set("owes", caller.owes)),
               false;
    }

    return endpoint.access == Access::OwnAccountFull || roleAllowed(responder, request, endpoint, caller);
}
