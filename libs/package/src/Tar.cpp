#include "updraft/package/Tar.h"

#include <cstring>
#include <limits>

namespace updraft::pkg {

namespace {
constexpr int kBlock = 512;

void putOctal(char *dst, int width, quint64 v)
{
    // width includes the trailing NUL
    QByteArray s = QByteArray::number(v, 8).rightJustified(width - 1, '0');
    memcpy(dst, s.constData(), size_t(width - 1));
    dst[width - 1] = '\0';
}

quint64 sumHeader(const char *h)
{
    quint64 s = 0;
    for (int i = 0; i < kBlock; ++i) s += (i >= 148 && i < 156) ? ' ' : static_cast<unsigned char>(h[i]);
    return s;
}

bool allZero(const char *b)
{
    for (int i = 0; i < kBlock; ++i) if (b[i]) return false;
    return true;
}

// Strict octal: digits (with optional leading spaces and trailing NUL/space). Returns false on anything else
// (base-256 extensions and negative numbers are refused).
bool parseOctal(const char *p, int n, quint64 *out)
{
    int i = 0;
    while (i < n && p[i] == ' ') ++i;
    quint64 v = 0;
    int digits = 0;
    for (; i < n && p[i] >= '0' && p[i] <= '7'; ++i, ++digits) {
        if (v > (std::numeric_limits<quint64>::max() >> 3)) return false;
        v = (v << 3) | quint64(p[i] - '0');
    }
    if (digits == 0) return false;
    for (; i < n; ++i) if (p[i] != '\0' && p[i] != ' ') return false;
    *out = v;
    return true;
}

QString field(const char *p, int n)
{
    int len = 0;
    while (len < n && p[len]) ++len;
    return QString::fromUtf8(p, len);
}
} // namespace

bool TarWriter::encodeName(const QString &path, QByteArray *name, QByteArray *prefix, QString *err)
{
    const QByteArray full = path.toUtf8();
    if (full.size() <= 100) { *name = full; prefix->clear(); return true; }
    for (int i = int(full.size()) - 1; i > 0; --i) {
        if (full[i] != '/') continue;
        const QByteArray pre = full.left(i), nm = full.mid(i + 1);
        if (pre.size() <= 155 && nm.size() <= 100 && !nm.isEmpty()) { *name = nm; *prefix = pre; return true; }
    }
    if (err) *err = QStringLiteral("path too long for the package format (max 100 bytes for the name, 155 for the directory): %1").arg(path);
    return false;
}

bool TarWriter::addEntry(const TarEntry &e, QString *err)
{
    const bool streamed = e.size >= 0 && e.data.isEmpty();
    const qint64 size = e.type == '0' ? (streamed ? e.size : e.data.size()) : 0;
    char h[kBlock];
    memset(h, 0, sizeof h);
    QByteArray name, prefix;
    QString path = e.path;
    if (e.type == '5' && !path.endsWith(u'/')) path += u'/';
    if (!encodeName(path, &name, &prefix, err)) return false;
    memcpy(h, name.constData(), size_t(name.size()));
    putOctal(h + 100, 8, quint64(e.mode & 07777));
    putOctal(h + 108, 8, 0);
    putOctal(h + 116, 8, 0);
    putOctal(h + 124, 12, quint64(size));
    putOctal(h + 136, 12, 0);                 // fixed mtime: deterministic output
    h[156] = e.type;
    const QByteArray ln = e.linkName.toUtf8();
    memcpy(h + 157, ln.constData(), size_t(std::min<qsizetype>(ln.size(), 100)));
    memcpy(h + 257, "ustar", 5);              // magic "ustar\0"
    h[262] = '\0';
    h[263] = '0'; h[264] = '0';
    memcpy(h + 345, prefix.constData(), size_t(prefix.size()));
    const quint64 sum = sumHeader(h);
    QByteArray s = QByteArray::number(sum, 8).rightJustified(6, '0');
    memcpy(h + 148, s.constData(), 6);
    h[154] = '\0';
    h[155] = ' ';
    if (!put(h, kBlock)) { if (err) *err = QStringLiteral("write failed"); return false; }
    if (streamed) { m_remaining = size; m_total = size; return true; }
    if (size > 0) {
        if (!put(e.data.constData(), size)) { if (err) *err = QStringLiteral("write failed"); return false; }
        const int pad = int((kBlock - size % kBlock) % kBlock);
        static const char zeros[kBlock] = {0};
        if (pad && !put(zeros, pad)) { if (err) *err = QStringLiteral("write failed"); return false; }
    }
    return true;
}

bool TarWriter::beginFile(const QString &path, qint64 size, int mode, QString *err)
{
    TarEntry e;
    e.path = path;
    e.mode = mode;
    e.size = size;
    if (size == 0) { e.size = -1; return addEntry(e, err); }
    return addEntry(e, err);
}

bool TarWriter::writeData(const char *data, qint64 size)
{
    if (size > m_remaining) return false;
    m_remaining -= size;
    return put(data, size);
}

bool TarWriter::endFile()
{
    if (m_remaining != 0) return false;
    const int pad = int((kBlock - m_total % kBlock) % kBlock);
    static const char zeros[kBlock] = {0};
    m_total = 0;
    return pad == 0 || put(zeros, pad);
}

bool TarWriter::finish()
{
    static const char zeros[kBlock * 2] = {0};
    return put(zeros, sizeof zeros);
}

std::optional<Error> TarReader::block(const char *b)
{
    if (allZero(b)) {
        if (++m_zeroBlocks >= 2) m_end = true;
        return std::nullopt;
    }
    if (m_zeroBlocks == 1) return Error(Error::Kind::Parse, QStringLiteral("corrupt archive: a lone zero block"));
    m_zeroBlocks = 0;

    quint64 stored = 0;
    if (!parseOctal(b + 148, 8, &stored) || stored != sumHeader(b)) return Error(Error::Kind::Parse, QStringLiteral("corrupt archive: bad header checksum"));
    if (memcmp(b + 257, "ustar", 5) != 0) return Error(Error::Kind::Parse, QStringLiteral("unsupported archive format (not POSIX ustar)"));

    TarEntry e;
    e.type = b[156] == '\0' ? '0' : b[156];
    const QString name = field(b, 100), prefix = field(b + 345, 155);
    e.path = prefix.isEmpty() ? name : prefix + u'/' + name;
    if (e.path.endsWith(u'/')) e.path.chop(1);
    quint64 mode = 0, size = 0;
    if (!parseOctal(b + 100, 8, &mode)) return Error(Error::Kind::Parse, QStringLiteral("corrupt archive: bad mode field"));
    if (!parseOctal(b + 124, 12, &size)) return Error(Error::Kind::Parse, QStringLiteral("corrupt archive: bad size field (large-file extensions are not supported)"));
    e.mode = int(mode & 07777);
    e.linkName = field(b + 157, 100);
    if (e.type != '0' && e.type != '5') {
        const char t = e.type;
        const QString kind = t == '1' ? "hard link" : t == '2' ? "symbolic link" : (t == 'x' || t == 'g') ? "pax extended header"
                           : (t == 'L' || t == 'K') ? "GNU long-name extension" : (t == '3' || t == '4') ? "device node" : t == '6' ? "FIFO" : "special";
        return Error(Error::Kind::Parse, QStringLiteral("unsupported archive entry '%1' (%2)").arg(e.path, kind));
    }
    if (e.type == '5') size = 0;
    if (size > quint64(std::numeric_limits<qint64>::max() / 2)) return Error(Error::Kind::Parse, QStringLiteral("corrupt archive: absurd entry size"));
    e.size = qint64(size);
    if (m_h.onEntry && !m_h.onEntry(e)) return m_failure.value_or(Error(Error::Kind::Parse, QStringLiteral("entry rejected")));
    m_dataLeft = e.size;
    m_padLeft = e.size ? (kBlock - e.size % kBlock) % kBlock : 0;
    if (m_dataLeft == 0 && m_h.onEntryEnd && !m_h.onEntryEnd()) return m_failure.value_or(Error(Error::Kind::Parse, QStringLiteral("entry rejected")));
    return std::nullopt;
}

std::optional<Error> TarReader::feed(const char *data, qint64 size)
{
    if (m_failure) return m_failure;
    qint64 pos = 0;
    while (pos < size) {
        if (m_end) {
            // Anything after the end marker must be zero padding (compressors/tar tools pad to 10 KiB).
            for (; pos < size; ++pos) if (data[pos]) return Error(Error::Kind::Parse, QStringLiteral("unexpected data after the end of the archive"));
            break;
        }
        if (m_dataLeft > 0) {
            const qint64 n = std::min(m_dataLeft, size - pos);
            if (m_h.onData && !m_h.onData(data + pos, n)) return m_failure.value_or(Error(Error::Kind::Parse, QStringLiteral("entry data rejected")));
            m_dataLeft -= n;
            pos += n;
            if (m_dataLeft == 0 && m_padLeft == 0 && m_h.onEntryEnd && !m_h.onEntryEnd()) return m_failure.value_or(Error(Error::Kind::Parse, QStringLiteral("entry rejected")));
            continue;
        }
        if (m_padLeft > 0) {
            const qint64 n = std::min(m_padLeft, size - pos);
            m_padLeft -= n;
            pos += n;
            if (m_padLeft == 0 && m_h.onEntryEnd && !m_h.onEntryEnd()) return m_failure.value_or(Error(Error::Kind::Parse, QStringLiteral("entry rejected")));
            continue;
        }
        const qint64 need = kBlock - m_buf.size();
        const qint64 n = std::min(need, size - pos);
        m_buf.append(data + pos, n);
        pos += n;
        if (m_buf.size() == kBlock) {
            const auto err = block(m_buf.constData());
            m_buf.clear();
            if (err) { m_failure = err; return err; }
        }
    }
    return std::nullopt;
}

std::optional<Error> TarReader::finish()
{
    if (m_failure) return m_failure;
    if (m_dataLeft > 0 || m_padLeft > 0 || !m_buf.isEmpty()) return Error(Error::Kind::Parse, QStringLiteral("archive is truncated"));
    if (!m_end) return Error(Error::Kind::Parse, QStringLiteral("archive is truncated (missing end marker)"));
    return std::nullopt;
}

} // namespace updraft::pkg
