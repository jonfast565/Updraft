#include "updraft/fleet_ui/SignInModel.h"

#include "updraft/fleet/LocalServers.h"
#include "updraft/fleet_client/SavedSession.h"
#include "updraft/fleet_client/Session.h"
#include "updraft/fleet_ui/Recent.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet_client::SavedSession;
using fleet_client::SignIn;
using Kind = SignIn::Answer::Kind;

SignInModel::SignInModel(QtFleetClient* client, secret_store::SecretStore* store, Open browser, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_store(store),
      m_browser(std::move(browser)),
      m_approving(client->newSignIn())
{}

SignInModel::~SignInModel() = default;

SignInModel::Find SignInModel::s_find;

void SignInModel::setFind(Find find)
{
    s_find = std::move(find);
}

void SignInModel::useSystem()
{
    const auto find = []
    {
        QStringList urls;

        for (const std::string& url : fleet::LocalServers::system().running())
        {
            urls << QString::fromStdString(url);
        }

        return urls;
    };

    setFind(find);
}

bool SignInModel::isHere(const QString& server) const
{
    const auto origin = [](const QString& text)
    {
        QUrl url = address(text);

        if (url.host() == u"localhost")
        {
            url.setHost(QStringLiteral("127.0.0.1"));
        }

        return SavedSession::origin(url.toEncoded().toStdString());
    };

    const auto isSame = [&origin, wanted = origin(server)](const QString& one)
    {
        return !wanted.empty() && origin(one) == wanted;
    };

    return std::ranges::any_of(m_here, isSame);
}

void SignInModel::useAnother()
{
    m_elsewhere = true;
    emit changed();
}

// What it was to start with is gone. Another one on this computer takes its place only where that was on it, too: an
// address elsewhere is the person's choice.
void SignInModel::leaveOut(const QString& server)
{
    const auto isIt = [&server](const QString& one)
    {
        return address(one) == address(server);
    };

    m_here.removeIf(isIt);

    const QString host = address(m_server).host();
    const bool wasHere = host == u"127.0.0.1" || host == u"localhost";
    if (m_elsewhere || m_here.isEmpty() || !wasHere || address(server) != address(m_server))
    {
        return;
    }

    m_server = m_here.first();
    emit serverChanged();
    lookAt(m_server);
}

void SignInModel::begin(const QUrl& server, const QString& user, const QString& reason,
                        secret_store::SecretStore* store, Open browser)
{
    close();
    m_store = store;
    m_browser = std::move(browser);
    m_here = s_find ? s_find() : QStringList();
    m_elsewhere = false;
    m_server = server.isEmpty() && !m_here.isEmpty() ? m_here.first() : server.toString();
    m_user = user;
    m_reason = reason;
    offer({});
    go(Form);
    emit wanted();
    lookAt(m_server);
}

QStringList SignInModel::servers() const
{
    QStringList all = m_here + Recent::list(QStringLiteral("servers"));

    all.removeDuplicates();
    return all;
}

void SignInModel::close()
{
    ++m_round;
    m_approving->cancel();
    m_challenge.clear();
    m_problem.clear();
    setBusy(false);
}

void SignInModel::say(const QString& problem)
{
    m_problem = problem;
    emit changed();
}

void SignInModel::setBusy(bool busy)
{
    m_busy = busy;

    if (busy)
    {
        m_problem.clear();
    }

    emit changed();
}

void SignInModel::go(Step s)
{
    m_step = s;
    say({});
    emit stepChanged();
}

void SignInModel::back()
{
    m_approving->cancel();
    go(Form);
}

// A name alone is enough: it is https then, except on this computer, where a server needs no certificate.
QUrl SignInModel::address(const QString& typed)
{
    const QString text = typed.trimmed();

    if (text.contains(u"://"))
    {
        return QUrl(text);
    }

    QUrl url(QStringLiteral("https://") + text);

    if (url.host() == u"localhost" || url.host() == u"127.0.0.1")
    {
        url.setScheme(QStringLiteral("http"));
    }

    return url;
}

bool SignInModel::use(const QString& server)
{
    if (server.trimmed().isEmpty())
    {
        return say(tr("Enter the server's address.")), false;
    }

    const std::string why = m_approving->setServer(address(server).toEncoded().toStdString());

    if (!why.empty())
    {
        say(QString::fromStdString(why));
    }

    return why.empty();
}

void SignInModel::lookAt(const QString& server)
{
    if (m_busy)
    {
        return;
    }

    say({});

    if (server.trimmed().isEmpty() || !use(server))
    {
        return offer({});
    }

    const auto onOptions = [this, asked = m_approving->server(), round = m_round](const SignIn::Options& o)
    {
        if (round == m_round && asked == m_approving->server())
        {
            offer(o);
        }

        if (round == m_round && !o.reached)
        {
            leaveOut(QString::fromStdString(asked));
        }
    };

    m_approving->options(onOptions);
}

void SignInModel::offer(const SignIn::Options& o)
{
    m_options = o;

    if (o.reached && !o.accounts)
    {
        m_problem = tr("This server has no accounts yet (it is older). Use its admin token.");
    }

    emit changed();
}

std::function<void(const SignInModel::Answer&)> SignInModel::mine(void (SignInModel::*then)(const Answer&))
{
    return [this, then, round = m_round](const Answer& a)
    {
        if (round == m_round)
        {
            (this->*then)(a);
        }
    };
}

void SignInModel::withPassword(const QString& server, const QString& user, const QString& password)
{
    if (m_busy || !use(server))
    {
        return;
    }

    if (user.trimmed().isEmpty() || password.isEmpty())
    {
        return say(tr("Enter your user name and password."));
    }

    setBusy(true);

    const std::string who = user.trimmed().toStdString();

    m_approving->password(who, password.toStdString(), SavedSession::device(*m_store, m_approving->server(), who),
                          mine(&SignInModel::answered));
}

void SignInModel::withCode(const QString& code)
{
    if (m_busy)
    {
        return;
    }

    if (code.trimmed().isEmpty())
    {
        return say(tr("Enter a code."));
    }

    setBusy(true);
    m_approving->code(m_challenge, code.trimmed().toStdString(), mine(&SignInModel::answered));
}

void SignInModel::withCompany(const QString& server)
{
    if (m_busy || !use(server))
    {
        return;
    }

    go(Browser);

    const auto openBrowser = [this](const std::string& url)
    {
        return m_browser(QUrl::fromEncoded(QByteArray::fromStdString(url), QUrl::StrictMode));
    };

    m_approving->sso(m_options, openBrowser, mine(&SignInModel::answered));
}

void SignInModel::askForToken(const QString& server)
{
    if (!m_busy && use(server))
    {
        go(Token);
    }
}

void SignInModel::withToken(const QString& server, const QString& token)
{
    if (m_busy || !use(server))
    {
        return;
    }

    const std::string typed = token.trimmed().toStdString();
    const std::string used =
        typed.empty() ? SavedSession::sharedToken(*m_store, m_approving->server()).value_or(std::string()) : typed;

    if (used.empty())
    {
        return say(tr("Enter the admin token."));
    }

    setBusy(true);
    m_approving->sharedToken(used, mine(&SignInModel::tokenAnswered));
}

void SignInModel::tokenAnswered(const Answer& a)
{
    setBusy(false);

    if (a.kind != Kind::SignedIn)
    {
        return say(QString::fromStdString(a.message));
    }

    const QUrl server(QString::fromStdString(m_approving->server()));
    const QByteArray token = QByteArray::fromStdString(a.session.token);

    close();
    emit finished();
    emit tokenAccepted(server, token);
}

void SignInModel::answered(const Answer& a)
{
    setBusy(false);

    if (a.kind == Kind::CodeNeeded)
    {
        m_challenge = a.challenge;
        return go(Code);
    }

    if (a.kind == Kind::Failed)
    {
        if (m_step == Browser || a.restart)
        {
            go(Form);
        }

        return say(QString::fromStdString(a.message));
    }

    SavedSession::keepDevice(*m_store, m_approving->server(), a.session.user, a.device);

    const QUrl server(QString::fromStdString(m_approving->server()));
    const fleet_client::Session session = a.session; // `a` is the caller's, and closing may end it

    close();
    emit finished();
    emit signedIn(server, session);
}

} // namespace updraft::fleet_ui
