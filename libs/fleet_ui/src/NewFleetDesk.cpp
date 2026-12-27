#include "updraft/fleet_ui/NewFleetDesk.h"

#include "updraft/fleet_ui/FleetTrust.h"
#include "updraft/fleet_ui/MyAccountDesk.h"
#include "updraft/fleet_ui/Recent.h"

#include <QHostAddress>
#include <QHostInfo>
#include <QNetworkInterface>
#include <QFileDialog>
#include <QPointer>
#include <QTimer>

namespace updraft::fleet_ui
{

using fleet_client::SignIn;
using fleet_setup::NewFleet;

namespace
{

constexpr int kTries = 60; // of a server that has just been started
constexpr std::chrono::milliseconds kBetween{ 250 };

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

std::string plain(const QString& s)
{
    return s.trimmed().toStdString();
}

QString pickFile(const QString& title, bool save)
{
    return save ? QFileDialog::getSaveFileName(nullptr, title, QStringLiteral("root.key"))
                : QFileDialog::getOpenFileName(nullptr, title);
}

}

NewFleetDesk::NewFleetDesk(ConsoleCore* core, MyAccountDesk* me, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_me(me),
      m_make(
          []
          {
              return std::make_unique<NewFleet>(NewFleet::Place::usual(), keys::KeyRing::shared(),
                                                keys::KnownFleet::shared());
          }),
      m_pick(pickFile)
{
    connect(me, &MyAccountDesk::closed, this, &NewFleetDesk::backFromAccount);
}

NewFleetDesk::~NewFleetDesk()
{
    m_job.cancel();
}

void NewFleetDesk::set(QString* field, const QString& value)
{
    if (*field == value)
    {
        return;
    }

    *field = value;
    m_problem.clear();
    emit changed();
}

void NewFleetDesk::begin()
{
    if (m_step == Working)
    {
        return emit asked();
    }

    if (!m_new || m_step == Ready)
    {
        m_new = m_make();
    }

    m_step = Form;
    m_whyNotHere = q(m_new->whyNot());
    m_replaces = q(m_new->replaces());
    m_replaceIt = false;

    for (QString* s : { &m_problem, &m_doing, &m_copy, &m_copyProblem, &m_address })
    {
        s->clear();
    }

    emit changed();
    emit asked();
}

// ---- the form

QString NewFleetDesk::fleetProblem() const
{
    return q(NewFleet::fleetProblem(plain(m_fleet)));
}

QString NewFleetDesk::userProblem() const
{
    return q(NewFleet::userProblem(plain(m_user)));
}

QString NewFleetDesk::personProblem() const
{
    return q(NewFleet::personProblem(plain(m_person)));
}

QStringList NewFleetDesk::hosts()
{
    const QString name = QHostInfo::localHostName(), domain = QHostInfo::localDomainName();
    QStringList out;

    if (!name.isEmpty())
    {
        out << (domain.isEmpty() || name.contains(u'.') ? name : name + u'.' + domain).toLower();
    }

    for (const QHostAddress& a : QNetworkInterface::allAddresses())
    {
        if (!a.isLoopback() && !a.isLinkLocal() && a.protocol() == QAbstractSocket::IPv4Protocol)
        {
            out << a.toString();
        }
    }

    out.removeDuplicates();
    return out;
}

QString NewFleetDesk::hostProblem() const
{
    return q(NewFleet::hostProblem(plain(m_host)));
}

QString NewFleetDesk::certificateProblem() const
{
    return q(NewFleet::pemProblem(m_certificate.toStdString(), false));
}

QString NewFleetDesk::keyProblem() const
{
    return q(NewFleet::pemProblem(m_certificateKey.toStdString(), true));
}

QString NewFleetDesk::passwordProblem(const QString& password) const
{
    return q(NewFleet::passwordProblem(password.toStdString(), plain(m_user)));
}

QString NewFleetDesk::whyNot(const QString& password, const QString& again) const
{
    if (!m_whyNotHere.isEmpty())
    {
        return m_whyNotHere;
    }

    if (plain(m_fleet).empty() || plain(m_user).empty() || password.isEmpty())
    {
        return tr("Name the fleet and yourself, and choose a password.");
    }

    const bool wrong = !fleetProblem().isEmpty() || !userProblem().isEmpty() || !personProblem().isEmpty() ||
                       !passwordProblem(password).isEmpty() || (!again.isEmpty() && again != password);
    if (wrong)
    {
        return tr("Something above is not right.");
    }

    if (again.isEmpty())
    {
        return tr("Enter the password again.");
    }

    if (m_open && (plain(m_host).empty() || m_certificate.isEmpty() || m_certificateKey.isEmpty()))
    {
        return tr("Other computers need the address, the certificate and its key.");
    }

    if (m_open && (!hostProblem().isEmpty() || !certificateProblem().isEmpty() || !keyProblem().isEmpty()))
    {
        return tr("Something above is not right.");
    }

    return m_replaces.isEmpty() || m_replaceIt ? QString() : tr("Say that this computer leaves its fleet.");
}

void NewFleetDesk::chooseCertificate()
{
    if (const QString f = m_pick(tr("Certificate (PEM)"), false); !f.isEmpty())
    {
        set(&m_certificate, f);
    }
}

void NewFleetDesk::chooseKey()
{
    if (const QString f = m_pick(tr("Its private key (PEM)"), false); !f.isEmpty())
    {
        set(&m_certificateKey, f);
    }
}

// ---- making it

void NewFleetDesk::say(const QString& doing)
{
    m_doing = doing;
    emit changed();
}

void NewFleetDesk::wipe()
{
    m_password.fill(u'\0');
    m_password.clear();
}

void NewFleetDesk::fail(const QString& why)
{
    wipe();

    if (m_new)
    {
        m_new->undo();
    }

    m_step = Form;
    m_problem = why;
    say({});
}

void NewFleetDesk::make(const QString& password, const QString& again)
{
    if (m_step != Form || !m_new || !whyNot(password, again).isEmpty())
    {
        return;
    }

    m_problem.clear();
    m_step = Working;
    m_password = password;

    NewFleet::Wanted w
    {
        plain(m_fleet),
        plain(m_user),
        plain(m_person),
        password.toStdString(),
        m_new->port()
    };

    if (m_open)
    {
        w.host = plain(m_host);
        w.tlsCert = m_certificate.toStdString();
        w.tlsKey = m_certificateKey.toStdString();
    }

    say(tr("Making the keys and starting the server"));
    m_job.start(
        [this, w, made = m_new.get()](const std::atomic<bool>&) -> BackgroundJob::Finish
        {
            const std::string why = made->serve(w);
            return [this, why]
            {
                if (!why.empty())
                {
                    return fail(q(why));
                }

                m_approving = m_core->client()->newSignIn();

                if (const std::string bad = m_approving->setServer(m_new->url()); !bad.empty())
                {
                    return fail(q(bad));
                }

                waitForServer(kTries);
            };
        });
}

void NewFleetDesk::waitForServer(int tries)
{
    m_approving->options(
        [this, self = QPointer(this), tries](const SignIn::Options& o)
        {
            if (!self || m_step != Working)
            {
                return;
            }

            if (o.reached)
            {
                return signIn();
            }

            if (tries <= 1)
            {
                return fail(
                    m_open ? tr("The server started, but can't be reached at %1. Check the name and the certificate.")
                                 .arg(q(m_new->url()))
                           : tr("The server started, but does not answer."));
            }

            QTimer::singleShot(kBetween, this,
                               [this, tries]
                               {
                                   if (m_step == Working)
                                   {
                                       waitForServer(tries - 1);
                                   }
                               });
        });
}

void NewFleetDesk::signIn()
{
    say(tr("Signing you in"));
    m_approving->password(m_new->user(), m_password.toStdString(), {},
                          [this, self = QPointer(this)](const Answer& a)
                          {
                              if (self && m_step == Working)
                              {
                                  signedIn(a);
                              }
                          });
}

// From here on the fleet is there to stay: its keys are saved, and only then this computer changes over to it.
void NewFleetDesk::signedIn(const Answer& a)
{
    if (a.kind != Answer::Kind::SignedIn)
    {
        return fail(q(a.message));
    }

    if (const std::string why = m_new->adopt(); !why.empty())
    {
        return fail(q(why));
    }

    const QUrl server(q(m_new->url()));
    const fleet_client::Session session = a.session;
    m_address = server.toString();
    m_step = Ready;
    m_doing.clear();
    m_core->fleetTrust()->refresh();
    m_core->session()->signedIn(server, session);
    wipe();
    emit changed();
}

bool NewFleetDesk::secondFactor() const
{
    return m_me->secondFactor();
}

// On the last page, and not required there: without one the server approves nothing for this person. My account takes over, and gives back.
void NewFleetDesk::setUpFactor()
{
    if (m_step != Ready)
    {
        return;
    }

    m_atFactor = true;
    emit finished();
    m_me->begin();
    m_me->go(MyAccountDesk::Factor);
}

void NewFleetDesk::backFromAccount()
{
    if (!m_atFactor)
    {
        return;
    }

    m_atFactor = false;
    emit changed(); // there may be a second factor now
    QTimer::singleShot(0, this,
                       [this]
                       {
                           if (m_step == Ready)
                           {
                               emit asked();
                           }
                       });
}

// ---- the last page

void NewFleetDesk::saveCopy()
{
    const QString file = m_step == Ready ? m_pick(tr("Copy of the root key"), true) : QString();

    if (file.isEmpty())
    {
        return;
    }

    m_copyProblem = q(keys::KeyRing::shared().copyRootTo(file.toStdString()));

    if (m_copyProblem.isEmpty())
    {
        m_copy = file;
    }

    emit changed();
}

void NewFleetDesk::addMachine()
{
    emit finished();
    emit machineWanted();
}

// While the server is being made, closing only hides it. The keys are forgotten once the last page was closed.
void NewFleetDesk::close()
{
    if (m_step == Working || m_atFactor)
    {
        return;
    }

    m_new.reset();
    m_step = Form;
    emit changed();
}

} // namespace updraft::fleet_ui
