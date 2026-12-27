#include "updraft/fleet_ui/ServerKeeper.h"

#include "updraft/fleet_setup/NewFleet.h"

namespace updraft::fleet_ui
{

using fleet_setup::NewFleet;
using fleet_setup::OwnServer;

void ServerKeeper::look()
{
    const NewFleet::Place place = NewFleet::Place::usual();
    if (place.carried)
    {
        look(std::make_shared<OwnServer>(place.folder, place.service), *place.carried);
    }
}

void ServerKeeper::look(std::shared_ptr<OwnServer> server, const OwnServer::Carried& carried)
{
    if (!server->due(carried))
    {
        return;
    }

    emit notice(tr("Updating the fleet server to %1.").arg(QString::fromStdString(carried.version)),
                ui_style::Tone::Neutral);
    m_job.start(
        [this, server, carried](const std::atomic<bool>& stop) -> BackgroundJob::Finish
        {
            const OwnServer::Outcome done = server->update(carried, stop);
            return [this, wanted = carried.version, done]
            {
                say(wanted, done);
            };
        });
}

void ServerKeeper::say(const std::string& wanted, const OwnServer::Outcome& done)
{
    const QString now = QString::fromStdString(done.version);

    if (done.problem.empty())
    {
        return emit notice(tr("The fleet server was updated to %1.").arg(now), ui_style::Tone::Success);
    }

    emit notice(tr("The fleet server stays at %1. Version %2 did not work: %3")
                    .arg(now, QString::fromStdString(wanted), QString::fromStdString(done.problem)),
                ui_style::Tone::Danger);
}

} // namespace updraft::fleet_ui
