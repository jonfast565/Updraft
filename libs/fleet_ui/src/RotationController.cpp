#include "updraft/fleet_ui/RotationController.h"

#include "updraft/keys/KeyRing.h"
#include "updraft/qt_convert/QtJson.h"

namespace updraft::fleet_ui {

using rotation::KeyRotation;
using rotation::RotationRecord;
using rotation::Stage;
using rotation::Status;
using ui_style::Tone;

namespace { constexpr qint64 kWaitingMs = 2 * 60 * 1000, kIdleMs = 60 * 60 * 1000; }

RotationController::RotationController(QtFleetClient *client, Publishing *publishing, QObject *parent) : QObject(parent), m_client(client), m_publishing(publishing)
{
    connect(m_client, &QtFleetClient::machinesChanged, this, [this] {
        m_fleet = KeyRotation::Fleet{m_client->server().toString().toStdString(), QtJson::fromQt(m_client->machines())};
        if (!tooSoon()) advance();
    });
    connect(m_publishing, &Publishing::changed, this, [this] {
        const publish::Destination to = m_publishing->destination();
        if (m_file.empty() || !m_record.on || to.toJson().dump() == m_record.destination.toJson().dump()) return;
        change([to](KeyRotation &r) { return r.moveTo(to); }, [this](const QString &why) { if (!why.isEmpty()) emit notice(why, Tone::Danger); });
    });
}

void RotationController::setRecord(const QString &file)
{
    m_file = file.toStdString();
    std::string why;
    if (const auto r = RotationRecord::read(m_file, &why)) m_record = *r;
    emit changed();
}

KeyRotation::World RotationController::world(const std::string &file, const std::string &token) { return {keys::KeyRing::shared(), file, token}; }

bool RotationController::tooSoon() const
{
    const bool waiting = m_status.stage == Stage::Introducing || m_status.stage == Stage::Confirming;
    return m_last.isValid() && m_last.elapsed() < (waiting ? kWaitingMs : kIdleMs);
}

void RotationController::advance()
{
    if (m_file.empty() || m_running) return;
    m_running = true;
    m_last.start();
    m_publishing->alone([this, file = m_file, fleet = m_fleet](const std::string &token) {
        const Status s = KeyRotation(world(file, token)).advance(fleet);
        const auto r = RotationRecord::read(file, nullptr);
        return std::function<void()>([this, s, r] { m_running = false; take(s, r.value_or(m_record)); });
    });
}

void RotationController::take(const Status &s, const RotationRecord &r)
{
    const std::string before = m_status.problem;
    m_status = s;
    m_record = r;
    for (const std::string &d : s.done) emit notice(QString::fromStdString(d) + u'.', Tone::Success);
    if (s.stage == Stage::Stuck && s.problem != before) emit notice(QStringLiteral("The signing key can't be changed. %1").arg(QString::fromStdString(s.problem)), Tone::Danger);
    else if (!s.holdups.empty() && s.done.empty() && !m_saidWaiting) emit notice(QStringLiteral("The change of the signing key waits. See Settings."), Tone::Neutral);
    m_saidWaiting = m_saidWaiting || !s.holdups.empty();
    if (!s.done.empty()) emit keysChanged();
    emit changed();
}

void RotationController::change(Edit edit, Then then)
{
    m_publishing->alone([this, edit = std::move(edit), then = std::move(then), file = m_file](const std::string &token) {
        KeyRotation k(world(file, token));
        const QString why = QString::fromStdString(edit(k));
        const auto r = RotationRecord::read(file, nullptr);
        return std::function<void()>([this, then, why, r] {
            if (r) m_record = *r;
            then(why);
            if (why.isEmpty()) advance();
        });
    });
}

void RotationController::setUp(const KeyRotation::Setup &s, Then then) { change([s](KeyRotation &r) { return r.setUp(s); }, std::move(then)); }
void RotationController::startNow(Then then) { change([](KeyRotation &r) { return r.startNow(); }, std::move(then)); }
void RotationController::excuse(const std::vector<std::string> &ids, Then then) { change([ids](KeyRotation &r) { return r.excuse(ids); }, std::move(then)); }
void RotationController::turnOff(Then then) { change([](KeyRotation &r) { return r.turnOff(); }, std::move(then)); }

} // namespace updraft::fleet_ui
