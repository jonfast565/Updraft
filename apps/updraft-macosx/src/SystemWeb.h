// +--------------------------------------------------------------------------------------------------+
// | File:        SystemWeb.h                                                                         |
// | Description: Web addresses through CFNetwork, which every Mac OS X has: https, and the proxies   |
// |              of System Preferences.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/WebAccess.h"
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace updraft::macosx
{

// Web addresses through CFNetwork, which every Mac OS X has: https, and the proxies of System Preferences. What a
// certificate must be like is the system's own decision, and no error of it is ever ignored. Up to 10.8 it speaks TLS
// 1.0 only.
class SystemWeb
{
public:
    static std::unique_ptr<legacy::Stream> fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& own,
                                                 int patience, legacy::WebAccess::Answer* answer, std::string* why);
};

} // namespace updraft::macosx
