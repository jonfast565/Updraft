#pragma once
#include "updraft/lite/Host.h"

#include <memory>
#include <string>

namespace updraft::win9x {

// TCP through Winsock 1.1, which all Windows versions from 95 on have. It is looked up while the program runs, so a computer
// without a network still starts the client.
class Winsock {
public:
    static std::unique_ptr<lite::Stream> connect(const std::string &server, int port, int patience, std::string *why);
};

} // namespace updraft::win9x
