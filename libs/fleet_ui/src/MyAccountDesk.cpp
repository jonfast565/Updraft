#include "updraft/fleet_ui/MyAccountDesk.h"

#include "updraft/accounts/AccountRules.h"
#include "updraft/fleet_ui/ServerReason.h"
#include "updraft/keys/ApprovalKey.h"

#include <QClipboard>
#include <QFileDialog>
#include <QGuiApplication>
#include <QJsonDocument>

namespace updraft::fleet_ui
{

using accounts::AccountRules;
using ui_style::Tone;

namespace
{

void copy(const QString& text)
{
    QGuiApplication::clipboard()->setText(text);
}

}

MyAccountDesk::MyAccountDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_sessions(core->client()),
      m_pick(
          []
          {
              return QFileDialog::getOpenFileName(nullptr, tr("Approval key file"));
          })
{
    connect(core->session(), &SessionController::changed, this, &MyAccountDesk::onSession);
}

void MyAccountDesk::begin()
{
    open(About, false);
}

void MyAccountDesk::settle(const std::string& owes)
{
    open(owes == "password" ? Password : Factor, true);
}

void MyAccountDesk::open(Step step, bool owed)
{
    forget();
    m_open = true;
    m_owed = owed;
    m_fingerprint = m_savedFingerprint = QString::fromStdString(session().operatorKey);

    if (!owed)
    {
        m_sessions.setPath(QStringLiteral("/admin/session/all"));
        m_sessions.load();
    }

    go(step);
    emit asked();
}

// The recovery codes are shown only once: they stay, whatever becomes of the session.
void MyAccountDesk::onSession()
{
    if (!m_open)
    {
        return;
    }

    const bool gone = !m_core->session()->person() || m_core->session()->ended();
    if (gone && m_step != Codes)
    {
        return emit finished();
    }

    if (m_fingerprint == m_savedFingerprint)
    {
        m_fingerprint = QString::fromStdString(session().operatorKey);
    }

    m_savedFingerprint = QString::fromStdString(session().operatorKey);
    emit changed();
}

void MyAccountDesk::forget()
{
    ++m_turn;

    for (QString* s : { &m_key, &m_link, &m_codes })
    {
        s->fill(u'\0');
        s->clear();
    }

    m_problem.clear();
    m_busy = m_kept = false;
}

void MyAccountDesk::close()
{
    forget();
    m_open = m_owed = false;
    m_sessions.setPath({});
    emit changed();
    emit closed();
}

void MyAccountDesk::back()
{
    forget();
    go(About);
}

void MyAccountDesk::go(int step)
{
    m_step = Step(step);
    m_problem.clear();
    emit changed();
    emit stepChanged();
}

// ---- the words

QString MyAccountDesk::title() const
{
    switch (m_step)
    {
    case About:
        break;
    case Password:
        return m_owed ? tr("Choose your password") : tr("Change password");
    case Factor:
    case FactorKey:
        return tr("Second factor");
    case Codes:
        return tr("Recovery codes");
    case TurnOff:
        return tr("Turn off second factor");
    case NewCodes:
        return tr("New recovery codes");
    }

    return tr("My account");
}

QString MyAccountDesk::words() const
{
    switch (m_step)
    {
    case About:
        break;
    case Password:
        return m_owed ? tr("An admin set your password. Choose your own before you go on.")
                      : tr("Your other sessions, access keys and connected programs end.");
    case Factor:
        return m_owed ? tr("Your role needs a second factor. Enter your password to begin.")
                      : tr("Enter your password to begin.");
    case FactorKey:
        return tr(
            "Enter this key in your authenticator app. Keep it secret: it makes your codes. Your other sessions, access keys and connected programs end.");
    case Codes:
        return tr("Each works once. They are shown only now.");
    case TurnOff:
        return tr(
            "After this your password alone signs you in. Your other sessions, access keys and connected programs end.");
    case NewCodes:
        return tr("The old recovery codes stop working.");
    }

    return {};
}

QString MyAccountDesk::verb() const
{
    switch (m_step)
    {
    case About:
        break;
    case Password:
        return tr("Change password");
    case Factor:
        return tr("Continue");
    case FactorKey:
        return tr("Turn on");
    case Codes:
        return tr("Done");
    case TurnOff:
        return tr("Turn off");
    case NewCodes:
        return tr("Make new codes");
    }

    return {};
}

QString MyAccountDesk::how() const
{
    const auto s = session();
    const QString how =
        s.method == "sso" ? tr("Signed in through your company.")
        : s.secondFactor  ? tr("Signed in with a password and a second factor.")
        : s.role == "admin"
            ? tr("Signed in with a password. The server approves nothing for you until you set up a second factor.")
            : tr("Signed in with a password. A second factor is recommended.");
    return s.secondFactor ? how + u' ' + tr("%1 recovery codes left.").arg(s.recoveryCodesLeft) : how;
}

// ---- asking the server

void MyAccountDesk::send(const QByteArray& method, const char* path, const QJsonObject& body, Then then, bool always)
{
    if (m_busy)
    {
        return;
    }

    m_busy = true;
    m_problem.clear();
    emit changed();
    m_core->client()->request(method, QStringLiteral("/admin/session/") + QLatin1String(path),
                              QJsonDocument(body).toJson(QJsonDocument::Compact),
                              [this, self = QPointer(this), turn = m_turn, then = std::move(then),
                               always](int status, const QJsonObject& answer)
                              {
                                  if (!self || (turn != m_turn && !(always && status == 200)))
                                  {
                                      return;
                                  }

                                  if (turn == m_turn)
                                  {
                                      m_busy = false;

                                      if (status != 200)
                                      {
                                          m_problem = ServerReason::text(status, answer.value(u"message").toString());
                                      }

                                      emit changed();
                                  }

                                  if (status == 200)
                                  {
                                      then(answer);
                                  }
                              });
}

// The old token is good for nothing any more, so this is taken over even when the sheet was closed meanwhile.
void MyAccountDesk::replaced(const QJsonObject& answer, const QString& done)
{
    if (!m_core->session()->person())
    {
        return; // signed out meanwhile
    }

    const bool owed = m_owed;
    m_core->session()->signedIn(m_core->client()->server(), QtFleetClient::sessionOf(answer));
    m_core->showNotice(done, Tone::Success);

    if (!m_open)
    {
        return;
    }

    if (owed && m_owed)
    {
        return m_step == Password ? emit finished() : void(); // or the next thing that is owed is open now
    }

    m_sessions.load();
    go(About);
}

QString MyAccountDesk::passwordProblem(const QString& fresh) const
{
    if (fresh.isEmpty())
    {
        return {};
    }

    const std::string why =
        AccountRules::checkPassword(AccountRules::normalPassword(fresh.toStdString()), session().user);
    return why.empty() ? QString() : ServerReason::text(400, QString::fromStdString(why));
}

QString MyAccountDesk::whyNotChange(const QString& current, const QString& fresh, const QString& again) const
{
    if (m_busy)
    {
        return tr("Waiting for the server.");
    }

    if (current.isEmpty() || fresh.isEmpty())
    {
        return tr("Enter your current password and a new one.");
    }

    if (current == fresh)
    {
        return tr("The new password is the old one.");
    }

    return fresh == again && passwordProblem(fresh).isEmpty() ? QString() : tr("Something above is not right.");
}

void MyAccountDesk::changePassword(const QString& current, const QString& fresh)
{
    if (!whyNotChange(current, fresh, fresh).isEmpty())
    {
        return;
    }

    send(
        "POST", "password", { { "current", current }, { "new", fresh } },
        [this](const QJsonObject& answer)
        {
            replaced(answer,
                     tr("Password changed. Your other sessions, access keys and connected programs have ended."));
        },
        true);
}

void MyAccountDesk::startFactor(const QString& password)
{
    send("POST", "two-factor", { { "password", password } },
         [this](const QJsonObject& answer)
         {
             m_key = answer.value(u"secret").toString();

             for (qsizetype i = 4; i < m_key.size(); i += 5)
             {
                 m_key.insert(i, u' ');
             }

             m_link = answer.value(u"uri").toString();
             go(FactorKey);
         });
}

void MyAccountDesk::confirmFactor(const QString& code)
{
    send("POST", "two-factor/confirm", { { "code", code } },
         [this](const QJsonObject& answer)
         {
             m_key.clear();
             m_link.clear();
             show(answer);

             if (m_owed)
             {
                 m_core->client()->startPolling();
             }
         });
}

void MyAccountDesk::makeCodes(const QString& password)
{
    send("POST", "two-factor/recovery-codes", { { "password", password } },
         [this](const QJsonObject& answer)
         {
             show(answer);
         });
}

void MyAccountDesk::show(const QJsonObject& answer)
{
    QStringList lines;

    for (const QJsonValue& c : answer.value(u"recovery_codes").toArray())
    {
        lines << c.toString();
    }

    m_codes = lines.join(u'\n');
    m_kept = false;
    go(Codes);
    m_core->session()->identify();
}

void MyAccountDesk::done()
{
    if (!m_kept)
    {
        return;
    }

    const bool here = !m_owed && m_core->session()->person() && !m_core->session()->ended();
    forget();

    if (!here)
    {
        return emit finished();
    }

    m_sessions.load();
    go(About);
}

void MyAccountDesk::turnOff(const QString& password, const QString& code)
{
    send(
        "POST", "two-factor/remove", { { "password", password }, { "code", code } },
        [this](const QJsonObject& answer)
        {
            replaced(answer, tr("The second factor is off."));
        },
        true);
}

void MyAccountDesk::copyKey() const
{
    copy(m_key);
}

void MyAccountDesk::copyLink() const
{
    copy(m_link);
}

void MyAccountDesk::copyCodes() const
{
    copy(m_codes);
}

// ---- which key is one's own

void MyAccountDesk::setFingerprint(const QString& hex)
{
    m_fingerprint = hex;
    m_problem.clear();
    emit changed();
}

QString MyAccountDesk::fingerprintProblem() const
{
    const std::string why = AccountRules::checkFingerprint(m_fingerprint.trimmed().toLower().toStdString());
    return why.empty() ? QString() : ServerReason::text(400, QString::fromStdString(why));
}

QString MyAccountDesk::whyNotSave() const
{
    if (m_busy)
    {
        return tr("Waiting for the server.");
    }

    if (!fingerprintProblem().isEmpty())
    {
        return tr("Something above is not right.");
    }

    return m_fingerprint.trimmed().toLower() == m_savedFingerprint ? tr("Nothing is different.") : QString();
}

// Worked out from the approval key itself; the key is read here and goes nowhere.
void MyAccountDesk::fromFile()
{
    const QString f = m_pick();
    if (!f.isEmpty())
    {
        take(keys::KeyRef::file(f.toStdString()));
    }
}

void MyAccountDesk::take(const keys::KeyRef& from)
{
    const auto key = keys::ApprovalKey::load(from);

    if (key.ok())
    {
        return setFingerprint(QString::fromStdString(KeyFingerprint::of(keys::ApprovalKey::publicKeyOf(key.key))));
    }

    m_problem = QString::fromStdString(key.error);
    emit changed();
}

void MyAccountDesk::save()
{
    if (!whyNotSave().isEmpty())
    {
        return;
    }

    send("PUT", "operator-key", { { "operator_key", m_fingerprint.trimmed().toLower() } },
         [this](const QJsonObject&)
         {
             m_core->showNotice(tr("Saved."), Tone::Success);
             m_core->session()->identify();
         });
}

} // namespace updraft::fleet_ui
