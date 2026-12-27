#pragma once
#include "Journal.h"
#include "PackageFile.h"
#include "updraft/legacy/Progress.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace updraft::legacy
{

// Something an install left on the computer.
struct Installed
{
    std::string kind; // file | dir | link | reg
    std::string target;
    std::string meta; // a file's SHA-256 when it came from the package, a value's name

    bool operator<(const Installed& o) const
    {
        return std::tie(kind, target, meta) < std::tie(o.kind, o.target, o.meta);
    }
};

// Runs a package's compiled script, silently, with everything it changes in the journal first. The commands mean what they mean
// in libs/uds_runtime; docs/old-systems.md lists the ones that are not here.
class Script
{
public:
    struct Run
    {
        std::string mode;              // install | upgrade | downgrade | repair
        std::string previous;          // the version before
        std::string work;              // a private folder, as the system writes it
        int seconds = 3600;            // the most a program it starts may take
        std::string into = {};         // goes before the script's own InstallDir
        std::string applications = {}; // the owner's folder for applications, "" = the system's
    };

    Script(Ground& ground, Journal& journal, const PackageFile& package, Run run);

    std::string refusal() const; // "" or what in it this system cannot do; asked before anything is changed
    bool run(std::string* why);
    bool takeAway(const std::string& dir, const std::set<Installed>& items, std::string* why); // instead of run()

    std::string folder() const { return var("INSTDIR"); }

    bool restart() const { return var("REBOOT_REQUIRED") == "1"; }

    const std::set<Installed>& installed() const { return m_installed; }

    bool remove(const std::vector<std::string>& paths, std::string* why);        // files and links, into the journal
    bool removeFolders(const std::vector<std::string>& paths, std::string* why); // those that are empty
    std::string store(const std::string& path, const std::string& bytes);        // a whole file; "" or why not

private:
    enum class Flow
    {
        Next,
        Return,
        Quit,
        Fail
    };

    struct Call
    { // one command with its variables filled in
        std::vector<std::string> a;
        std::map<std::string, std::vector<std::string>> flags;
        const base::Json& data;

        bool has(const char* flag) const { return flags.count(flag) > 0; }

        std::string flag(const char* name) const;

        std::string arg(std::size_t i) const { return i < a.size() ? a[i] : std::string(); }
    };

    using Command = std::string (Script::*)(const Call&); // "" or why it failed

    struct Spec
    {
        Command run;
        std::set<int> raw; // arguments that are a variable's name or a label
        int command = -1;  // the one that is a command line (uds::OpSpec::commandArgs)
    };

    static const std::map<std::string, Spec>& commands();

    std::string codeRefusal(const std::vector<uds::Instr>& code) const;
    std::string requirementRefusal(const uds::RequirementIR& r) const;
    void setUp(Run run);
    std::string requirement(const uds::RequirementIR& r);
    std::string systems(const uds::RequirementIR& r) const;
    std::string space(const uds::RequirementIR& r);
    Flow code(const std::vector<uds::Instr>& code, int depth);
    Flow call(const std::string& function);
    Flow execute(const uds::Instr& in);
    Flow stopped(const uds::Instr& in, const std::string& why);
    std::optional<std::string> expand(const std::string& text, std::string* why, bool command = false) const;
    std::optional<bool> condition(const base::Json& c, std::string* why) const;

    std::string var(const std::string& name) const;

    void set(const std::string& name, std::string value) { m_vars[name] = std::move(value); }

    void result(const std::string& name, const std::optional<std::string>& value);
    std::string path(const std::string& given) const;
    std::string nativePaths(std::string text) const; // the folders a script knows, as this system writes them

    void note(const std::string& kind, const std::string& target, const std::string& meta = {})
    {
        m_installed.insert({ kind, target, meta });
    }

    // Changing files. Each is one record in the journal, then the change.
    struct Place
    {
        std::string from, to;
        int mode = -1;
        bool payload = false;
        std::string sha256;
        std::int64_t size = 0;
    };

    std::vector<std::string> newFolders(const std::string& folder) const;
    void takesAway(const std::string& path, base::Json::Array* undo, std::map<std::string, std::string>* backups);
    std::string put(const std::vector<Place>& files);
    std::string folder(const std::string& path);
    std::optional<std::string> text(const std::string& path, std::string* why) const; // "" for one that is not there
    std::string tree(const std::string& at, std::vector<std::string>* folders, std::vector<std::string>* files) const;

    bool isFile(const std::string& p) const { return m_ground.kind(p) == Ground::Kind::File; }

    bool isFolder(const std::string& p) const { return m_ground.kind(p) == Ground::Kind::Folder; }

    std::string writeValue(const std::string& key, const std::string& name, const RegValue& value);
    bool removeValue(const std::string& key, const std::string& name, std::string* why);
    std::string start(const Call& c, bool wait, int* code);
    static std::vector<std::string> words(const std::string& command);

    std::string strCpy(const Call&), strCmp(const Call&), intOp(const Call&), nothing(const Call&), sleep(const Call&),
        messageBox(const Call&);
    std::string setOutPath(const Call&), file(const Call&), deleteFile(const Call&), rmDir(const Call&),
        rename(const Call&), copyFiles(const Call&);
    std::string createDirectory(const Call&), chmod(const Call&), symlink(const Call&), ifFileExists(const Call&);
    std::string fileWrite(const Call&), fileReplace(const Call&), writeIni(const Call&), readIni(const Call&),
        deleteIni(const Call&), jsonSet(const Call&), jsonGet(const Call&);
    std::string exec(const Call&), execWait(const Call&), readEnv(const Call&);
    std::string writeText(const Call&), writeExpand(const Call&), writeDword(const Call&), writeQword(const Call&),
        readReg(const Call&), deleteValue(const Call&), deleteKey(const Call&);
    std::string shortcut(const Call&), uninstallEntry(const Call&), rebootRequired(const Call&), diskSpace(const Call&),
        osVersion(const Call&), isAdmin(const Call&);
    std::string number(const Call& c, std::uint64_t max, bool wide);

    Ground& m_ground;
    Journal& m_journal;
    const PackageFile& m_package;
    const uds::Program& m_program;
    std::string m_into;
    std::string m_work;
    int m_seconds;
    std::map<std::string, std::string> m_vars;
    std::vector<std::string> m_folderVars;
    std::set<Installed> m_installed;
    std::string m_why;
    int m_jump = -1;
    std::int64_t m_steps = 0;
    Progress m_progress;
};

} // namespace updraft::legacy
