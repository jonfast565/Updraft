#include "updraft/accounts/SsoConfig.h"

#include "updraft/accounts/OAuthAddress.h"

#include "updraft/accounts/AccountRules.h"
#include "updraft/accounts/Roles.h"
#include "updraft/base/Origin.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <functional>

namespace updraft::accounts
{

using base::Json;
using base::Text;
using base::Url;

namespace
{

using Setter = std::function<bool(const Json&, SsoConfig*)>;

bool shortText(const Json& v, std::string* out)
{
    if (!v.isString() || v.asString().empty() || v.asString().size() > 2048)
    {
        return false;
    }

    *out = v.asString();

    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20;
    };

    return std::ranges::none_of(*out, matches);
}

bool texts(const Json& v, std::vector<std::string>* out)
{
    if (!v.isArray() || v.size() == 0 || v.size() > 100)
    {
        return false;
    }

    out->clear();

    for (const Json& e : v.array())
    {
        if (!shortText(e, &out->emplace_back()))
        {
            return false;
        }
    }

    return true;
}

bool domains(const Json& v, std::vector<std::string>* out)
{
    if (!texts(v, out))
    {
        return false;
    }

    for (std::string& d : *out)
    {
        d = Text::lower(d);

        if (d.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos ||
            d.find('.') == std::string::npos)
        {
            return false;
        }
    }

    return true;
}

bool roles(const Json& v, std::map<std::string, Role>* out)
{
    if (!v.isObject() || v.size() == 0 || v.size() > 200)
    {
        return false;
    }

    for (const auto& [group, role] : v.object())
    {
        const auto parsedRoles = Roles::parse(role.asString());

        if (group.empty() || !parsedRoles)
        {
            return false;
        }

        (*out)[group] = *parsedRoles;
    }

    return true;
}

bool ports(const Json& v, std::vector<int>* out)
{
    if (!v.isArray() || v.size() == 0 || v.size() > 10)
    {
        return false;
    }

    for (const Json& p : v.array())
    {
        const auto number = p.integer();

        if (!number || *number < 1024 || *number > 65535)
        {
            return false;
        }

        out->push_back(int(*number));
    }

    return true;
}

bool flag(const Json& v, bool* out)
{
    *out = v.asBool();

    return v.isBool();
}

bool minutes(const Json& v, int* out)
{
    const auto number = v.integer();

    if (!number || *number < 5 || *number > 60)
    {
        return false;
    }

    *out = int(*number);

    return true;
}

const std::map<std::string, Setter>& setters()
{
    static const std::map<std::string, Setter> s =
    {
        {
            "name",
            [](const Json& v, SsoConfig* c)
            {
                return shortText(v, &c->name) && AccountRules::checkDisplayName(c->name).empty();
            }
        },
        {
            "issuer",
            [](const Json& v, SsoConfig* c)
            {
                return shortText(v, &c->issuer);
            }
        },
        {
            "public_url",
            [](const Json& v, SsoConfig* c)
            {
                return shortText(v, &c->publicUrl);
            }
        },
        {
            "client_id",
            [](const Json& v, SsoConfig* c)
            {
                return shortText(v, &c->clientId);
            }
        },
        {
            "client_secret",
            [](const Json& v, SsoConfig* c)
            {
                return shortText(v, &c->clientSecret);
            }
        },
        {
            "redirect_ports",
            [](const Json& v, SsoConfig* c)
            {
                return ports(v, &c->redirectPorts);
            }
        },
        {
            "scopes",
            [](const Json& v, SsoConfig* c)
            {
                return texts(v, &c->scopes) && std::ranges::find(c->scopes, "openid") != c->scopes.end();
            }
        },
        {
            "groups_claim",
            [](const Json& v, SsoConfig* c)
            {
                return shortText(v, &c->groupsClaim);
            }
        },
        {
            "group_roles",
            [](const Json& v, SsoConfig* c)
            {
                return roles(v, &c->groupRoles);
            }
        },
        {
            "email_domains",
            [](const Json& v, SsoConfig* c)
            {
                return domains(v, &c->emailDomains);
            }
        },
        {
            "hosted_domains",
            [](const Json& v, SsoConfig* c)
            {
                return domains(v, &c->hostedDomains);
            }
        },
        {
            "default_role",
            [](const Json& v, SsoConfig* c)
            {
                return (c->defaultRole = Roles::parse(v.asString())).has_value();
            }
        },
        {
            "require_second_factor",
            [](const Json& v, SsoConfig* c)
            {
                return flag(v, &c->requireSecondFactor);
            }
        },
        {
            "second_factor_values",
            [](const Json& v, SsoConfig* c)
            {
                return texts(v, &c->secondFactorValues);
            }
        },
        {
            "request_amr",
            [](const Json& v, SsoConfig* c)
            {
                return flag(v, &c->requestAmr);
            }
        },
        {
            "session_minutes",
            [](const Json& v, SsoConfig* c)
            {
                return minutes(v, &c->sessionMinutes);
            }
        },
    };

    return s;
}

} // namespace

bool SsoConfig::safeUrl(const std::string& text, bool loopbackHttp, bool allowQuery)
{
    const auto url = Url::parse(text);

    if (!url || !url->hasAuthority() || url->host().empty() || !url->userInfo().empty() || url->hasFragment() ||
        (url->hasQuery() && !allowQuery))
    {
        return false;
    }

    return url->scheme() == "https" || (loopbackHttp && url->scheme() == "http" && url->host() == "127.0.0.1");
}

// Microsoft's shared addresses stand for every tenant there is: a token from any company would do.
bool SsoConfig::sharedTenant(const std::string& issuer)
{
    const auto url = Url::parse(issuer);

    if (!url || !url->host().starts_with("login.microsoftonline."))
    {
        return false;
    }

    const auto parts = Text::split(url->path(), '/');
    const std::string tenant = parts.size() > 1 ? Text::lower(parts[1]) : std::string();
    const bool guid = tenant.size() == 36 && tenant.find_first_not_of("0123456789abcdef-") == std::string::npos;

    return !guid || tenant == "9188040d-6c67-4c5b-b112-36a304b66dad"; // the tenant of personal accounts
}

bool SsoConfig::parse(const Json& j, SsoConfig* out, std::string* why)
{
    const auto fail = [why](std::string text)
    {
        if (why)
        {
            *why = "sso: " + std::move(text);
        }

        return false;
    };

    if (!j.isObject())
    {
        return fail("must be a JSON object");
    }

    SsoConfig config;

    for (const auto& [key, value] : j.object())
    {
        const auto found = setters().find(key);

        if (found == setters().end())
        {
            return fail("unknown key '" + key + "'");
        }

        if (!found->second(value, &config))
        {
            return fail("'" + key + "' has the wrong type or value");
        }
    }

    if (config.name.empty() || config.issuer.empty() || config.clientId.empty())
    {
        return fail("name, issuer and client_id are needed");
    }

    const auto here = Url::parse(config.publicUrl);
    const bool address = here && !base::Origin::of(config.publicUrl).empty() && here->userInfo().empty() &&
                         !here->hasQuery() && !here->hasFragment() && (here->path().empty() || here->path() == "/");
    const bool local =
        address && here->scheme() == "http" && (here->host() == "127.0.0.1" || here->host() == "localhost");
    if (!address || (here->scheme() != "https" && !local))
    {
        return fail(
            "public_url is needed: the https address people type for this server, for example https://fleet.example.com:8444");
    }

    if (!safeUrl(config.issuer, false))
    {
        return fail("the issuer must be a plain https address");
    }

    if (sharedTenant(config.issuer))
    {
        return fail("the issuer must name one Entra tenant by its id, not common, organizations or consumers");
    }

    if (config.groupRoles.empty() && !config.defaultRole)
    {
        return fail("say who gets in: group_roles, or default_role with email_domains or hosted_domains");
    }

    if (config.defaultRole && config.emailDomains.empty() && config.hostedDomains.empty())
    {
        return fail(
            "default_role needs email_domains or hosted_domains: otherwise anyone with an account there would get in");
    }

    if (config.defaultRole == Role::Admin)
    {
        return fail("default_role cannot be admin: name a group in group_roles, or raise people one by one");
    }

    *out = config;

    return true;
}

bool SsoConfig::domainsLetIn(const Json& claims, std::string* why) const
{
    if (!hostedDomains.empty() &&
        std::ranges::find(hostedDomains, Text::lower(claims["hd"].asString())) == hostedDomains.end())
    {
        *why = "not in an allowed organisation";

        return false;
    }

    if (emailDomains.empty())
    {
        return true;
    }

    const bool verified = claims["email_verified"].asBool() ||
                          claims["email_verified"].asString() == "true"; // Google documents it as text
    if (!verified)
    {
        *why = "the e-mail address is not verified";

        return false;
    }

    const std::string& email = claims["email"].asString();
    const std::size_t at = email.rfind('@');
    const std::string domain = at == std::string::npos ? std::string() : Text::lower(email.substr(at + 1));
    if (std::ranges::find(emailDomains, domain) != emailDomains.end())
    {
        return true;
    }

    *why = "the e-mail address is not in an allowed domain";

    return false;
}

SsoConfig::Decision SsoConfig::decide(const Json& claims) const
{
    Decision decision;

    if (!domainsLetIn(claims, &decision.why))
    {
        return decision;
    }

    for (const Json& g : claims[groupsClaim].array())
    {
        const auto it = groupRoles.find(g.asString());
        if (it != groupRoles.end() && (!decision.role || Roles::covers(it->second, *decision.role)))
        {
            decision.role = it->second;
        }
    }

    if (!decision.role)
    {
        decision.role = defaultRole;
    }

    // Entra leaves the list out for people in very many groups and points at another service instead
    const bool left = claims["_claim_names"].contains(groupsClaim) || claims["hasgroups"].asBool();
    if (!decision.role)
    {
        decision.why =
            left ? "in too many groups for the provider to list; use app roles instead" : "in no allowed group";
    }

    return decision;
}

bool SsoConfig::provesSecondFactor(const Json& claims) const
{
    const auto counts = [this](const std::string& v)
    {
        return std::ranges::find(secondFactorValues, v) != secondFactorValues.end();
    };

    const auto& amr = claims["amr"].array();

    const auto matches = [&](const Json& v)
    {
        return counts(v.asString());
    };

    return counts(claims["acr"].asString()) || std::ranges::any_of(amr, matches);
}

bool SsoConfig::provesSecondFactor(const std::string& recorded) const
{
    for (const std::string& word : Text::split(recorded, ' '))
    {
        const std::string part = word.starts_with("acr=") ? word.substr(4) : word;
        if (!part.empty() && std::ranges::find(secondFactorValues, part) != secondFactorValues.end())
        {
            return true;
        }
    }

    return false;
}

std::string SsoConfig::pageRedirect() const
{
    return OAuthAddress::issuer(publicUrl) + "/oauth/company";
}

std::string SsoConfig::redirectPath() const
{
    return "/callback/" + base::Origin::tag(publicUrl);
}

std::string SsoConfig::amrOf(const Json& claims)
{
    std::string out;

    const auto add = [&out](const std::string& v)
    {
        const auto matches = [](char c)
        {
            return c > 0x20 && c < 0x7f;
        };

        const bool plain = !v.empty() && v.size() <= 60 && std::ranges::all_of(v, matches);
        if (plain && out.size() < 200)
        {
            out += (out.empty() ? "" : " ") + v;
        }
    };

    for (const Json& v : claims["amr"].array())
    {
        add(v.asString());
    }

    if (!claims["acr"].asString().empty())
    {
        add("acr=" + claims["acr"].asString());
    }

    return out;
}

} // namespace updraft::accounts
