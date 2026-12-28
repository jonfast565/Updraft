// +--------------------------------------------------------------------------------------------------+
// | File:        Script.h                                                                            |
// | Description: Runs a package's compiled script, silently, with everything it changes in the       |
// |              journal first.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Installed.h"
#include "Journal.h"
#include "PackageFile.h"
#include "updraft/legacy/Progress.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::legacy
{

// Runs a package's compiled script, silently, with everything it changes in the journal first. The commands mean what
// they mean in libs/uds_runtime; docs/old-systems.md lists the ones that are not here.
class Script
{
public:
    struct Run
    {
        std::string mode;                       // install | upgrade | downgrade | repair
        std::string previous;                   // the version before
        std::string work;                       // a private folder, as the system writes it
        int seconds = 3600;                     // the most a program it starts may take
        std::string into = {};                  // goes before the script's own InstallDir
        std::string applications = {};          // the owner's folder for applications, "" = the system's
        std::vector<std::string> sections = {}; // the optional ones that were chosen
    };

    Script(Ground& ground, Journal& journal, const PackageFile& package, Run run);

    std::string refusal() const; // "" or what in it this system cannot do; asked before anything is changed
    bool run(std::string* why);
    bool takeAway(const std::string& dir, const std::set<Installed>& items, std::string* why); // instead of run()

    std::string folder() const { return var("INSTDIR"); }

    bool restart() const { return var("REBOOT_REQUIRED") == "1"; }

    const std::set<Installed>& installed() const { return m_installed; }

    void removed(const std::string& path, int done, int all) const;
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

    // one command with its variables filled in
    struct Call
    {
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
    bool isLeftOut(const uds::SectionIR& section) const;
    bool isOfLeftOutPart(const uds::RequirementIR& r) const;
    std::string requirementRefusal(const uds::RequirementIR& r) const;
    static std::string pageRefusal(const uds::PageIR& page);
    std::string pathRefusal(const std::string& path) const;
    void setUp(Run run);
    std::string requirement(const uds::RequirementIR& r);
    std::string systems(const uds::RequirementIR& r) const;
    std::string space(const uds::RequirementIR& r);
    Flow code(const std::vector<uds::Instr>& code, int depth);
    Flow step(const uds::Instr& in, int depth, int* at); // `at`: becomes the number of the next one
    Flow call(const std::string& function);
    Flow execute(const uds::Instr& in);
    Flow stopped(const uds::Instr& in, const std::string& why);
    std::optional<std::string> expand(const std::string& text, std::string* why, bool command = false) const;
    bool addFlag(const std::string& name, const std::vector<std::string>& values, Call* call, std::string* why) const;
    std::optional<bool> condition(const base::Json& c, std::string* why) const;
    std::optional<bool> conditions(const base::Json& list, bool all, std::string* why) const;

    std::string var(const std::string& name) const;

    void set(const std::string& name, std::string value) { m_vars[name] = std::move(value); }

    void result(const std::string& name, const std::optional<std::string>& value);
    std::string path(const std::string& given) const;
    std::string nativePaths(std::string text) const; // the folders a script knows, as this system writes them

    void note(const std::string& kind, const std::string& target, const std::string& meta = {})
    {
        m_installed.insert({ kind, target, meta });
        log(kind == "file"   ? "Copied"
            : kind == "dir"  ? "Folder"
            : kind == "link" ? "Shortcut"
                             : "Registry",
            kind, target, meta);
    }

    // For the log of an installer: "Copied C:\Updraft\Updraft.exe".
    void log(const char* what, const std::string& kind, const std::string& target, const std::string& meta) const;

    // Changing files. Each is one record in the journal, then the change.
    struct Place
    {
        std::string from;
        std::string to;
        int mode = -1;
        bool payload = false;
        std::string sha256;
        std::int64_t size = 0;
    };

    void tell(const Place& place, std::int64_t bytes) const; // how much of this file is written

    std::vector<std::string> newFolders(const std::string& folder) const;
    void takesAway(const std::string& path, base::Json::Array* undo, std::map<std::string, std::string>* backups);
    std::string put(const std::vector<Place>& files);
    void planFolders(const std::string& folder, base::Json::Array* undo, std::set<std::string>* folders) const;
    std::string plan(const std::vector<Place>& files, base::Json::Array* undo,
                     std::map<std::string, std::string>* backups, std::set<std::string>* folders);
    std::string putOne(const Place& place, const std::string& own, std::map<std::string, std::string>* backups);
    std::string addPlace(const base::Json& entry, std::vector<Place>* files); // or makes the folder that it is
    static bool hasControl(const Shortcut& shortcut);
    bool makeRoom(const std::string& path, std::string* why); // for a new file: what is there goes into the journal
    std::string folder(const std::string& path);
    std::optional<std::string> text(const std::string& path, std::string* why) const; // "" for one that is not there
    std::string tree(const std::string& at, std::vector<std::string>* folders, std::vector<std::string>* files) const;

    bool isFile(const std::string& p) const { return m_ground.kind(p) == Ground::Kind::File; }

    bool isFolder(const std::string& p) const { return m_ground.kind(p) == Ground::Kind::Folder; }

    std::string writeValue(const std::string& key, const std::string& name, const RegValue& value);
    bool removeValue(const std::string& key, const std::string& name, std::string* why);
    std::string start(const Call& c, bool wait, int* code);
    static std::vector<std::string> words(const std::string& command);

    std::string strCpy(const Call&);
    std::string strCmp(const Call&);
    std::string intOp(const Call&);
    std::string nothing(const Call&);
    std::string sleep(const Call&);
    std::string messageBox(const Call&);
    std::string setOutPath(const Call&);
    std::string file(const Call&);
    std::string deleteFile(const Call&);
    std::string rmDir(const Call&);
    std::string rename(const Call&);
    std::string copyFiles(const Call&);
    std::string createDirectory(const Call&);
    std::string chmod(const Call&);
    std::string symlink(const Call&);
    std::string ifFileExists(const Call&);
    std::string fileWrite(const Call&);
    std::string fileReplace(const Call&);
    std::string writeIni(const Call&);
    std::string readIni(const Call&);
    std::string deleteIni(const Call&);
    std::string jsonSet(const Call&);
    std::string jsonGet(const Call&);
    std::string exec(const Call&);
    std::string execWait(const Call&);
    std::string readEnv(const Call&);
    std::string writeText(const Call&);
    std::string writeExpand(const Call&);
    std::string writeDword(const Call&);
    std::string writeQword(const Call&);
    std::string readReg(const Call&);
    std::string deleteValue(const Call&);
    std::string deleteKey(const Call&);
    std::string shortcut(const Call&);
    std::string uninstallEntry(const Call&);
    std::string rebootRequired(const Call&);
    std::string diskSpace(const Call&);
    std::string osVersion(const Call&);
    std::string isAdmin(const Call&);
    std::string number(const Call& c, std::uint64_t max, bool wide);

    Ground& m_ground;
    Journal& m_journal;
    const PackageFile& m_package;
    const uds::Program& m_program;
    std::string m_into;
    std::vector<std::string> m_sections;
    std::string m_work;
    int m_seconds;
    std::map<std::string, std::string> m_vars;
    std::vector<std::string> m_folderVars;
    std::set<Installed> m_installed;
    std::string m_why;
    int m_jump = -1;
    std::int64_t m_steps = 0;
    Progress m_progress;
    bool m_goes = false; // the package is taken away
};

} // namespace updraft::legacy
