// +--------------------------------------------------------------------------------------------------+
// | File:        ScreenHelper.h                                                                      |
// | Description: Starts "Updraft Screen.app" in the session of whoever is at the screen, and ends    |
// |              it. launchd's job runs outside of everybody's session and sees no screen.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/FarScreen.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace updraft::macosx
{

// Starts "Updraft Screen.app" in the session of whoever is at the screen, and ends it. launchd's job runs outside of
// everybody's session and sees no screen. The helper gets two files: its line to this program, and the memory for rows.
class ScreenHelper
{
public:
    // `program`: the helper's; `version`: the system's, "10.5.8"
    ScreenHelper(std::string program, std::string version)
        : m_program(std::move(program)),
          m_version(std::move(version))
    {}

    ~ScreenHelper() { stop(); }

    ScreenHelper(const ScreenHelper&) = delete;
    ScreenHelper& operator=(const ScreenHelper&) = delete;

    bool there() const; // it is installed
    std::optional<legacy::FarScreen::Helper> start();
    void stop();

    static constexpr int kLine = 3; // the numbers of its two files
    static constexpr int kMemory = 4;

private:
    bool trusted() const;     // root starts it, so only root may be able to change it
    bool share();             // the memory, without a name on the disk
    static int consoleUser(); // 0 = nobody
    static int dockOf(int user);
    [[noreturn]] static void become(char* const* argv, int line, int memory);

    static constexpr int kPatience = 60; // seconds: a question is open for 30

    std::string m_program;
    std::string m_version;
    int m_child = -1;
    int m_file = -1;
    std::uint8_t* m_memory = nullptr;
};

} // namespace updraft::macosx
