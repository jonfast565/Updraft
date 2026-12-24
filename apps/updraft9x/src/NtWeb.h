#pragma once
#include "updraft/lite/Host.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace updraft::win9x {

// Web addresses through WinHTTP, which Windows 2000 SP3, XP SP1 and later have: https, and the proxy that a setup script names.
// What a certificate must be like is Windows' own decision, and no error of it is ever ignored. XP knows no newer TLS than 1.0,
// and 7 needs its updates for 1.2: a server that asks for more cannot be reached from there.
class NtWeb {
public:
    static bool there();
    static std::unique_ptr<lite::Stream> fetch(const lite::Address &file, const std::optional<lite::Proxy> &own, int patience, std::int64_t *length, std::string *why);
};

} // namespace updraft::win9x
