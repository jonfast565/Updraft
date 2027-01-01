#include "PushAction.h"

#include "updraft/base/Text.h"

#include <iostream>
#include <string>

bool PushAction::wrong(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return false;
}

std::string PushAction::shownServer() const
{
    return updraft::base::Text::shellQuote(m_p.value("server"));
}
