#include "updraft/legacy/DeskLink.h"

#include "link/Carrier.h"
#include "link/LinkMessages.h"
#include "link/Requests.h"
#include "link/StandingLine.h"

#include <algorithm>

namespace updraft::legacy
{

DeskLink::DeskLink(Post post, std::string link, std::string ticket, Standing standing)
    : m_messages(std::make_unique<LinkMessages>())
{
    if (standing.open)
    {
        m_carriers.push_back(std::make_unique<StandingLine>(*m_messages, std::move(standing)));
    }

    m_carriers.push_back(std::make_unique<Requests>(*m_messages, std::move(post), std::move(link), std::move(ticket)));
}

DeskLink::~DeskLink() = default;

Carrier& DeskLink::best() const
{
    const auto usable = [](const std::unique_ptr<Carrier>& c)
    {
        return c->usable() || c->asks();
    };

    return **std::find_if(m_carriers.begin(), m_carriers.end(), usable);
}

void DeskLink::send(std::string message)
{
    m_messages->add(std::move(message));
}

std::size_t DeskLink::waiting() const
{
    return m_messages->bytes();
}

DeskLink::Turn DeskLink::turn(int hold, std::vector<std::string>* in)
{
    for (const auto& carrier : m_carriers)
    {
        carrier->look();
    }

    switch (best().turn(hold, in))
    {
    case Carrier::Turn::Fine:
        return Turn::Fine;
    case Carrier::Turn::Failed:
        return Turn::Failed;
    case Carrier::Turn::Over:
        break;
    }

    return Turn::Over;
}

bool DeskLink::stays() const
{
    return best().stays();
}

void DeskLink::took(std::uint64_t milliseconds)
{
    best().took(milliseconds);
}

std::size_t DeskLink::most() const
{
    return best().most();
}

void DeskLink::goodbye()
{
    for (const auto& carrier : m_carriers)
    {
        if (carrier->usable() && carrier->goodbye())
        {
            return;
        }
    }
}

} // namespace updraft::legacy
