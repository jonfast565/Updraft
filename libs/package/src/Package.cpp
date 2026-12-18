#include "updraft/package/Package.h"

#include "updraft/core/FileModes.h"
#include "updraft/package/Tar.h"
#include "updraft/package/Zstd.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <algorithm>

namespace updraft::pkg {

namespace {

constexpr qint64 kMaxPackageJson = 64 * 1024;

Error parseErr(const QString &m) { return Error(Error::Kind::Parse, m); }

QFileDevice::Permissions permsFor(int mode, bool dir) { return permissionsFromMode(normalizedMode(mode, dir)); }

QByteArray packageJson(const PackageInfo &i)
{
    const QJsonObject o{{"format_version", i.formatVersion}, {"product", i.product}, {"version", i.version}, {"platform", i.platform}};
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

} // namespace

QString validateEntryPath(const QString &p)
{
    if (p.isEmpty()) return QStringLiteral("empty path");
    if (p.size() > 1024) return QStringLiteral("path is too long");
    if (p.startsWith(u'/')) return QStringLiteral("absolute path");
    if (p.contains(u'\\')) return QStringLiteral("backslash in path");
    if (p.size() >= 2 && p[1] == u':') return QStringLiteral("drive-letter path");
    for (const QChar c : p) if (c.unicode() < 0x20 || c.unicode() == 0x7f) return QStringLiteral("control character in path");
    for (const QString &part : p.split(u'/')) {
        if (part.isEmpty()) return QStringLiteral("empty path component");
        if (part == u"." || part == u"..") return QStringLiteral("'%1' path component").arg(part);
        if (part.contains(u':')) return QStringLiteral("':' in path component");
    }
    return {};
}

// ---------------------------------------------------------------- build
Result<bool> buildPackage(const QString &outPath, const PackageInfo &info, const QByteArray &installScript,
                          const QByteArray &uninstallScript, const QString &payloadDir, const BuildOptions &opt)
{
    struct Item { QString rel; QString abs; bool dir; qint64 size; int mode; };
    QList<Item> items;
    // absolute: QDir::relativeFilePath() returns a relative path unchanged, which would keep the payload folder in every name
    const QDir root(payloadDir.isEmpty() ? QString() : QFileInfo(payloadDir).absoluteFilePath());
    if (!payloadDir.isEmpty()) {
        if (!root.exists()) return Error(Error::Kind::Io, QStringLiteral("payload directory %1 does not exist").arg(payloadDir));
        QDirIterator it(root.absolutePath(), QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            const QFileInfo fi = it.fileInfo();
            const QString rel = root.relativeFilePath(fi.filePath());
            if (fi.isSymLink()) return Error(Error::Kind::Io, QStringLiteral("symlinks are not allowed in a payload: %1").arg(rel));
            if (!fi.isDir() && !fi.isFile()) return Error(Error::Kind::Io, QStringLiteral("not a regular file or directory: %1").arg(rel));
            if (const QString why = validateEntryPath(rel); !why.isEmpty())
                return Error(Error::Kind::Io, QStringLiteral("payload path '%1' is not allowed: %2").arg(rel, why));
            items.append({rel, fi.filePath(), fi.isDir(), fi.isDir() ? 0 : fi.size(), (fi.permissions() & QFileDevice::ExeOwner) ? 0755 : 0644});
        }
        std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.rel.toUtf8() < b.rel.toUtf8(); });
    }

    QSaveFile out(outPath);
    if (!out.open(QIODevice::WriteOnly)) return Error(Error::Kind::Io, QStringLiteral("cannot write %1: %2").arg(outPath, out.errorString()));
    ZstdCompressor z(opt.compressionLevel);
    bool sinkOk = true;
    const auto sink = [&](std::string_view b) { sinkOk = out.write(b.data(), qint64(b.size())) == qint64(b.size()); return sinkOk; };
    TarWriter tar([&](const char *d, qint64 n) { return z.write(std::string_view(d, size_t(n)), sink); });
    std::string err;
    const auto errText = [&](const char *fallback) { return err.empty() ? QString::fromUtf8(fallback) : QString::fromStdString(err); };

    auto addBlob = [&](const QString &name, const QByteArray &data) {
        TarEntry e;
        e.path = name.toStdString();
        e.data = data.toStdString();
        e.mode = 0644;
        if (data.isEmpty()) { e.size = -1; }
        return tar.addEntry(e, &err);
    };
    if (!addBlob(QStringLiteral("package.json"), packageJson(info)) || !addBlob(QStringLiteral("install.udsc"), installScript)
        || (!uninstallScript.isEmpty() && !addBlob(QStringLiteral("uninstall.udsc"), uninstallScript)))
        return Error(Error::Kind::Io, errText("cannot write package"));

    if (!items.isEmpty()) {
        TarEntry d;
        d.path = "payload";
        d.type = '5';
        d.mode = 0755;
        if (!tar.addEntry(d, &err)) return Error(Error::Kind::Io, errText("write failed"));
    }
    QByteArray buf(256 * 1024, Qt::Uninitialized);
    for (const Item &it : items) {
        const QString name = QStringLiteral("payload/") + it.rel;
        if (it.dir) {
            TarEntry d;
            d.path = name.toStdString();
            d.type = '5';
            d.mode = 0755;
            if (!tar.addEntry(d, &err)) return Error(Error::Kind::Io, errText("write failed"));
            continue;
        }
        QFile f(it.abs);
        if (!f.open(QIODevice::ReadOnly)) return Error(Error::Kind::Io, QStringLiteral("cannot read %1: %2").arg(it.abs, f.errorString()));
        if (!tar.beginFile(name.toStdString(), it.size, it.mode, &err)) return Error(Error::Kind::Io, errText("write failed"));
        qint64 left = it.size;
        while (left > 0) {
            const qint64 n = f.read(buf.data(), std::min<qint64>(buf.size(), left));
            if (n <= 0) return Error(Error::Kind::Io, QStringLiteral("%1 changed while the package was being built").arg(it.abs));
            if (!tar.writeData(buf.constData(), n)) return Error(Error::Kind::Io, QStringLiteral("write failed"));
            left -= n;
        }
        if (f.read(1).size() != 0) return Error(Error::Kind::Io, QStringLiteral("%1 changed while the package was being built").arg(it.abs));
        if (!tar.endFile()) return Error(Error::Kind::Io, QStringLiteral("internal error finishing %1").arg(name));
    }
    if (!tar.finish() || !z.finish(sink) || !sinkOk) return Error(Error::Kind::Io, QStringLiteral("cannot write %1").arg(outPath));
    if (!out.commit()) return Error(Error::Kind::Io, QStringLiteral("cannot finalize %1: %2").arg(outPath, out.errorString()));
    return true;
}

// ---------------------------------------------------------------- read
namespace {

// One pass over the archive; `dest` empty = listing only.
Result<PackageContents> scan(const QString &path, const QString &dest, const PackageLimits &lim, const ByteProgress &progress = {})
{
    PackageContents res;
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) return Error(Error::Kind::Io, QStringLiteral("cannot open %1: %2").arg(path, in.errorString()));

    const bool extract = !dest.isEmpty();
    if (extract) {
        const QFileInfo di(dest);
        if (di.exists() && (!di.isDir() || !QDir(dest).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)))
            return Error(Error::Kind::Io, QStringLiteral("extraction target %1 must be an empty directory").arg(dest));
        if (!QDir().mkpath(dest)) return Error(Error::Kind::Io, QStringLiteral("cannot create %1").arg(dest));
    }
    const QString payloadRoot = dest + QStringLiteral("/payload");

    int entryCount = 0;
    qint64 declared = 0, produced = 0;
    bool first = true, haveInstall = false, haveUninstall = false, havePayloadDir = false;
    QSet<QString> seen;
    QByteArray pkgJson;
    enum class Target { None, PackageJson, Install, Uninstall, PayloadFile, Skip } target = Target::None;
    QFile outFile;
    PackageEntry curEntry;
    QString failure;

    auto fail = [&](const QString &m) { failure = m; return false; };

    TarReader::Handler h;
    h.onEntry = [&](const TarEntry &te) {
        struct { QString path; char type; std::int64_t size; int mode; } e{QString::fromStdString(te.path), te.type, te.size, te.mode};
        if (++entryCount > lim.maxEntries) return fail(QStringLiteral("package has too many entries"));
        if (const QString why = validateEntryPath(e.path); !why.isEmpty()) return fail(QStringLiteral("unsafe path '%1' in package: %2").arg(e.path, why));
        const QString key = e.path.toLower();
        if (seen.contains(key)) return fail(QStringLiteral("duplicate entry '%1' in package").arg(e.path));
        seen.insert(key);
        if (first) {
            if (e.path != u"package.json" || e.type != '0') return fail(QStringLiteral("package.json must be the first entry"));
            if (e.size > kMaxPackageJson) return fail(QStringLiteral("package.json is too large"));
            target = Target::PackageJson;
            first = false;
            return true;
        }
        declared += e.size;
        if (declared > lim.maxTotalBytes) return fail(QStringLiteral("package contents exceed the %1 byte limit").arg(lim.maxTotalBytes));
        if (e.path == u"install.udsc" || e.path == u"uninstall.udsc") {
            if (e.type != '0') return fail(QStringLiteral("%1 must be a file").arg(e.path));
            if (e.size > lim.maxScriptBytes) return fail(QStringLiteral("%1 is too large").arg(e.path));
            bool &flag = e.path == u"install.udsc" ? haveInstall : haveUninstall;
            flag = true;
            target = e.path == u"install.udsc" ? Target::Install : Target::Uninstall;
            return true;
        }
        if (e.path == u"payload") {
            if (e.type != '5') return fail(QStringLiteral("'payload' must be a directory"));
            havePayloadDir = true;
            target = Target::Skip;
            return true;
        }
        if (!e.path.startsWith(QStringLiteral("payload/"))) return fail(QStringLiteral("unexpected entry '%1' in package").arg(e.path));
        const QString rel = e.path.mid(8);
        curEntry = {rel, e.size, e.mode, e.type == '5'};
        res.listing.entries << curEntry;
        if (e.type == '0') res.listing.payloadBytes += e.size;
        if (!extract) { target = Target::Skip; return true; }
        const QString abs = payloadRoot + u'/' + rel;
        if (e.type == '5') {
            if (!QDir().mkpath(abs)) return fail(QStringLiteral("cannot create directory '%1' (conflicts with another entry?)").arg(rel));
            QFile::setPermissions(abs, permsFor(0755, true));
            target = Target::Skip;
            return true;
        }
        if (!QDir().mkpath(QFileInfo(abs).absolutePath())) return fail(QStringLiteral("cannot create parent of '%1' (conflicts with another entry?)").arg(rel));
        outFile.setFileName(abs);
        if (!outFile.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return fail(QStringLiteral("cannot create '%1': %2").arg(rel, outFile.errorString()));
        target = Target::PayloadFile;
        return true;
    };
    const qint64 inSize = in.size();
    qint64 lastReport = -1;
    h.onData = [&](const char *d, qint64 n) {
        if (progress && (lastReport < 0 || in.pos() - lastReport >= (256 << 10))) { lastReport = in.pos(); progress(lastReport, inSize); }
        switch (target) {
        case Target::PackageJson: pkgJson.append(d, n); return true;
        case Target::Install: res.installScript.append(d, n); return true;
        case Target::Uninstall: res.uninstallScript.append(d, n); return true;
        case Target::PayloadFile:
            if (outFile.write(d, n) != n) return fail(QStringLiteral("write failed (disk full?)"));
            return true;
        default: return true;
        }
    };
    h.onEntryEnd = [&]() {
        if (target == Target::PackageJson) {
            QJsonParseError pe;
            const QJsonObject o = QJsonDocument::fromJson(pkgJson, &pe).object();
            if (pe.error != QJsonParseError::NoError || o.isEmpty()) return fail(QStringLiteral("package.json is not valid JSON"));
            const int fv = o.value(u"format_version").toInt(0);
            if (fv < 1) return fail(QStringLiteral("package.json has no valid format_version"));
            if (fv > 1) return fail(QStringLiteral("this package uses format version %1; update Updraft to install it").arg(fv));
            res.listing.info = {fv, o.value(u"product").toString(), o.value(u"version").toString(), o.value(u"platform").toString()};
            if (res.listing.info.product.isEmpty() || res.listing.info.version.isEmpty() || res.listing.info.platform.isEmpty())
                return fail(QStringLiteral("package.json is missing product, version or platform"));
        } else if (target == Target::PayloadFile) {
            const QString p = outFile.fileName();
            outFile.close();
            QFile::setPermissions(p, permsFor(curEntry.mode, false));
        }
        target = Target::None;
        return true;
    };

    TarReader tar(h);
    ZstdDecompressor z;
    QByteArray chunk(256 * 1024, Qt::Uninitialized);
    const qint64 hardCap = lim.maxTotalBytes + qint64(lim.maxEntries) * 1024 + (1 << 20); // data + headers/padding
    std::optional<Error> err;
    while (!in.atEnd()) {
        const qint64 n = in.read(chunk.data(), chunk.size());
        if (n < 0) return Error(Error::Kind::Io, QStringLiteral("read error on %1").arg(path));
        const auto zerr = z.feed(std::string_view(chunk.constData(), size_t(n)), [&](std::string_view part) {
            const char *d = part.data();
            const qint64 m = qint64(part.size());
            produced += m;
            if (produced > hardCap) { failure = QStringLiteral("package expands beyond the allowed size (decompression bomb?)"); return false; }
            const auto te = tar.feed(d, m);
            if (te) { if (failure.isEmpty()) failure = QString::fromStdString(te->message); return false; }
            return true;
        });
        if (zerr) err = Error(*zerr);
        if (err || !failure.isEmpty()) break;
    }
    if (outFile.isOpen()) outFile.close();
    if (!failure.isEmpty()) return parseErr(failure);
    if (err) return *err;
    if (z.midFrame() || !z.finished()) return parseErr(QStringLiteral("package is truncated"));
    if (const auto te = tar.finish()) return Error(*te);
    if (first) return parseErr(QStringLiteral("package is empty"));
    if (!haveInstall) return parseErr(QStringLiteral("package has no install.udsc"));
    res.listing.hasUninstallScript = haveUninstall;
    Q_UNUSED(havePayloadDir);
    res.payloadDir = extract ? payloadRoot : QString();
    if (extract) QDir().mkpath(payloadRoot);   // packages without a payload still get an (empty) directory
    return res;
}

} // namespace

Result<PackageListing> inspectPackage(const QString &path, const PackageLimits &limits)
{
    auto r = scan(path, {}, limits);
    if (!r) return r.error();
    return r->listing;
}

Result<PackageContents> extractPackage(const QString &path, const QString &destDir, const PackageLimits &limits, const ByteProgress &progress)
{
    if (destDir.isEmpty()) return Error(Error::Kind::Io, QStringLiteral("no destination directory"));
    // Precondition checked here, before anything can be cleaned up: never touch a directory we did not start empty.
    const QFileInfo di(destDir);
    if (di.exists() && (!di.isDir() || !QDir(destDir).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)))
        return Error(Error::Kind::Io, QStringLiteral("extraction target %1 must be an empty directory").arg(destDir));
    const bool preExisting = di.exists();
    auto r = scan(path, destDir, limits, progress);
    if (r && progress) progress(QFileInfo(path).size(), QFileInfo(path).size());
    if (!r) {
        // never leave a half-extracted tree behind (a pre-existing empty directory stays, emptied again)
        if (preExisting) {
            const QDir d(destDir);
            for (const QString &n : d.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
                const QString full = destDir + u'/' + n;
                if (QFileInfo(full).isDir() && !QFileInfo(full).isSymLink()) QDir(full).removeRecursively(); else QFile::remove(full);
            }
        } else {
            QDir(destDir).removeRecursively();
        }
        return r.error();
    }
    return r;
}

} // namespace updraft::pkg
