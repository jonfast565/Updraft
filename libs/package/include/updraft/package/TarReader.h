// +--------------------------------------------------------------------------------------------------+
// | File:        TarReader.h                                                                         |
// | Description: Incremental ustar parser.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"
#include "updraft/package/Export.h"
#include "updraft/package/TarEntry.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace updraft::pkg
{

// Incremental ustar parser. Feed it decompressed bytes in any chunking.
class UPDRAFT_PACKAGE_EXPORT TarReader
{
public:
    struct Handler
    {
        // return false to abort with `error` set via the reader (see abort()).
        std::function<bool(const TarEntry& header)> onEntry;   // header only (data empty, size set)
        std::function<bool(const char*, std::int64_t)> onData; // file bytes
        std::function<bool()> onEntryEnd;
    };

    explicit TarReader(Handler h)
        : m_h(std::move(h))
    {}

    std::optional<base::Error> feed(const char* data, std::int64_t size);
    // Call when input ends. Error if the archive was cut off or has no end marker.
    std::optional<base::Error> finish();

    bool sawEnd() const { return m_end; }

    void abort(const std::string& why) { m_failure = base::Error(base::Error::Kind::Parse, why); }

private:
    static bool allZero(const char* b);
    static bool parseOctal(const char* p, int n, std::uint64_t* out);
    static std::string field(const char* p, int n);

    static const char* kindOf(char type);
    static std::optional<base::Error> readHeader(const char* b, TarEntry* entry);
    static std::optional<base::Error> checkRest(const char* data, std::int64_t size);

    std::optional<base::Error> block(const char* b);
    std::optional<base::Error> endEntry();
    // The next piece, as much of it as belongs together: `*taken` bytes.
    std::optional<base::Error> take(const char* data, std::int64_t size, std::int64_t* taken);
    std::optional<base::Error> takeData(const char* data, std::int64_t size, std::int64_t* taken);
    Handler m_h;
    std::string m_buf;
    std::int64_t m_dataLeft = 0;
    std::int64_t m_padLeft = 0;
    bool m_end = false;
    int m_zeroBlocks = 0;
    std::optional<base::Error> m_failure;
};

} // namespace updraft::pkg
