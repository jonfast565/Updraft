#pragma once
#include "updraft/base/Json.h"
#include "updraft/sealed/SealedBox.h"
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
// Keys stay in memory: not the signing key, only the pair made from it that opens these.
class UPDRAFT_SEALED_SCRIPT_EXPORT PageReader {
public:
    using Identity = std::function<std::string(const std::string &machine)>;   // KnownMachines::identity
    enum class Note { None, Opened, Unchecked, NoKey, Missing, Forged };       // from best to worst

    explicit PageReader(Identity identity) : m_identity(std::move(identity)) {}
    bool addKey(std::string_view signingKey);            // false when it is not a signing key
    void again() { m_progress.clear(); }                 // a key or a machine's identity is new: what was read before is read again
    std::size_t keys() const { return m_keys.size(); }
    void expect(const std::string &command) { m_expected[command] = true; }   // sent encrypted from here: clear text under its id is not the machine's

    base::Json read(const std::string &path, base::Json answer);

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

    Identity m_identity;
    std::vector<sealed::SealedBox::Keys> m_keys;
    std::map<std::string, bool> m_expected;
    std::map<std::string, Progress> m_progress;          // "command/machine" -> what its pages so far came to
};

} // namespace updraft::sealed_script
