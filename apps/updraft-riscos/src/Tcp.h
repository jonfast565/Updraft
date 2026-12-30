// +--------------------------------------------------------------------------------------------------+
// | File:        Tcp.h                                                                               |
// | Description: Finds a server by its name and connects to it.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Socket.h"

#include <memory>
#include <string>

namespace updraft::riscos
{

// Finds a server by its name and connects to it.
class Tcp
{
public:
    static std::unique_ptr<legacy::Stream> connect(const std::string& server, int port, int patience,
                                                   const Socket::Pause& pause, std::string* why);
};

} // namespace updraft::riscos
