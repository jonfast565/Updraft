#include "updraft/legacy/Installation.h"

#include "ClientFolder.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/OwnFile.h"
#include "updraft/legacy/SetupWork.h"

namespace updraft::legacy
{

using base::Version;

Installation::Installation(Host& host, InstallerSystem& system, const std::string& file)
    : m_host(host),
      m_system(system),
      m_box(host, file)
{
    m_damage = system.refusal().empty() ? m_box.open() : std::string();
    m_folder = system.folder();
    setFleetFile(system.fleetFile());
    look();
}

// What is in the folder now. Whoever is in a fleet already isn't offered another one by a file that happens to be
// there.
void Installation::look()
{
    m_before = m_system.installed(m_folder);

    const auto chosen = Setup(m_host, m_folder).sections(kProduct);

    m_starts = chosen.empty();

    for (const std::string& section : chosen)
    {
        m_starts = m_starts || section.starts_with(kStarts);
    }

    m_joins = !m_fleetFile.empty() && m_fleet.problem.empty() &&
              !Files::exists(m_host, CentralSettings::fileOf(m_host, m_folder));
}

std::string Installation::title() const
{
    switch (m_page)
    {
    case Page::Welcome:
        return updates() ? "Update Updraft" : "Install Updraft";
    case Page::Folder:
        return "Folder";
    case Page::Options:
        return "Options";
    case Page::Ready:
        return updates() ? "Ready to Update" : "Ready to Install";
    case Page::Installing:
        return updates() ? "Updating" : "Installing";
    default:
        return worked() ? "Finished" : "Not Installed";
    }
}

std::string Installation::text() const
{
    switch (m_page)
    {
    case Page::Welcome:
        if (version().empty()) // a damaged installer
        {
            return "Updraft keeps the software on this computer up to date.";
        }

        return updates() ? "Updraft " + m_before + " is on this computer. This makes it " + version() +
                               ". Settings and history stay."
                         : "Updraft keeps the software on this computer up to date.\n\nVersion " + version();
    case Page::Folder:
        return "Install Updraft in this folder:";
    case Page::Options:
        return {};
    case Page::Ready:
        return readyText();
    case Page::Installing:
        return "Updraft " + version();
    default:
        return finishedText();
    }
}

std::string Installation::readyText() const
{
    std::string out = "Updraft " + version() + "\nFolder: " + m_folder;

    if (starts())
    {
        out += "\nChecks at every start";
    }

    if (m_joins)
    {
        return out + "\nJoins the fleet at " + m_fleet.server;
    }

    const bool alone = !Files::exists(m_host, CentralSettings::fileOf(m_host, m_folder));

    return alone && !CentralSettings::home(m_host).empty() ? out + "\nKeeps itself up to date from " + kHome : out;
}

std::string Installation::finishedText() const
{
    if (!m_trouble.empty())
    {
        return m_trouble + "\n\nNothing was changed.";
    }

    const std::string advice = m_system.advice();

    return "Updraft " + version() + " is installed." + (advice.empty() ? "" : "\n\n" + advice) +
           (m_restart ? "\n\nRestart the computer to finish." : std::string());
}

std::string Installation::nextLabel() const
{
    switch (m_page)
    {
    case Page::Ready:
        return updates() ? "&Update" : "&Install";
    case Page::Installing:
    case Page::Finished:
        return "&Finish";
    default:
        return "&Next >";
    }
}

std::string Installation::whyNot() const
{
    if (m_page == Page::Folder)
    {
        const std::string why = m_system.folderProblem(m_folder);

        return !why.empty() ? why : updates() ? beforeProblem() : strangers();
    }

    if (m_page == Page::Options)
    {
        return fleetIsWrong() ? fleetText() : std::string();
    }

    if (m_page != Page::Welcome)
    {
        return {};
    }

    if (const std::string why = m_system.refusal(); !why.empty())
    {
        return why;
    }

    if (!m_damage.empty())
    {
        return m_damage;
    }

    return m_box.has(m_host.platform()) ? beforeProblem() : "This installer has nothing for this system";
}

// An older version comes only by a policy that a person approved (GoingBack), never by an old disk that lies around.
std::string Installation::beforeProblem() const
{
    const auto there = Version::parse(m_before);
    const auto here = Version::parse(version());

    return there && here && *there > *here ? "Updraft " + m_before + " is on this computer, and it is newer."
                                           : std::string();
}

// A folder of somebody else's: Updraft would close it to others, and share it with files it doesn't know. What it left
// itself is no reason.
std::string Installation::strangers() const
{
    const Computer& computer = *m_host.computer();
    const auto names = computer.kind(m_folder) == Computer::Kind::Folder ? computer.list(m_folder) : std::nullopt;

    if (computer.kind(m_folder) == Computer::Kind::File)
    {
        return "This is a file.";
    }

    for (const std::string& name : names.value_or(std::vector<std::string>()))
    {
        const std::string lower = base::Text::lower(name);
        if (lower == "config.jsn" || lower == "state.jsn" || lower == "undo")
        {
            return {};
        }
    }

    return !names || names->empty() ? "" : "There are other files in this folder. Choose a new one.";
}

bool Installation::mayGoBack() const
{
    return m_page > Page::Welcome && m_page < Page::Installing;
}

void Installation::goOn()
{
    if (!mayGoOn() || m_page == Page::Finished)
    {
        return;
    }

    m_page = m_page == Page::Welcome && updates() ? Page::Options : Page(int(m_page) + 1);
}

void Installation::goBack()
{
    if (mayGoBack())
    {
        m_page = m_page == Page::Options && updates() ? Page::Welcome : Page(int(m_page) - 1);
    }
}

void Installation::setFolder(const std::string& folder)
{
    m_folder = folder;

    while (m_folder.size() > 3 && (m_folder.back() == '\\' || m_folder.back() == ' '))
    {
        m_folder.pop_back();
    }

    if (m_system.folderProblem(m_folder).empty())
    {
        look();
    }
}

void Installation::setFleetFile(const std::string& file)
{
    m_fleetFile = file;
    m_fleet = {};
    m_fleetSha.clear();

    if (file.empty())
    {
        return;
    }

    std::string why;
    const auto text = Files::read(m_host, file, Config::kMaxBytes, &why);

    if (!text)
    {
        m_fleet.problem = why;
        return;
    }

    m_fleet = JoinFile::read(*text);
    m_fleetSha = base::Crypto::sha256Hex(*text);
}

bool Installation::fleetIsWrong() const
{
    return m_joins && (m_fleetFile.empty() || !m_fleet.problem.empty());
}

std::string Installation::fleetText() const
{
    if (m_fleetFile.empty())
    {
        return "Choose the config.jsn that the fleet's administrator gave you.";
    }

    return m_fleet.problem.empty() ? m_fleet.question() : m_fleet.problem;
}

std::string Installation::packageFile() const
{
    return m_host.paths().join(m_host.computer()->places(true)["TEMP"], "UPDRAFT.UPK");
}

void Installation::install()
{
    if (m_page != Page::Installing)
    {
        return;
    }

    beginLog();

    const bool fresh = m_host.computer()->kind(m_folder) == Computer::Kind::None;

    m_trouble = m_system.stop(m_folder);

    if (m_trouble.empty())
    {
        m_trouble = work(fresh);
    }

    if (m_trouble.empty() || updates())
    {
        m_system.resume(m_folder);
    }

    m_page = Page::Finished;
    endLog();
}

void Installation::beginLog()
{
    if (SetupWork* work = m_host.setupWork())
    {
        work->note("Updraft " + version() + (updates() ? " over " + m_before : std::string()));
        work->note("Started " + base::Time::toIso(m_host.now()));
        work->note("Folder " + m_folder);
    }
}

// Beside Updraft, or where files for a while are when Updraft isn't there.
void Installation::endLog()
{
    SetupWork* work = m_host.setupWork();

    if (!work)
    {
        return;
    }

    work->note(m_trouble.empty() ? std::string("Installed") : "Not installed: " + m_trouble);
    work->note("Ended " + base::Time::toIso(m_host.now()));

    const bool there = m_host.computer()->kind(m_folder) == Computer::Kind::Folder;

    m_logFile = work->write(m_host, there ? m_folder : SetupWork::folder(m_host, m_system));
}

std::string Installation::work(bool fresh)
{
    std::string why = m_system.prepare(m_folder);

    if (why.empty())
    {
        why = putIn();
    }

    if (why.empty())
    {
        why = arrange();
    }

    if (why.empty())
    {
        why = Setup(m_host, m_folder).keep();
    }

    if (!why.empty())
    {
        putBack(fresh);
    }

    return why;
}

std::string Installation::putIn()
{
    m_host.working("Checking");

    const std::string file = packageFile();

    if (const std::string why = m_box.take(m_host.platform(), file); !why.empty())
    {
        return why;
    }

    m_host.working("Copying");

    Setup::Order order
    {
        kProduct,
        version(),
        m_before,
        updates() ? "upgrade" : "install"
    };

    order.into = m_folder;
    order.sections = m_system.sections(starts());

    if (m_before == version())
    {
        order.mode = "repair";
    }

    const std::string why = Setup(m_host, m_folder).install(file, order, &m_restart);

    m_host.remove(file);
    return why;
}

// What is not in the package. Joining comes last: it is one step, so there is nothing of it to put back.
std::string Installation::arrange()
{
    m_host.working("Finishing");

    if (const std::string why = m_system.proof(m_folder, version()); !why.empty())
    {
        return why;
    }

    if (const std::string why = m_system.settle(m_folder, starts()); !why.empty())
    {
        return why;
    }

    return m_joins ? OwnFile::join(m_host, m_folder, m_fleetFile, m_fleetSha) : std::string();
}

void Installation::putBack(bool fresh)
{
    const std::string left = Setup(m_host, m_folder).putBack();

    if (!updates())
    {
        m_system.unsettle(m_folder);
    }
    else
    {
        look(); // how it was arranged before
        m_system.settle(m_folder, starts());
    }

    if (fresh && left.empty())
    {
        ClientFolder(m_host, *m_host.computer(), m_folder).clear(true);
    }
}

} // namespace updraft::legacy
