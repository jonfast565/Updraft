// +--------------------------------------------------------------------------------------------------+
// | File:        SetupSystem.h                                                                       |
// | Description: Where the client goes on Windows 3.1 to NT 4, and what goes with it: the service on |
// |              NT, a group in the Program Manager before Windows 95.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ClientLock.h"
#include "OpenWindow.h"
#include "updraft/legacy/InstallerSystem.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::win9x
{

// Where the client goes on Windows 3.1 to NT 4, and what goes with it: the service on NT, a group in the Program
// Manager before Windows 95.
class SetupSystem : public legacy::InstallerSystem
{
public:
    std::string refusal() const override;
    std::string folder() const override;
    std::string folderProblem(const std::string& folder) const override;
    std::string installed(const std::string& folder) const override;
    std::string fleetFile() const override;
    std::string startLabel() const override;
    std::vector<std::string> sections(bool starts) const override;
    std::string stop(const std::string& folder) override;
    void resume(const std::string& folder) override;
    std::string prepare(const std::string& folder) override;
    std::string proof(const std::string& folder, const std::string& version) override;
    std::string settle(const std::string& folder, bool starts) override;

    std::string advice() const override { return m_advice; }

    void unsettle(const std::string& folder) override;

    static std::string programFolder();          // where this program is
    static bool open(const std::string& folder); // the client's window
    static bool read(const std::string& file);   // in Notepad

private:
    static bool start(std::string line, const std::string& folder); // its first word is the program, in quotes
    std::string m_advice;
    static const char* client();
    static bool run(const std::string& program, const std::string& arguments, unsigned long* code);
    static std::string badName(const std::string& name);

    std::unique_ptr<OpenWindow> m_window;
    std::unique_ptr<ClientLock> m_lock;
};

} // namespace updraft::win9x
