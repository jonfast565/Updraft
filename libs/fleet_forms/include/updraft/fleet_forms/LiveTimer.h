// +--------------------------------------------------------------------------------------------------+
// | File:        LiveTimer.h                                                                         |
// | Description: When a view asks the server again.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/QtFleetClient.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QStringList>
#include <QTimer>

namespace updraft::fleet_ui
{

// When a view asks the server again. While the live channel is up: as soon as the server says that one of the view's
// topics changed, and once in a while in case a hint was lost. Without it: at the interval, like a QTimer. A view may
// drop a tick while its last answer is still on its way, so each hint brings a second one a moment later.
class UPDRAFT_FLEET_FORMS_EXPORT LiveTimer : public QObject
{
    Q_OBJECT
public:
    explicit LiveTimer(QtFleetClient* client, QObject* parent = nullptr);
    ~LiveTimer() override;

    void setInterval(int ms) { m_interval = ms; }

    void setSingleShot(bool on) { m_single = on; } // it must be started again after each tick

    void setTopics(const QStringList& topics);
    void start();
    void stop();

    bool isActive() const { return m_on; }

    // For a view whose answers are dear: between these two no hint makes it ask, and after an answer that took long it
    // waits longer.
    void asked();
    void answered();

    static constexpr int kSafetyNetMs = 30000;
    static constexpr int kApartMs = 300;
    static constexpr int kSecondMs = 1000;
    static constexpr int kMostMs = 15000;

signals:
    void timeout();

private:
    void hint();
    void tick();
    void arm();

    QPointer<QtFleetClient> m_client;
    QStringList m_topics;
    QTimer m_timer;
    QTimer m_soon;
    // m_asked: valid while an answer is on its way
    QElapsedTimer m_last;
    QElapsedTimer m_asked;
    qint64 m_took = 0;
    quint64 m_watch = 0;
    // m_owed: ticks that hints still bring
    int m_interval = 3000;
    int m_owed = 0;
    bool m_single = false;
    bool m_on = false;
};

} // namespace updraft::fleet_ui
