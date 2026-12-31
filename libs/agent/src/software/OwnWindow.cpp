#include "OwnWindow.h"

#include "SoftwareContext.h"
#include "updraft/agent_install/OwnPackage.h"
#include "updraft/agent_install/OwnParts.h"
#include "updraft/agent_install/OwnUpdate.h"
#include "updraft/agent_run/OpenPrograms.h"
#include "updraft/agent_sessions/SessionApp.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Json;
using base::Version;

std::string OwnWindow::program() const
{
    if (OwnPackage::isIt(m_context.config))
    {
        return OwnPackage::window(m_context.config);
    }

    const auto place = OwnParts::place(*OwnParts::find(OwnParts::kWindow), m_context.config);

    return place ? place->program : std::string();
}

bool OwnWindow::waits() const
{
    if (m_context.releases->pending(OwnParts::kWindow).reason() == "in-use")
    {
        return true;
    }

    return OwnPackage::isIt(m_context.config) && m_context.releases->pending(OwnUpdate::kId).reason() == "in-use" &&
           OpenPrograms::under(program());
}

// The window closes itself for its update as soon as nobody needs it, so it isn't kept waiting for long.
std::chrono::milliseconds OwnWindow::checkEvery() const
{
    const bool window = waits() || !m_context.db.setting("window.back").empty();

    return window ? std::min(m_checkEvery, std::chrono::milliseconds(10000)) : m_checkEvery;
}

void OwnWindow::bringBack()
{
    constexpr const char* kBack = "window.back";

    if (waits())
    {
        m_context.db.setSetting(kBack, "1");
        return;
    } // it was open when its update came

    const bool updating = m_context.installs->has(OwnParts::kWindow) || m_context.installs->has(OwnUpdate::kId) ||
                          m_context.selfUpdate->holding() ||
                          m_context.releases->pending(OwnUpdate::kId).reason() == "in-use";
    if (m_context.db.setting(kBack).empty() || updating)
    {
        return;
    }

    m_context.db.setSetting(kBack, {});

    const std::string program = this->program();
    if (program.empty() || OpenPrograms::under(program))
    {
        return;
    }

    const std::string why = m_open ? m_open() : SessionApp::start(m_context.config.scope, m_context.config.ipcName);
    if (!why.empty())
    {
        m_context.voice.log("info", OwnParts::kWindow, "its window was not opened again: " + why);
    }
}

bool OwnWindow::due() const
{
    return !m_context.db.setting("window.back").empty();
}

} // namespace updraft::agent
