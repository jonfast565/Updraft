// +--------------------------------------------------------------------------------------------------+
// | File:        MachineHistory.h                                                                    |
// | Description: What changed on one machine, newest first, asked for while it is looked at.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/fleet_forms/RowsModel.h"

#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// What changed on one machine, newest first, asked for while it is looked at.
class UPDRAFT_FLEET_UI_EXPORT MachineHistory : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachineDetail")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // name, text, time
    Q_PROPERTY(
        QString note READ note NOTIFY changed FINAL) // instead of rows, or how far back they go; "" = nothing to say
    Q_PROPERTY(bool more READ more NOTIFY changed FINAL) // there are older ones
public:
    static constexpr int kPollMs = 15000;
    MachineHistory(QtFleetClient* client, QObject* parent = nullptr);
    void watch(const QString& machine); // "" stops

    RowsModel* rows() { return &m_rows; }

    QString note() const;

    bool more() const { return m_more; }

    Q_INVOKABLE void older();

signals:
    void changed();

private:
    void ask(qint64 before);
    void took(const QJsonObject& page, qint64 before);
    static QVariantMap rowOf(const QJsonValue& change);
    static qint64 idOf(const QVariantMap& row);
    static void addOlder(const QList<QVariantMap>& had, QList<QVariantMap>* rows); // that `rows` doesn't have
    QtFleetClient* m_client;
    LiveTimer m_timer;
    RowsModel m_rows;
    QString m_machine;
    int m_kept = 0; // days
    bool m_known = false;
    bool m_failed = false;
    bool m_more = false;
};

} // namespace updraft::fleet_ui
