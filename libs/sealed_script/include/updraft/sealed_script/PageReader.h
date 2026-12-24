#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Command.h"
#include "updraft/sealed_script/Export.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::sealed_script {

// Opens what the fleet server answers about encrypted scripts, so that everything which shows output or a script's text reads
// one shape. It changes two answers and leaves every other alone:
//   GET /admin/commands/<id>/output   sealed chunks become "out" and "err" ones; "sealed" says how that went (see Note)
//   GET /admin/commands/<id>/script   "script" is filled in from "sealed"
// The keys given to it stay in memory.
class UPDRAFT_SEALED_SCRIPT_EXPORT PageReader {
public:
    using MachineKeys = std::function<std::vector<std::string>(const std::string &machine)>;   // certs::EnrolledMachine::keys; empty = not known whose it is
    enum class Note { None, Opened, Unchecked, NoKey, Missing, Forged };       // from best to worst

    explicit PageReader(MachineKeys machineKeys) : m_machineKeys(std::move(machineKeys)) {}
    bool addKey(const std::string &secretKey);            // of a person; false when it is not whole
    void again() { m_progress.clear(); }                 // a key or a machine's identity is new: what was read before is read again
    std::size_t keys() const { return m_keys.size(); }
    void expect(const std::string &command) { m_expected[command] = true; }   // sent encrypted from here: clear text under its id is not the machine's

    base::Json read(const std::string &path, base::Json answer);
    std::optional<fleet::Script> script(const fleet::Command &c) const;   // of a command sealed to one of these keys

    static std::string noteName(Note n);                 // "opened", "unchecked", "no-key", "forged", "missing"
    static std::string text(const std::string &noteName);   // for a person; "" for none

private:
    // Only ever grows, so that several views may read the same output at once, each from its own place.
    struct Progress { Note worst = Note::None; bool sealed = false, clear = false, ended = false; std::string outcome; };
    static bool missing(const Progress &p, const base::Json &answer, bool gap, bool expected);
    base::Json output(const std::string &command, const std::string &machine, std::int64_t after, base::Json answer);
    base::Json script(const std::string &command, base::Json answer) const;
    // The chunk in clear; nullopt when it is not to be shown.
    std::optional<base::Json> chunk(const std::string &command, const std::string &machine, const base::Json &c, Progress *p) const;

    MachineKeys m_machineKeys;
    std::vector<std::string> m_keys;
    std::map<std::string, bool> m_expected;
    std::map<std::string, Progress> m_progress;          // "command/machine" -> what its pages so far came to
};

} // namespace updraft::sealed_script
