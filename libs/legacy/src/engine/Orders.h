// +--------------------------------------------------------------------------------------------------+
// | File:        Orders.h                                                                            |
// | Description: Does what the fleet's signed commands say.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Choices.h"
#include "ChosenSoftware.h"
#include "Common.h"
#include "Installs.h"
#include "PolicyCheck.h"
#include "Restarts.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/legacy/Commands.h"
#include "updraft/legacy/Desk.h"

#include <string>

namespace updraft::legacy
{

// Does what the fleet's signed commands say.
class Orders
{
public:
    Orders(Common& common, Installs& installs, ChosenSoftware& chosenSoftware, Choices& choices,
           PolicyCheck& policyCheck, Restarts& restarts);

    void obey();

private:
    Commands::Outcome
    ordered(const fleet::Command& command); // an install somebody signed for; "" = the new client will know
    Commands::Outcome installOrdered(const fleet::Command& command);
    Commands::Outcome orderedBack(const fleet::Command& command);
    Commands::Outcome orderedFiles(const fleet::Command& command, const fleet::ApprovedBy& by, std::string* said);
    Desk::Way wayToRelay();
    Commands::Outcome orderedDesk(const fleet::Command& command, const fleet::ApprovedBy& by, std::string* said);

    Common& m_common;
    Installs& m_installs;
    ChosenSoftware& m_chosenSoftware;
    Choices& m_choices;
    PolicyCheck& m_policyCheck;
    Restarts& m_restarts;
};

} // namespace updraft::legacy
