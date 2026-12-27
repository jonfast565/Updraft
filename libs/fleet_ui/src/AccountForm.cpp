#include "updraft/fleet_ui/AccountForm.h"

#include "updraft/accounts/AccountRules.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet_ui/ServerReason.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonDocument>

namespace updraft::fleet_ui
{

using accounts::AccountRules;

AccountForm::AccountForm(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client)
{}

const QStringList& AccountForm::roleNames()
{
    static const QStringList names{ QStringLiteral("viewer"), QStringLiteral("operator"), QStringLiteral("admin") };
    return names;
}

QStringList AccountForm::roles()
{
    return
    {
        tr("Viewer: sees machines and compliance"), tr("Operator: also scripts, output, commands, rules"),
        tr("Admin: also accounts and settings")
    };
}

// Easy to read out: no letters that look like another one.
QString AccountForm::freshPassword()
{
    static constexpr std::string_view kLetters = "abcdefghjkmnpqrstuvwxyz23456789";
    constexpr int kGroups = 4, kEach = 5;
    QString out;

    while (out.size() < kGroups * (kEach + 1) - 1)
    {
        if (out.size() % (kEach + 1) == kEach)
        {
            out += u'-';
        }

        const auto byte = std::size_t(static_cast<unsigned char>(base::Crypto::randomBytes(1)[0]));
        if (byte < 256 / kLetters.size() * kLetters.size())
        {
            out += QLatin1Char(kLetters[byte % kLetters.size()]); // each as likely as the others
        }
    }

    return out;
}

void AccountForm::begin(const QStringList& taken)
{
    m_id.clear();
    m_user.clear();
    m_taken = taken;
    open();
}

void AccountForm::begin(const QString& id, const QString& user, const QString& ends)
{
    m_id = id;
    m_user = user;
    m_ends = ends;
    open();
}

void AccountForm::open()
{
    ++m_turn;
    m_name.clear();
    m_refused.clear();
    m_role = 0;
    m_made = m_busy = false;
    m_password = freshPassword();
    emit changed();
    emit asked();
}

QString AccountForm::title() const
{
    return m_made    ? tr("Password of %1").arg(m_user)
           : fresh() ? tr("New account")
                     : tr("Reset password of %1").arg(m_user);
}

QString AccountForm::words() const
{
    if (m_made)
    {
        return tr("Hand it over in person. It is shown only now, and has to be changed at the first sign-in.");
    }

    return fresh() ? QString() : m_ends;
}

QString AccountForm::said(const std::string& why)
{
    return why.empty() ? QString() : ServerReason::text(400, QString::fromStdString(why));
}

QString AccountForm::userProblem() const
{
    const QString typed = m_user.trimmed();

    if (!fresh() || typed.isEmpty())
    {
        return {};
    }

    const QString name = QString::fromStdString(AccountRules::userName(typed.toStdString()));

    if (name.isEmpty())
    {
        return tr("Up to 64 of a-z, 0-9 and . _ - @ +, starting with a letter or digit.");
    }

    return m_taken.contains(name) && !m_made ? tr("That name is taken.") : QString();
}

QString AccountForm::nameProblem() const
{
    return said(AccountRules::checkDisplayName(m_name.toStdString()));
}

QString AccountForm::passwordProblem() const
{
    return m_password.isEmpty()
               ? QString()
               : said(AccountRules::checkPassword(AccountRules::normalPassword(m_password.toStdString()),
                                                  AccountRules::userName(m_user.trimmed().toStdString())));
}

QString AccountForm::whyNot() const
{
    if (m_made)
    {
        return {};
    }

    if (m_busy)
    {
        return tr("Waiting for the server.");
    }

    if (m_user.trimmed().isEmpty())
    {
        return tr("Give a user name.");
    }

    if (m_password.isEmpty())
    {
        return tr("Give a password.");
    }

    return userProblem().isEmpty() && nameProblem().isEmpty() && passwordProblem().isEmpty()
               ? QString()
               : tr("Something above is not right.");
}

void AccountForm::touched()
{
    m_refused.clear();
    emit changed();
}

void AccountForm::copy() const
{
    QGuiApplication::clipboard()->setText(m_password);
}

void AccountForm::save()
{
    if (m_made)
    {
        return emit finished();
    }

    if (!whyNot().isEmpty())
    {
        return;
    }

    m_busy = true;
    m_refused.clear();
    emit changed();

    QJsonObject body
    {
        {
            "password",
            m_password
        }
    };

    if (fresh())
    {
        body.insert("user", m_user.trimmed());
        body.insert("display_name", m_name);
        body.insert("role", roleNames()[m_role]);
    }

    const QString path =
        fresh() ? QStringLiteral("/admin/accounts") : QStringLiteral("/admin/accounts/%1/password").arg(m_id);
    m_client->request("POST", path, QJsonDocument(body).toJson(QJsonDocument::Compact),
                      [this, self = QPointer(this), turn = m_turn,
                       user = m_user.trimmed().toLower()](int status, const QJsonObject& answer)
                      {
                          if (!self)
                          {
                              return;
                          }

                          if (status == 200)
                          {
                              emit saved(user); // the list is read again even when the sheet is gone
                          }

                          if (turn != m_turn)
                          {
                              return;
                          }

                          m_busy = false;
                          m_made = status == 200;

                          if (!m_made)
                          {
                              m_refused = ServerReason::text(status, answer.value(u"message").toString());
                          }
                          else
                          {
                              m_user = user;
                          }

                          emit changed();
                      });
}

void AccountForm::close()
{
    ++m_turn;
    m_password.fill(u'\0');
    m_password.clear();
    m_made = m_busy = false;
    emit changed();
}

} // namespace updraft::fleet_ui
