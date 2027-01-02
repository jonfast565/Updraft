// +--------------------------------------------------------------------------------------------------+
// | File:        ScreenServer.h                                                                      |
// | Description: The helper's side of a FarScreen: it asks the screen that is really there, until    |
// |              the client is gone.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Screen.h"
#include "updraft/legacy/ScreenCall.h"
#include "updraft/stuffit/Stream.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace updraft::legacy
{

// The helper's side of a FarScreen: it asks the screen that is really there, until the client is gone. Then nothing of
// it stays on that screen.
class UPDRAFT_LEGACY_EXPORT ScreenServer
{
public:
    // `memory`: where the client looks for the rows.
    ScreenServer(Stream& line, Screen& screen, std::uint8_t* memory, std::size_t size)
        : m_line(line),
          m_screen(screen),
          m_memory(memory),
          m_size(size)
    {}

    void run();

private:
    std::optional<std::string> answer(const ScreenCall& call); // none: this is no client
    std::string ask(const std::string& text);
    std::string show(const std::string& text);
    std::string idle(const std::string& text);
    std::string shape();
    std::string rows(const std::string& text);
    std::string input(const std::string& text);

    static constexpr int kLongestIdle = 1000; // milliseconds

    Stream& m_line;
    Screen& m_screen;
    std::uint8_t* m_memory;
    std::size_t m_size;
};

} // namespace updraft::legacy
