#include "RemoveWizard.h"

#include "resource.h"

namespace updraft::win9x
{

using Page = legacy::Removal::Page;

RemoveWizard::RemoveWizard(HINSTANCE program, const std::string& folder)
    : WizardWindow(program),
      m_removal(m_host, m_system, folder)
{
    m_host.shows = [this](const std::string& what, int percent)
    {
        say(IDC_TEXT, what);
        progress(percent);
    };
}

void RemoveWizard::show()
{
    const Page page = m_removal.page();
    const std::string why = m_removal.whyNot();
    hidePage();
    say(IDC_TITLE, m_removal.title());
    say(IDC_TEXT, m_removal.text());
    say(IDC_PROBLEM, why);
    say(IDC_TICK, legacy::Removal::allLabel());
    visible(IDC_TICK, page == Page::Ask && why.empty());
    visible(IDC_BAR, page == Page::Removing);
    visible(IDC_BACK, false);
    visible(IDCANCEL, page == Page::Ask);
    visible(IDOK, page != Page::Removing);
    say(IDOK, page == Page::Ask ? "&Uninstall" : "&Finish");
    enable(IDOK, why.empty());
}

void RemoveWizard::goOn()
{
    if (m_removal.page() == Page::Finished)
    {
        return close();
    }

    m_removal.goOn();
    show();
    pump();
    m_removal.remove();
    show();
    SetFocus(control(IDOK));
}

bool RemoveWizard::mayClose() const
{
    return m_removal.page() != Page::Removing;
}

void RemoveWizard::changed(int id, int)
{
    if (id == IDC_TICK)
    {
        m_removal.setAll(ticked(IDC_TICK));
    }
}

} // namespace updraft::win9x
