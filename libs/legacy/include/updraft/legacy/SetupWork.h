// +--------------------------------------------------------------------------------------------------+
// | File:        SetupWork.h                                                                         |
// | Description: What an installer is doing: for the two bars of its window, and for the log that it |
// |              leaves.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::legacy
{

class InstallerSystem;

// What an installer is doing: for the two bars of its window, and for the log that it leaves.
class UPDRAFT_LEGACY_EXPORT SetupWork
{
public:
    static constexpr const char* kFile = "install.log";

    std::function<void()> changed; // the window shows it now

    void working(const std::string& what); // "" = still at it
    void progress(int percent);            // of all of it
    void file(const std::string& path, int percent);
    void note(const std::string& line); // only for the log

    int percent() const { return m_percent; } // -1 = not known

    int filePercent() const { return m_filePercent; }

    std::string fileLine() const; // "File: Updraft.exe"
    std::string allLine() const;  // "Copying: 36 %"

    static std::string folder(Host& host, const InstallerSystem& system); // for a log that Updraft's folder can't keep

    std::string text(const char* end) const; // the log, with this after each line

    // Into this folder: the file's path, "" = it could not be written. A log is no reason to fail.
    std::string write(Host& host, const std::string& folder) const;

private:
    void tell() const;

    std::string m_what;
    std::string m_path;
    int m_percent = -1;
    int m_filePercent = -1;
    std::vector<std::string> m_lines;
};

} // namespace updraft::legacy
