#include "updraft/fleet_ui/PrivateScripts.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/ui_style/Theme.h"

#include <QEvent>
#include <QHBoxLayout>

#include <algorithm>

namespace updraft::fleet_ui {

using sealed_script::PageReader;
using sealed_script::Recipients;
using sealed_script::ScriptSealer;
using ui_style::Tone;

PrivateScripts::PrivateScripts(QtFleetClient *client, QObject *parent)
    : QObject(parent), m_client(client), m_reader([this](const std::string &machine) { return keysOf(machine); })
{
    m_client->setReader([this](const std::string &path, base::Json answer) { return read(path, std::move(answer)); });
    m_client->setMachineKeys([this](const std::string &machine) { return keysOf(machine); });
}

PrivateScripts::~PrivateScripts()
{
    if (!m_client) return;
    m_client->setReader({});
    m_client->setMachineKeys({});
}

std::vector<std::string> PrivateScripts::keysOf(const std::string &machine) const
{
    const auto it = std::find_if(m_machines.begin(), m_machines.end(), [&](const auto &m) { return m.machine == machine; });
    return it == m_machines.end() ? std::vector<std::string>() : it->keys;
}

void PrivateScripts::setMachines(Machines machines)
{
    const auto same = [](const auto &a, const auto &b) { return a.machine == b.machine && a.key == b.key && a.access == b.access && a.standing == b.standing && a.name == b.name && a.keys == b.keys; };
    if (std::equal(machines.begin(), machines.end(), m_machines.begin(), m_machines.end(), same)) return;
    m_machines = std::move(machines);
    m_reader.again();   // what could not be checked before may be now
    emit changed();
    if (m_client) emit m_client->keysChanged(false);
}

// The saved keys are asked for when something first needs them, once: this runs with every poll.
base::Json PrivateScripts::read(const std::string &path, base::Json answer)
{
    if (m_triedSaved || keys::KeyRing::shared().all().empty()) return m_reader.read(path, std::move(answer));
    base::Json out = m_reader.read(path, answer);
    const bool script = out.contains("sealed") && out.contains("account") && out["script"].isNull();   // the script itself, not its output
    if (out["sealed"].asString() != "no-key" && !script) return out;
    QString why;
    return openWithSaved(&why) ? m_reader.read(path, std::move(answer)) : out;
}

bool PrivateScripts::openWithSaved(QString *why)
{
    m_triedSaved = true;
    std::string problem;
    const auto saved = keys::KeyRing::shared().openingKeys(&problem);
    for (const std::string &key : saved) addKey(key);
    *why = QString::fromStdString(problem);
    return !saved.empty();
}

PrivateScripts::Offer PrivateScripts::offer(const PushTarget &target, bool leaveOut) const
{
    const Recipients r = Recipients::of(QtJson::fromQt(m_client->machines()), target, m_machines);
    return {int(r.ready.size()), r.left(), QString::fromStdString(r.problem(leaveOut))};
}

void PrivateScripts::addKey(const std::string &secretKey)
{
    const std::size_t before = m_reader.keys();
    m_reader.addKey(secretKey);
    if (m_reader.keys() != before) emit m_client->keysChanged(true);
}

BuiltCommand PrivateScripts::seal(const fleet::Command &command, const keys::KeyRef &which, bool leaveOut)
{
    const auto key = keys::SigningKey::load(which);
    if (!key.ok()) return {std::nullopt, key.error};
    const Recipients to = Recipients::of(QtJson::fromQt(m_client->machines()), {command.allMachines, command.hostGroups, command.machines}, m_machines);
    if (const std::string why = to.problem(leaveOut); !why.empty()) return {std::nullopt, why};
    const auto others = command.cosign ? ScriptSealer::signers(m_trust, base::Time::now()) : std::vector<std::string>();
    BuiltCommand sealed = ScriptSealer::seal(command, to.keys(), others, key.key);
    if (sealed.command) addKey(key.key);
    return sealed;
}

std::optional<fleet::Script> PrivateScripts::open(const fleet::Command &command)
{
    auto script = m_reader.script(command);
    QString why;
    if (!script && !m_triedSaved && openWithSaved(&why)) script = m_reader.script(command);
    return script;
}

QString PrivateScripts::openWith(const keys::KeyRef &which)
{
    const auto key = keys::SigningKey::load(which);
    if (!key.ok()) return QString::fromStdString(key.error);
    addKey(key.key);
    return {};
}

QString PrivateScripts::Offer::readers() const { return QStringLiteral("Only %1 and whoever signs can read it.").arg(ready == 1 ? QStringLiteral("the machine") : QStringLiteral("these machines")); }

QString PrivateScripts::aboutReaders()
{
    return QStringLiteral("A script and its output can be read by the machines it is for and by whoever signs it, not by the fleet server. The server sees who gets it, the exit "
                          "code and the names of the checks.\n\nThat works only for a machine whose key somebody vouched for: Machines, Joining.");
}

QString PrivateScripts::noteText(const QString &sealed) { return QString::fromStdString(PageReader::text(sealed.toStdString())); }

void PrivateScripts::show(const QString &sealed, QLabel *note, QPushButton *open)
{
    const bool bad = sealed == u"forged" || sealed == u"missing";
    note->setStyleSheet(bad ? QStringLiteral("color: %1;").arg(ui_style::toneColor(Tone::Danger, note->palette()).name()) : QString());
    open->setVisible(sealed == u"no-key");
}

// ---- who can read it -------------------------------------------------------------------------------------------------

ScriptReaders::ScriptReaders(QWidget *parent)
    : QWidget(parent), m_box(new QCheckBox), m_note(new QLabel),
      m_info(new ui_style::InfoBubble(QStringLiteral("who can read a script"), PrivateScripts::aboutReaders()))
{
    m_box->setAccessibleName(QStringLiteral("Leave out the machines that can't be sent a script"));
    m_note->setAccessibleName(QStringLiteral("Who can read the script"));
    m_note->setTextFormat(Qt::PlainText);   // machine names
    m_note->setWordWrap(true);
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(m_note, 1);
    row->addWidget(m_box);
    row->addWidget(m_info);
    connect(m_box, &QCheckBox::toggled, this, &ScriptReaders::refresh);
    refresh();
}

void ScriptReaders::setPrivate(PrivateScripts *scripts)
{
    m_scripts = scripts;
    if (scripts) {
        connect(scripts, &PrivateScripts::changed, this, &ScriptReaders::refresh, Qt::UniqueConnection);
        scripts->refresh();
    }
    refresh();
}

void ScriptReaders::setTarget(const PushTarget &target)
{
    if (target.all == m_target.all && target.groups == m_target.groups && target.machines == m_target.machines) return;
    m_target = target;
    refresh();
}

void ScriptReaders::refresh()
{
    m_offer = m_scripts ? m_scripts->offer(m_target, m_box->isChecked()) : PrivateScripts::Offer();
    describe();
    emit changed();
}

void ScriptReaders::describe()
{
    m_box->setVisible(m_offer.left > 0 && m_offer.ready > 0);
    m_box->setText(QStringLiteral("Leave out %1").arg(m_offer.left));
    m_note->setText(blocked() ? m_offer.problem : m_offer.readers());
    m_note->setProperty("muted", !blocked());
    m_note->setStyleSheet(blocked() ? QStringLiteral("color: %1;").arg(ui_style::toneColor(Tone::Danger, palette()).name()) : QString());
}

void ScriptReaders::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::PaletteChange) describe();
}

} // namespace updraft::fleet_ui
