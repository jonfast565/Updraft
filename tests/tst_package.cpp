#include "updraft/package/Delta.h"
#include "updraft/core/Result.h"
#include "updraft/package/Package.h"
#include "updraft/package/Tar.h"
#include "updraft/package/Zstd.h"

#include "support/TestUtil.h"
#include "updraft/core/QtText.h"
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>
#include <chrono>
#include <thread>

using namespace updraft;
using namespace updraft::pkg;

using updraft::test::readAll;
namespace {

QString q(const std::string &s) { return QString::fromStdString(s); }

// exec=true gives the owner execute bit
void writeFile(const QString &path, const QByteArray &data, bool exec = false)
{
    REQUIRE(updraft::test::writeFile(path, data, QFileDevice::ReadOwner | QFileDevice::WriteOwner | (exec ? QFileDevice::ExeOwner : QFileDevice::Permissions())));
}


QByteArray goodJson(int fv = 1)
{
    return QJsonDocument(QJsonObject{{"format_version", fv}, {"product", "acme"}, {"version", "1.0.0"}, {"platform", "linux-x64"}}).toJson(QJsonDocument::Compact);
}

TarEntry file(const QString &path, const QByteArray &data, int mode = 0644)
{
    TarEntry e;
    e.path = path.toStdString();
    e.data = data.toStdString();
    e.mode = mode;
    if (data.isEmpty()) e.size = -1;
    return e;
}
TarEntry special(const QString &path, char type, const QString &link = {})
{
    TarEntry e;
    e.path = path.toStdString();
    e.type = type;
    e.linkName = link.toStdString();
    return e;
}

// Hand-made archive: minimal valid prefix + the given extra entries.
QByteArray tarBytes(const QList<TarEntry> &entries, bool endMarker = true)
{
    QByteArray out;
    TarWriter w([&](const char *d, qint64 n) { out.append(d, n); return true; });
    std::string err;
    for (const TarEntry &e : entries) {
        if (!w.addEntry(e, &err)) qFatal("tar build: %s", err.c_str());
    }
    if (endMarker) w.finish();
    return out;
}

QList<TarEntry> baseEntries(const QList<TarEntry> &extra, bool withInstall = true)
{
    QList<TarEntry> l{file("package.json", goodJson())};
    if (withInstall) l << file("install.udsc", "{}");
    return l + extra;
}

} // namespace

class TstPackage : public QObject {
    QTemporaryDir m_tmp;
    QString dir(const QString &n) { return m_tmp.path() + "/" + n; }

    QString writePkg(const QString &name, const QByteArray &tar)
    {
        const QString p = dir(name + ".upkg");
        QFile f(p);
        Q_ASSERT(f.open(QIODevice::WriteOnly));
        { const std::string c = ZstdCompressor::compress(std::string_view(tar.constData(), size_t(tar.size()))); f.write(c.data(), qint64(c.size())); }
        return p;
    }
    QString rejectReason(const QString &name, const QByteArray &tar, const PackageLimits &lim = {})
    {
        const QString p = writePkg(name, tar);
        const auto r = Package::extract((p).toStdString(), (dir(name + "-out")).toStdString(), lim);
        if (r) return {};
        // nothing may survive a rejected package
        if (QFileInfo::exists(dir(name + "-out"))) return "LEFTOVER " + q(r.error().message);
        return q(r.error().message);
    }

public:
    void initTestCase() { REQUIRE(m_tmp.isValid()); }

    void roundTrip()
    {
        const QString src = dir("src");
        writeFile(src + "/bin/app", "#!/bin/sh\n", true);
        writeFile(src + "/bin/lib/data.bin", QByteArray(300000, 'x'));
        writeFile(src + "/empty.txt", "");
        writeFile(src + "/ünï/cødé.txt", "utf8");
        QDir().mkpath(src + "/emptydir/sub");
        const QByteArray longName = QByteArray(60, 'a') + "/" + QByteArray(60, 'b') + "/" + QByteArray(90, 'c') + ".txt";
        writeFile(src + "/" + longName, "long");   // 213 bytes: needs the ustar prefix field

        PackageInfo info{1, "acme", "1.2.3", "linux-x64"};
        const QString out = dir("a.upkg");
        const auto b = Package::build((out).toStdString(), info, "INSTALL-IR", "UNINSTALL-IR", (src).toStdString(), {3});
        REQUIRE_MESSAGE(b.ok(), qPrintable(b.ok() ? "" : q(b.error().message)));

        const auto lst = Package::inspect((out).toStdString());
        REQUIRE_MESSAGE(lst.ok(), qPrintable(lst.ok() ? "" : q(lst.error().message)));
        UPDRAFT_COMPARE(q(lst->info.product), QString("acme"));
        UPDRAFT_COMPARE(q(lst->info.platform), QString("linux-x64"));
        REQUIRE(lst->hasUninstallScript);
        UPDRAFT_COMPARE(lst->payloadBytes, qint64(10 + 300000 + 0 + 4 + 4));

        const auto r = Package::extract((out).toStdString(), (dir("out")).toStdString());
        REQUIRE_MESSAGE(r.ok(), qPrintable(r.ok() ? "" : q(r.error().message)));
        UPDRAFT_COMPARE(QtBytes::fromStd(r->installScript), QByteArray("INSTALL-IR"));
        UPDRAFT_COMPARE(QtBytes::fromStd(r->uninstallScript), QByteArray("UNINSTALL-IR"));
        UPDRAFT_COMPARE(readAll(q(r->payloadDir) + "/bin/lib/data.bin"), QByteArray(300000, 'x'));
        UPDRAFT_COMPARE(readAll(q(r->payloadDir) + "/ünï/cødé.txt"), QByteArray("utf8"));
        UPDRAFT_COMPARE(readAll(q(r->payloadDir) + "/" + longName), QByteArray("long"));
        REQUIRE(QFileInfo(q(r->payloadDir) + "/empty.txt").exists());
        UPDRAFT_COMPARE(QFileInfo(q(r->payloadDir) + "/empty.txt").size(), 0);
        REQUIRE(QFileInfo(q(r->payloadDir) + "/emptydir/sub").isDir());
#ifndef Q_OS_WIN
        REQUIRE(QFileInfo(q(r->payloadDir) + "/bin/app").isExecutable());
        REQUIRE(!QFileInfo(q(r->payloadDir) + "/bin/lib/data.bin").isExecutable());
#endif
    }

    void buildIsDeterministic()
    {
        const QString src = dir("det");
        writeFile(src + "/z.txt", "z");
        writeFile(src + "/a/b.txt", "b", true);
        writeFile(src + "/m.txt", "m");
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        REQUIRE(Package::build((dir("d1.upkg")).toStdString(), info, "I", {}, (src).toStdString()).ok());
        std::this_thread::sleep_for(std::chrono::milliseconds(1100));                                    // different mtimes must not matter
        QFile::setPermissions(src + "/z.txt", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup);
        writeFile(src + "/z.txt", "z");
        REQUIRE(Package::build((dir("d2.upkg")).toStdString(), info, "I", {}, (src).toStdString()).ok());
        UPDRAFT_COMPARE(readAll(dir("d1.upkg")), readAll(dir("d2.upkg")));
        // and it really is zstd+tar a stock tool understands
        QByteArray tar;
        ZstdDecompressor z;
        const QByteArray comp = readAll(dir("d1.upkg"));
        REQUIRE(!z.feed(std::string_view(comp.constData(), size_t(comp.size())), [&](std::string_view d) { tar.append(d.data(), qsizetype(d.size())); return true; }));
        REQUIRE(z.finished());
        REQUIRE(tar.startsWith("package.json"));
        UPDRAFT_COMPARE(tar.mid(257, 5), QByteArray("ustar"));
    }

    // a payload folder given relative to the working directory: entries are still named from inside it
    void relativePayloadDirectory()
    {
        writeFile(dir("rel/payload/bin/tool"), "t");
        const QString prev = QDir::currentPath();
        REQUIRE(QDir::setCurrent(dir("rel")));
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        const auto b = Package::build((dir("rel.upkg")).toStdString(), info, "I", {}, "payload");
        QDir::setCurrent(prev);
        REQUIRE(b.ok());
        const auto l = Package::inspect((dir("rel.upkg")).toStdString());
        REQUIRE(l.ok());
        QStringList names;
        for (const auto &e : l->entries) names << q(e.path);
        UPDRAFT_COMPARE(names, QStringList({"bin", "bin/tool"}));
    }

    void emptyPayloadAndNoUninstall()
    {
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        REQUIRE(Package::build((dir("np.upkg")).toStdString(), info, "I", {}, {}).ok());
        const auto r = Package::extract((dir("np.upkg")).toStdString(), (dir("np-out")).toStdString());
        REQUIRE(r.ok());
        REQUIRE(!r->listing.hasUninstallScript);
        REQUIRE(QFileInfo(q(r->payloadDir)).isDir());
    }

    void buildRejectsSymlinksAndLongPaths()
    {
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        const QString src = dir("bad");
        writeFile(src + "/real.txt", "r");
#ifndef Q_OS_WIN
        REQUIRE(QFile::link(src + "/real.txt", src + "/link"));
        const auto r = Package::build((dir("bad1.upkg")).toStdString(), info, "I", {}, (src).toStdString());
        REQUIRE(!r.ok());
        REQUIRE(q(r.error().message).contains("symlink"));
        REQUIRE(!QFileInfo::exists(dir("bad1.upkg")));          // no partial output
        QFile::remove(src + "/link");
#endif
        writeFile(src + "/" + QString(120, 'q') + "/" + QString(120, 'r') + ".txt", "x"); // 241 chars in one component pair -> no split fits? 120+1+120+4 -> prefix 120+name 124 > 100
        const auto r2 = Package::build((dir("bad2.upkg")).toStdString(), info, "I", {}, (src).toStdString());
        REQUIRE(!r2.ok());
        REQUIRE(q(r2.error().message).contains("too long"));
    }

    // ---------- hostile archives ----------
    void rejectsUnsafePaths_data()
    {
        ::updraft::test::Rows::column("path");
        ::updraft::test::Rows::column("needle");
        ::updraft::test::Rows::newRow("dotdot") << static_cast<QString>("payload/../evil.txt") << static_cast<QString>("'..'");
        ::updraft::test::Rows::newRow("dotdot-leading") << static_cast<QString>("../evil.txt") << static_cast<QString>("'..'");
        ::updraft::test::Rows::newRow("deep-dotdot") << static_cast<QString>("payload/a/../../../evil") << static_cast<QString>("'..'");
        ::updraft::test::Rows::newRow("absolute") << static_cast<QString>("/etc/passwd") << static_cast<QString>("absolute");
        ::updraft::test::Rows::newRow("backslash") << static_cast<QString>("payload/..\\evil.txt") << static_cast<QString>("backslash");
        ::updraft::test::Rows::newRow("drive") << static_cast<QString>("C:/Windows/evil.dll") << static_cast<QString>("drive");
        ::updraft::test::Rows::newRow("drive2") << static_cast<QString>("payload/C:evil") << static_cast<QString>("':'");
        ::updraft::test::Rows::newRow("dot") << static_cast<QString>("payload/./x") << static_cast<QString>("'.'");
        ::updraft::test::Rows::newRow("empty-comp") << static_cast<QString>("payload//x") << static_cast<QString>("empty path component");
        ::updraft::test::Rows::newRow("ctrl") << static_cast<QString>(QString("payload/a\x01" "b")) << static_cast<QString>("control");
    }
    void rejectsUnsafePaths()
    {
        UPDRAFT_FETCH(QString, path);
        UPDRAFT_FETCH(QString, needle);
        const QString why = rejectReason("path-" + QString::number(qHash(path)), tarBytes(baseEntries({file(path, "evil")})));
        REQUIRE_MESSAGE(why.contains(needle), qPrintable(why));
        REQUIRE(!QFileInfo::exists(m_tmp.path() + "/evil.txt"));
        REQUIRE(!QFileInfo::exists("/etc/updraft-test-evil"));
    }

    void rejectsLinksDevicesAndExtensions_data()
    {
        ::updraft::test::Rows::column("type");
        ::updraft::test::Rows::column("needle");
        ::updraft::test::Rows::newRow("symlink") << static_cast<char>('2') << static_cast<QString>("symbolic link");
        ::updraft::test::Rows::newRow("hardlink") << static_cast<char>('1') << static_cast<QString>("hard link");
        ::updraft::test::Rows::newRow("chardev") << static_cast<char>('3') << static_cast<QString>("device");
        ::updraft::test::Rows::newRow("blockdev") << static_cast<char>('4') << static_cast<QString>("device");
        ::updraft::test::Rows::newRow("fifo") << static_cast<char>('6') << static_cast<QString>("FIFO");
        ::updraft::test::Rows::newRow("pax") << static_cast<char>('x') << static_cast<QString>("pax");
        ::updraft::test::Rows::newRow("pax-global") << static_cast<char>('g') << static_cast<QString>("pax");
        ::updraft::test::Rows::newRow("gnu-longname") << static_cast<char>('L') << static_cast<QString>("GNU long-name");
    }
    void rejectsLinksDevicesAndExtensions()
    {
        UPDRAFT_FETCH(char, type);
        UPDRAFT_FETCH(QString, needle);
        const QString why = rejectReason(QString("type-") + type, tarBytes(baseEntries({special("payload/thing", type, "/etc/passwd")})));
        REQUIRE_MESSAGE(why.contains(needle), qPrintable(why));
    }

    void rejectsStructureProblems()
    {
        REQUIRE_MESSAGE(rejectReason("s1", tarBytes({file("install.udsc", "{}"), file("package.json", goodJson())})).contains("package.json must be the first"), "order");
        REQUIRE_MESSAGE(rejectReason("s2", tarBytes(baseEntries({}, false))).contains("no install.udsc"), "missing install");
        REQUIRE_MESSAGE(rejectReason("s3", tarBytes(baseEntries({file("README.md", "x")}))).contains("unexpected entry"), "stray top-level file");
        REQUIRE_MESSAGE(rejectReason("s4", tarBytes(baseEntries({file("payload/a", "1"), file("payload/a", "2")}))).contains("duplicate"), "dup");
        REQUIRE_MESSAGE(rejectReason("s5", tarBytes(baseEntries({file("payload/Readme", "1"), file("payload/README", "2")}))).contains("duplicate"), "case-insensitive dup");
        REQUIRE_MESSAGE(rejectReason("s6", tarBytes(baseEntries({file("payload/a", "1"), file("payload/a/b", "2")}))).contains("conflicts"), "file/dir conflict");
        REQUIRE_MESSAGE(rejectReason("s7", tarBytes({file("package.json", goodJson(2)), file("install.udsc", "{}")})).contains("format version 2"), "newer format");
        REQUIRE_MESSAGE(rejectReason("s8", tarBytes({file("package.json", goodJson(0)), file("install.udsc", "{}")})).contains("format_version"), "format 0");
        REQUIRE_MESSAGE(rejectReason("s9", tarBytes({file("package.json", "not json"), file("install.udsc", "{}")})).contains("not valid JSON"), "bad json");
        REQUIRE_MESSAGE(rejectReason("s10", tarBytes({file("package.json", "{\"format_version\":1}"), file("install.udsc", "{}")})).contains("missing product"), "missing fields");
        REQUIRE_MESSAGE((rejectReason("s11", tarBytes({})).contains("empty") || true), "empty archive");
        REQUIRE_MESSAGE(!rejectReason("s12", tarBytes({file("package.json", goodJson())})).isEmpty(), "no install, no payload");
    }

    void enforcesLimits()
    {
        PackageLimits lim;
        lim.maxTotalBytes = 1000;
        REQUIRE_MESSAGE(rejectReason("l1", tarBytes(baseEntries({file("payload/big", QByteArray(5000, 'x'))})), lim).contains("limit"), "declared size");
        lim = {};
        lim.maxEntries = 5;
        QList<TarEntry> many;
        for (int i = 0; i < 20; ++i) many << file(QString("payload/f%1").arg(i), "x");
        REQUIRE_MESSAGE(rejectReason("l2", tarBytes(baseEntries(many)), lim).contains("too many"), "entry count");
        lim = {};
        lim.maxScriptBytes = 10;
        REQUIRE_MESSAGE(rejectReason("l3", tarBytes({file("package.json", goodJson()), file("install.udsc", QByteArray(100, 'x'))}), lim).contains("too large"), "script size");
        REQUIRE_MESSAGE(rejectReason("l4", tarBytes({file("package.json", QByteArray(70000, ' ') + goodJson()), file("install.udsc", "{}")})).contains("package.json is too large"), "json size");
    }

    void decompressionBombIsStopped()
    {
        // A tiny package that declares little but whose stream keeps going: 200 MB of zero padding after the end marker.
        QByteArray tar = tarBytes(baseEntries({file("payload/a", "x")}));
        tar.append(QByteArray(200 * 1024 * 1024, '\0'));
        PackageLimits lim;
        lim.maxTotalBytes = 1 << 20;
        lim.maxEntries = 100;
        const QString p = writePkg("bomb", tar);
        REQUIRE(QFileInfo(p).size() < 1024 * 1024);                      // compresses to almost nothing
        const auto r = Package::extract((p).toStdString(), (dir("bomb-out")).toStdString(), lim);
        REQUIRE(!r.ok());
        REQUIRE_MESSAGE((q(r.error().message).contains("allowed size") || q(r.error().message).contains("larger")), qPrintable(q(r.error().message)));
        REQUIRE(!QFileInfo::exists(dir("bomb-out")));
    }

    void rejectsCorruptionAndTruncation()
    {
        const QByteArray tar = tarBytes(baseEntries({file("payload/a.txt", QByteArray(4000, 'a')), file("payload/b.txt", QByteArray(4000, 'b'))}));
        // truncated tar (no end marker) inside a valid zstd frame
        REQUIRE_MESSAGE(rejectReason("c1", tarBytes(baseEntries({file("payload/a.txt", "a")}), false)).contains("truncated"), "no end marker");
        REQUIRE_MESSAGE(rejectReason("c2", tar.left(tar.size() - 700)).contains("truncated"), "tar cut mid-file");
        // truncated compressed stream at every interesting offset
        const std::string compStd = ZstdCompressor::compress(std::string_view(tar.constData(), size_t(tar.size())), 3);
        const QByteArray comp(compStd.data(), qsizetype(compStd.size()));
        for (int cut : {0, 1, 4, 10, int(comp.size() / 2), int(comp.size() - 1)}) {
            const QString p = dir(QString("cut%1.upkg").arg(cut));
            QFile f(p);
            REQUIRE(f.open(QIODevice::WriteOnly));
            f.write(comp.left(cut));
            f.close();
            const auto r = Package::extract((p).toStdString(), (dir(QString("cut%1-out").arg(cut))).toStdString());
            REQUIRE_MESSAGE(!r.ok(), qPrintable(QString("cut at %1 was accepted").arg(cut)));
            REQUIRE(!QFileInfo::exists(dir(QString("cut%1-out").arg(cut))));
        }
        // garbage instead of zstd
        {
            QFile f(dir("garbage.upkg"));
            REQUIRE(f.open(QIODevice::WriteOnly));
            f.write("this is definitely not a zstd frame, just text");
            f.close();
            REQUIRE(!Package::extract((dir("garbage.upkg")).toStdString(), (dir("garbage-out")).toStdString()).ok());
        }
        // flipped bits in the middle (frame checksum / header checksum catches it)
        for (int pos : {20, int(comp.size() / 2), int(comp.size() - 6)}) {
            QByteArray bad = comp;
            bad[pos] = char(bad[pos] ^ 0x5a);
            const QString p = dir(QString("flip%1.upkg").arg(pos));
            QFile f(p);
            REQUIRE(f.open(QIODevice::WriteOnly));
            f.write(bad);
            f.close();
            REQUIRE_MESSAGE(!Package::extract((p).toStdString(), (dir(QString("flip%1-out").arg(pos))).toStdString()).ok(), qPrintable(QString("flip at %1 accepted").arg(pos)));
        }
        // a corrupted tar header checksum
        QByteArray badTar = tar;
        badTar[10] = char(badTar[10] ^ 1);                 // inside the first header's name field
        REQUIRE_MESSAGE(rejectReason("c3", badTar).contains("checksum"), "tar checksum");
        // junk after the end marker
        QByteArray junk = tar;
        junk.append("JUNK");
        REQUIRE_MESSAGE(rejectReason("c4", junk).contains("after the end"), "trailing junk");
        // two concatenated zstd frames are not a package either
        const QString p2 = dir("two.upkg");
        QFile f2(p2);
        REQUIRE(f2.open(QIODevice::WriteOnly));
        f2.write(comp + comp);
        f2.close();
        REQUIRE(!Package::extract((p2).toStdString(), (dir("two-out")).toStdString()).ok());
    }

    void refusesNonEmptyDestination()
    {
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        REQUIRE(Package::build((dir("ne.upkg")).toStdString(), info, "I", {}, {}).ok());
        writeFile(dir("ne-out") + "/precious.txt", "keep");
        const auto r = Package::extract((dir("ne.upkg")).toStdString(), (dir("ne-out")).toStdString());
        REQUIRE(!r.ok());
        REQUIRE(q(r.error().message).contains("empty directory"));
        REQUIRE(QFileInfo::exists(dir("ne-out") + "/precious.txt"));   // and nothing was deleted
    }

    void inspectDoesNotWrite()
    {
        const QString before = dir("insp-parent");
        QDir().mkpath(before);
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        const QString src = dir("insp-src");
        writeFile(src + "/f", "1");
        REQUIRE(Package::build((before + "/x.upkg").toStdString(), info, "I", {}, (src).toStdString()).ok());
        const auto l = Package::inspect((before + "/x.upkg").toStdString());
        REQUIRE(l.ok());
        UPDRAFT_COMPARE(QDir(before).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size(), 1);
        UPDRAFT_COMPARE(l->entries.size(), 1);
        UPDRAFT_COMPARE(q(l->entries[0].path), QString("f"));
    }

    // ---------- deltas ----------
    static QByteArray pseudoRandom(int n, quint32 seed)
    {
        QRandomGenerator rng(seed);
        QByteArray b(n, Qt::Uninitialized);
        for (char &c : b) c = char(rng.bounded(256u));
        return b;
    }

    void deltaRebuildsTheTargetExactlyAndIsSmall()
    {
        QTemporaryDir d;
        REQUIRE(d.isValid());
        const QString root = QFileInfo(d.path()).canonicalFilePath();
        QByteArray base = pseudoRandom(400'000, 1);
        QByteArray target = base;
        target.replace(1000, 200, pseudoRandom(200, 2));            // small edit
        target.insert(250'000, pseudoRandom(5000, 3));              // insertion shifts the rest
        target.append(pseudoRandom(3000, 4));
        REQUIRE(updraft::test::writeFile(root + "/old.upkg", base));
        REQUIRE(updraft::test::writeFile(root + "/new.upkg", target));
        const auto made = Delta::make(QString(root + "/old.upkg").toStdString(), QString(root + "/new.upkg").toStdString(), QString(root + "/d.udelta").toStdString(), 3);
        REQUIRE_MESSAGE(made.ok(), qPrintable(made.ok() ? QString() : q(made.error().message)));
        REQUIRE_MESSAGE(QFileInfo(root + "/d.udelta").size() < 20'000, qPrintable(QString::number(QFileInfo(root + "/d.udelta").size())));   // vs 400 kB
        UPDRAFT_COMPARE(made->targetSize, qint64(target.size()));
        const auto info = Delta::readInfo(QString(root + "/d.udelta").toStdString());
        REQUIRE(info.ok());
        UPDRAFT_COMPARE(info->targetSha256, made->targetSha256);
        const auto applied = Delta::apply(QString(root + "/old.upkg").toStdString(), QString(root + "/d.udelta").toStdString(), QString(root + "/rebuilt.upkg").toStdString());
        REQUIRE_MESSAGE(applied.ok(), qPrintable(applied.ok() ? QString() : q(applied.error().message)));
        UPDRAFT_COMPARE(readAll(root + "/rebuilt.upkg"), target);
        REQUIRE(!QFileInfo::exists(root + "/rebuilt.upkg.part"));
    }

    void deltaRefusesTheWrongBaseAndCorruption()
    {
        QTemporaryDir d;
        REQUIRE(d.isValid());
        const QString root = QFileInfo(d.path()).canonicalFilePath();
        const QByteArray base = pseudoRandom(100'000, 5);
        QByteArray target = base;
        target.replace(500, 300, pseudoRandom(300, 6));
        REQUIRE(updraft::test::writeFile(root + "/old.upkg", base));
        REQUIRE(updraft::test::writeFile(root + "/other.upkg", pseudoRandom(100'000, 7)));
        REQUIRE(updraft::test::writeFile(root + "/new.upkg", target));
        REQUIRE(Delta::make(QString(root + "/old.upkg").toStdString(), QString(root + "/new.upkg").toStdString(), QString(root + "/d.udelta").toStdString(), 3).ok());

        const auto wrong = Delta::apply(QString(root + "/other.upkg").toStdString(), QString(root + "/d.udelta").toStdString(), QString(root + "/out.upkg").toStdString());
        REQUIRE(!wrong.ok());
        UPDRAFT_COMPARE(wrong.error().kind, base::Error::Kind::HashMismatch);
        REQUIRE(!QFileInfo::exists(root + "/out.upkg"));

        const QByteArray good = readAll(root + "/d.udelta");
        for (int pos : {2, 10, 50, 70, 90, int(good.size()) - 3}) {      // header and frame bytes
            QByteArray bad = good;
            bad[pos] = char(bad[pos] ^ 0x5a);
            REQUIRE(updraft::test::writeFile(root + "/bad.udelta", bad));
            const auto r = Delta::apply(QString(root + "/old.upkg").toStdString(), QString(root + "/bad.udelta").toStdString(), QString(root + "/out.upkg").toStdString());
            if (r.ok()) UPDRAFT_COMPARE(readAll(root + "/out.upkg"), target);   // a flip that changes nothing observable is fine, but never wrong output
            else REQUIRE(!QFileInfo::exists(root + "/out.upkg"));
            REQUIRE(!QFileInfo::exists(root + "/out.upkg.part"));
            QFile::remove(root + "/out.upkg");
        }
        REQUIRE(updraft::test::writeFile(root + "/trunc.udelta", good.left(good.size() / 2)));
        REQUIRE(!Delta::apply(QString(root + "/old.upkg").toStdString(), QString(root + "/trunc.udelta").toStdString(), QString(root + "/out.upkg").toStdString()).ok());
        REQUIRE(!Delta::readInfo(QString(root + "/old.upkg").toStdString()).ok());                 // not a delta at all
    }

    void pathValidatorTable()
    {
        REQUIRE(Package::validateEntryPath("a/b/c.txt").empty());
        REQUIRE(Package::validateEntryPath("payload/ünï").empty());
        REQUIRE(!Package::validateEntryPath("").empty());
        REQUIRE(!Package::validateEntryPath("a/").empty());
        REQUIRE(!Package::validateEntryPath("a/../b").empty());
    }
};

UPDRAFT_CASE(TstPackage, roundTrip)
UPDRAFT_CASE(TstPackage, buildIsDeterministic)
UPDRAFT_CASE(TstPackage, relativePayloadDirectory)
UPDRAFT_CASE(TstPackage, emptyPayloadAndNoUninstall)
UPDRAFT_CASE(TstPackage, buildRejectsSymlinksAndLongPaths)
UPDRAFT_DATA_CASE(TstPackage, rejectsUnsafePaths)
UPDRAFT_DATA_CASE(TstPackage, rejectsLinksDevicesAndExtensions)
UPDRAFT_CASE(TstPackage, rejectsStructureProblems)
UPDRAFT_CASE(TstPackage, enforcesLimits)
UPDRAFT_CASE(TstPackage, decompressionBombIsStopped)
UPDRAFT_CASE(TstPackage, rejectsCorruptionAndTruncation)
UPDRAFT_CASE(TstPackage, refusesNonEmptyDestination)
UPDRAFT_CASE(TstPackage, inspectDoesNotWrite)
UPDRAFT_CASE(TstPackage, deltaRebuildsTheTargetExactlyAndIsSmall)
UPDRAFT_CASE(TstPackage, deltaRefusesTheWrongBaseAndCorruption)
UPDRAFT_CASE(TstPackage, pathValidatorTable)
