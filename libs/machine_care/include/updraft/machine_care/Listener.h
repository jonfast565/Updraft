// +--------------------------------------------------------------------------------------------------+
// | File:        Listener.h                                                                          |
// | Description: A program that waits for connections from other computers.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/Export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

// A program that waits for connections from other computers.
struct UPDRAFT_MACHINE_CARE_EXPORT Listener
{
    // path: where it is, when that is known
    std::string program;
    std::string path;
    int port = 0;
    bool udp = false;
    std::uint64_t pid = 0;
    bool remote = false; // known to be the way to this machine's screen

    std::string words() const { return program + " (" + std::to_string(port) + (udp ? "/udp)" : "/tcp)"); }

    // Whether it must not be cut off. `more`: programs that work for Updraft on this machine.
    bool needed(const std::vector<std::string>& more) const;
    // "22", "80,443", "6000:6007" or "6000-6007"
    static bool holds(std::string_view ports, int port);
    static std::vector<Listener> fromSs(std::string_view text);   // ss -H -l -n -t -u -p
    static std::vector<Listener> fromLsof(std::string_view text); // lsof -nP -iTCP -sTCP:LISTEN -F pcn

    static int openPort(const std::string& address);
};

} // namespace updraft::agent
