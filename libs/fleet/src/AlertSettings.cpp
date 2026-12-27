#include "updraft/fleet/AlertSettings.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/AuditRecord.h"
#include "updraft/fleet/MachineTags.h"
#include "updraft/model/MailAddress.h"

#include <algorithm>
#include <set>

namespace updraft::fleet
{

using base::Json;
using base::Text;

namespace
{

bool plainText(const std::string& s, std::size_t most)
{
    return s.size() <= most && AuditEntry::isPlain(s);
}

// Reads the members of one object and remembers the first that is not as it should be, or is not known.
class Members
{
public:
    Members(const Json& j, std::string name, std::string* why)
        : m_j(j),
          m_name(std::move(name)),
          m_why(why)
    {
        if (!j.isObject())
        {
            fail("must be an object");
        }
    }

    Members& flag(const char* key, bool* out)
    {
        if (const Json* v = take(key))
        {
            if (v->isBool())
            {
                *out = v->asBool();
            }
            else
            {
                fail(std::string(key) + " must be true or false");
            }
        }

        return *this;
    }

    Members& text(const char* key, std::string* out)
    {
        if (const Json* v = take(key))
        {
            if (v->isString())
            {
                *out = v->asString();
            }
            else
            {
                fail(std::string(key) + " must be text");
            }
        }

        return *this;
    }

    Members& number(const char* key, int* out)
    {
        const Json* v = take(key);

        if (!v)
        {
            return *this;
        }

        const double n = v->isNumber() ? v->asNumber() : -1;
        if (n >= 0 && n <= 1e6 && n == double(int(n)))
        {
            *out = int(n);
        }
        else
        {
            fail(std::string(key) + " must be a whole number");
        }

        return *this;
    }

    const Json* take(const char* key)
    {
        m_known.insert(key);
        const Json& v = m_j[key];
        return m_j.isObject() && !v.isNull() ? &v : nullptr;
    }

    void fail(const std::string& what)
    {
        if (m_why->empty())
        {
            *m_why = (m_name.empty() ? "" : m_name + ": ") + what;
        }
    }

    void end()
    {
        if (m_j.isObject())
        {
            for (const auto& [key, v] : m_j.object())
            {
                if (!m_known.contains(key))
                {
                    fail("unknown key '" + Text::leftUtf16(key, 40) + "'");
                }
            }
        }
    }

private:
    const Json& m_j;
    std::string m_name;
    std::string* m_why;
    std::set<std::string> m_known;
};

void readRules(const Json& list, AlertSettings* out, std::string* why)
{
    if (!list.isArray() || list.size() > AlertSettings::kMaxRules)
    {
        *why = "rules: must be a list of at most 200";
        return;
    }

    std::set<std::string> seen;
    for (const Json& one : list.array())
    {
        AlertSettings::Rule r;
        Members m(one, "rules", why);
        m.text("rule", &r.rule).number("minutes", &r.minutes).end();

        if (r.rule.empty() || !plainText(r.rule, 100) || !seen.insert(r.rule).second)
        {
            m.fail("each names a rule, once");
        }

        if (const std::string p = AlertSettings::minutesProblem(r.minutes); !p.empty())
        {
            m.fail(p);
        }

        out->rules.push_back(std::move(r));
    }
}

} // namespace

std::string AlertSettings::minutesProblem(int minutes, int least)
{
    if (minutes >= least && minutes <= kMaxMinutes)
    {
        return {};
    }

    return least > 0 ? "From " + std::to_string(least) + " minutes to 7 days" : "At most 7 days";
}

std::optional<int> AlertSettings::minuteOfDay(std::string_view t)
{
    const auto digit = [&t](std::size_t i)
    {
        return t[i] >= '0' && t[i] <= '9';
    };

    if (t.size() != 5 || t[2] != ':' || !digit(0) || !digit(1) || !digit(3) || !digit(4))
    {
        return std::nullopt;
    }

    const int h = (t[0] - '0') * 10 + t[1] - '0', m = (t[3] - '0') * 10 + t[4] - '0';
    return h < 24 && m < 60 ? std::optional(h * 60 + m) : std::nullopt;
}

bool AlertSettings::quietAt(int now) const
{
    const auto a = minuteOfDay(quiet.from), b = minuteOfDay(quiet.to);

    if (!quiet.on || !a || !b || *a == *b)
    {
        return false;
    }

    return *a < *b ? now >= *a && now < *b : now >= *a || now < *b;
}

std::string AlertSettings::webhookProblem(const std::string& url)
{
    const auto u = base::Url::parse(url);

    const bool local =
        u && u->scheme() == "http" && (u->host() == "localhost" || u->host() == "127.0.0.1" || u->host() == "[::1]");
    if (!u || !u->hasAuthority() || u->host().empty() || !(u->scheme() == "https" || local))
    {
        return "the webhook address must be an https URL (http only to this machine)";
    }

    if (!u->userInfo().empty() || u->hasFragment())
    {
        return "the webhook address must not contain a user name, a password or a fragment";
    }

    return {};
}

std::string AlertSettings::problem(Field f) const
{
    const bool tags = contact.on && !contact.tag.empty();
    switch (f)
    {
    case Field::ContactMinutes:
        return contact.on ? minutesProblem(contact.minutes, kLeastSilentMinutes) : std::string();
    case Field::ContactTag:
        return tags && !MachineTags::valid(contact.tag) ? "That is not a tag" : std::string();
    case Field::QuietFrom:
        return quiet.on && !minuteOfDay(quiet.from) ? "A time like 22:00" : std::string();
    case Field::QuietTo:
        return !quiet.on                ? std::string()
               : !minuteOfDay(quiet.to) ? "A time like 07:00"
               : quiet.from == quiet.to ? "Must differ from the start"
                                        : std::string();
    default:
        break;
    }

    if (f == Field::WebhookUrl)
    {
        return webhook.on ? webhookProblem(webhook.url) : std::string();
    }

    if (f == Field::WebhookSecret)
    {
        if (!webhook.on || (webhook.secret.empty() && webhook.secretSet))
        {
            return {};
        }

        return webhook.secret.size() < kLeastWebhookSecret || !plainText(webhook.secret, kMaxSecret)
                   ? "At least 16 characters"
                   : std::string();
    }

    if (!mail.on)
    {
        return {};
    }

    switch (f)
    {
    case Field::MailServer:
        return MailAddress::hostProblem(mail.server);
    case Field::MailPort:
        return mail.port >= 1 && mail.port <= 65535 ? std::string() : "From 1 to 65535";
    case Field::MailSecurity:
        if (mail.security == "none")
        {
            return MailAddress::thisComputer(mail.server)
                       ? std::string()
                       : "Without encryption only to the fleet server's own computer";
        }

        return mail.security == "starttls" || mail.security == "tls" ? std::string() : "starttls, tls or none";
    case Field::MailUser:
        return plainText(mail.user, 254) ? std::string() : "One line, please";
    case Field::MailPassword:
        if (!plainText(mail.password, kMaxSecret))
        {
            return "One line, please";
        }

        return !mail.user.empty() && mail.password.empty() && !mail.passwordSet ? "Enter the password for this server"
                                                                                : std::string();
    case Field::MailFrom:
        return MailAddress::valid(mail.from) ? std::string() : "An address like updraft@example.com";
    case Field::MailTo:
        if (mail.to.empty())
        {
            return "Who gets the mail?";
        }

        if (mail.to.size() > kMaxReceivers)
        {
            return "At most 20 addresses";
        }

        for (const std::string& a : mail.to)
        {
            if (!MailAddress::valid(a))
            {
                return "Not an address: " + Text::leftUtf16(a, 60);
            }
        }

        return {};
    default:
        return {};
    }
}

std::string AlertSettings::problem() const
{
    static constexpr const char* kNames[] =
    {
        "contact minutes", "contact tag", "quiet from", "quiet to", "mail server", "mail port", "mail security",
        "mail user", "mail password", "mail from", "mail to", "webhook url", "webhook secret"
    };

    static_assert(std::size(kNames) == std::size_t(Field::Count));

    for (int i = 0; i < int(Field::Count); ++i)
    {
        if (const std::string why = problem(Field(i)); !why.empty())
        {
            return std::string(kNames[i]) + ": " + why;
        }
    }

    return {};
}

Json AlertSettings::toJson(bool secrets) const
{
    Json rs = Json::Array{}, to = Json::Array{};

    for (const Rule& r : rules)
    {
        rs.push(Json().set("rule", r.rule).set("minutes", r.minutes));
    }

    for (const std::string& a : mail.to)
    {
        to.push(a);
    }

    Json m = Json()
                 .set("on", mail.on)
                 .set("server", mail.server)
                 .set("port", mail.port)
                 .set("security", mail.security)
                 .set("user", mail.user)
                 .set("from", mail.from)
                 .set("to", std::move(to));
    Json w = Json().set("on", webhook.on).set("url", webhook.url);

    if (secrets && !mail.password.empty())
    {
        m.set("password", mail.password);
    }

    if (secrets && !webhook.secret.empty())
    {
        w.set("secret", webhook.secret);
    }

    if (!secrets)
    {
        m.set("password_set", mail.passwordSet || !mail.password.empty());
        w.set("secret_set", webhook.secretSet || !webhook.secret.empty());
    }

    return Json()
        .set("contact", Json().set("on", contact.on).set("minutes", contact.minutes).set("tag", contact.tag))
        .set("rules", std::move(rs))
        .set("help", help)
        .set("rights", rights)
        .set("trust", trust)
        .set("quiet", Json().set("on", quiet.on).set("from", quiet.from).set("to", quiet.to))
        .set("mail", std::move(m))
        .set("webhook", std::move(w));
}

// Only the shape; whether it can be used is problem(), after the secrets are there.
std::optional<AlertSettings> AlertSettings::read(const Json& j, std::string* why)
{
    AlertSettings s;
    why->clear();
    Members all(j, {}, why);

    if (const Json* c = all.take("contact"))
    {
        Members(*c, "contact", why)
            .flag("on", &s.contact.on)
            .number("minutes", &s.contact.minutes)
            .text("tag", &s.contact.tag)
            .end();
    }

    if (const Json* r = all.take("rules"))
    {
        readRules(*r, &s, why);
    }

    all.flag("help", &s.help).flag("rights", &s.rights).flag("trust", &s.trust);

    if (const Json* q = all.take("quiet"))
    {
        Members(*q, "quiet", why).flag("on", &s.quiet.on).text("from", &s.quiet.from).text("to", &s.quiet.to).end();
    }

    if (const Json* w = all.take("webhook"))
    {
        Members(*w, "webhook", why)
            .flag("on", &s.webhook.on)
            .text("url", &s.webhook.url)
            .text("secret", &s.webhook.secret)
            .flag("secret_set", &s.webhook.secretSet)
            .end();
    }

    if (const Json* m = all.take("mail"))
    {
        Members in(*m, "mail", why);
        in.flag("on", &s.mail.on)
            .text("server", &s.mail.server)
            .number("port", &s.mail.port)
            .text("security", &s.mail.security)
            .text("user", &s.mail.user);
        in.text("password", &s.mail.password).flag("password_set", &s.mail.passwordSet).text("from", &s.mail.from);

        const Json* to = in.take("to");
        if (to && (!to->isArray() || to->size() > kMaxReceivers))
        {
            in.fail("to must be a list of at most 20 addresses");
        }
        else if (to)
        {
            for (const Json& a : to->array())
            {
                s.mail.to.push_back(a.asString());
            }
        }

        in.end();
    }

    all.end();

    const std::size_t longest = std::max(
        { s.webhook.url.size(), s.contact.tag.size(), s.mail.server.size(), s.mail.from.size(), s.mail.user.size() });
    if (why->empty() && longest > 2000)
    {
        *why = "a text is too long";
    }

    return why->empty() ? std::optional(std::move(s)) : std::nullopt;
}

void AlertSettings::keepSecrets(const AlertSettings& stored)
{
    if (mail.password.empty() && !mail.user.empty() && mail.sameAccount(stored.mail))
    {
        mail.password = stored.mail.password;
    }

    if (webhook.secret.empty())
    {
        webhook.secret = stored.webhook.secret;
    }

    mail.passwordSet = !mail.password.empty(); // what the asker says of it does not count
    webhook.secretSet = !webhook.secret.empty();
}

} // namespace updraft::fleet
