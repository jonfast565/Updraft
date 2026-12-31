// +--------------------------------------------------------------------------------------------------+
// | File:        BundleRunner.h                                                                      |
// | Description: Signed collect commands, one at a time: the owner's listed files, packed and sealed |
// |              on a thread of its own, then handed over as chunks of the command's output (stream  |
// |              "file", base64), which wait in the outbox like any other report.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/agent_work/VmRunner.h"
#include "updraft/fleet/Collect.h"
#include "updraft/io/EventLoop.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace updraft::agent
{

// Signed collect commands, one at a time: the owner's listed files, packed and sealed on a thread of its own, then
// handed over as chunks of the command's output (stream "file", base64), which wait in the outbox like any other
// report.
class UPDRAFT_AGENT_EXPORT BundleRunner
{
public:
    static constexpr std::size_t kPiece =
        15000; // a multiple of 3: the pieces' base64 joins up. The server takes 20 KiB

    struct Options
    {
        AgentConfig::Collect config;
        std::string machine;
        std::string stateDir;                      // nothing is ever taken from it
        const MachineIdentity* identity = nullptr; // signs what is sent; outlives this
    };

    struct Host
    {
        std::function<void(const std::string& id, const ScriptChunk&)> chunk;
        std::function<void(const std::string& id, const std::string& outcome, const std::string& code)> result;
        std::function<void(const std::string& id)> running; // saved: "" = none
        // A picture of a VM's screen: "" and a job for the worker thread, or the refusal's code. Empty: none here.
        std::function<std::string(const std::string& vm, VmRunner::Picture* job)> picture;
        std::function<int()> room; // how many more records the outbox holds
    };

    BundleRunner(io::Scheduler& scheduler, Options options, Host host);
    ~BundleRunner();
    BundleRunner(const BundleRunner&) = delete;
    BundleRunner& operator=(const BundleRunner&) = delete;

    std::string
    refusal(const fleet::Collect& c) const; // "" or collect-off, not-listed, busy, or why there is no picture
    std::string start(const std::string& id, const fleet::Collect& c,
                      std::vector<std::string> readers); // the keys of those who signed it

    bool runs(const std::string& id) const { return !m_id.empty() && m_id == id; }

    bool idle() const { return m_id.empty(); }

    void cancel() { m_cancel = true; }

    void interrupted(const std::string& id); // the agent stopped in the middle of it

private:
    using Pictures = std::map<std::string, VmRunner::Picture>; // by VM
    static std::string take(const Pictures& pictures, const std::atomic<bool>& cancel,
                            std::map<std::string, std::string>* files);

    struct Made
    {
        std::string code;
        std::string sealed;
        std::string summary;
    };

    // From the worker's thread to the scheduler's, where done() is only for a runner that still lives.
    void deliver(Made made, const std::shared_ptr<bool>& alive);
    void done(const Made& made);
    std::string send(const std::string& sealed);

    io::Scheduler& m_scheduler;
    Options m_opt;
    Host m_host;
    std::string m_id;
    std::int64_t m_seq = 0;
    std::atomic<bool> m_cancel{ false };
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    std::thread m_worker;
};

} // namespace updraft::agent
