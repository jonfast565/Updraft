// +--------------------------------------------------------------------------------------------------+
// | File:        InstallWorker.h                                                                     |
// | Description: Installs one package or runs one vendor's installer, on a thread of its own.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/agent_install/InstallWork.h"
#include "updraft/agent_install/VendorWork.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/uds/RunResult.h"

#include <cstdint>
#include <functional>
#include <string>

namespace updraft::agent
{

// Installs one package or runs one vendor's installer, on a thread of its own. It never touches the agent: what it has
// to say goes through the functions it is given, which are called on that thread.
class UPDRAFT_AGENT_INSTALL_EXPORT InstallWorker
{
public:
    struct Events
    {
        std::function<void(double fraction, const std::string& stage)> preparing;
        std::function<void(int index, int count, const std::string& text)> operation;
        std::function<void(std::int64_t done, std::int64_t total, const std::string& item)> step;
        std::function<void(const std::string& line)> line;
        std::function<void(bool holding)> holding; // a paused install really waits, or goes on
    };

    struct Done
    {
        uds::RunResult result;
        std::string installedIn; // where its setup put it
        std::string program;     // how to remove it
    };

    static Done run(const InstallWork& work, const Events& events);
    static ExternalResult runVendor(const VendorWork& work, const std::function<void(const std::string&)>& line);
};

} // namespace updraft::agent
