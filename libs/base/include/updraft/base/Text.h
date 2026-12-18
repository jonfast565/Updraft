#pragma once
#include "updraft/base/Export.h"

#include <cstdint>
#include <string>
#include <vector>
#include <string_view>

namespace updraft::base {

// UTF-8 text helpers shared by every layer. Std-only.
class UPDRAFT_BASE_EXPORT Text {
public:
    // `s` as one POSIX shell word: single-quoted, embedded quotes escaped.
    static std::string shellQuote(std::string_view s);
    // Length in UTF-16 code units, the unit length limits in signed documents have always been counted in.
    static std::size_t utf16Length(std::string_view utf8);
    static std::string lower(std::string_view ascii);   // ASCII letters only
    static std::string trimmed(std::string_view s);     // without leading and trailing ASCII whitespace
    static bool contains(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }
    static std::string join(const std::vector<std::string> &parts, std::string_view sep);

    // Binary units (B, KiB, ... TiB): "0 B", "1.50 KiB", "250.0 GiB" (two decimals below 10, else one).
    static std::string bytesIec(double bytes);

    // Decimal units, whole numbers (KB, MB) with one decimal from GB up: what installers print for disk space.
    static std::string bytesSi(std::int64_t bytes);
};

} // namespace updraft::base
