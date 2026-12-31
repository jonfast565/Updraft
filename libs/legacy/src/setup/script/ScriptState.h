// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptState.h                                                                       |
// | Description: What a setup script knows while it runs: its variables, the folders among them, and |
// |              where it goes on.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../Ground.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::legacy
{

// What a setup script knows while it runs: its variables, the folders among them, and where it goes on.
class ScriptState
{
public:
    explicit ScriptState(Ground& ground)
        : m_ground(ground)
    {}

    std::string var(const std::string& name) const;

    void set(const std::string& name, std::string value) { m_vars[name] = std::move(value); }

    void setFolder(const std::string& name, std::string value); // one whose name in a text is written the system's way

    void isFolderVar(const std::string& name) { m_folderVars.push_back(name); }

    void result(const std::string& name, const std::optional<std::string>& value); // and LASTERROR
    std::optional<std::string> expand(const std::string& text, std::string* why, bool command = false) const;
    std::string path(const std::string& given) const;
    std::string nativePaths(std::string text) const; // the folders a script knows, as this system writes them

    void jumpTo(int instruction) { m_jump = instruction; }

    std::optional<int> takeJump(); // where the last command wants to go on, if not at the next one

private:
    Ground& m_ground;
    std::map<std::string, std::string> m_vars;
    std::vector<std::string> m_folderVars;
    std::optional<int> m_jump;
};

} // namespace updraft::legacy
