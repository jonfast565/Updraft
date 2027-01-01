// +--------------------------------------------------------------------------------------------------+
// | File:        ParcelPost.h                                                                        |
// | Description: Leaves files of this computer on the fleet server's shelf, encrypted, before the    |
// |              command that names them is sent.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/SendForm.h"
#include "updraft/ui_style/BackgroundJob.h"

#include <QObject>

namespace updraft::fleet_ui
{

class QtFleetClient;

// Leaves files of this computer on the fleet server's shelf, encrypted, before the command that names them is sent.
// What no command names goes from there by itself after a day.
class ParcelPost : public QObject
{
    Q_OBJECT
public:
    using Parcel = SendForm::Parcel;
    using Done = std::function<void(const std::optional<Parcel>& parcel, const QString& why)>;

    explicit ParcelPost(QtFleetClient* client, QObject* parent = nullptr);

    void leave(const QStringList& files, Done done); // `done` isn't called when it is stopped

    void stop() { m_job.cancel(); }

    bool busy() const { return m_job.running(); }

    double progress() const { return m_progress; } // -1: still counting

signals:
    void progressed();

private:
    QtFleetClient* m_client;
    double m_progress = -1;
    ui_style::BackgroundJob m_job; // last: its thread uses the rest
};

} // namespace updraft::fleet_ui
