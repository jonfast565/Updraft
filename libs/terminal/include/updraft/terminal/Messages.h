// +--------------------------------------------------------------------------------------------------+
// | File:        Messages.h                                                                          |
// | Description: What travels inside the sealed records of a terminal session.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/terminal/Export.h"

#include <cstdint>
#include <string>

namespace updraft::terminal
{

// What travels inside the sealed records of a terminal session. A message with a wrong length, an unknown kind or a
// value out of range is refused whole, and the session ends.
struct Messages
{
    static constexpr std::size_t kChunk = 32 * 1024;     // of input or output in one message
    static constexpr std::uint64_t kWindow = 256 * 1024; // sent and not yet acknowledged, in each direction
    static constexpr int kMaxCols = 1000;
    static constexpr int kMaxRows = 500;

    // from the console
    struct Ready
    {
        int cols = 80;
        int rows = 24;
    }; // the machine was recognised: start the shell

    struct Resize
    {
        int cols = 80;
        int rows = 24;
    };

    struct Input
    {
        std::string data;
    };

    struct Ping
    {
        std::uint64_t stamp = 0;
    };

    // from the machine
    struct Welcome
    {
        std::uint32_t seconds = 0;
        std::string account;
        std::string shell;
    }; // seconds left

    struct Output
    {
        std::string data;
    };

    struct Pong
    {
        std::uint64_t stamp = 0;
    };

    struct Exit
    {
        std::int32_t code = 0;
    }; // the shell ended by itself, after all its output

    // from either
    struct Ack
    {
        std::uint64_t total = 0;
    }; // bytes of the other side's data dealt with so far

    struct Bye
    {
        std::string reason;
    };
};

} // namespace updraft::terminal
