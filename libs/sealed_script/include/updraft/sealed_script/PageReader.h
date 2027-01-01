// +--------------------------------------------------------------------------------------------------+
// | File:        PageReader.h                                                                        |
// | Description: Opens what the fleet server answers about encrypted scripts, so that everything     |
// |              which shows output or a script's text reads one shape.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Script.h"
#include "updraft/model/Trust.h"
#include "updraft/sealed_script/Export.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::sealed_script
{

// Opens what the fleet server answers about encrypted scripts, so that everything which shows output or a script's text
// reads one shape. It changes three answers and leaves every other alone:
//   GET /admin/commands/<id>/output   sealed chunks become "out" and "err" ones; "sealed" says how that went (see Note)
//   GET /admin/commands/<id>/script   "script" is filled in from "sealed"
//   GET /admin/automation/runs/<id>/output   which the server opened: only after automatic() said yes, and always
//   marked as the server's word
// The keys given to it stay in memory.
class UPDRAFT_SEALED_SCRIPT_EXPORT PageReader
{
public:
    using MachineKeys = std::function<std::vector<std::string>(
        const std::string& machine)>;          // certs::EnrolledMachine::keys; empty = not known whose it is
    using FleetTrust = std::function<Trust()>; // whose signatures count for whoever reads
    enum class Note
    {
        None,
        Opened,
        Unchecked,
        NoKey,
        Missing,
        Forged, // from best to worst
        Server,
        ServerPart, // the server opened it: all there is, as it says, or not
        Unproven
    }; // clear text, and nothing shows yet that it isn't of a script

    explicit PageReader(MachineKeys machineKeys)
        : m_machineKeys(std::move(machineKeys))
    {}

    bool addKey(const std::string& secretKey); // of a person; false when it is not whole

    void again() { m_progress.clear(); } // a key or a machine's identity is new: what was read before is read again

    std::size_t keys() const { return m_keys.size(); }

    void expect(const std::string& command)
    {
        m_sent.insert(command);
    } // sent encrypted from here: clear text under its id is not the machine's

    // Where the output of a script is asked for. A server marks what automation signed ("automatic"), and only it can
    // open that; but it could mark anything, and could call a script something else, whose output is clear text. So its
    // mark, like the note "unproven", is a reason to get the command as it was signed, to ask here, and to read the
    // output again: `envelope` is the answer to envelopePath(). True: at outputPath(command, true) from now on. False,
    // also when it can't be told: at the command's own.
    void setTrust(FleetTrust trust) { m_trust = std::move(trust); }

    bool automatic(const std::string& command, const base::Json& envelope);
    static std::string envelopePath(const std::string& command);
    static std::string outputPath(const std::string& command, bool automatic); // without "?machine=…&after=…"

    base::Json read(const std::string& path, base::Json answer);
    std::optional<fleet::Script> script(const fleet::Command& c) const; // of a command sealed to one of these keys

    // What a machine wrote for the people these keys belong to (fleet::MachineLetter). Nothing and why: "no-key",
    // "no-proof" when nobody vouched for the machine, "forged".
    std::optional<std::string> letter(const std::string& about, const std::string& machine, const std::string& base64,
                                      std::string* why) const;
    std::optional<fleet::FileJob> fileJob(const fleet::Command& c) const; // likewise

    static std::string
    noteName(Note n); // "opened", "unchecked", "no-key", "forged", "missing", "server", "server-part", "unproven"
    static std::string text(const std::string& noteName); // for a person; "" for none

private:
    // Only ever grows, so that several views may read the same output at once, each from its own place.
    struct Progress
    {
        Note worst = Note::None;
        bool sealed = false;
        bool clear = false;
        bool ended = false;
        std::string outcome;
    };

    static std::string parameter(const std::string& query, const std::string& name);

    static bool missing(const Progress& p, const base::Json& answer, bool gap, bool expected);
    base::Json output(const std::string& command, const std::string& machine, std::int64_t after, base::Json answer);
    base::Json script(const std::string& command, base::Json answer) const;
    base::Json openedByServer(const std::string& command, base::Json answer) const;
    bool sent(const std::string& command) const; // from here, or a run of a schedule that was
    // The chunk in clear; nullopt when it is not to be shown.
    std::optional<base::Json> chunk(const std::string& command, const std::string& machine, const base::Json& c,
                                    Progress* p) const;

    MachineKeys m_machineKeys;
    std::vector<std::string> m_keys;
    FleetTrust m_trust;
    // commands: sent from here; scripts, as the server or the signed command says
    std::set<std::string> m_sent;
    std::set<std::string> m_scripts;
    // as the signed command says: scripts of automation; what is no script
    std::set<std::string> m_automatic;
    std::set<std::string> m_others;
    std::map<std::string, Progress> m_progress; // "command/machine" -> what its pages so far came to
};

} // namespace updraft::sealed_script
