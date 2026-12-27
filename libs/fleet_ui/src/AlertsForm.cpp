#include "updraft/fleet_ui/AlertsForm.h"

#include "updraft/fleet_ui/ServerReason.h"
#include "updraft/qt_convert/QtJson.h"

#include <QRegularExpression>

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

const char* const kSecurities[] = { "starttls", "tls", "none" };

}

static_assert(int(AlertsForm::FieldCount) == int(fleet::AlertSettings::Field::Count));

AlertsForm::AlertsForm(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_rules({ "text", "on", "minutes", "problem" })
{
    connect(core, &ConsoleCore::rulesChanged, this,
            [this]
            {
                showRules();
                emit changed();
            });
    connect(core->session(), &SessionController::changed, this, &AlertsForm::changed);
    fill();
}

QString AlertsForm::words() const
{
    if (m_ready)
    {
        return {};
    }

    if (!m_core->client()->configured())
    {
        return tr("Sign in to the fleet server first.");
    }

    if (const RoleGate* gate = m_core->session()->gate(); !gate->may("admin"))
    {
        return gate->why("admin");
    }

    return m_problem.isEmpty() ? tr("Reading the server's settings.") : m_problem;
}

void AlertsForm::load()
{
    if (!m_core->client()->configured() || !m_core->session()->gate()->may("admin"))
    {
        return empty();
    }

    m_core->client()->request("GET", QStringLiteral("/admin/alerts/settings"), {},
                              [this, self = QPointer(this)](int status, const QJsonObject& answer)
                              {
                                  if (!self || !m_core->client()->configured())
                                  {
                                      return;
                                  }

                                  if (status == 200 && !edited())
                                  {
                                      return take(answer);
                                  }

                                  m_problem = status == 200 ? QString()
                                                            : ServerReason::text(status, answer[u"message"].toString());
                                  emit changed();
                              });
}

void AlertsForm::empty()
{
    m_ready = m_busy = false;
    m_saved = {};
    m_problem.clear();
    m_said.clear();
    m_mailTrouble.clear();
    m_webhookTrouble.clear();
    emit wiped();
    fill();
}

void AlertsForm::take(const QJsonObject& answer)
{
    std::string why;
    const auto read = AlertSettings::read(QtJson::fromQt(answer[u"settings"]), &why);
    m_ready = read.has_value();
    m_problem = read ? QString() : q(why);

    if (read)
    {
        m_saved = *read;
    }

    m_reach = answer[u"reach"].toObject();
    m_clock = answer[u"clock"].toString().right(5);
    m_mailTrouble = answer[u"mail_trouble"].toString();
    m_webhookTrouble = answer[u"webhook_trouble"].toString();
    fill();
}

void AlertsForm::fill()
{
    m_now = m_saved;
    m_touched.clear();
    m_minutes.clear();
    QStringList to;

    for (const std::string& a : m_now.mail.to)
    {
        to << q(a);
    }

    m_texts =
    {
        QString::number(m_now.contact.minutes),
        q(m_now.contact.tag),
        q(m_now.quiet.from),
        q(m_now.quiet.to),
        q(m_now.mail.server),
        QString::number(m_now.mail.port),
        {},
        q(m_now.mail.user),
        {},
        q(m_now.mail.from),
        to.join(QStringLiteral(", ")),
        q(m_now.webhook.url),
        {}
    };

    showRules();
    emit changed();
}

void AlertsForm::undo()
{
    emit wiped();
    m_said.clear();
    fill();
}

int AlertsForm::minutesOf(const QString& text)
{
    bool ok = false;
    const int n = text.trimmed().toInt(&ok);
    return ok ? n : -1;
}

// Those of the compliance page, and one that is watched but gone, so that it can be taken off.
void AlertsForm::showRules()
{
    QList<QVariantMap> rows;
    const auto add = [&](const QString& id, const QString& title)
    {
        const auto on = std::find_if(m_now.rules.begin(), m_now.rules.end(),
                                     [&](const AlertSettings::Rule& r)
                                     {
                                         return r.rule == id.toStdString();
                                     });
        const bool watched = on != m_now.rules.end();
        const QString minutes = watched ? m_minutes.value(id, QString::number(on->minutes)) : QString();
        rows << QVariantMap
        {
            {
                "key",
                id
            },
            {
                "text",
                title
            },
            {
                "on",
                watched
            },
            {
                "minutes",
                minutes
            },
            {
                "problem",
                watched ? q(AlertSettings::minutesProblem(minutesOf(minutes))) : QString()
            }
        };
    };

    QSet<QString> there;

    for (const QJsonValue& r : m_core->rules())
    {
        const QString id = r[u"id"].toString(), title = r[u"title"].toString();
        there << id;
        add(id, title.isEmpty() ? id : title);
    }

    for (const AlertSettings::Rule& r : m_saved.rules)
    {
        if (!there.contains(q(r.rule)))
        {
            add(q(r.rule), tr("%1 (deleted)").arg(q(r.rule)));
        }
    }

    m_rules.put(rows);
}

void AlertsForm::say(const QString& text, Tone tone)
{
    m_said = text;
    m_tone = tone;
    emit changed();
}

void AlertsForm::edit()
{
    showRules();
    say({}, Tone::Neutral);
}

void AlertsForm::flip(bool* what, bool on)
{
    if (*what == on)
    {
        return;
    }

    *what = on;
    edit();
}

int AlertsForm::security() const
{
    return int(std::find(std::begin(kSecurities), std::end(kSecurities), m_now.mail.security) -
               std::begin(kSecurities));
}

// The usual port comes along, unless another was typed.
void AlertsForm::setSecurity(int way)
{
    static const QStringList usual{ QStringLiteral("587"), QStringLiteral("465"), QStringLiteral("25") };

    if (way < 0 || way >= int(std::size(kSecurities)) || way == security())
    {
        return;
    }

    m_now.mail.security = kSecurities[way];
    m_touched << MailSecurity;

    if (usual.contains(m_texts[MailPort]))
    {
        m_texts[MailPort] = usual[way];
        put(MailPort, usual[way]);
    }

    edit();
}

void AlertsForm::type(int field, const QString& text)
{
    if (field < 0 || field >= FieldCount || field == MailPassword || field == WebhookSecret || m_texts[field] == text)
    {
        return;
    }

    m_texts[field] = text;
    m_touched << field;
    put(field, text.trimmed());
    edit();
}

void AlertsForm::put(int field, const QString& t)
{
    const std::string s = t.toStdString();
    switch (field)
    {
    case ContactMinutes:
        m_now.contact.minutes = minutesOf(t);
        break;
    case ContactTag:
        m_now.contact.tag = s;
        break;
    case QuietFrom:
        m_now.quiet.from = s;
        break;
    case QuietTo:
        m_now.quiet.to = s;
        break;
    case MailServer:
        m_now.mail.server = s;
        break;
    case MailPort:
        m_now.mail.port = minutesOf(t);
        break;
    case MailUser:
        m_now.mail.user = s;
        break;
    case MailFrom:
        m_now.mail.from = s;
        break;
    case MailTo:
        m_now.mail.to.clear();

        for (const QString& a : t.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts))
        {
            m_now.mail.to.push_back(a.toStdString());
        }

        break;
    case WebhookUrl:
        m_now.webhook.url = s;
        break;
    default:
        break;
    }
}

QStringList AlertsForm::problems() const
{
    QStringList out;

    for (int f = 0; f < FieldCount; ++f)
    {
        out << (m_touched.contains(f) ? q(m_now.problem(Of(f))) : QString());
    }

    return out;
}

void AlertsForm::tick(const QString& rule)
{
    const std::string id = rule.toStdString();
    if (std::erase_if(m_now.rules,
                      [&](const AlertSettings::Rule& r)
                      {
                          return r.rule == id;
                      }) == 0)
    {
        const auto before = std::find_if(m_saved.rules.begin(), m_saved.rules.end(),
                                         [&](const AlertSettings::Rule& r)
                                         {
                                             return r.rule == id;
                                         });
        m_now.rules.push_back(before == m_saved.rules.end() ? AlertSettings::Rule{ id, 0 } : *before);
    }

    m_minutes.remove(rule);
    edit();
}

void AlertsForm::setRuleMinutes(const QString& rule, const QString& minutes)
{
    for (AlertSettings::Rule& r : m_now.rules)
    {
        if (r.rule == rule.toStdString())
        {
            r.minutes = minutesOf(minutes);
        }
    }

    m_minutes[rule] = minutes;
    edit();
}

QString AlertsForm::contactHint() const
{
    const int live = m_reach[u"live"].toInt(), others = m_reach[u"others"].toInt(),
              most = m_reach[u"others_minutes"].toInt();

    if (others == 0)
    {
        return {};
    }

    const int minutes = std::max(most, m_now.contact.minutes);
    const QString span = minutes < 120 ? tr("%1 minutes").arg(minutes) : tr("%1 hours").arg((minutes + 59) / 60);
    return live == 0 ? tr("No machine has a live line: it takes up to %1.").arg(span)
                     : tr("%1 machines have no live line: for them it takes up to %2.").arg(others).arg(span);
}

QString AlertsForm::summary() const
{
    if (!m_ready)
    {
        return {};
    }

    if (!m_saved.anything())
    {
        return tr("Off");
    }

    return m_saved.mail.on || m_saved.webhook.on ? tr("On") : tr("Only in the console");
}

AlertsForm::AlertSettings AlertsForm::with(const QString& password, const QString& secret) const
{
    AlertSettings s = m_now;
    s.mail.password = password.toStdString();
    s.mail.passwordSet = passwordSet();
    s.webhook.secret = secret.trimmed().toStdString();
    return s;
}

QString AlertsForm::firstProblem(const AlertSettings& s)
{
    static const QStringList names
    {
        tr("After minutes"), tr("Only with the tag"), tr("Quiet from"), tr("Quiet to"), tr("Mail server"), tr("Port"),
        tr("Encryption"), tr("User name"), tr("Password"), tr("From"), tr("To"), tr("Webhook"), tr("Secret")
    };

    for (int f = 0; f < FieldCount; ++f)
    {
        if (const std::string why = s.problem(Of(f)); !why.empty())
        {
            return tr("%1: %2").arg(names[f], q(why));
        }
    }

    return q(s.problem());
}

QString AlertsForm::whyNot(const QString& password, const QString& secret) const
{
    if (m_busy)
    {
        return tr("Waiting for the server.");
    }

    const AlertSettings s = with(password, secret);

    for (const AlertSettings::Rule& r : s.rules)
    {
        if (const std::string why = AlertSettings::minutesProblem(r.minutes); !why.empty())
        {
            return q(why);
        }
    }

    return firstProblem(s);
}

QString AlertsForm::whyNotTest(bool hook, const QString& password, const QString& secret) const
{
    if (m_busy)
    {
        return tr("Waiting for the server.");
    }

    AlertSettings s = with(password, secret);
    s.contact = {};
    s.quiet = {};
    s.rules.clear();
    s.mail.on = !hook;
    s.webhook.on = hook;
    return firstProblem(s);
}

void AlertsForm::save(const QString& password, const QString& secret)
{
    if (!m_ready || !whyNot(password, secret).isEmpty())
    {
        return;
    }

    m_busy = true;
    say({}, Tone::Neutral);
    const std::string body = with(password, secret).toJson(true).dump();
    m_core->client()->request("PUT", QStringLiteral("/admin/alerts/settings"), QByteArray::fromStdString(body),
                              [this, self = QPointer(this)](int status, const QJsonObject& answer)
                              {
                                  if (!self)
                                  {
                                      return;
                                  }

                                  m_busy = false;

                                  if (status != 200)
                                  {
                                      return say(ServerReason::text(status, answer[u"message"].toString()),
                                                 Tone::Danger);
                                  }

                                  emit wiped();
                                  take(answer);
                                  say(tr("Saved."), Tone::Success);
                              });
}

void AlertsForm::test(bool hook, const QString& password, const QString& secret)
{
    if (!m_ready || !whyNotTest(hook, password, secret).isEmpty())
    {
        return;
    }

    m_busy = true;
    say(tr("Sending a test."), Tone::Neutral);
    AlertSettings s = with(password, secret);

    if (hook)
    {
        s.mail = {};
    }
    else
    {
        s.webhook = {};
    }

    s.contact = {};
    s.quiet = {};
    s.rules.clear();
    const std::string body = base::Json().set("by", hook ? "webhook" : "mail").set("settings", s.toJson(true)).dump();
    m_core->client()->request("POST", QStringLiteral("/admin/alerts/test"), QByteArray::fromStdString(body),
                              [this, self = QPointer(this), hook](int status, const QJsonObject& answer)
                              {
                                  if (!self)
                                  {
                                      return;
                                  }

                                  m_busy = false;

                                  if (status == 200)
                                  {
                                      return say(hook ? tr("The webhook took the test.")
                                                      : tr("The mail server took the test. See whether it arrives."),
                                                 Tone::Success);
                                  }

                                  say(ServerReason::text(status, answer[u"message"].toString()), Tone::Danger);
                              });
}

} // namespace updraft::fleet_ui
