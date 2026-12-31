#include "PageQuestions.h"

#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/ConsoleDesk.h"

namespace updraft::fleet_ui
{

using ui_style::Tone;

PageQuestions::PageQuestions(ConsoleDesk& desk)
    : m_desk(desk),
      m_core(desk.core())
{}

void PageQuestions::link()
{
    const auto ask = [this](const QUrl& server, const QString& reason)
    {
        m_desk.signIn()->begin(server, QString::fromStdString(m_core->session()->lastUser()), reason,
                               m_core->session()->store(), m_core->session()->browser());
    };

    m_core->session()->setAsk(ask);

    const auto askToSend = [this](fleet::CommandAction action, const QString& product, const QString& version,
                                  const fleet::Packages* packages, const PushTarget& target)
    {
        m_desk.sending()->begin(
            { action, product, version, packages ? std::optional(*packages) : std::nullopt, target });
    };

    m_core->setAskToSend(askToSend);

    const auto askToApprove = [this](const ApprovalQuestion& question, ApprovalQuestion::Answer answer)
    {
        ApproveDesk* there =
            m_desk.sessions()->approving(); // asked from a session's window; the main one and the editor share theirs

        (there ? there : m_desk.approving())->ask(question, std::move(answer));
    };

    m_core->sender()->setAskToApprove(askToApprove);

    const auto open = [this](fleet::CommandAction kind, const QString& machine, const QString& name)
    {
        m_desk.sessions()->open(kind, machine, name);
    };

    m_core->setOpenSession(open);

    const auto show = [this]
    {
        m_desk.me()->begin();
    };

    m_core->session()->setAskAccount(show);

    const auto askOwed = [this](const std::string& owes)
    {
        m_desk.me()->settle(owes);
    };

    m_core->session()->setAskOwed(askOwed);
    linkSure();
}

// What can't be undone asks first, wherever it is done.
void PageQuestions::linkSure()
{
    const auto ask = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_desk.sure()->ask(question, std::move(yes));
    };

    m_desk.compliance()->setAsk(ask);
    m_desk.savedRoot()->setAsk(ask);
    m_desk.keys()->setAsk(ask);
    m_desk.software()->setAsk(ask);
    m_desk.accounts()->setAsk(ask);
    m_desk.rollouts()->commands()->setAsk(ask);
    m_desk.accessKeys()->setAsk(ask);
    m_core->session()->setAskUnsent(ask);
    m_desk.joining()->setAsk(ask);
    m_desk.machineSettings()->setAsk(ask);
}

void PageQuestions::link(RolloutPlans* plans)
{
    const auto askPlan = [this](const rollout::Inventory& inv, const rollout::Plan& draft, PlanForm::Save save)
    {
        m_desk.plan()->ask(inv, draft, std::move(save));
    };

    const auto askApproval = [this](const ApprovalQuestion& question, ApprovalQuestion::Answer answer)
    {
        m_desk.approving()->ask(question, std::move(answer));
    };

    const auto askSure = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_desk.sure()->ask(question, std::move(yes));
    };

    plans->setAsk({ askPlan, askApproval, askSure });
}

} // namespace updraft::fleet_ui
