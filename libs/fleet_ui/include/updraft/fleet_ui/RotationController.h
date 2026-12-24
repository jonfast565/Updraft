#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/rotation/KeyRotation.h"
#include "updraft/ui_style/Theme.h"

#include <QElapsedTimer>
#include <QObject>

#include <functional>
#include <optional>

namespace updraft::fleet_ui {

// Keeps the change of the signing key going while the console is open: each time the machines are read, not too often, it takes
// the steps that are possible (rotation::KeyRotation), in turn with whatever else is being published.
class UPDRAFT_FLEET_UI_EXPORT RotationController : public QObject {
    Q_OBJECT
public:
    RotationController(QtFleetClient *client, Publishing *publishing, QObject *parent = nullptr);
    void setRecord(const QString &file);      // without one it does nothing

    const rotation::Status &status() const { return m_status; }
    const rotation::RotationRecord &record() const { return m_record; }
    QtFleetClient *client() const { return m_client; }
    Publishing *publishing() const { return m_publishing; }

    using Then = std::function<void(const QString &why)>;   // "" = it worked
    void setUp(const rotation::KeyRotation::Setup &s, Then then);
    void startNow(Then then);
    void excuse(const std::vector<std::string> &ids, Then then);
    void turnOff(Then then);
    void advance();

signals:
    void changed();
    void keysChanged();                       // the keys saved on this computer are others now
    void notice(const QString &text, updraft::ui_style::Tone tone);

private:
    using Edit = std::function<std::string(rotation::KeyRotation &)>;
    void change(Edit edit, Then then);
    void take(const rotation::Status &s, const rotation::RotationRecord &r);
    bool tooSoon() const;
    static rotation::KeyRotation::World world(const std::string &file, const std::string &token);

    QtFleetClient *m_client;
    Publishing *m_publishing;
    std::string m_file;
    std::optional<rotation::KeyRotation::Fleet> m_fleet;
    rotation::Status m_status;
    rotation::RotationRecord m_record;
    QElapsedTimer m_last;
    bool m_running = false, m_saidWaiting = false;
};

} // namespace updraft::fleet_ui
