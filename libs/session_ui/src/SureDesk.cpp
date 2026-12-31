#include "updraft/session_ui/SureDesk.h"

#include <utility>

namespace updraft::fleet_ui
{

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
