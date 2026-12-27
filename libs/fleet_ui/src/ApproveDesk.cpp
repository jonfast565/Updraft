#include "updraft/fleet_ui/ApproveDesk.h"

#include <utility>

namespace updraft::fleet_ui
{

ApproveDesk::ApproveDesk(QObject* parent)
    : QObject(parent)
{
    connect(&m_key, &packager_ui::KeyModel::changed, this,
            [this]
            {
                m_problem.clear();
                emit changed();
            });
}

void ApproveDesk::ask(const ApprovalQuestion& question, ApprovalQuestion::Answer answer)
{
    if (m_answer)
    {
        return emit asked();
    }

    m_question = question;
    m_answer = std::move(answer);
    m_understood = false;
    m_reason.clear();
    m_problem.clear();
    m_key.begin();
    emit changed();
    emit asked();
}

void ApproveDesk::setUnderstood(bool on)
{
    m_understood = on;
    emit changed();
}

void ApproveDesk::setReason(const QString& r)
{
    m_reason = r;
    emit changed();
}

QString ApproveDesk::whyNot() const
{
    if (lossy() && !m_understood)
    {
        return tr("Tick that you understand what is lost.");
    }

    if (needReason() && m_reason.trimmed().isEmpty())
    {
        return tr("Say why you go on.");
    }

    return byServer() || m_key.ready() || !m_question.withoutKey.isEmpty() ? QString() : tr("Choose the approval key.");
}

void ApproveDesk::approve()
{
    if (!m_answer || !whyNot().isEmpty())
    {
        return;
    }

    const keys::KeyRef key = byServer() ? keys::KeyRef() : m_key.key();

    if (const QString why = byServer() || !m_key.ready() ? QString() : m_key.accepted(); !why.isEmpty())
    { // it was to be remembered, and could not be
        m_problem = why;
        return emit changed();
    }

    const auto answer = std::exchange(m_answer, {}); // it may ask the next question itself
    emit finished();
    answer({ key, m_reason.trimmed() });
}

void ApproveDesk::close()
{
    m_answer = {};
}

int SureDesk::ask(const SureQuestion& question, std::function<void()> yes)
{
    m_question = question;
    m_yes = std::move(yes);
    const int number = ++m_number;
    emit asked();
    return number;
}

void SureDesk::takeBack(int number)
{
    if (number != m_number || !m_yes)
    {
        return;
    }

    close();
    emit takenBack();
}

void SureDesk::yes()
{
    if (const auto then = std::exchange(m_yes, {}))
    {
        then();
    }
}

} // namespace updraft::fleet_ui
