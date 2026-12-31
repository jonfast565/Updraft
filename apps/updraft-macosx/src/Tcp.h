// +--------------------------------------------------------------------------------------------------+
// | File:        Tcp.h                                                                               |
// | Description: TCP with the calls Mac OS X 10.4 has.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <memory>
#include <string>

namespace updraft::macosx
{

// TCP with the calls Mac OS X 10.4 has.
class Tcp
{
public:
    static std::unique_ptr<legacy::Stream> connect(const std::string& server, int port, int patience, std::string* why);
};

} // namespace updraft::macosx
