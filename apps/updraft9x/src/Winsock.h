// +--------------------------------------------------------------------------------------------------+
// | File:        Winsock.h                                                                           |
// | Description: TCP through Winsock 1.1, which all Windows versions from 95 on have.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft::win9x
{

// TCP through Winsock 1.1, which all Windows versions from 95 on have. It is looked up while the program runs, so a
// computer without a network still starts the client.
class Winsock
{
public:
    using GoOn = std::function<bool()>; // asked many times a second while it waits; false: give up
    static std::unique_ptr<legacy::Stream> connect(const std::string& server, int port, int patience, GoOn goOn,
                                                   std::string* why);
};

} // namespace updraft::win9x
