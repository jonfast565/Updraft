#include "updraft/fleet_ui/AccessKeysDesk.h"

#include "updraft/accounts/AccessKey.h"
#include "updraft/accounts/AccountRules.h"
#include "updraft/base/Url.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/ServerReason.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPointer>

namespace updraft::fleet_ui
{

using accounts::AccountRules;
using accounts::KeyScope;
using accounts::KeyScopes;
using accounts::Roles;
using ui_style::Tone;

namespace
{

const QString kPath = QStringLiteral("/admin/access-keys");
constexpr int kDays[] = { 7, 30, 90, 366 };

}

AccessKeysDesk::AccessKeysDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_rows({ "text", "line", "tone", "connected" }),
      m_scopes({ "text", "hint", "ticked", "whyNot" })
{
    connect(core->session(), &SessionController::changed, this,
            [this]
            {
                const bool gone = !m_core->session()->person() || m_core->session()->ended();
                if (gone && m_step != Made)
                {
                    emit finished(); // a new key is shown only once: it stays
                }
            });
}

QString AccessKeysDesk::role() const
{
    const auto s = m_core->session()->session();
    return s ? QString::fromStdString(s->role) : QString();
}

void AccessKeysDesk::begin()
{
    forget();
    m_state = Loading;
    m_rows.put({});
    go(List);
    load();
    emit asked();
}

void AccessKeysDesk::forget()
{
    ++m_turn;
    m_secret.fill(u'\0');
    m_secret.clear();
    m_refused.clear();
    m_busy = m_kept = false;
}

void AccessKeysDesk::close()
{
    forget();
    go(List);
}

void AccessKeysDesk::empty()
{
    if (m_step != Made)
    {
        forget(); // a new key is shown only once: it stays until it is kept
    }

    m_rows.put({});
    m_state = Loading;
    m_problem.clear();
    emit changed();
}

void AccessKeysDesk::go(Step step)
{
    m_step = step;
    emit changed();
    emit stepChanged();
}

// ---- the list

void AccessKeysDesk::load()
{
    m_problem.clear();

    if (m_rows.count() == 0)
    {
        m_state = Loading;
    }

    emit changed();
    m_core->client()->request("GET", kPath, {},
                              [this, self = QPointer(this), turn = m_turn](int status, const QJsonObject& body)
                              {
                                  if (!self || turn != m_turn)
                                  {
                                      return;
                                  }

                                  if (status == 200)
                                  {
                                      m_on = body.value(u"on").toBool();
                                      m_offered = body.value(u"mcp").toBool();
                                      m_signInAt = QString::fromStdString(base::Url::forCommand(
                                          body.value(u"sign_in_at").toString().toStdString())); // the server's word
                                      put(body.value(u"keys").toArray());
                                  }
                                  else
                                  {
                                      m_state = m_rows.count() > 0 ? Shown : Failed;
                                      m_problem = ServerReason::text(status, body.value(u"message").toString());
                                  }

                                  emit changed();
                              });
}

void AccessKeysDesk::put(const QJsonArray& keys)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    QList<QVariantMap> rows;

    for (const QJsonValue& v : keys)
    {
        const QJsonObject k = v.toObject();
        QStringList may, line;

        for (const QJsonValue& s : k.value(u"scopes").toArray())
        {
            may << s.toString();
        }

        const bool over = k.value(u"ended").toBool(), connected = !k.value(u"client").toString().isEmpty();
        const QString until = QLocale().toString(
                          QDateTime::fromString(k.value(u"expires").toString(), Qt::ISODate).toLocalTime().date(),
                          QLocale::ShortFormat),
                      used = k.value(u"last_used").toString();

        if (!k.value(u"mine").toBool())
        {
            line << k.value(u"user").toString();
        }

        if (connected)
        {
            line << tr("signed in, back to %1").arg(k.value(u"back_to").toString());
        }

        line << may.join(QStringLiteral(", ")) << (over ? tr("ended %1").arg(until) : tr("until %1").arg(until));
        line << (used.isEmpty()
                     ? tr("never used")
                     : tr("used %1").arg(
                           MachinesModel::relativeTime(QDateTime::fromString(used, Qt::ISODate), now).toLower()));

        rows << QVariantMap
        {
            {
                "key",
                k.value(u"id").toString()
            },
            {
                "text",
                k.value(u"name").toString()
            },
            {
                "line",
                line.join(QStringLiteral(" · "))
            },
            {
                "tone",
                int(over ? Tone::Warning : Tone::Neutral)
            },
            {
                "connected",
                connected
            }
        };
    }

    m_rows.put(rows);
    m_state = rows.isEmpty() ? Empty : Shown;
}

QString AccessKeysDesk::note() const
{
    if (m_state != Shown && m_state != Empty)
    {
        return {};
    }

    if (!m_offered)
    {
        return tr("This server doesn't let AI clients in. It has to be started with --mcp.");
    }

    return m_on ? QString() : tr("An admin has switched access keys off. None works now.");
}

QString AccessKeysDesk::whyNotMake() const
{
    if (m_state != Shown && m_state != Empty)
    {
        return tr("The access keys are not loaded.");
    }

    const auto s = m_core->session()->session();
    return s && !s->hasPassword
               ? (signInAt().isEmpty() ? tr("Accounts that sign in through the company can't have any.")
                                       : tr("Company accounts have none: let the program sign in."))
               : QString();
}

void AccessKeysDesk::end(const QString& id)
{
    const int row = m_rows.rowOf(id);

    if (row < 0 || !m_ask)
    {
        return;
    }

    const QString name = m_rows.rows()[row].value("text").toString();
    const bool connected = m_rows.rows()[row].value("connected").toBool();
    const SureQuestion words =
        connected
            ? SureQuestion
            {
                tr("Disconnect “%1”?").arg(name),
                tr("It is refused from then on, until somebody signs in for it again."), tr("Disconnect")
            }
            : SureQuestion
            {
                tr("End the access key “%1”?").arg(name), tr("Whatever uses it is refused from then on."), tr("End")
            };
    m_ask(words,
          [this, id, name]
          {
              m_core->client()->request(
                  "DELETE", kPath + u'/' + id, {},
                  [this, self = QPointer(this), name](int status, const QJsonObject& body)
                  {
                      if (!self)
                      {
                          return;
                      }

                      m_core->showNotice(status == 200 ? tr("%1 has ended.").arg(name)
                                                       : ServerReason::text(status, body.value(u"message").toString()),
                                         status == 200 ? Tone::Success : Tone::Danger);
                      load();
                  });
          });
}

// ---- a new one

void AccessKeysDesk::start()
{
    if (!whyNotMake().isEmpty())
    {
        return;
    }

    forget();
    m_name.clear();
    m_period = 1;
    m_ticked = { QStringLiteral("read") };
    showScopes();
    go(New);
}

void AccessKeysDesk::back()
{
    if (m_busy)
    {
        return; // the key would be made and never seen
    }

    forget();

    if (!m_core->session()->person() || m_core->session()->ended())
    {
        return emit finished();
    }

    go(List);
    load();
}

void AccessKeysDesk::setName(const QString& name)
{
    m_name = name;
    m_refused.clear();
    emit changed();
}

QString AccessKeysDesk::nameProblem() const
{
    if (m_name.trimmed().isEmpty())
    {
        return {};
    }

    const std::string why = AccountRules::checkKeyName(m_name.trimmed().toStdString());
    return why.empty() ? QString() : ServerReason::text(400, QString::fromStdString(why));
}

QStringList AccessKeysDesk::periods()
{
    return { tr("7 days"), tr("30 days"), tr("90 days"), tr("1 year") };
}

void AccessKeysDesk::setPeriod(int at)
{
    m_period = std::clamp(at, 0, int(std::size(kDays)) - 1);
    emit changed();
}

void AccessKeysDesk::showScopes()
{
    static const QList<std::tuple<KeyScope, QString, QString>> all
    {
        {
            KeyScope::Read,
            tr("Read"),
            tr("Machines, compliance, alerts, commands. Always on.")
        },
        {
            KeyScope::Private,
            tr("Read scripts and output"),
            tr("Also the server's record and hardware addresses.")
        },
        {
            KeyScope::Change,
            tr("Make changes"),
            tr("Rules, tags, exceptions, alerts. Also forgets machines for good, shuts them out and denies waiting commands. Never sends a command.")
        },
        {
            KeyScope::Sign,
            tr("Let the server approve"),
            tr("Versions, rollouts, settings and assigned software, on every machine.")
        },
        {
            KeyScope::Run,
            tr("Run commands without a person"),
            tr("Scripts, installs and restarts, at once, on the machines that automation was granted for.")
        }
    };

    const auto mine = Roles::parse(role().toStdString());
    QList<QVariantMap> rows;

    for (const auto& [scope, text, hint] : all)
    {
        const QString key = QString::fromLatin1(KeyScopes::name(scope));
        const bool may = mine && Roles::covers(*mine, KeyScopes::least(scope));
        const QString why = may ? QString() : tr("Your role can't do this.");
        rows << QVariantMap
        {
            {
                "key",
                key
            },
            {
                "text",
                text
            },
            {
                "hint",
                may ? hint : why
            },
            {
                "ticked",
                m_ticked.contains(key)
            },
            {
                "whyNot",
                why
            }
        };
    }

    m_scopes.put(rows);
}

void AccessKeysDesk::toggle(const QString& scope)
{
    const int row = m_scopes.rowOf(scope);
    if (row < 0 || scope == u"read" || !m_scopes.rows()[row].value("whyNot").toString().isEmpty())
    {
        return;
    }

    if (m_ticked.erase(scope) == 0)
    {
        m_ticked.insert(scope);
    }

    showScopes();
    emit changed();
}

QString AccessKeysDesk::whyNotCreate(const QString& password) const
{
    if (m_busy)
    {
        return tr("Waiting for the server.");
    }

    if (m_name.trimmed().isEmpty())
    {
        return tr("Give it a name.");
    }

    if (!nameProblem().isEmpty())
    {
        return tr("Something above is not right.");
    }

    return password.isEmpty() ? tr("Enter your password.") : QString();
}

void AccessKeysDesk::create(const QString& password)
{
    if (m_step != New || !whyNotCreate(password).isEmpty())
    {
        return;
    }

    QJsonArray scopes;

    for (const QString& s : m_ticked)
    {
        scopes << s;
    }

    const QJsonObject body
    {
        {
            "password",
            password
        },
        {
            "name",
            m_name.trimmed()
        },
        {
            "scopes",
            scopes
        },
        {
            "days",
            kDays[m_period]
        }
    };

    m_busy = true;
    m_refused.clear();
    emit changed();
    m_core->client()->request("POST", kPath, QJsonDocument(body).toJson(QJsonDocument::Compact),
                              [this, self = QPointer(this), turn = m_turn](int status, const QJsonObject& answer)
                              {
                                  if (!self || turn != m_turn)
                                  {
                                      return;
                                  }

                                  m_busy = false;

                                  if (status != 200)
                                  {
                                      m_refused = ServerReason::text(status, answer.value(u"message").toString());
                                      return emit changed();
                                  }

                                  const QString key = answer.value(u"key").toString();

                                  if (!accounts::AccessKey::isSecret(key.toStdString()))
                                  {
                                      m_refused = tr("The server's answer is not an access key.");
                                      return emit changed();
                                  }

                                  m_secret = key;
                                  go(Made);
                              });
}

void AccessKeysDesk::setKept(bool on)
{
    m_kept = on;
    emit changed();
}

QString AccessKeysDesk::address() const
{
    return m_core->client()->server().toString(QUrl::StripTrailingSlash | QUrl::RemoveQuery | QUrl::RemoveFragment) +
           QStringLiteral("/mcp");
}

void AccessKeysDesk::copyKey() const
{
    QGuiApplication::clipboard()->setText(m_secret);
}

void AccessKeysDesk::copyCommand() const
{
    QGuiApplication::clipboard()->setText(
        QStringLiteral("claude mcp add --transport http updraft \"%1\" --header \"Authorization: Bearer %2\"")
            .arg(address(), m_secret));
}

void AccessKeysDesk::copySignIn() const
{
    QGuiApplication::clipboard()->setText(
        QStringLiteral("claude mcp add --transport http updraft \"%1\"").arg(m_signInAt));
}

} // namespace updraft::fleet_ui
