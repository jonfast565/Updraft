#pragma once
#include "updraft/sealed_script/Export.h"

#include <functional>
#include <map>
#include <optional>
#include <string>

namespace updraft::sealed_script {

// The machine identities this computer has seen, in one owner-only file the console and updraftctl share. The fleet server
// hands the keys out, so the first one is taken on trust; after that another key for the same machine is refused until a
// person says it is right (the machine was installed again).
class UPDRAFT_SEALED_SCRIPT_EXPORT KnownMachines {
public:
    enum class Standing { First, Known, Changed };
    // Identities a person compared in another way ("" = none); they count before the file.
    using Compared = std::function<std::string(const std::string &machine)>;

    explicit KnownMachines(std::string file, Compared compared = {}) : m_file(std::move(file)), m_compared(std::move(compared)) {}
    static std::string defaultFile();   // per user, beside the rollout plans
    const std::string &file() const { return m_file; }
    void setFile(std::string file) { m_file = std::move(file); }   // "": known in memory only

    // False and *why when there is a file that cannot be read: then nothing is known, and nothing may be taken as new.
    bool load(std::string *why);
    bool readable() const { return m_readable; }              // how the last load() went
    std::string identity(const std::string &machine) const;   // 32 raw bytes, or ""
    const std::map<std::string, std::string> &all() const { return m_known; }   // the file's, by machine
    Standing standing(const std::string &machine, const std::string &identity) const;
    bool remember(const std::map<std::string, std::string> &identities, std::string *why);   // machine -> identity; read and written at once
    bool forget(const std::string &machine, std::string *why);

private:
    bool save(std::string *why) const;
    std::string m_file;
    Compared m_compared;
    bool m_readable = true;
    std::map<std::string, std::string> m_known;
};

} // namespace updraft::sealed_script
