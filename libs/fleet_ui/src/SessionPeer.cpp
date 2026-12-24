#include "updraft/fleet_ui/SessionPeer.h"
#include "updraft/fleet_ui/SessionWindow.h"

namespace updraft::fleet_ui {

namespace {

class PinnedPeer final : public SessionPeer {
public:
    PinnedPeer(QSettings *settings, QString machine, QString name) : m_pins(settings), m_machine(std::move(machine)), m_name(std::move(name)) {}

    // The name comes from the fleet server: a machine shown under another name than it was compared as is compared again.
    void look(bool compareAnyway, Known then) override
    {
        const bool compare = compareAnyway || m_pins.name(m_machine) != m_name;
        then({}, compare ? std::string() : m_pins.key(m_machine));
    }
    QString doubt(const std::string &answered) const override
    {
        const std::string before = m_pins.key(m_machine);
        return before.empty()       ? QObject::tr("First connection: not verified.")
               : before != answered ? QObject::tr("Changed key: not verified.")
                                    : QObject::tr("This machine was called “%1” when you verified it.").arg(m_pins.name(m_machine));
    }
    QString print(const std::string &answered) const override
    {
        const std::string before = m_pins.key(m_machine);
        const QString now = DeskPins::fingerprint(answered);
        return before.empty() ? now : QObject::tr("%1 (before: %2)").arg(now, DeskPins::fingerprint(before));
    }
    void compared(const std::string &answered) override { m_pins.set(m_machine, answered, m_name); }
    QString changed(const std::string &answered) const override
    {
        return QObject::tr("%1 answered with another key than before. It was set up anew, or something poses as it. Nothing was sent to it.\n\n"
                           "Known key: %2\nNew key: %3\n\nConnect only if you know why it changed.")
            .arg(m_name, DeskPins::fingerprint(m_pins.key(m_machine)), DeskPins::fingerprint(answered));
    }

private:
    DeskPins m_pins;
    QString m_machine, m_name;
};

} // namespace

std::unique_ptr<SessionPeer> SessionPeer::pinned(QSettings *settings, const QString &machine, const QString &name) { return std::make_unique<PinnedPeer>(settings, machine, name); }

} // namespace updraft::fleet_ui
