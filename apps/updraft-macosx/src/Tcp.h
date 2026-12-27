#pragma once
#include "updraft/lite/Host.h"

#include <memory>
#include <string>

namespace updraft::macosx {

// TCP with the calls Mac OS X 10.4 has.
class Tcp {
public:
    static std::unique_ptr<lite::Stream> connect(const std::string &server, int port, int patience, std::string *why);
};

} // namespace updraft::macosx
