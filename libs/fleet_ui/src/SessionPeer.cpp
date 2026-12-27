#include "updraft/fleet_ui/SessionPeer.h"
#include "updraft/base/Time.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/keys/MachineDesk.h"
#include "updraft/model/MachineName.h"
#include "updraft/qt_convert/QtJson.h"

#include <QPointer>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using Standing = certs::EnrolledMachine::Standing;

SessionPeer::SessionPeer(QtFleetClient* client, QString machine, QString name, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_machine(std::move(machine)),
      m_name(std::move(name))
{}

void SessionPeer::look(Known then)
{
    m_client->request("GET", QStringLiteral("/admin/enrolment"), {},
                      [self = QPointer(this), then = std::move(then)](int status, const QJsonObject& list)
                      {
                          if (!self)
                          {
                              return;
                          }

                          if (status != 200)
                          {
                              return then(tr("The fleet server does not say which key this machine has."), {});
                          }

                          self->read(list, then);
                      });
}

// The list is the server's; what it says of a key counts only as far as it can be checked here.
void SessionPeer::read(const QJsonObject& enrolment, const Known& then)
{
    const auto all =
        keys::MachineDesk(keys::KeyRing::shared(), keys::KnownFleet::shared()).read(QtJson::fromQt(enrolment));
    const auto it = std::find_if(all.begin(), all.end(),
                                 [id = m_machine.toStdString()](const certs::EnrolledMachine& m)
                                 {
                                     return m.machine == id;
                                 });

    if (it == all.end())
    {
        return then(tr("This machine has not joined the fleet."), {});
    }

    m_enrolled = *it;

    if (m_enrolled.access != "open")
    {
        return then(tr("%1 is not let in (Machines, Joining).").arg(m_name), {});
    }

    if (m_enrolled.standing == Standing::Broken)
    {
        return then(
            tr("The key of %1 does not follow from the one %2 vouched for. Something may be posing as it. It has to join again (Machines, Joining).")
                .arg(m_name, QString::fromStdString(m_enrolled.byName)),
            {});
    }

    // The name comes from the fleet server, which could swap two of them: one that nobody vouched for is compared, too.
    then({}, !m_enrolled.believed() || !m_enrolled.called(reported()) ? std::string() : m_enrolled.key);
}

QString SessionPeer::shown(const QString& machine, const QString& name)
{
    const std::string plain = MachineName::plain(name.toStdString());
    return QString::fromStdString(plain.empty() ? MachineName::unnamed(machine.toStdString()) : plain);
}

std::string SessionPeer::reported() const
{
    std::string name = m_name.toStdString();
    return name == MachineName::unnamed(m_machine.toStdString()) ? std::string() : name;
}

QString SessionPeer::doubt() const
{
    if (!m_enrolled.believed())
    {
        return tr("Nobody has vouched for this machine.");
    }

    return m_enrolled.name.empty()
               ? tr("Nobody has vouched for the name of this machine.")
               : tr("This machine was vouched for as “%1”.").arg(QString::fromStdString(m_enrolled.name));
}

QString SessionPeer::print(const std::string& key)
{
    return QString::fromStdString(KeyFingerprint::of(key));
}

void SessionPeer::compared()
{
    if (!m_enrolled.believed() || !m_enrolled.called(reported()))
    {
        vouch();
    }
}

// Who may not vouch has compared it for themself: the session goes on, and the next one asks again.
void SessionPeer::vouch()
{
    std::string why;
    const auto body = keys::MachineDesk(keys::KeyRing::shared(), keys::KnownFleet::shared())
                          .vouch(m_enrolled, reported(), base::Time::now(), &why);
    if (body)
    {
        m_client->request("POST", QStringLiteral("/admin/machines/%1/vouch").arg(m_machine),
                          QByteArray::fromStdString(body->dump()), [](int, const QJsonObject&) {});
    }
}

} // namespace updraft::fleet_ui
