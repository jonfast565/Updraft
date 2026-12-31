#include "SetupGuide.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/ConsoleDesk.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"

namespace updraft::fleet_ui
{

using ui_style::Tone;

SetupGuide::SetupGuide(ConsoleDesk& desk)
    : m_desk(desk),
      m_core(desk.core())
{}

void SetupGuide::look()
{
    m_desk.steps()->put(facts());
    m_desk.steps()->hide(m_hidden.contains(m_desk.server()));
}

// Whether the server may approve is otherwise asked for by the page ConsoleDesk::Keys only.
void SetupGuide::ask()
{
    if (m_desk.place() == ConsoleDesk::Overview && m_desk.admin() && m_core->client()->connected())
    {
        m_desk.keys()->approvers()->work()->load();
    }
}

void SetupGuide::hide(bool on)
{
    m_hidden.removeAll(m_desk.server());

    if (on)
    {
        m_hidden << m_desk.server();
    }

    look();
}

SetupSteps::Facts SetupGuide::facts()
{
    using State = SetupSteps::State;
    const auto known = m_core->session()->session();

    if (!m_desk.configured() || !known || m_desk.machines()->state() == MachinesDesk::Loading)
    {
        return {};
    }

    const auto is = [](bool done)
    {
        return done ? State::Done : State::Open;
    };

    const CatalogStore* store = m_desk.software()->catalog()->store();
    return
    {
        .mayAdd = m_desk.joining()->whyNotCode().isEmpty(),
        .admin = m_desk.admin(),
        .root = keys::KnownFleet::shared().root().has_value(),
        .key = keys::KeyRing::shared().approver().has_value(),
        .machines = m_desk.overview()->total(),
        .factor = known->method == "sso" ? State::Unknown : is(known->secondFactor),
        .server = serverState(),
        .package = store->known() ? is(!store->catalog().packages.empty()) : State::Unknown
    };
}

// Whether the server approves what an admin asks for. In a fleet where people approve everything it is not meant to.
SetupSteps::State SetupGuide::serverState()
{
    const ApprovalsDesk* work = m_desk.keys()->approvers()->work();
    const QJsonObject& approver = work->approver();

    if (approver.isEmpty() ||
        (work->file() && ApproverChange::modeOf(*work->file()) == int(fleet::ApprovalMode::Kind::People)))
    {
        return SetupSteps::State::Unknown;
    }

    return approver.value(u"problem").toString().isEmpty() ? SetupSteps::State::Done : SetupSteps::State::Open;
}

} // namespace updraft::fleet_ui
