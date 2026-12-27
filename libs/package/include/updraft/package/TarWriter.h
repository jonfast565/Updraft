// +--------------------------------------------------------------------------------------------------+
// | File:        TarWriter.h                                                                         |
// | Description: Writes a tar archive to a sink, entry by entry or streaming one file.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/package/Export.h"
#include "updraft/package/TarEntry.h"

#include <cstdint>
#include <functional>
#include <string>

namespace updraft::pkg
{

class UPDRAFT_PACKAGE_EXPORT TarWriter
{
public:
    using Sink = std::function<bool(const char*, std::int64_t)>;

    explicit TarWriter(Sink sink)
        : m_sink(std::move(sink))
    {}

    // Writes header (+ data when `e.data` is given). For streamed files use beginFile/writeData/endFile.
    bool addEntry(const TarEntry& e, std::string* err);
    bool beginFile(const std::string& path, std::int64_t size, int mode, std::string* err);
    bool writeData(const char* data, std::int64_t size);
    bool endFile(); // pads to a block boundary
    bool finish();  // two zero blocks

    static bool encodeName(const std::string& path, std::string* name, std::string* prefix, std::string* err);

private:
    static void putDigits(char* to, int digits, std::uint64_t v);
    static void putOctal(char* field, int width, std::uint64_t v);
    // A whole block at `h`.
    static void fillHeader(char* h, const TarEntry& e, std::int64_t size, const std::string& name,
                           const std::string& prefix);

    bool put(const char* d, std::int64_t n) { return m_sink(d, n); }

    Sink m_sink;
    std::int64_t m_remaining = 0;
    std::int64_t m_total = 0;
};

} // namespace updraft::pkg
