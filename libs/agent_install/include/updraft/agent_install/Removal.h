// +--------------------------------------------------------------------------------------------------+
// | File:        Removal.h                                                                           |
// | Description: Takes a product off this machine, on the caller's thread and with a database        |
// |              connection of its own.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/Export.h"
#include "updraft/agent_run/AppImage.h"
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/state/JobRecord.h"
#include "updraft/state/StateDb.h"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace updraft::agent
{

// Takes a product off this machine, on the caller's thread and with a database connection of its own. How it goes was
// written down when it was installed: the package's own removal script and log, the vendor's uninstaller, or the
// application from a disk image. It is forgotten in the database only once it is gone, in one step with the job;
// stopped before that, recover() puts back what can be put back.
class UPDRAFT_AGENT_INSTALL_EXPORT Removal
{
public:
    struct Work
    {
        int job = 0;
        std::string product;
        std::string version;
        std::string database; // the state database's file
        std::string os;       // windows, macos or linux
        AgentConfig config;
        const std::atomic<bool>* cancel = nullptr;
    };

    struct Host
    {
        std::function<void(const std::string&)> line;
        std::function<void(int index, int count, const std::string& detail)> progress;
    };

    struct Result
    {
        bool ok = false;
        bool rolledBack = false; // everything is as it was
        std::string error;
        std::vector<std::string> warnings;
    };

    static Result run(const Work& work, const Host& host);

    // Why it can't be taken off here, "" = it can: "by-hand" when nothing says how, or its uninstaller needs somebody
    // at it.
    static std::string refusal(const StateDb& db, const std::string& product);
    // After a restart in the middle of removal job `job`; to be called before anything else about the product.
    static Result recover(StateDb& db, const JobRecord& job, const std::string& stateDir);

    // Written with every install, for the day it goes: the package's removal script, or the application a disk image
    // brought.
    static std::string scriptKey(const std::string& product) { return "program." + product; }

    static std::string vendorKey(const std::string& product) { return "external." + product; }

    static std::string hadKey(const std::string& product)
    {
        return "had." + product;
    } // the version it had when it was removed: an older one is going back

    static std::string areaFor(const std::string& stateDir, const std::string& product)
    {
        return stateDir + "/applications/" + product;
    }

private:
    static AppImage::Placed placed(const base::Json& record, const std::string& stateDir, const std::string& product);
    static bool isApplication(const base::Json& record);
    static base::Json recordOf(const StateDb& db, const std::string& product);

    static Result package(const Work& w, StateDb& db, const Host& host);
    static Result vendor(const Work& w, StateDb& db, const base::Json& record, const Host& host);
    static Result application(const Work& w, StateDb& db, const base::Json& record, const Host& host);
    static bool forget(StateDb& db, const Work& w, Result* r);
};

} // namespace updraft::agent
