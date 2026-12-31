// +--------------------------------------------------------------------------------------------------+
// | File:        MachineInstalls.h                                                                   |
// | Description: One machine's recent installs and the chosen one's log, asked for from where the    |
// |              last page ended while it is looked at.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/fleet_forms/RowsModel.h"

#include <QJsonArray>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// One machine's recent installs and the chosen one's log, asked for from where the last page ended while it is looked
// at.
class UPDRAFT_FLEET_UI_EXPORT MachineInstalls : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachineDetail")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // title, line, tone, time
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(QJsonArray log READ log NOTIFY logChanged FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL) // about the log
    Q_PROPERTY(QString kept READ kept NOTIFY changed FINAL) // how far back the list goes
    Q_PROPERTY(bool known READ known NOTIFY changed FINAL)  // the server has answered
public:
    static constexpr int kPollMs = 3000;
    MachineInstalls(QtFleetClient* client, QObject* parent = nullptr);
    void watch(const QString& machine); // "" stops

    RowsModel* rows() { return &m_rows; }

    QString chosen() const { return m_log; }

    void choose(const QString& log);

    QJsonArray log() const { return m_chunks; }

    QString note() const { return m_note; }

    QString kept() const { return m_kept; }

    bool known() const { return m_known; }

signals:
    void changed();
    void logChanged();

private:
    static QVariantMap row(const QJsonObject& install);
    void forgetLog();
    void poll();
    void fetchInstalls();
    void putInstalls(const QJsonObject& body);
    void fetchLog();
    void took(const QJsonObject& page);

    QtFleetClient* m_client;
    LiveTimer m_timer;
    RowsModel m_rows;
    QString m_machine;
    QString m_log;
    QString m_note;
    QString m_kept;
    QJsonArray m_chunks;
    qint64 m_after = 0;
    bool m_known = false;
    bool m_final = false;
    bool m_inFlight = false;
    int m_generation = 0;
};

} // namespace updraft::fleet_ui
