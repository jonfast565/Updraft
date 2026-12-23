#pragma once
#include "updraft/lite/Export.h"
#include "updraft/lite/Host.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::lite {

// Whole files, a block at a time.
class UPDRAFT_LITE_EXPORT Files {
public:
    static bool exists(Host &host, const std::string &path);
    // nullopt with *why when it cannot be read or is larger than `max`.
    static std::optional<std::string> read(Host &host, const std::string &path, std::size_t max, std::string *why);
    static bool write(Host &host, const std::string &path, std::string_view bytes, std::string *why);
    // Copies and checks in one pass; what does not match the signed size and SHA-256 is deleted again.
    static bool copyChecked(Host &host, const std::string &from, const std::string &to, std::int64_t size, const std::string &sha256, std::string *why);
    static bool matches(Host &host, const std::string &path, std::int64_t size, const std::string &sha256);
};

} // namespace updraft::lite
