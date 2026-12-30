// +--------------------------------------------------------------------------------------------------+
// | File:        Pty.h                                                                               |
// | Description: A program on a pseudoterminal of its own. read() and write() block and are for one  |
// |              thread each; the rest is for any thread.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Environment.h"
#include "updraft/terminal/Export.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::terminal
{

// A program on a pseudoterminal of its own. read() and write() block and are for one thread each; the rest is for any
// thread. The program and what it left in the foreground end with this object.
class UPDRAFT_TERMINAL_EXPORT Pty
{
public:
    struct Options
    {
        std::string program;
        std::vector<std::string> args;
        base::Environment environment;
        std::string workingDir;
        int cols = 80;
        int rows = 24;
    };

    static bool possible(); // Windows has pseudoterminals since 10 (1809)
    static std::unique_ptr<Pty> start(const Options& o, std::string* why);
    virtual ~Pty() = default;

    // The next piece of output, at most `max` bytes; false when the program has ended and everything was read, or after
    // hangUp().
    virtual bool read(std::string* out, std::size_t max) = 0;
    virtual bool write(std::string_view data) = 0; // false after hangUp() or when nobody can read it any more
    virtual void resize(int cols, int rows) = 0;
    virtual void hangUp() = 0;                 // returns at once; read() and write() end soon
    virtual std::optional<int> exitCode() = 0; // once read() has returned false: what the program exited with by itself
};

} // namespace updraft::terminal
