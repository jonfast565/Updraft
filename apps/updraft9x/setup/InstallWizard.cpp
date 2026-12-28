#include "InstallWizard.h"

#include "resource.h"
#include "SystemDll.h"

#include <commdlg.h>
#include <shlobj.h>

namespace updraft::win9x
{

using Page = legacy::Installation::Page;

InstallWizard::InstallWizard(HINSTANCE program, const std::string& file)
    : WizardWindow(program),
      m_installation(m_host, m_system, file)
{
    m_host.setupWork()->changed = [this]
    {
        showWork(*m_host.setupWork());
    };
}

void InstallWizard::show()
{
    const Page page = m_installation.page();

    hidePage();
    say(IDC_TITLE, m_installation.title());
    say(IDC_TEXT, m_installation.text());
    visible(IDC_TEXT, page != Page::Options);

    if (page == Page::Folder)
    {
        say(IDC_PLACE, m_installation.folder());
        visible(IDC_PLACE, true);
        visible(IDC_BROWSE, NtSystem::shell95());
    }

    if (page == Page::Options)
    {
        showOptions();
    }

    showBars(page == Page::Installing);
    visible(IDC_LOG, page == Page::Finished && !m_installation.logFile().empty());

    if (page == Page::Finished && m_installation.worked() && !m_installation.restart())
    {
        say(IDC_TICK, "&Open Updraft");
        tick(IDC_TICK, true);
        visible(IDC_TICK, true);
    }

    showButtons();
}

void InstallWizard::showOptions() const
{
    const std::string noStart = m_installation.noStart();

    say(IDC_STARTS, m_installation.startLabel());
    tick(IDC_STARTS, m_installation.starts());
    enable(IDC_STARTS, noStart.empty());
    say(IDC_NO_START, noStart);
    visible(IDC_NO_START, !noStart.empty());
    tick(IDC_JOINS, m_installation.joins());
    say(IDC_FLEET, m_installation.fleetFile());

    for (const int id : { IDC_STARTS, IDC_JOINS })
    {
        visible(id, true);
    }

    for (const int id : { IDC_FLEET, IDC_FLEET_BROWSE, IDC_FLEET_TEXT })
    {
        visible(id, m_installation.joins());
    }
}

// What is wrong with the fleet's file is said right below it already.
void InstallWizard::showButtons() const
{
    const Page page = m_installation.page();

    say(IDC_FLEET_TEXT, m_installation.fleetText());
    say(IDC_PROBLEM, page == Page::Options ? std::string() : m_installation.whyNot());
    say(IDOK, m_installation.nextLabel());
    enable(IDOK, m_installation.mayGoOn());
    visible(IDC_BACK, page != Page::Finished);
    visible(IDCANCEL, page != Page::Finished);
    enable(IDC_BACK, m_installation.mayGoBack());
    enable(IDCANCEL, m_installation.mayCancel());
}

void InstallWizard::goOn()
{
    if (m_installation.page() == Page::Finished)
    {
        if (IsWindowVisible(control(IDC_TICK)) && ticked(IDC_TICK))
        {
            SetupSystem::open(m_installation.folder());
        }

        return close();
    }

    m_installation.goOn();
    show();

    if (m_installation.page() == Page::Installing)
    {
        return install();
    }

    if (m_installation.page() == Page::Folder)
    {
        SetFocus(control(IDC_PLACE));
    }
}

void InstallWizard::goBack()
{
    m_installation.goBack();
    show();
    SetFocus(control(IDOK));
}

void InstallWizard::install()
{
    const HCURSOR before = SetCursor(LoadCursorA(nullptr, reinterpret_cast<const char*>(IDC_WAIT)));

    pump();
    m_installation.install();
    SetCursor(before);
    show();
    SetFocus(control(IDOK));
}

bool InstallWizard::mayClose() const
{
    return m_installation.page() != Page::Installing;
}

void InstallWizard::changed(int id, int what)
{
    if (id == IDC_PLACE && what == EN_CHANGE)
    {
        m_installation.setFolder(typed(IDC_PLACE));
        showButtons();
    }
    else if (id == IDC_FLEET && what == EN_CHANGE)
    {
        m_installation.setFleetFile(typed(IDC_FLEET));
        showButtons();
    }
    else if (id == IDC_STARTS)
    {
        m_installation.setStarts(ticked(IDC_STARTS));
    }
    else if (id == IDC_JOINS)
    {
        m_installation.setJoins(ticked(IDC_JOINS));
        show();
    }
    else if (id == IDC_LOG)
    {
        SetupSystem::read(m_installation.logFile());
    }
    else if (id == IDC_BROWSE)
    {
        browseFolder();
    }
    else if (id == IDC_FLEET_BROWSE)
    {
        browseFleet();
    }
}

void InstallWizard::browseFolder()
{
    const auto choose = SystemDll::find<decltype(::SHBrowseForFolderA)>("shell32.dll", "SHBrowseForFolderA");
    const auto place = SystemDll::find<decltype(::SHGetPathFromIDListA)>("shell32.dll", "SHGetPathFromIDListA");
    char path[MAX_PATH] = "";
    BROWSEINFOA how = {};
    how.hwndOwner = window();
    how.pszDisplayName = path;
    how.lpszTitle = "Install Updraft in:";
    how.ulFlags = BIF_RETURNONLYFSDIRS;

    LPITEMIDLIST chosen = choose && place ? choose(&how) : nullptr; // a small leak, once
    if (!chosen || !place(chosen, path) || !*path)
    {
        return;
    }

    std::string folder = path;
    folder += folder.back() == '\\' ? "Updraft" : "\\Updraft";

    m_installation.setFolder(folder);
    show();
}

void InstallWizard::browseFleet()
{
    const auto choose = SystemDll::find<decltype(::GetOpenFileNameA)>("comdlg32.dll", "GetOpenFileNameA");
    char path[MAX_PATH] = "";
    OPENFILENAMEA how = {};
    how.lStructSize = OPENFILENAME_SIZE_VERSION_400A; // the only one before Windows 2000
    how.hwndOwner = window();
    how.lpstrFilter = "Settings of a fleet\0*.jsn;*.jso;*.json\0All files\0*.*\0";
    how.lpstrFile = path;
    how.nMaxFile = sizeof path;
    how.lpstrTitle = "Join a Fleet";
    how.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_EXPLORER;

    if (!choose || !choose(&how))
    {
        return;
    }

    m_installation.setFleetFile(path);
    show();
}

} // namespace updraft::win9x
