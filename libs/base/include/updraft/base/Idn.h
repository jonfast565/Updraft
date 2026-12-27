// +--------------------------------------------------------------------------------------------------+
// | File:        Idn.h                                                                               |
// | Description: Internationalised host names (IDNA 2008, through libidn2 or the ICU of Windows).    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

// Internationalised host names (IDNA 2008, through libidn2 or the ICU of Windows).
class UPDRAFT_BASE_EXPORT Idn
{
public:
    // The ASCII form of a host name ("bücher.de" -> "xn--bcher-kva.de"), lower-cased; an ASCII name comes back
    // lower-cased as it is. nullopt when the name is not valid under IDNA 2008.
    static std::optional<std::string> toAscii(std::string_view host);
};

} // namespace updraft::base
