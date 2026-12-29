#include "updraft/legacy/Removal.h"

#include "ClientFolder.h"
#include "updraft/base/Time.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Installation.h"
#include "updraft/legacy/SetupWork.h"

#include <algorithm>

namespace updraft::legacy
{

Removal::Removal(Host& host, InstallerSystem& system, std::string folder)
    : m_host(host),
      m_system(system),
      m_folder(std::move(folder))
{}

std::string Removal::title() const
{
    switch (m_page)
    {
    case Page::Ask:
        return "Uninstall Updraft";
    case Page::Removing:
        return "Uninstalling";
    default:
        return worked() ? "Finished" : "Not Uninstalled";
    }
}

std::string Removal::text() const
{
    switch (m_page)
    {
    case Page::Ask:
        return "Updraft goes from this computer, and no more updates come. What it installed stays.";
    case Page::Removing:
        return {};
    default:
        break;
    }

    if (!m_trouble.empty())
    {
        return m_trouble + "\n\nNothing was changed.";
    }

    const Computer& computer = *m_host.computer();
    const auto names = computer.kind(m_folder) == Computer::Kind::Folder ? computer.list(m_folder) : std::nullopt;
    const bool left = !m_all && names && !names->empty();

    return std::string("Updraft is gone.") + (left ? " Its settings and history are in " + m_folder : std::string()) +
           (m_restart ? "\n\nRestart the computer to finish." : "");
}

std::string Removal::whyNot() const
{
    if (m_page != Page::Ask)
    {
        return {};
    }

    if (!m_host.computer()->administrator())
    {
        return "Only an administrator can do that.";
    }

    return Setup(m_host, m_folder).has(Installation::kProduct) ? "" : "There is no record of what was installed here.";
}

void Removal::goOn()
{
    if (m_page == Page::Ask && whyNot().empty())
    {
        m_page = Page::Removing;
    }
}

void Removal::remove()
{
    if (m_page != Page::Removing)
    {
        return;
    }

    SetupWork* log = m_host.setupWork();

    if (log)
    {
        log->note("Uninstalling Updraft from " + m_folder);
        log->note("Started " + base::Time::toIso(m_host.now()));
    }

    m_trouble = m_system.stop(m_folder);

    if (m_trouble.empty())
    {
        m_trouble = work();
    }

    if (!m_trouble.empty())
    {
        m_system.resume(m_folder);
    }

    m_page = Page::Finished;

    if (log)
    {
        log->note(m_trouble.empty() ? std::string("Uninstalled") : "Not uninstalled: " + m_trouble);
        log->write(m_host, SetupWork::folder(m_host, m_system));
    }
}

// The client's own record comes first: its files are the newer ones.
std::vector<Setup::Order> Removal::orders() const
{
    std::vector<std::string> names;

    std::string why;
    if (const auto config = CentralSettings::load(m_host, m_folder, false, &why))
    {
        for (const Product& product : config->products)
        {
            if (product.self)
            {
                names.push_back(product.name);
            }
        }
    }

    if (std::find(names.begin(), names.end(), "updraft") == names.end())
    {
        names.emplace_back("updraft");
    }

    names.emplace_back(Installation::kProduct);

    std::vector<Setup::Order> out;

    for (const std::string& name : names)
    {
        out.push_back({ name, {}, {}, "uninstall" });
    }

    return out;
}

std::string Removal::work()
{
    m_host.working("Removing");

    Setup setup(m_host, m_folder);

    if (const std::string why = setup.removeAll(orders(), &m_restart); !why.empty())
    {
        return why;
    }

    m_system.unsettle(m_folder);

    if (const std::string why = setup.keep(); !why.empty())
    {
        return why;
    }

    ClientFolder(m_host, *m_host.computer(), m_folder).clear(m_all);
    return {};
}

} // namespace updraft::legacy
