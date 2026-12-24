#pragma once
#include "updraft/lite/Host.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace updraft::macosx {

// Web addresses through CFNetwork, which every Mac OS X has: https, and the proxies of System Preferences. What a certificate must
// be like is the system's own decision, and no error of it is ever ignored. Up to 10.8 it speaks TLS 1.0 only.
class SystemWeb {
public:
    static std::unique_ptr<lite::Stream> fetch(const lite::Address &file, const std::optional<lite::Proxy> &own, int patience, lite::Host::Answer *answer, std::string *why);
};

} // namespace updraft::macosx
