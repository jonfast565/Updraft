#pragma once
#include "updraft/base/Export.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::base {

// UTF-8 text helpers shared by every layer. Std-only.
class UPDRAFT_BASE_EXPORT Text {
public:
    // `s` as one POSIX shell word: single-quoted, embedded quotes escaped.
    static std::string shellQuote(std::string_view s);

    // Binary units (B, KiB, ... TiB): "0 B", "1.50 KiB", "250.0 GiB" (two decimals below 10, else one).
    static std::string bytesIec(double bytes);

    // Decimal units, whole numbers (KB, MB) with one decimal from GB up: what installers print for disk space.
    static std::string bytesSi(std::int64_t bytes);
};

} // namespace updraft::base
