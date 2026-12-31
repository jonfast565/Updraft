// +--------------------------------------------------------------------------------------------------+
// | File:        WebAccess.h                                                                         |
// | Description: A system that fetches web addresses itself, proxies and all, and speaks https: a    |
// |              part of a Host that only some have.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Proxy.h"
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace updraft::legacy
{

// A system that fetches web addresses itself, proxies and all, and speaks https: a part of a Host that only some have.
// Where there is none, legacy::Download does it, over Host::connect().
class UPDRAFT_LEGACY_EXPORT WebAccess
{
public:
    virtual ~WebAccess() = default;

    struct Answer
    {
        std::int64_t length = -1; // -1: not said
        std::string elsewhere;    // null was returned, and this is where the server says the file is
    };

    // What it answered with 200. `proxy`: the owner's own, else the system's.
    virtual std::unique_ptr<Stream> fetch(const Address& file, const std::optional<Proxy>& proxy, Answer* answer,
                                          std::string* why) const = 0;
};

} // namespace updraft::legacy
