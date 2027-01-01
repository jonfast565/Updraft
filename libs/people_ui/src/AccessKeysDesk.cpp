#include "updraft/people_ui/AccessKeysDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/accounts/AccessKey.h"
#include "updraft/accounts/AccountRules.h"
#include "updraft/accounts/KeyScope.h"
#include "updraft/accounts/KeyScopes.h"
#include "updraft/accounts/Roles.h"
#include "updraft/base/Url.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPointer>

#include <algorithm>
#include <tuple>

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
      m_scopes({ "text", "hint", "info", "ticked", "whyNot" })
{
    const auto onChanged = [this]
    {
        const bool gone = !m_core->session()->person() || m_core->session()->ended();
        if (gone && m_step != Made)
        {
            emit finished(); // a new key is shown only once: it stays
        }
    };

    connect(core->session(), &SessionController::changed, this, onChanged);
}

QString AccessKeysDesk::role() const
{
    const auto session = m_core->session()->session();

    return session ? QString::fromStdString(session->role) : QString();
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
    const bool made = m_step == Made;

    forget();
    go(List);

    if (made && m_core->session()->person() && !m_core->session()->ended())
    {
        load(); // the new one is in it
    }
}

void AccessKeysDesk::empty()
{
    if (m_step != Made)
    {
        forget(); // a new key is shown only once: it stays until it is kept
    }

    ++m_loads;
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

void AccessKeysDesk::load()
{
    m_problem.clear();

    if (m_rows.count() == 0)
    {
        m_state = Loading;
    }

    emit changed();

    auto done = [this, self = QPointer(this), turn = ++m_loads](int status, const QJsonObject& body)
    {
        if (!self || turn != m_loads)
        {
            return;
        }

        if (status == 200)
        {
            m_on = body.value(u"on").toBool();
            m_offered = body.value(u"mcp").toBool();
            m_signInAt = QString::fromStdString(
                base::Url::forCommand(body.value(u"sign_in_at").toString().toStdString())); // the server's word
            put(body.value(u"keys").toArray());
        }
        else
        {
            m_state = m_rows.count() > 0 ? Shown : Failed;
            m_problem = ServerReason::text(status, body.value(u"message").toString());
        }

        emit changed();
    };

    m_core->client()->request("GET", kPath, {}, std::move(done));
}

void AccessKeysDesk::put(const QJsonArray& keys)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    QList<QVariantMap> rows;

    for (const QJsonValue& v : keys)
    {
        const QJsonObject object = v.toObject();
        QStringList may;
        QStringList line;

        for (const QJsonValue& s : object.value(u"scopes").toArray())
        {
            may << s.toString();
        }

        const bool over = object.value(u"ended").toBool();
        const bool connected = !object.value(u"client").toString().isEmpty();
        const QString until = QLocale().toString(
            QDateTime::fromString(object.value(u"expires").toString(), Qt::ISODate).toLocalTime().date(),
            QLocale::ShortFormat);
        const QString used = object.value(u"last_used").toString();

        if (!object.value(u"mine").toBool())
        {
            line << object.value(u"user").toString();
        }

        if (connected)
        {
            line << tr("signed in, back to %1").arg(object.value(u"back_to").toString());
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
                object.value(u"id").toString()
            },
            {
                "text",
                object.value(u"name").toString()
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

    const auto session = m_core->session()->session();

    return session && !session->hasPassword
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
                tr("Revoke the access key “%1”?").arg(name), tr("Whatever uses it is refused from then on."),
                tr("Revoke")
            };

    auto endKey = [this, id, name]
    {
        auto done = [this, self = QPointer(this), name](int status, const QJsonObject& body)
        {
            if (!self)
            {
                return;
            }

            m_core->showNotice(status == 200 ? tr("%1 is revoked.").arg(name)
                                             : ServerReason::text(status, body.value(u"message").toString()),
                               status == 200 ? Tone::Success : Tone::Danger);
            load();
        };

        m_core->client()->request("DELETE", kPath + u'/' + id, {}, std::move(done));
    };

    m_ask(words, std::move(endKey));
}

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
    emit asked();
}

void AccessKeysDesk::back()
{
    if (m_busy)
    {
        return; // the key would be made and never seen
    }

    emit finished();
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
            tr("It may see machines, compliance, alerts and the commands that were sent, but not what scripts say or print. Every key may do this.")
        },
        {
            KeyScope::Private,
            tr("Read scripts and output"),
            tr("It may also read the text of scripts, what they printed, the server's record of who did what, and the hardware addresses of machines. Scripts that are encrypted stay unreadable.")
        },
        {
            KeyScope::Change,
            tr("Make changes"),
            tr("It may edit rules, tags, exceptions and alerts. It may also forget machines for good, shut them out and deny commands that wait for approval. It can't send a command.")
        },
        {
            KeyScope::Sign,
            tr("Let the server approve"),
            tr("It may have the server approve versions, rollouts, settings and assigned software, for every machine and without asking you.")
        },
        {
            KeyScope::Run,
            tr("Run commands without a person"),
            tr("It may run scripts, install software and restart machines. Nobody is asked first. It reaches only the machines that automation was granted for, and only where the owner allows it.")
        }
    };

    const auto mine = Roles::parse(role().toStdString());
    QList<QVariantMap> rows;

    for (const auto& [scope, text, hint] : all)
    {
        const QString key = QString::fromLatin1(KeyScopes::name(scope));
        const bool may = mine && Roles::covers(*mine, KeyScopes::least(scope));

        rows << scopeRow(key, text, hint, may);
    }

    m_scopes.put(rows);
}

QVariantMap AccessKeysDesk::scopeRow(const QString& key, const QString& text, const QString& hint, bool may) const
{
    const QString why = may ? QString() : tr("Your role can't do this.");
    return
    {
        { "key", key },
        { "text", text },
        { "hint", why },
        { "info", may ? hint : QString() },
        { "ticked", m_ticked.contains(key) },
        { "whyNot", why }
    };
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

    auto done = [this, self = QPointer(this), turn = m_turn](int status, const QJsonObject& answer)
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
    };

    m_core->client()->request("POST", kPath, QJsonDocument(body).toJson(QJsonDocument::Compact), std::move(done));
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
