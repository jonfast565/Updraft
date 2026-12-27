#pragma once
#include "updraft/legacy/Host.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace updraft::macosx
{

// Web addresses through CFNetwork, which every Mac OS X has: https, and the proxies of System Preferences. What a certificate must
// be like is the system's own decision, and no error of it is ever ignored. Up to 10.8 it speaks TLS 1.0 only.
class SystemWeb
{
public:
    static std::unique_ptr<legacy::Stream> fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& own,
                                                 int patience, legacy::Host::Answer* answer, std::string* why);
};

} // namespace updraft::macosx
