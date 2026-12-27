#pragma once
// What the parts of SystemKeeper reach a system through. Tests give their own, so every system's part is tried on every system.

#include "updraft/agent/Export.h"
#include "updraft/agent/PostureCollector.h"
#include "updraft/agent/SystemRecordFile.h"
#include "updraft/base/Json.h"
#include "updraft/uds/Registry.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent {

// Programs and settings files of a Mac or of Linux.
class UPDRAFT_AGENT_EXPORT SystemHost {
public:
    using Args = std::vector<std::string>;
    SystemHost(PostureCollector::Exec exec, std::string root = {}) : m_exec(std::move(exec)), m_root(std::move(root)) {}
    const PostureCollector::Exec &exec() const { return m_exec; }
    const std::string &root() const { return m_root; }

    bool has(const std::string &path) const;
    std::optional<std::string> ask(const std::string &program, const Args &args) const;   // what it printed; nothing when it failed
    std::string tell(const std::string &program, const Args &args) const;                 // "" or why it failed
    // A small settings file. Null: there is none. `why`: there is one that can't be read.
    base::Json text(const std::string &path, std::string *why) const;
    std::string write(const std::string &path, const base::Json &text) const;             // null removes it
    std::vector<std::string> list(const std::string &folder) const;                       // its files by name, in order; none where there is no folder

    bool unitOn(const std::string &unit) const;                                           // it starts with the system
    std::string setUnit(const std::string &unit, bool on) const;                          // now, too

private:
    PostureCollector::Exec m_exec;
    std::string m_root;
};

// Settings files made of groups and `key=value` lines.
class UPDRAFT_AGENT_EXPORT IniText {
public:
    using Groups = std::map<std::string, std::map<std::string, std::string>>;
    static Groups read(const std::string &text);
    static std::string with(const std::string &text, const std::string &group, const std::string &key, const std::string &value);   // the rest stays as it is
};

// /Library/Preferences through `defaults`, so that programs that run see it at once.
class UPDRAFT_AGENT_EXPORT MacPreferences {
public:
    explicit MacPreferences(const SystemHost &host) : m_host(host) {}
    struct Value { bool read = true; base::Json now; };            // {"type", "value"}, or null when there is none; read: false = that can't be told
    Value get(const std::string &file, const std::string &key) const;
    std::string set(const std::string &file, const std::string &key, const base::Json &value) const;   // null removes it
    bool managed(const std::string &file, const std::string &key) const;                 // a profile decides it

private:
    static bool saysNone(const std::string &said);
    const SystemHost &m_host;
};

// The registry of a Windows computer, and what else has to be known of it.
struct UPDRAFT_AGENT_EXPORT WindowsHost {
    std::shared_ptr<uds::RegistryStore> registry;
    bool managed = false;                                          // in a domain or under device management, whose rules use the same values
    std::function<bool()> restartDue = [] { return false; };       // wantRestart() was called since Windows started
    std::function<void()> wantRestart = [] {};
    std::function<bool()> updatesOff = [] { return false; };       // the service of Windows Update is switched off

    base::Json get(const std::string &key, const std::string &name) const;                                    // {"type", "data"} or {"none": whether the key is there}
    std::string put(const std::string &key, const std::string &name, const base::Json &value) const;         // what get() said before
    std::optional<std::int64_t> number(const std::string &key, const std::string &name) const;
};

} // namespace updraft::agent
