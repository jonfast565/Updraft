#include "updraft/fleet_ui/AccountsDesk.h"

#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/ServerReason.h"

#include <QJsonDocument>

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;

namespace
{

const QString kRules = QStringLiteral("rules"), kAccounts = QStringLiteral("/admin/accounts"),
              kSettings = QStringLiteral("/admin/settings");
const QString kShared = QStringLiteral("shared_token"), kCompanyOnly = QStringLiteral("sso_only"),
              kKeys = QStringLiteral("access_keys"), kFactor = QStringLiteral("require_2fa_");

QString message(const QJsonObject& body)
{
    return body.value(u"message").toString();
}

}

AccountsDesk::AccountsDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_form(core->client()),
      m_approvers(core),
      m_sessions(core->client()),
      m_list({ "group", "text", "line", "tone" }),
      m_facts({ "name", "value" }),
      m_policy({ "text", "ticked", "marked", "whyNot" }),
      m_companyFacts({ "name", "value" }),
      m_chosen(kRules)
{
    connect(&m_form, &AccountForm::saved, this,
            [this](const QString& user)
            {
                m_wanted = user;
                load();
            });
    connect(core->session(), &SessionController::changed, this, &AccountsDesk::changed);
}

void AccountsDesk::setShown(bool on)
{
    if (on && !m_shown)
    {
        load();
    }

    m_shown = on;
}

void AccountsDesk::empty()
{
    ++m_turn;
    m_known = m_shown = false;
    m_accounts = {};
    m_settings = {};
    m_marked.clear();
    m_problem.clear();
    m_policyProblem.clear();
    m_search.clear();
    m_wanted.clear();
    m_chosen = kRules;
    m_view = SigningIn;
    m_form.close();
    m_approvers.empty();
    show();
    emit emptied();
}

void AccountsDesk::load()
{
    const int turn = ++m_turn;
    m_core->client()->request("GET", kAccounts, {},
                              [this, self = QPointer(this), turn](int status, const QJsonObject& body)
                              {
                                  if (!self || turn != m_turn)
                                  {
                                      return;
                                  }

                                  m_known = status == 200;
                                  m_accounts = body.value(u"accounts").toArray();
                                  m_problem = m_known ? QString() : ServerReason::text(status, message(body));
                                  show();
                              });
    m_core->client()->request("GET", kSettings, {},
                              [this, self = QPointer(this), turn](int status, const QJsonObject& body)
                              {
                                  if (!self || turn != m_turn)
                                  {
                                      return;
                                  }

                                  m_settings = status == 200 ? body : QJsonObject();
                                  m_policyProblem =
                                      status == 200 ? QString() : ServerReason::text(status, message(body));
                                  show();
                              });
    m_approvers.load();
}

void AccountsDesk::setView(int view)
{
    m_view = view;
    emit changed();
}

// ---- the list

QString AccountsDesk::stateOf(const QJsonObject& a)
{
    return !a.value(u"enabled").toBool()      ? tr("Disabled")
           : a.value(u"must_change").toBool() ? tr("Waiting for first sign-in")
                                              : tr("Active");
}

QString AccountsDesk::waysOf(const QJsonObject& a)
{
    QStringList ways;

    if (a.value(u"has_password").toBool())
    {
        ways << (a.value(u"two_factor").toBool() ? tr("password and code") : tr("password"));
    }

    if (!a.value(u"issuer").toString().isEmpty())
    {
        ways << tr("company");
    }

    return ways.join(QStringLiteral(", "));
}

void AccountsDesk::show()
{
    putList();
    look();
    showPolicy();
    emit changed();
}

void AccountsDesk::putList()
{
    QList<QVariantMap> rows;

    if (m_known && m_search.isEmpty())
    {
        rows << QVariantMap
        {
            {
                "key",
                kRules
            },
            {
                "group",
                tr("Server")
            },
            {
                "text",
                tr("Signing in")
            },
            {
                "line",
                company()
            },
            {
                "tone",
                int(Tone::Neutral)
            }
        };
    }

    for (const QJsonValue& v : m_accounts)
    {
        const QJsonObject a = v.toObject();
        const QString user = a.value(u"user").toString(), name = a.value(u"display_name").toString(),
                      role = a.value(u"role").toString(), state = stateOf(a);

        if (user == m_wanted)
        { // the list may still be the one before
            m_chosen = a.value(u"id").toString();
            m_wanted.clear();
        }

        const QString all = QStringList{ user, name, role, state }.join(u' ');
        const QStringList words = m_search.split(u' ', Qt::SkipEmptyParts);
        if (!std::all_of(words.begin(), words.end(),
                         [&](const QString& w)
                         {
                             return all.contains(w, Qt::CaseInsensitive);
                         }))
        {
            continue;
        }

        const bool active = a.value(u"enabled").toBool() && !a.value(u"must_change").toBool();
        QStringList line{ role };

        if (!name.isEmpty())
        {
            line.prepend(name);
        }

        if (!active)
        {
            line << state.toLower();
        }

        rows << QVariantMap
        {
            {
                "key",
                a.value(u"id").toString()
            },
            {
                "group",
                tr("Accounts")
            },
            {
                "text",
                user
            },
            {
                "line",
                line.join(QStringLiteral(" · "))
            },
            {
                "tone",
                int(Tone::Neutral)
            }
        };
    }

    m_list.put(rows);
}

int AccountsDesk::state() const
{
    if (!m_known)
    {
        return m_problem.isEmpty() ? Loading : Failed;
    }

    return m_list.count() > 0 ? Shown : NoMatch;
}

void AccountsDesk::setSearch(const QString& s)
{
    m_search = s;
    putList();
    emit changed();
}

void AccountsDesk::setChosen(const QString& key)
{
    if (key == m_chosen)
    {
        return;
    }

    m_chosen = key;
    m_wanted.clear();
    m_role.reset();
    m_disabled.reset();
    look();
    emit changed();
}

// ---- one account

bool AccountsDesk::own() const
{
    return m_core->session()->person() && user().toStdString() == m_core->session()->session()->user;
}

void AccountsDesk::look()
{
    const auto it = std::find_if(m_accounts.begin(), m_accounts.end(),
                                 [this](const QJsonValue& v)
                                 {
                                     return v.toObject().value(u"id").toString() == m_chosen;
                                 });
    m_account = it == m_accounts.end() ? QJsonObject() : it->toObject();

    if (!person() && m_known)
    {
        m_chosen = kRules;
    }

    if (m_role == roleNow())
    {
        m_role.reset();
    }

    if (m_disabled == !enabledNow())
    {
        m_disabled.reset();
    }

    putFacts();
    m_sessions.setPath(person() ? path("/sessions") : QString());
    m_sessions.load();
}

void AccountsDesk::putFacts()
{
    QList<QVariantMap> rows;
    const auto add = [&](const QString& name, const QString& value)
    {
        if (person() && !value.isEmpty())
        {
            rows << QVariantMap
            {
                {
                    "key",
                    name
                },
                {
                    "name",
                    name
                },
                {
                    "value",
                    value
                }
            };
        }
    };

    const QString last = m_account.value(u"last_sign_in").toString();
    add(tr("Name"), m_account.value(u"display_name").toString());
    add(tr("Signs in with"), waysOf(m_account));
    add(tr("Last sign-in"), last.isEmpty() ? tr("Never")
                                           : MachinesModel::relativeTime(QDateTime::fromString(last, Qt::ISODate),
                                                                         QDateTime::currentDateTimeUtc()));
    add(tr("Says their approval key is"), m_account.value(u"operator_key").toString());
    m_facts.put(rows);
}

QString AccountsDesk::about() const
{
    return person() ? own() ? tr("%1 · you").arg(stateOf(m_account)) : stateOf(m_account) : QString();
}

int AccountsDesk::aboutTone() const
{
    return int(!person() || !enabledNow()                 ? Tone::Neutral
               : m_account.value(u"must_change").toBool() ? Tone::Accent
                                                          : Tone::Success);
}

void AccountsDesk::setRole(int at)
{
    m_role = at == roleNow() ? std::nullopt : std::optional(at);
    emit changed();
}

void AccountsDesk::setDisabled(bool on)
{
    m_disabled = on == !enabledNow() ? std::nullopt : std::optional(on);
    emit changed();
}

void AccountsDesk::putBack()
{
    m_role.reset();
    m_disabled.reset();
    emit changed();
}

QString AccountsDesk::whyNotApply() const
{
    return m_role || m_disabled ? QString() : tr("Nothing is different.");
}

QString AccountsDesk::whyNotReset() const
{
    return own() ? tr("Change your own password under My account.") : QString();
}

QString AccountsDesk::whyNotResetFactor() const
{
    return !m_account.value(u"two_factor").toBool() ? tr("There is no second factor.")
           : own()                                  ? tr("Turn your own off under My account.")
                                                    : QString();
}

QString AccountsDesk::whyNotLink() const
{
    if (!m_account.value(u"issuer").toString().isEmpty())
    {
        return tr("It signs in through the company already.");
    }

    if (!m_account.value(u"has_password").toBool())
    {
        return tr("Only for an account with a password.");
    }

    return companies().isEmpty() ? tr("Nobody has signed in through the company yet. Ask them to do it once first.")
                                 : QString();
}

QStringList AccountsDesk::companies() const
{
    QStringList out;

    for (const QJsonValue& v : m_accounts)
    {
        if (const QJsonObject o = v.toObject(); !o.value(u"issuer").toString().isEmpty())
        {
            out << QStringLiteral("%1 (%2)").arg(o.value(u"user").toString(), o.value(u"display_name").toString());
        }
    }

    return out;
}

// ---- changing it

QString AccountsDesk::ending(bool known) const
{
    const int n = m_sessions.count();
    const QString of = !known   ? tr("This ends every session of %1.").arg(user())
                       : n == 0 ? tr("%1 has no session now.").arg(user())
                       : n == 1 ? tr("This ends %1's session.").arg(user())
                                : tr("This ends %1's %2 sessions.").arg(user()).arg(n);
    const QString all = of + u' ' + tr("Its access keys and connected programs end too.");
    return own() ? all + u' ' + tr("It is your own account: you are signed out.") : all;
}

// How many sessions end is asked now, not taken from what was on screen.
void AccountsDesk::apply()
{
    if (!person() || !whyNotApply().isEmpty())
    {
        return;
    }

    m_sessions.load(
        [this, of = m_chosen](bool known)
        {
            if (of == m_chosen && whyNotApply().isEmpty())
            {
                askToApply(known);
            }
        });
}

void AccountsDesk::askToApply(bool known)
{
    QStringList words;
    QList<QPair<QJsonObject, QString>> changes;

    if (m_role)
    {
        words << tr("%1 gets another role. %2.").arg(user(), roles()[*m_role]);
        changes << qMakePair(QJsonObject{ { "role", AccountForm::roleNames()[*m_role] } },
                             tr("Role changed. Their sessions have ended."));
    }

    if (m_disabled)
    {
        words << (*m_disabled ? tr("%1 can't sign in any more.").arg(user()) : tr("%1 can sign in again.").arg(user()));
        changes << qMakePair(QJsonObject{ { "enabled", !*m_disabled } },
                             *m_disabled ? tr("Disabled. Their sessions have ended.") : tr("Enabled."));
    }

    words << ending(known);

    if (m_ask)
    {
        m_ask({ tr("Change %1").arg(user()), words.join(u' '), tr("Apply") },
              [this, to = path(), changes]
              {
                  putBack();
                  sendChanges(to, changes);
              });
    }
}

// The server takes one change at a time. The next is not sent when one is refused.
void AccountsDesk::sendChanges(const QString& to, QList<QPair<QJsonObject, QString>> changes)
{
    const auto [body, done] = changes.takeFirst();
    send("PUT", to, body, done,
         [this, to, changes](bool ok)
         {
             if (ok && !changes.isEmpty())
             {
                 sendChanges(to, changes);
             }
         });
}

void AccountsDesk::create()
{
    QStringList taken;

    for (const QJsonValue& v : m_accounts)
    {
        taken << v.toObject().value(u"user").toString();
    }

    m_form.begin(taken);
}

void AccountsDesk::resetPassword()
{
    if (!person() || !whyNotReset().isEmpty())
    {
        return;
    }

    m_sessions.load(
        [this, of = m_chosen](bool known)
        {
            if (of == m_chosen)
            {
                m_form.begin(of, user(), ending(known));
            }
        });
}

void AccountsDesk::resetFactor()
{
    if (!person() || !whyNotResetFactor().isEmpty() || !m_ask)
    {
        return;
    }

    m_sessions.load(
        [this, of = m_chosen](bool known)
        {
            if (of != m_chosen)
            {
                return;
            }

            const QString words =
                tr("Turn off the second factor of “%1”? Until they set up a new one, they need only a password. Check that they asked for this.")
                    .arg(user());
            m_ask({ tr("Reset second factor"), words + u' ' + ending(known), tr("Turn off") },
                  [this, to = path("/reset-two-factor")]
                  {
                      send("POST", to, {}, tr("The second factor is off."));
                  });
        });
}

void AccountsDesk::link(int company)
{
    if (!person() || !whyNotLink().isEmpty())
    {
        return;
    }

    int at = -1;
    for (const QJsonValue& v : m_accounts)
    {
        if (const QJsonObject o = v.toObject(); !o.value(u"issuer").toString().isEmpty() && ++at == company)
        {
            return send("POST", path("/link"), { { "from", o.value(u"id").toString() } }, tr("Linked."));
        }
    }
}

// The list is read again either way: a refused change must not stay on screen.
void AccountsDesk::send(const QByteArray& method, const QString& path, const QJsonObject& body, const QString& done,
                        Done then)
{
    m_core->client()->request(
        method, path, QJsonDocument(body).toJson(QJsonDocument::Compact),
        [this, self = QPointer(this), done, then = std::move(then)](int status, const QJsonObject& answer)
        {
            if (!self)
            {
                return;
            }

            m_core->showNotice(status == 200 ? done : ServerReason::text(status, message(answer)),
                               status == 200 ? Tone::Success : Tone::Danger);

            if (then)
            {
                then(status == 200);
            }

            load();
        });
}

// ---- signing in

QString AccountsDesk::company() const
{
    const QJsonObject o = m_settings.value(u"sso").toObject();
    return m_settings.isEmpty() ? QString()
           : o.isEmpty()        ? tr("Company sign-in is not set up.")
                                : tr("Company sign-in: %1").arg(o.value(u"name").toString());
}

void AccountsDesk::showPolicy()
{
    static const QList<QPair<QString, QString>> rules
    {
        {
            kShared,
            tr("Accept the shared admin token (nobody can tell who used it)")
        },
        {
            kCompanyOnly,
            tr("Company sign-in only, except admins with a password")
        },
        {
            kFactor + QStringLiteral("viewer"),
            tr("Viewers need a second factor")
        },
        {
            kFactor + QStringLiteral("operator"),
            tr("Operators need a second factor")
        },
        {
            kFactor + QStringLiteral("admin"),
            tr("Admins need a second factor")
        },
        {
            kKeys,
            tr("Let AI clients act for people, with access keys or by signing in")
        }
    };

    const QJsonObject o = m_settings.value(u"sso").toObject();
    QList<QVariantMap> rows, facts;

    for (const auto& [key, text] : rules)
    {
        const bool now = m_settings.value(key).toBool();

        if (m_marked.contains(key) && m_marked.value(key) == now)
        {
            m_marked.remove(key);
        }

        const QString why = key == kShared && !m_settings.value(u"shared_token_configured").toBool()
                                ? tr("The server was started without one.")
                            : key == kCompanyOnly && o.isEmpty()
                                ? tr("Company sign-in is set up in the server's config file.")
                                : QString();
        if (!m_settings.isEmpty())
        {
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
                    "ticked",
                    m_marked.value(key, now)
                },
                {
                    "marked",
                    m_marked.contains(key)
                },
                {
                    "whyNot",
                    why
                }
            };
        }
    }

    const auto add = [&](const QString& name, const QString& value)
    {
        facts << QVariantMap
        {
            {
                "key",
                name
            },
            {
                "name",
                name
            },
            {
                "value",
                value
            }
        };
    };

    if (!o.isEmpty())
    {
        add(tr("Issuer"), o.value(u"issuer").toString());
        add(tr("Accounts disabled there"), tr("End here within %1 minutes").arg(o.value(u"session_minutes").toInt()));
        add(tr("Address"), o.value(u"public_url").toString());
        add(tr("Redirect address"), o.value(u"redirect_uri").toString());
    }

    m_policy.put(rows);
    m_companyFacts.put(facts);
}

void AccountsDesk::togglePolicy(const QString& key)
{
    const int row = m_policy.rowOf(key);

    if (row < 0 || !m_policy.rows()[row].value("whyNot").toString().isEmpty())
    {
        return;
    }

    m_marked[key] = !m_policy.rows()[row].value("ticked").toBool();
    showPolicy();
    emit changed();
}

void AccountsDesk::putBackPolicy()
{
    m_marked.clear();
    showPolicy();
    emit changed();
}

QString AccountsDesk::whyNotPolicy() const
{
    return m_marked.isEmpty() ? tr("Nothing is different.") : QString();
}

int AccountsDesk::without(const QString& role) const
{
    return int(std::count_if(m_accounts.begin(), m_accounts.end(),
                             [&](const QJsonValue& v)
                             {
                                 const QJsonObject a = v.toObject();
                                 return a.value(u"enabled").toBool() && a.value(u"has_password").toBool() &&
                                        !a.value(u"two_factor").toBool() && a.value(u"role").toString() == role;
                             }));
}

QString AccountsDesk::lost(const QString& rule, bool on) const
{
    if (rule == kShared)
    {
        return on ? tr("Anyone with the shared token is an admin, and its use can't be traced.")
                  : tr("Whatever uses the shared token is refused from then on.");
    }

    if (rule == kCompanyOnly)
    {
        return on ? tr("Passwords stop working, except for admins.")
                  : tr("Every account with a password can sign in with it.");
    }

    if (rule == kKeys)
    {
        return on ? tr("Access keys and connected programs work again.")
                  : tr("No access key and no connected program works until this is on again.");
    }

    const QString role = rule.mid(kFactor.size());

    if (!on)
    {
        return tr("A password alone signs in accounts with the role %1.").arg(role);
    }

    const int n = without(role);
    return n == 0 ? tr("Every %1 with a password has a second factor.").arg(role)
           : n == 1
               ? tr("1 %1 has none and must set one up before going on.").arg(role)
               : tr("%1 accounts with the role %2 have none and must set one up before going on.").arg(n).arg(role);
}

void AccountsDesk::applyPolicy()
{
    if (!whyNotPolicy().isEmpty() || !m_ask)
    {
        return;
    }

    QStringList words;
    QJsonObject body;

    for (const QVariantMap& row : m_policy.rows())
    {
        const QString key = row.value("key").toString();

        if (!m_marked.contains(key))
        {
            continue;
        }

        body.insert(key, m_marked.value(key));
        words << lost(key, m_marked.value(key));
    }

    m_ask({ tr("Change how people sign in"), words.join(u'\n'), tr("Apply") },
          [this, body]
          {
              m_marked.clear();
              send("PUT", kSettings, body, tr("Saved."));
          });
}

} // namespace updraft::fleet_ui
