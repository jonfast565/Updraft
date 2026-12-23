#include "updraft/fleet_ui/PrivateScripts.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/ui_style/Theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using sealed_script::PageReader;
using sealed_script::Recipients;
using ui_style::Tone;

PrivateScripts::PrivateScripts(QtFleetClient *client, QObject *parent)
    : QObject(parent), m_client(client), m_pins(&m_settings),
      m_known({}, [this](const std::string &machine) { return m_pins.key(QString::fromStdString(machine)); }),
      m_reader([this](const std::string &machine) { return m_known.identity(machine); })
{
    m_client->setReader([this](const std::string &path, base::Json answer) { return read(path, std::move(answer)); });
}

// The saved keys are asked for when something first needs them, once: this runs with every poll.
base::Json PrivateScripts::read(const std::string &path, base::Json answer)
{
    if (m_triedSaved || keys::KeyRing::shared().all().empty()) return m_reader.read(path, std::move(answer));
    base::Json out = m_reader.read(path, answer);
    if (out["sealed"].asString() != "no-key") return out;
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

PrivateScripts::~PrivateScripts() { if (m_client) m_client->setReader({}); }

void PrivateScripts::setKnownFile(const QString &file)
{
    m_known.setFile(file.toStdString());
    std::string why;
    m_known.load(&why);   // a damaged file is said when a script is to be encrypted
}

Recipients PrivateScripts::recipients(const PushTarget &target, QString *why)
{
    std::string problem;
    if (!m_known.load(&problem)) { *why = QStringLiteral("The list of machine keys can't be read: %1").arg(QString::fromStdString(problem)); return {}; }
    const Recipients r = Recipients::of(QtJson::fromQt(m_client->machines()), target, m_known);
    *why = QString::fromStdString(r.problem());
    return r;
}

PrivateScripts::Offer PrivateScripts::offer(const PushTarget &target)
{
    Offer o;
    if (m_cosign) { o.problem = QStringLiteral("Scripts need two signatures here, and the second person could not read an encrypted one."); return o; }
    const Recipients r = recipients(target, &o.problem);
    o.possible = o.problem.isEmpty();
    o.lost = r.lost || (r.count() == 0 && !m_known.readable());
    o.acceptable = !r.changed.empty();
    QStringList keys;
    const auto line = [](const Recipients::Machine &m) { return QStringLiteral("%1: %2").arg(QString::fromStdString(m.name), DeskPins::fingerprint(m.card.identity)); };
    for (const auto &m : r.changed) {
        if (!m_pins.key(QString::fromStdString(m.id)).empty()) o.acceptable = false;   // compared by a person before, so it takes one again
        keys << line(m);
    }
    for (const auto &m : r.ready) if (m_known.standing(m.id, m.card.identity) == sealed_script::KnownMachines::Standing::First) keys << line(m);
    o.keys = keys.mid(0, 10).join(u'\n');
    if (!r.changed.empty() && !o.acceptable) o.problem += QStringLiteral(" Open its screen or terminal to compare the new key.");
    // machines that never had a key are the usual case, not something to list names for
    if (!o.possible && !o.lost && r.ready.empty()) o.problem.clear();
    return o;
}

void PrivateScripts::acceptKeys(const PushTarget &target)
{
    QString why;
    std::map<std::string, std::string> keys;
    for (const auto &m : recipients(target, &why).changed) keys[m.id] = m.card.identity;
    std::string failed;
    if (!keys.empty() && m_known.remember(keys, &failed)) { m_reader.again(); emit m_client->keysChanged(); }
}

void PrivateScripts::addKey(const std::string &signingKey)
{
    const std::size_t before = m_reader.keys();
    m_reader.addKey(signingKey);
    if (m_reader.keys() != before) emit m_client->keysChanged();
}

BuiltCommand PrivateScripts::seal(const fleet::Command &command, const keys::KeyRef &which)
{
    const auto key = keys::SigningKey::load(which);
    if (!key.ok()) return {std::nullopt, key.error};
    QString why;
    const Recipients to = recipients({command.allMachines, command.hostGroups, command.machines}, &why);
    if (!why.isEmpty()) return {std::nullopt, why.toStdString()};
    BuiltCommand sealed = sealed_script::ScriptSealer::seal(command, to, key.key);
    if (!sealed.command) return sealed;
    m_sending.insert(QString::fromStdString(command.id), to.identities());
    m_reader.expect(command.id);
    addKey(key.key);
    return sealed;
}

QString PrivateScripts::sent(const QString &command)
{
    std::string why;
    return m_known.remember(m_sending.take(command), &why) ? QString() : QStringLiteral("The machines' keys were not saved: %1").arg(QString::fromStdString(why));
}

QString PrivateScripts::openWith(const keys::KeyRef &which)
{
    const auto key = keys::SigningKey::load(which);
    if (!key.ok()) return QString::fromStdString(key.error);
    addKey(key.key);
    return {};
}

QString PrivateScripts::noteText(const QString &sealed) { return QString::fromStdString(PageReader::text(sealed.toStdString())); }

void PrivateScripts::show(const QString &sealed, QLabel *note, QPushButton *open)
{
    const bool bad = sealed == u"forged" || sealed == u"missing";
    note->setStyleSheet(bad ? QStringLiteral("color: %1;").arg(ui_style::toneColor(Tone::Danger, note->palette()).name()) : QString());
    open->setVisible(sealed == u"no-key");
}

// ---- the choice ------------------------------------------------------------------------------------------------------

EncryptChoice::EncryptChoice(QWidget *parent)
    : QWidget(parent), m_box(new QCheckBox(QStringLiteral("Encrypt"))), m_note(new QLabel), m_accept(new QPushButton(QStringLiteral("Accept the new key"))),
      m_info(new ui_style::InfoBubble(QStringLiteral("encrypting a script"), {}))
{
    m_box->setAccessibleName(QStringLiteral("Encrypt the script and its output"));
    m_note->setAccessibleName(QStringLiteral("Who can read the script"));
    m_note->setTextFormat(Qt::PlainText);   // machine names
    m_note->setWordWrap(true);
    m_accept->setAccessibleName(QStringLiteral("Accept the machine's new key"));
    m_accept->setAutoDefault(false);
    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(m_box);
    row->addWidget(m_note, 1);
    row->addWidget(m_accept);
    row->addWidget(m_info);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addLayout(row);
    connect(m_box, &QCheckBox::clicked, this, [this](bool on) { m_declined = !on; });   // only a person's click: what they chose stays
    connect(m_box, &QCheckBox::toggled, this, [this] { describe(); emit changed(); });
    connect(m_accept, &QPushButton::clicked, this, [this] { m_scripts->acceptKeys(m_target); refresh(); });
    refresh();
}

void EncryptChoice::setTarget(const PushTarget &target)
{
    if (target.all == m_target.all && target.groups == m_target.groups && target.machines == m_target.machines) return;
    m_target = target;
    refresh();
}

void EncryptChoice::refresh()
{
    m_offer = m_scripts && !m_cosigned ? m_scripts->offer(m_target) : PrivateScripts::Offer();
    if (m_scripts && m_cosigned) m_offer.problem = QStringLiteral("The second person could not read an encrypted script.");
    m_box->setEnabled(m_offer.possible || m_offer.lost);
    {
        const QSignalBlocker block(m_box);
        m_box->setChecked((m_offer.possible || m_offer.lost) && !m_declined);
    }
    describe();
    emit changed();
}

void EncryptChoice::describe()
{
    const QString clear = QStringLiteral("Not encrypted: the fleet server keeps its text.");
    m_note->setText(blocked()     ? m_offer.problem + QStringLiteral(" Untick to send it in clear.")
                    : on()        ? m_offer.keys.isEmpty() ? QStringLiteral("The fleet server can't read it.") : QStringLiteral("The fleet server can't read it. New keys: compare them.")
                    : m_offer.problem.isEmpty() ? clear : clear + u' ' + m_offer.problem);
    m_accept->setVisible(blocked() && m_offer.acceptable);
    m_note->setProperty("muted", !blocked());
    m_note->setStyleSheet(blocked() ? QStringLiteral("color: %1;").arg(ui_style::toneColor(Tone::Danger, palette()).name()) : QString());
    QString about = QStringLiteral("An encrypted script can be read by the machines listed now and by you; its output opens only with your signing key. "
                                   "The server still sees who gets it, the exit code and the names of the checks. A machine takes part when its owner sets scripts.encryption.");
    if (!m_offer.keys.isEmpty()) about += QStringLiteral("\n\nNew keys. The machine itself shows its own with: updraftd desk-fingerprint\n") + m_offer.keys;
    m_info->setExplanation(about);
}

void EncryptChoice::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::PaletteChange) describe();
}

} // namespace updraft::fleet_ui
