#pragma once
#include "updraft/package/Export.h"
#include "updraft/base/Result.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace updraft::pkg {

// Minimal POSIX ustar. Only what packages need: regular files and directories, names up to
// prefix(155)+name(100). Everything else is rejected by the reader (never silently skipped).
struct UPDRAFT_PACKAGE_EXPORT TarEntry {
    std::string path;       // forward slashes, no trailing slash
    char type = '0';        // '0' file, '5' directory (tests also use others to build hostile archives)
    int mode = 0644;
    std::string linkName;   // links only (tests)
    std::string data;       // regular files
    std::int64_t size = -1;      // if >= 0 and data is empty: header only, caller streams `size` bytes via writeData()
};

class UPDRAFT_PACKAGE_EXPORT TarWriter {
public:
    using Sink = std::function<bool(const char *, std::int64_t)>;
    explicit TarWriter(Sink sink) : m_sink(std::move(sink)) {}

    // Writes header (+ data when `e.data` is given). For streamed files use beginFile/writeData/endFile.
    bool addEntry(const TarEntry &e, std::string *err);
    bool beginFile(const std::string &path, std::int64_t size, int mode, std::string *err);
    bool writeData(const char *data, std::int64_t size);
    bool endFile();                       // pads to a block boundary
    bool finish();                        // two zero blocks

    static bool encodeName(const std::string &path, std::string *name, std::string *prefix, std::string *err);

private:
    bool put(const char *d, std::int64_t n) { return m_sink(d, n); }
    Sink m_sink;
    std::int64_t m_remaining = 0;
    std::int64_t m_total = 0;
};

// Incremental ustar parser. Feed it decompressed bytes in any chunking.
class UPDRAFT_PACKAGE_EXPORT TarReader {
public:
    struct Handler {
        // return false to abort with `error` set via the reader (see abort()).
        std::function<bool(const TarEntry &header)> onEntry;                 // header only (data empty, size set)
        std::function<bool(const char *, std::int64_t)> onData;                    // file bytes
        std::function<bool()> onEntryEnd;
    };
    explicit TarReader(Handler h) : m_h(std::move(h)) {}

    std::optional<base::Error> feed(const char *data, std::int64_t size);
    // Call when input ends. Error if the archive was cut off or has no end marker.
    std::optional<base::Error> finish();
    bool sawEnd() const { return m_end; }
    void abort(const std::string &why) { m_failure = base::Error(base::Error::Kind::Parse, why); }

private:
    std::optional<base::Error> block(const char *b);
    Handler m_h;
    std::string m_buf;
    std::int64_t m_dataLeft = 0;
    std::int64_t m_padLeft = 0;
    bool m_end = false;
    int m_zeroBlocks = 0;
    std::optional<base::Error> m_failure;
};

} // namespace updraft::pkg
