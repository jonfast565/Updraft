// +--------------------------------------------------------------------------------------------------+
// | File:        NoSession.h                                                                         |
// | Description: Where the fleet server can't be set up from here, and why.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_setup/ServerService.h"

#include <string>
#include <utility>

namespace updraft::fleet_setup
{

// Where the fleet server can't be set up from here, and why.
class NoSession : public ServerService
{
public:
    explicit NoSession(std::string why)
        : m_why(std::move(why))
    {}

    std::string problem() const override { return m_why; }

    std::string start(const Spec&) override { return m_why; }

    std::string replace(const Spec&) override { return m_why; }

    void stop() override {}

private:
    std::string m_why;
};

} // namespace updraft::fleet_setup
