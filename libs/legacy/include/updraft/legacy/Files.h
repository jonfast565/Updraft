// +--------------------------------------------------------------------------------------------------+
// | File:        Files.h                                                                             |
// | Description: Whole files, a block at a time.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/stuffit/Stream.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::legacy
{

// Whole files, a block at a time. The ones at an Address may come from a server.
class UPDRAFT_LEGACY_EXPORT Files
{
public:
    static bool exists(Host& host, const std::string& path);
    // nullopt with *why when it cannot be read or is larger than `max`.
    static std::optional<std::string> read(Host& host, const std::string& path, std::size_t max, std::string* why);
    static std::optional<std::string> read(Host& host, const Address& file, std::size_t max, std::string* why);
    static std::optional<std::string> read(Stream& in, const std::string& name, std::size_t max, std::string* why);
    static bool writePrivate(Host& host, const std::string& path, std::string_view bytes,
                             std::string* why); // Host::openPrivate
    static bool write(Host& host, const std::string& path, std::string_view bytes, std::string* why);
    // Copies and checks in one pass; what does not match the signed size and SHA-256 is deleted again.
    static bool copyChecked(Host& host, const Address& from, const std::string& to, std::int64_t size,
                            const std::string& sha256, std::string* why);
    static bool matches(Host& host, const std::string& path, std::int64_t size, const std::string& sha256);

private:
    static bool put(std::unique_ptr<Stream> out, const std::string& path, std::string_view bytes, std::string* why);

    static std::unique_ptr<Stream> open(Host& host, const Address& file, std::string* why);
};

} // namespace updraft::legacy
