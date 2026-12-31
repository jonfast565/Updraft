// +--------------------------------------------------------------------------------------------------+
// | File:        FetchCommand.h                                                                      |
// | Description: A file to fetch.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/BackgroundCommand.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

class FetchDesk;

// A file to fetch. Its progress goes to the fleet as output.
class FetchCommand : public BackgroundCommand
{
public:
    explicit FetchCommand(const std::unique_ptr<FetchDesk>& fetches)
        : m_fetches(fetches)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::Fetch }; }

private:
    std::string refusal(const CommandOrder& order) const override;
    bool start(const CommandOrder& order) override;
    bool waits(const std::string& command) const override;

    const std::unique_ptr<FetchDesk>& m_fetches;
};

} // namespace updraft::agent
