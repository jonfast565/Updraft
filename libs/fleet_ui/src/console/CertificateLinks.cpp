#include "CertificateLinks.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/Publishing.h"
#include "updraft/console_core/ServerAccount.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/ConsoleDesk.h"

namespace updraft::fleet_ui
{

using ui_style::Tone;

CertificateLinks::CertificateLinks(ConsoleDesk& desk)
    : m_desk(desk),
      m_core(desk.core())
{}

// Certificates that end: asked for again, named on the overview, and renewed by themselves only where a person keeps
// the main key.
void CertificateLinks::link()
{
    ApprovalsDesk* approving = m_desk.keys()->approvers()->work();

    const auto admin = [this]
    {
        return m_core->session()->gate()->may("admin");
    };

    m_desk.certificates()->setAdmin(admin);

    const auto file = [this]
    {
        return m_desk.publishing() ? m_desk.publishing()->workingCopy().toStdString() : std::string();
    };

    m_desk.certificates()->setPolicy(file);
    QObject::connect(m_desk.certificates(), &CertificateKeeper::notificationRaised, m_core,
                     &ConsoleCore::notificationRaised);

    auto onAsked = [this, approving]
    {
        if (m_core->session()->gate()->may("admin"))
        {
            approving->load();
        }
    };

    QObject::connect(m_desk.certificates(), &CertificateKeeper::asked, &m_desk, std::move(onAsked));

    const auto onProblem = [this](const QString& why)
    {
        m_core->showNotice(why, Tone::Danger);
    };

    QObject::connect(m_desk.certificates(), &CertificateKeeper::problem, &m_desk, onProblem);

    const auto ending = [this]
    {
        showEnding();
    };

    QObject::connect(m_desk.certificates(), &CertificateKeeper::dueChanged, &m_desk, ending);
    QObject::connect(m_desk.newFleet(), &NewFleetDesk::changed, m_desk.savedRoot(), &SavedRoot::look);
    QObject::connect(m_desk.certificates(), &CertificateKeeper::looked, m_desk.savedRoot(), &SavedRoot::look);
    QObject::connect(m_desk.keys()->approvers()->root(), &RootKeyForm::ringChanged, m_desk.savedRoot(),
                     &SavedRoot::look);

    auto onChanged = [this, approving]
    {
        m_core->serverAccount()->set(approving->approver().value(u"account").toString());
    };

    QObject::connect(approving, &ApprovalsDesk::changed, &m_desk, std::move(onChanged));

    const auto goOn = [this]
    {
        m_desk.certificates()->look(base::Time::now());
    };

    QObject::connect(m_core->fleetTrust(), &FleetTrust::changed, &m_desk, goOn);
    m_desk.certificates()->look(base::Time::now());
}

// Only while somebody is signed in: which fleet it is about is not known before.
void CertificateLinks::showEnding()
{
    const auto now = base::Time::now();
    const auto& due = m_desk.certificates()->due();
    QStringList texts;

    if (m_core->session()->session())
    {
        for (const auto& d : due)
        {
            texts << d.text(now);
        }
    }

    m_desk.overview()->putWarnings(texts, !due.isEmpty() && due.first().urgent(now));
}

} // namespace updraft::fleet_ui
