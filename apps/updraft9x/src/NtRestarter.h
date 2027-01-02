// +--------------------------------------------------------------------------------------------------+
// | File:        NtRestarter.h                                                                       |
// | Description: NT 3.1 to 8.1: this client is a service there, and whoever works at the computer is |
// |              in a session of their own.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Restarter.h"

namespace updraft::win9x
{

// NT 3.1 to 8.1: this client is a service there, and whoever works at the computer is in a session of their own.
class NtRestarter : public legacy::Restarter
{
public:
    bool may() const override;
    std::string restart() override;

private:
    static bool allowItself(); // an account has that right only once it says so
};

} // namespace updraft::win9x
