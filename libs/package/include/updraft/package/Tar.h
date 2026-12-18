#pragma once
#include "updraft/package/Export.h"
#include "updraft/core/Result.h"

#include <QByteArray>
#include <QString>
#include <functional>

namespace updraft::pkg {

// Minimal POSIX ustar. Only what packages need: regular files and directories, names up to
// prefix(155)+name(100). Everything else is rejected by the reader (never silently skipped).
struct UPDRAFT_PACKAGE_EXPORT TarEntry {
    QString path;           // forward slashes, no trailing slash
    char type = '0';        // '0' file, '5' directory (tests also use others to build hostile archives)
    int mode = 0644;
    QString linkName;       // links only (tests)
    QByteArray data;        // regular files
    qint64 size = -1;       // if >= 0 and data is empty: header only, caller streams `size` bytes via writeData()
};

class UPDRAFT_PACKAGE_EXPORT TarWriter {
public:
    using Sink = std::function<bool(const char *, qint64)>;
    explicit TarWriter(Sink sink) : m_sink(std::move(sink)) {}

    // Writes header (+ data when `e.data` is given). For streamed files use beginFile/writeData/endFile.
    bool addEntry(const TarEntry &e, QString *err);
    bool beginFile(const QString &path, qint64 size, int mode, QString *err);
    bool writeData(const char *data, qint64 size);
    bool endFile();                       // pads to a block boundary
    bool finish();                        // two zero blocks

    static bool encodeName(const QString &path, QByteArray *name, QByteArray *prefix, QString *err);

private:
    bool put(const char *d, qint64 n) { return m_sink(d, n); }
    Sink m_sink;
    qint64 m_remaining = 0;
    qint64 m_total = 0;
};

// Incremental ustar parser. Feed it decompressed bytes in any chunking.
class UPDRAFT_PACKAGE_EXPORT TarReader {
public:
    struct Handler {
        // return false to abort with `error` set via the reader (see abort()).
        std::function<bool(const TarEntry &header)> onEntry;                 // header only (data empty, size set)
        std::function<bool(const char *, qint64)> onData;                    // file bytes
        std::function<bool()> onEntryEnd;
    };
    explicit TarReader(Handler h) : m_h(std::move(h)) {}

    std::optional<Error> feed(const char *data, qint64 size);
    // Call when input ends. Error if the archive was cut off or has no end marker.
    std::optional<Error> finish();
    bool sawEnd() const { return m_end; }
    void abort(const QString &why) { m_failure = Error(Error::Kind::Parse, why); }

private:
    std::optional<Error> block(const char *b);
    Handler m_h;
    QByteArray m_buf;
    qint64 m_dataLeft = 0;
    qint64 m_padLeft = 0;
    bool m_end = false;
    int m_zeroBlocks = 0;
    std::optional<Error> m_failure;
};

} // namespace updraft::pkg
