#include "updraft/fleet_forms/PrivateScripts.h"

#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/qt_convert/QtJson.h"

#include <algorithm>
#include <set>

namespace updraft::fleet_ui
{

using sealed_script::PageReader;
using sealed_script::Recipients;
using sealed_script::ScriptSealer;

PrivateScripts::PrivateScripts(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_reader(
          [this](const std::string& machine)
          {
              return keysOf(machine);
          })
{
    const auto reader = [this](const std::string& path, base::Json answer)
    {
        return read(path, std::move(answer));
    };

    m_client->setReader(reader);

    const auto keys = [this](const std::string& machine)
    {
        return keysOf(machine);
    };

    m_client->setMachineKeys(keys);

    const auto automatic = [this](const std::string& command, const base::Json& envelope)
    {
        return m_reader.automatic(command, envelope);
    };

    m_client->setAutomatic(automatic);

    const auto trust = [this]
    {
        return m_trust;
    };

    m_reader.setTrust(trust);
}

PrivateScripts::~PrivateScripts()
{
    if (!m_client)
    {
        return;
    }

    m_client->setReader({});
    m_client->setMachineKeys({});
    m_client->setAutomatic({});
}

std::vector<std::string> PrivateScripts::keysOf(const std::string& machine) const
{
    const auto hasMachine = [&](const auto& m)
    {
        return m.machine == machine;
    };

    const auto it = std::ranges::find_if(m_machines, hasMachine);

    return it == m_machines.end() ? std::vector<std::string>() : it->keys;
}

void PrivateScripts::setTrust(const Trust& trust)
{
    const bool same = trust.root() == m_trust.root() && trust.json() == m_trust.json();

    m_trust = trust;

    if (!same && m_client)
    {
        emit m_client->keysChanged(false); // who approved something may be known now
    }
}

void PrivateScripts::setMachines(Machines machines)
{
    const auto same = [](const auto& a, const auto& b)
    {
        return a.machine == b.machine && a.key == b.key && a.access == b.access && a.standing == b.standing &&
               a.name == b.name && a.keys == b.keys;
    };

    if (std::equal(machines.begin(), machines.end(), m_machines.begin(), m_machines.end(), same))
    {
        return;
    }

    m_machines = std::move(machines);
    m_reader.again(); // what could not be checked before may be now
    emit changed();

    if (m_client)
    {
        emit m_client->keysChanged(false);
    }
}

// The saved keys are asked for when something first needs them, once: this runs with every poll.
base::Json PrivateScripts::read(const std::string& path, base::Json answer)
{
    if (m_triedSaved || keys::KeyRing::shared().all().empty())
    {
        return m_reader.read(path, std::move(answer));
    }

    base::Json out = m_reader.read(path, answer);

    const bool script = out.contains("sealed") && out.contains("account") &&
                        out["script"].isNull(); // the script itself, not its output
    if (out["sealed"].asString() != "no-key" && !script)
    {
        return out;
    }

    QString why;

    return openWithSaved(&why) ? m_reader.read(path, std::move(answer)) : out;
}

bool PrivateScripts::openWithSaved(QString* why)
{
    m_triedSaved = true;

    std::string problem;
    const auto saved = keys::KeyRing::shared().openingKeys(&problem);

    for (const std::string& key : saved)
    {
        addKey(key);
    }

    *why = QString::fromStdString(problem);

    return !saved.empty();
}

PrivateScripts::Offer PrivateScripts::offer(const PushTarget& target, bool leaveOut) const
{
    const Recipients recipients = Recipients::of(QtJson::fromQt(m_client->machines()), target, m_machines);

    Offer offer
    {
        int(recipients.ready.size()),
        recipients.left(),
        QString::fromStdString(recipients.problem(leaveOut)),
        {},
        {}
    };

    for (const auto& m : recipients.ready)
    {
        offer.ids.push_back(m.id);
        offer.names << QString::fromStdString(m.name);
    }

    return offer;
}

void PrivateScripts::addKey(const std::string& secretKey)
{
    const std::size_t before = m_reader.keys();

    m_reader.addKey(secretKey);

    if (m_reader.keys() != before)
    {
        emit m_client->keysChanged(true);
    }
}

BuiltCommand PrivateScripts::seal(const fleet::Command& command, const keys::KeyRef& which, const To& whom)
{
    const auto key = keys::ApprovalKey::load(which);

    if (!key.ok())
    {
        return { std::nullopt, key.error };
    }

    const Recipients to = Recipients::of(QtJson::fromQt(m_client->machines()),
                                         { command.allMachines, command.hostGroups, command.machines }, m_machines);

    if (const std::string why = to.problem(whom.leaveOut); !why.empty())
    {
        return { std::nullopt, why };
    }

    std::set<std::string> now;

    for (const auto& m : to.ready)
    {
        now.insert(m.id);
    }

    const bool named = !command.allMachines && command.hostGroups.empty();
    if (whom.seen ? now != std::set(whom.seen->begin(), whom.seen->end()) : !named)
    {
        return { std::nullopt, "The machines have changed since they were shown. Look at them again." };
    }

    const auto others = command.needsTwo ? ScriptSealer::approvers(m_trust, base::Time::now(), command.action)
                                         : std::vector<std::string>();
    BuiltCommand sealed = ScriptSealer::seal(command, to.keys(), others, key.key);

    if (!sealed.command)
    {
        return sealed;
    }

    m_reader.expect(sealed.command->id); // whatever the server says of it later, a person approved it
    addKey(key.key);
    return sealed;
}

std::optional<fleet::Script> PrivateScripts::open(const fleet::Command& command)
{
    auto script = m_reader.script(command);

    QString why;
    if (!script && !m_triedSaved && openWithSaved(&why))
    {
        script = m_reader.script(command);
    }

    return script;
}

std::optional<fleet::FileJob> PrivateScripts::openFiles(const fleet::Command& command)
{
    auto job = m_reader.fileJob(command);

    QString why;
    if (!job && !m_triedSaved && openWithSaved(&why))
    {
        job = m_reader.fileJob(command);
    }

    return job;
}

std::optional<std::string> PrivateScripts::letter(const std::string& about, const std::string& machine,
                                                  const std::string& base64, std::string* why)
{
    auto text = m_reader.letter(about, machine, base64, why);

    QString problem;
    if (!text && *why == "no-key" && !m_triedSaved && openWithSaved(&problem))
    {
        text = m_reader.letter(about, machine, base64, why);
    }

    return text;
}

QString PrivateScripts::openWith(const keys::KeyRef& which)
{
    const auto key = keys::ApprovalKey::load(which);

    if (!key.ok())
    {
        return QString::fromStdString(key.error);
    }

    addKey(key.key);
    return {};
}

QString PrivateScripts::Offer::readers() const
{
    return QStringLiteral("Only %1 and whoever approves can read it.")
        .arg(ready == 1 ? QStringLiteral("the machine") : QStringLiteral("these machines"));
}

QString PrivateScripts::aboutReaders()
{
    return QStringLiteral(
        "A script and its output can be read by the machines it is for and by whoever approves it, not by the fleet server. The server sees who gets it, the exit "
        "code and the names of the checks.\n\nThat works only for a machine whose key somebody vouched for: Machines, Joining.");
}

QString PrivateScripts::noteText(const QString& sealed)
{
    return QString::fromStdString(PageReader::text(sealed.toStdString()));
}

} // namespace updraft::fleet_ui
