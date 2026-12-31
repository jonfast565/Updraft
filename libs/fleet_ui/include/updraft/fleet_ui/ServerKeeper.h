// +--------------------------------------------------------------------------------------------------+
// | File:        ServerKeeper.h                                                                      |
// | Description: Brings the fleet server that was set up on this computer up to the version this     |
// |              console comes with, once, when the console opens.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/BackgroundJob.h"
#include "updraft/fleet_setup/OwnServer.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/ui_style/Theme.h"

namespace updraft::fleet_ui
{

// Brings the fleet server that was set up on this computer up to the version this console comes with, once, when the
// console opens.
class UPDRAFT_FLEET_UI_EXPORT ServerKeeper : public QObject
{
    Q_OBJECT
public:
    explicit ServerKeeper(QObject* parent = nullptr)
        : QObject(parent)
    {}

    void look(); // the one of this person, with what this console carries
    void look(std::shared_ptr<fleet_setup::OwnServer> server, const fleet_setup::OwnServer::Carried& carried);

signals:
    void notice(const QString& text, updraft::ui_style::Tone tone);

private:
    void say(const std::string& wanted, const fleet_setup::OwnServer::Outcome& done);
    BackgroundJob m_job;
};

} // namespace updraft::fleet_ui
