#include "updraft/fleet/AlertSettings.h"

#include "Members.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/model/MailAddress.h"
#include "updraft/rule_lang/MachineTags.h"

#include <algorithm>
#include <set>

namespace updraft::fleet
{

using base::Json;
using base::Text;

bool AlertSettings::plainText(const std::string& s, std::size_t most)
{
    return s.size() <= most && AuditEntry::isPlain(s);
}

void AlertSettings::readRules(const Json& list, AlertSettings* out, std::string* why)
{
    if (!list.isArray() || list.size() > AlertSettings::kMaxRules)
    {
        *why = "rules: must be a list of at most 200";

        return;
    }

    std::set<std::string> seen;
    for (const Json& one : list.array())
    {
        AlertSettings::Rule rule;
        Members members(one, "rules", why);

        members.text("rule", &rule.rule).number("minutes", &rule.minutes).end();

        if (rule.rule.empty() || !plainText(rule.rule, 100) || !seen.insert(rule.rule).second)
        {
            members.fail("each names a rule, once");
        }

        if (const std::string minutesProblem = AlertSettings::minutesProblem(rule.minutes); !minutesProblem.empty())
        {
            members.fail(minutesProblem);
        }

        out->rules.push_back(std::move(rule));
    }
}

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

    const int h = (t[0] - '0') * 10 + t[1] - '0';
    const int m = (t[3] - '0') * 10 + t[4] - '0';

    return h < 24 && m < 60 ? std::optional(h * 60 + m) : std::nullopt;
}

bool AlertSettings::quietAt(int now) const
{
    const auto minute = minuteOfDay(quiet.from);
    const auto otherMinute = minuteOfDay(quiet.to);

    if (!quiet.on || !minute || !otherMinute || *minute == *otherMinute)
    {
        return false;
    }

    return *minute < *otherMinute ? now >= *minute && now < *otherMinute : now >= *minute || now < *otherMinute;
}

std::string AlertSettings::webhookProblem(const std::string& url)
{
    const auto parsedUrl = base::Url::parse(url);

    const bool local =
        parsedUrl && parsedUrl->scheme() == "http" &&
        (parsedUrl->host() == "localhost" || parsedUrl->host() == "127.0.0.1" || parsedUrl->host() == "[::1]");
    if (!parsedUrl || !parsedUrl->hasAuthority() || parsedUrl->host().empty() ||
        !(parsedUrl->scheme() == "https" || local))
    {
        return "the webhook address must be an https URL (http only to this machine)";
    }

    if (!parsedUrl->userInfo().empty() || parsedUrl->hasFragment())
    {
        return "the webhook address must not contain a user name, a password or a fragment";
    }

    return {};
}

std::string AlertSettings::quietEndProblem() const
{
    if (!minuteOfDay(quiet.to))
    {
        return "A time like 07:00";
    }

    return quiet.from == quiet.to ? "Must differ from the start" : std::string();
}

std::string AlertSettings::webhookSecretProblem() const
{
    if (!webhook.on || (webhook.secret.empty() && webhook.secretSet))
    {
        return {};
    }

    return webhook.secret.size() < kLeastWebhookSecret || !plainText(webhook.secret, kMaxSecret)
               ? "At least 16 characters"
               : std::string();
}

std::string AlertSettings::receiversProblem() const
{
    if (mail.to.empty())
    {
        return "Who gets the mail?";
    }

    if (mail.to.size() > kMaxReceivers)
    {
        return "At most 20 addresses";
    }

    for (const std::string& address : mail.to)
    {
        if (!MailAddress::valid(address))
        {
            return "Not an address: " + Text::leftUtf16(address, 60);
        }
    }

    return {};
}

std::string AlertSettings::mailProblem(Field f) const
{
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
        return receiversProblem();
    default:
        return {};
    }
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
        return quiet.on ? quietEndProblem() : std::string();
    case Field::WebhookUrl:
        return webhook.on ? webhookProblem(webhook.url) : std::string();
    case Field::WebhookSecret:
        return webhookSecretProblem();
    default:
        return mail.on ? mailProblem(f) : std::string();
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
    Json rs = Json::Array{};
    Json to = Json::Array{};

    for (const Rule& r : rules)
    {
        rs.push(Json().set("rule", r.rule).set("minutes", r.minutes));
    }

    for (const std::string& a : mail.to)
    {
        to.push(a);
    }

    Json json = Json()
                    .set("on", mail.on)
                    .set("server", mail.server)
                    .set("port", mail.port)
                    .set("security", mail.security)
                    .set("user", mail.user)
                    .set("from", mail.from)
                    .set("to", std::move(to));
    Json otherJson = Json().set("on", webhook.on).set("url", webhook.url);

    if (secrets && !mail.password.empty())
    {
        json.set("password", mail.password);
    }

    if (secrets && !webhook.secret.empty())
    {
        otherJson.set("secret", webhook.secret);
    }

    if (!secrets)
    {
        json.set("password_set", mail.passwordSet || !mail.password.empty());
        otherJson.set("secret_set", webhook.secretSet || !webhook.secret.empty());
    }

    return Json()
        .set("contact", Json().set("on", contact.on).set("minutes", contact.minutes).set("tag", contact.tag))
        .set("rules", std::move(rs))
        .set("help", help)
        .set("rights", rights)
        .set("trust", trust)
        .set("quiet", Json().set("on", quiet.on).set("from", quiet.from).set("to", quiet.to))
        .set("mail", std::move(json))
        .set("webhook", std::move(otherJson));
}

void AlertSettings::readMail(const Json& o, Mail* out, std::string* why)
{
    Members in(o, "mail", why);

    in.flag("on", &out->on)
        .text("server", &out->server)
        .number("port", &out->port)
        .text("security", &out->security)
        .text("user", &out->user);
    in.text("password", &out->password).flag("password_set", &out->passwordSet).text("from", &out->from);

    const Json* to = in.take("to");
    if (to && (!to->isArray() || to->size() > kMaxReceivers))
    {
        in.fail("to must be a list of at most 20 addresses");
    }
    else if (to)
    {
        for (const Json& address : to->array())
        {
            out->to.push_back(address.asString());
        }
    }

    in.end();
}

// Only the shape; whether it can be used is problem(), after the secrets are there.
std::optional<AlertSettings> AlertSettings::read(const Json& j, std::string* why)
{
    AlertSettings settings;

    why->clear();

    Members all(j, {}, why);

    if (const Json* taken = all.take("contact"))
    {
        Members(*taken, "contact", why)
            .flag("on", &settings.contact.on)
            .number("minutes", &settings.contact.minutes)
            .text("tag", &settings.contact.tag)
            .end();
    }

    if (const Json* taken = all.take("rules"))
    {
        readRules(*taken, &settings, why);
    }

    all.flag("help", &settings.help).flag("rights", &settings.rights).flag("trust", &settings.trust);

    if (const Json* taken = all.take("quiet"))
    {
        Members(*taken, "quiet", why)
            .flag("on", &settings.quiet.on)
            .text("from", &settings.quiet.from)
            .text("to", &settings.quiet.to)
            .end();
    }

    if (const Json* taken = all.take("webhook"))
    {
        Members(*taken, "webhook", why)
            .flag("on", &settings.webhook.on)
            .text("url", &settings.webhook.url)
            .text("secret", &settings.webhook.secret)
            .flag("secret_set", &settings.webhook.secretSet)
            .end();
    }

    if (const Json* taken = all.take("mail"))
    {
        readMail(*taken, &settings.mail, why);
    }

    all.end();

    const std::size_t longest =
        std::max(
        {
            settings.webhook.url.size(), settings.contact.tag.size(), settings.mail.server.size(),
            settings.mail.from.size(), settings.mail.user.size()
        });
    if (why->empty() && longest > 2000)
    {
        *why = "a text is too long";
    }

    return why->empty() ? std::optional(std::move(settings)) : std::nullopt;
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
