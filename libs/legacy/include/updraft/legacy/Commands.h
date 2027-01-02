// +--------------------------------------------------------------------------------------------------+
// | File:        Commands.h                                                                          |
// | Description: Signed commands for this computer, which come with its fleet server's answer to a   |
// |              report.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Abilities.h"
#include "updraft/fleet/CommandDoor.h"
#include "updraft/fleet/ScheduledTask.h"
#include "updraft/fleet/TaskBook.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/RunResult.h"
#include "updraft/legacy/State.h"
#include "updraft/model/Trust.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::legacy
{

// Signed commands for this computer, which come with its fleet server's answer to a report. Whether one counts is
// decided by the code the agent uses (fleet::CommandVerifier). What an old system can't do is refused as "old-system".
class UPDRAFT_LEGACY_EXPORT Commands
{
public:
    using Save = std::function<bool(std::string* why)>;

    struct Outcome
    {
        std::string outcome;
        std::string code;
    }; // applied, refused or failed, and the agent's code for why

    // the engine's part
    struct Updates
    {
        std::function<bool()> check;
        std::function<bool(bool)> pause;
        // outcome "": known after the next start, code = the client's version by then
        std::function<Outcome(const fleet::Command&)> install;
        std::function<Outcome(const fleet::Command&)> rollBack;
        std::function<Outcome(const fleet::Command&)> uninstall;
        std::function<Outcome(const fleet::Command&, const fleet::ApprovedBy&, std::string* said)>
            desktop; // `said`: for whoever asked
        std::function<Outcome(const fleet::Command&, const fleet::ApprovedBy&, std::string* said)> files;
        std::function<Outcome(const fleet::Command&, const fleet::ApprovedBy&)> fileJob;
        std::function<std::optional<Outcome>(const fleet::JobControl&)> control; // nothing: not its work
        std::function<Outcome(const fleet::Command&, const fleet::ApprovedBy&)> restart;
    };

    Commands(Host& host, const Config& config, State& state, const Trust& trust, std::string machine,
             std::string folder, Save save)
        : m_host(host),
          m_config(config),
          m_state(state),
          m_trust(trust),
          m_machine(std::move(machine)),
          m_folder(std::move(folder)),
          m_save(std::move(save))
    {
        m_tasks.restore(m_state.tasks);
    } // a damaged record is none: nothing of it runs

    void interrupted(
        const std::string& version);    // after a start of this version: what was not finished before is reported so
    fleet::Abilities abilities() const; // what obey() refuses here whatever is asked
    void describe(base::Json* report) const; // what the server has to know to send the right ones
    void take(const base::Json& envelopes);  // each is remembered before it runs, so none runs twice

    void tell(const std::string& id, const Outcome& o); // how something ended that went on after its command

    bool waiting() const { return !m_waiting.empty(); }

    void run(const Updates& updates); // all that wait
    void runTasks();                  // scheduled scripts whose time has come
    void tellPeople();                // the messages nobody has seen yet

    // What scripts printed and files that were asked for, sealed, as reports. Sent before the results (State::unsent),
    // and not kept on the disk.
    std::vector<base::Json>& output() { return m_output; }

private:
    struct Waiting
    {
        fleet::Command command;
        fleet::ApprovedBy by;
    };

    static bool has(const std::vector<std::string>& all, const std::string& one);
    static std::string fileBytes(const std::string& interpreter, const std::string& body);

    Outcome obey(Waiting& w, const Updates& updates, base::Json* result);
    bool takeOne(const std::string& envelope); // false: it couldn't be remembered, so it doesn't count
    Outcome script(const Waiting& waiting, base::Json* result);
    RunResult runScript(const fleet::Script& script, const std::string& file, const std::string& said);
    base::Json checked(const fleet::Script& script, const RunResult& ran, const std::string& text,
                       bool* pass) const; // what each of its checks came to
    static Outcome outcomeOf(const RunResult& ran, bool pass);
    Outcome schedule(const Waiting& w);
    Outcome message(const Waiting& w);
    Outcome
    control(const fleet::JobControl& job); // of a scheduled script: nothing else goes on while commands are read
    void runTask(const fleet::ScheduledTask& task);
    void endTask(const std::string& id, const Outcome& o);
    bool keepTasks();
    Outcome collect(const Waiting& w);
    std::string scriptRefusal(const fleet::Script& s, std::string* file) const;
    std::string open(fleet::Command* c) const;
    std::string placeOf(const std::string& place) const; // files::Places here, "" = there is none

    bool hasFiles() const { return m_config.files.enabled && m_host.disks(); }

    void put(const Waiting& w, std::string_view stream,
             std::string_view text); // one sealed piece, the next of this command
    void finish(const Waiting& w, const Outcome& o, base::Json result);
    std::string printed(const std::string& file, std::int64_t* bytes) const;

    Host& m_host;
    const Config& m_config;
    State& m_state;
    const Trust& m_trust;
    std::string m_machine;
    std::string m_folder;
    Save m_save;
    fleet::TaskBook m_tasks;
    std::vector<Waiting> m_waiting;
    std::vector<base::Json> m_output;
    fleet::CommandDoor m_door;
    std::int64_t m_seq = 0;
};

} // namespace updraft::legacy
