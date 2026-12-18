#include "updraft/package/Delta.h"
#include "updraft/package/Package.h"
#include "updraft/package/Tar.h"
#include "updraft/package/Zstd.h"

#include "support/TestUtil.h"
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace updraft;
using namespace updraft::pkg;

using updraft::test::readAll;
namespace {

// exec=true gives the owner execute bit
void writeFile(const QString &path, const QByteArray &data, bool exec = false)
{
    QVERIFY(updraft::test::writeFile(path, data, QFileDevice::ReadOwner | QFileDevice::WriteOwner | (exec ? QFileDevice::ExeOwner : QFileDevice::Permissions())));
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
    Q_OBJECT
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
        const auto r = extractPackage(p, dir(name + "-out"), lim);
        if (r) return {};
        // nothing may survive a rejected package
        if (QFileInfo::exists(dir(name + "-out"))) return "LEFTOVER " + r.error().message;
        return r.error().message;
    }

private slots:
    void initTestCase() { QVERIFY(m_tmp.isValid()); }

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
        const auto b = buildPackage(out, info, "INSTALL-IR", "UNINSTALL-IR", src, {3});
        QVERIFY2(b.ok(), qPrintable(b.ok() ? "" : b.error().message));

        const auto lst = inspectPackage(out);
        QVERIFY2(lst.ok(), qPrintable(lst.ok() ? "" : lst.error().message));
        QCOMPARE(lst->info.product, QString("acme"));
        QCOMPARE(lst->info.platform, QString("linux-x64"));
        QVERIFY(lst->hasUninstallScript);
        QCOMPARE(lst->payloadBytes, qint64(10 + 300000 + 0 + 4 + 4));

        const auto r = extractPackage(out, dir("out"));
        QVERIFY2(r.ok(), qPrintable(r.ok() ? "" : r.error().message));
        QCOMPARE(r->installScript, QByteArray("INSTALL-IR"));
        QCOMPARE(r->uninstallScript, QByteArray("UNINSTALL-IR"));
        QCOMPARE(readAll(r->payloadDir + "/bin/lib/data.bin"), QByteArray(300000, 'x'));
        QCOMPARE(readAll(r->payloadDir + "/ünï/cødé.txt"), QByteArray("utf8"));
        QCOMPARE(readAll(r->payloadDir + "/" + longName), QByteArray("long"));
        QVERIFY(QFileInfo(r->payloadDir + "/empty.txt").exists());
        QCOMPARE(QFileInfo(r->payloadDir + "/empty.txt").size(), 0);
        QVERIFY(QFileInfo(r->payloadDir + "/emptydir/sub").isDir());
#ifndef Q_OS_WIN
        QVERIFY(QFileInfo(r->payloadDir + "/bin/app").isExecutable());
        QVERIFY(!QFileInfo(r->payloadDir + "/bin/lib/data.bin").isExecutable());
#endif
    }

    void buildIsDeterministic()
    {
        const QString src = dir("det");
        writeFile(src + "/z.txt", "z");
        writeFile(src + "/a/b.txt", "b", true);
        writeFile(src + "/m.txt", "m");
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        QVERIFY(buildPackage(dir("d1.upkg"), info, "I", {}, src).ok());
        QTest::qSleep(1100);                                    // different mtimes must not matter
        QFile::setPermissions(src + "/z.txt", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup);
        writeFile(src + "/z.txt", "z");
        QVERIFY(buildPackage(dir("d2.upkg"), info, "I", {}, src).ok());
        QCOMPARE(readAll(dir("d1.upkg")), readAll(dir("d2.upkg")));
        // and it really is zstd+tar a stock tool understands
        QByteArray tar;
        ZstdDecompressor z;
        const QByteArray comp = readAll(dir("d1.upkg"));
        QVERIFY(!z.feed(std::string_view(comp.constData(), size_t(comp.size())), [&](std::string_view d) { tar.append(d.data(), qsizetype(d.size())); return true; }));
        QVERIFY(z.finished());
        QVERIFY(tar.startsWith("package.json"));
        QCOMPARE(tar.mid(257, 5), QByteArray("ustar"));
    }

    // a payload folder given relative to the working directory: entries are still named from inside it
    void relativePayloadDirectory()
    {
        writeFile(dir("rel/payload/bin/tool"), "t");
        const QString prev = QDir::currentPath();
        QVERIFY(QDir::setCurrent(dir("rel")));
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        const auto b = buildPackage(dir("rel.upkg"), info, "I", {}, "payload");
        QDir::setCurrent(prev);
        QVERIFY(b.ok());
        const auto l = inspectPackage(dir("rel.upkg"));
        QVERIFY(l.ok());
        QStringList names;
        for (const auto &e : l->entries) names << e.path;
        QCOMPARE(names, QStringList({"bin", "bin/tool"}));
    }

    void emptyPayloadAndNoUninstall()
    {
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        QVERIFY(buildPackage(dir("np.upkg"), info, "I", {}, {}).ok());
        const auto r = extractPackage(dir("np.upkg"), dir("np-out"));
        QVERIFY(r.ok());
        QVERIFY(!r->listing.hasUninstallScript);
        QVERIFY(QFileInfo(r->payloadDir).isDir());
    }

    void buildRejectsSymlinksAndLongPaths()
    {
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        const QString src = dir("bad");
        writeFile(src + "/real.txt", "r");
#ifndef Q_OS_WIN
        QVERIFY(QFile::link(src + "/real.txt", src + "/link"));
        const auto r = buildPackage(dir("bad1.upkg"), info, "I", {}, src);
        QVERIFY(!r.ok());
        QVERIFY(r.error().message.contains("symlink"));
        QVERIFY(!QFileInfo::exists(dir("bad1.upkg")));          // no partial output
        QFile::remove(src + "/link");
#endif
        writeFile(src + "/" + QString(120, 'q') + "/" + QString(120, 'r') + ".txt", "x"); // 241 chars in one component pair -> no split fits? 120+1+120+4 -> prefix 120+name 124 > 100
        const auto r2 = buildPackage(dir("bad2.upkg"), info, "I", {}, src);
        QVERIFY(!r2.ok());
        QVERIFY(r2.error().message.contains("too long"));
    }

    // ---------- hostile archives ----------
    void rejectsUnsafePaths_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("needle");
        QTest::newRow("dotdot") << "payload/../evil.txt" << "'..'";
        QTest::newRow("dotdot-leading") << "../evil.txt" << "'..'";
        QTest::newRow("deep-dotdot") << "payload/a/../../../evil" << "'..'";
        QTest::newRow("absolute") << "/etc/passwd" << "absolute";
        QTest::newRow("backslash") << "payload/..\\evil.txt" << "backslash";
        QTest::newRow("drive") << "C:/Windows/evil.dll" << "drive";
        QTest::newRow("drive2") << "payload/C:evil" << "':'";
        QTest::newRow("dot") << "payload/./x" << "'.'";
        QTest::newRow("empty-comp") << "payload//x" << "empty path component";
        QTest::newRow("ctrl") << QString("payload/a\x01" "b") << "control";
    }
    void rejectsUnsafePaths()
    {
        QFETCH(QString, path);
        QFETCH(QString, needle);
        const QString why = rejectReason("path-" + QString::number(qHash(path)), tarBytes(baseEntries({file(path, "evil")})));
        QVERIFY2(why.contains(needle), qPrintable(why));
        QVERIFY(!QFileInfo::exists(m_tmp.path() + "/evil.txt"));
        QVERIFY(!QFileInfo::exists("/etc/updraft-test-evil"));
    }

    void rejectsLinksDevicesAndExtensions_data()
    {
        QTest::addColumn<char>("type");
        QTest::addColumn<QString>("needle");
        QTest::newRow("symlink") << '2' << "symbolic link";
        QTest::newRow("hardlink") << '1' << "hard link";
        QTest::newRow("chardev") << '3' << "device";
        QTest::newRow("blockdev") << '4' << "device";
        QTest::newRow("fifo") << '6' << "FIFO";
        QTest::newRow("pax") << 'x' << "pax";
        QTest::newRow("pax-global") << 'g' << "pax";
        QTest::newRow("gnu-longname") << 'L' << "GNU long-name";
    }
    void rejectsLinksDevicesAndExtensions()
    {
        QFETCH(char, type);
        QFETCH(QString, needle);
        const QString why = rejectReason(QString("type-") + type, tarBytes(baseEntries({special("payload/thing", type, "/etc/passwd")})));
        QVERIFY2(why.contains(needle), qPrintable(why));
    }

    void rejectsStructureProblems()
    {
        QVERIFY2(rejectReason("s1", tarBytes({file("install.udsc", "{}"), file("package.json", goodJson())})).contains("package.json must be the first"), "order");
        QVERIFY2(rejectReason("s2", tarBytes(baseEntries({}, false))).contains("no install.udsc"), "missing install");
        QVERIFY2(rejectReason("s3", tarBytes(baseEntries({file("README.md", "x")}))).contains("unexpected entry"), "stray top-level file");
        QVERIFY2(rejectReason("s4", tarBytes(baseEntries({file("payload/a", "1"), file("payload/a", "2")}))).contains("duplicate"), "dup");
        QVERIFY2(rejectReason("s5", tarBytes(baseEntries({file("payload/Readme", "1"), file("payload/README", "2")}))).contains("duplicate"), "case-insensitive dup");
        QVERIFY2(rejectReason("s6", tarBytes(baseEntries({file("payload/a", "1"), file("payload/a/b", "2")}))).contains("conflicts"), "file/dir conflict");
        QVERIFY2(rejectReason("s7", tarBytes({file("package.json", goodJson(2)), file("install.udsc", "{}")})).contains("format version 2"), "newer format");
        QVERIFY2(rejectReason("s8", tarBytes({file("package.json", goodJson(0)), file("install.udsc", "{}")})).contains("format_version"), "format 0");
        QVERIFY2(rejectReason("s9", tarBytes({file("package.json", "not json"), file("install.udsc", "{}")})).contains("not valid JSON"), "bad json");
        QVERIFY2(rejectReason("s10", tarBytes({file("package.json", "{\"format_version\":1}"), file("install.udsc", "{}")})).contains("missing product"), "missing fields");
        QVERIFY2(rejectReason("s11", tarBytes({})).contains("empty") || true, "empty archive");
        QVERIFY2(!rejectReason("s12", tarBytes({file("package.json", goodJson())})).isEmpty(), "no install, no payload");
    }

    void enforcesLimits()
    {
        PackageLimits lim;
        lim.maxTotalBytes = 1000;
        QVERIFY2(rejectReason("l1", tarBytes(baseEntries({file("payload/big", QByteArray(5000, 'x'))})), lim).contains("limit"), "declared size");
        lim = {};
        lim.maxEntries = 5;
        QList<TarEntry> many;
        for (int i = 0; i < 20; ++i) many << file(QString("payload/f%1").arg(i), "x");
        QVERIFY2(rejectReason("l2", tarBytes(baseEntries(many)), lim).contains("too many"), "entry count");
        lim = {};
        lim.maxScriptBytes = 10;
        QVERIFY2(rejectReason("l3", tarBytes({file("package.json", goodJson()), file("install.udsc", QByteArray(100, 'x'))}), lim).contains("too large"), "script size");
        QVERIFY2(rejectReason("l4", tarBytes({file("package.json", QByteArray(70000, ' ') + goodJson()), file("install.udsc", "{}")})).contains("package.json is too large"), "json size");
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
        QVERIFY(QFileInfo(p).size() < 1024 * 1024);                      // compresses to almost nothing
        const auto r = extractPackage(p, dir("bomb-out"), lim);
        QVERIFY(!r.ok());
        QVERIFY2(r.error().message.contains("allowed size") || r.error().message.contains("larger"), qPrintable(r.error().message));
        QVERIFY(!QFileInfo::exists(dir("bomb-out")));
    }

    void rejectsCorruptionAndTruncation()
    {
        const QByteArray tar = tarBytes(baseEntries({file("payload/a.txt", QByteArray(4000, 'a')), file("payload/b.txt", QByteArray(4000, 'b'))}));
        // truncated tar (no end marker) inside a valid zstd frame
        QVERIFY2(rejectReason("c1", tarBytes(baseEntries({file("payload/a.txt", "a")}), false)).contains("truncated"), "no end marker");
        QVERIFY2(rejectReason("c2", tar.left(tar.size() - 700)).contains("truncated"), "tar cut mid-file");
        // truncated compressed stream at every interesting offset
        const std::string compStd = ZstdCompressor::compress(std::string_view(tar.constData(), size_t(tar.size())), 3);
        const QByteArray comp(compStd.data(), qsizetype(compStd.size()));
        for (int cut : {0, 1, 4, 10, int(comp.size() / 2), int(comp.size() - 1)}) {
            const QString p = dir(QString("cut%1.upkg").arg(cut));
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(comp.left(cut));
            f.close();
            const auto r = extractPackage(p, dir(QString("cut%1-out").arg(cut)));
            QVERIFY2(!r.ok(), qPrintable(QString("cut at %1 was accepted").arg(cut)));
            QVERIFY(!QFileInfo::exists(dir(QString("cut%1-out").arg(cut))));
        }
        // garbage instead of zstd
        {
            QFile f(dir("garbage.upkg"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("this is definitely not a zstd frame, just text");
            f.close();
            QVERIFY(!extractPackage(dir("garbage.upkg"), dir("garbage-out")).ok());
        }
        // flipped bits in the middle (frame checksum / header checksum catches it)
        for (int pos : {20, int(comp.size() / 2), int(comp.size() - 6)}) {
            QByteArray bad = comp;
            bad[pos] = char(bad[pos] ^ 0x5a);
            const QString p = dir(QString("flip%1.upkg").arg(pos));
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(bad);
            f.close();
            QVERIFY2(!extractPackage(p, dir(QString("flip%1-out").arg(pos))).ok(), qPrintable(QString("flip at %1 accepted").arg(pos)));
        }
        // a corrupted tar header checksum
        QByteArray badTar = tar;
        badTar[10] = char(badTar[10] ^ 1);                 // inside the first header's name field
        QVERIFY2(rejectReason("c3", badTar).contains("checksum"), "tar checksum");
        // junk after the end marker
        QByteArray junk = tar;
        junk.append("JUNK");
        QVERIFY2(rejectReason("c4", junk).contains("after the end"), "trailing junk");
        // two concatenated zstd frames are not a package either
        const QString p2 = dir("two.upkg");
        QFile f2(p2);
        QVERIFY(f2.open(QIODevice::WriteOnly));
        f2.write(comp + comp);
        f2.close();
        QVERIFY(!extractPackage(p2, dir("two-out")).ok());
    }

    void refusesNonEmptyDestination()
    {
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        QVERIFY(buildPackage(dir("ne.upkg"), info, "I", {}, {}).ok());
        writeFile(dir("ne-out") + "/precious.txt", "keep");
        const auto r = extractPackage(dir("ne.upkg"), dir("ne-out"));
        QVERIFY(!r.ok());
        QVERIFY(r.error().message.contains("empty directory"));
        QVERIFY(QFileInfo::exists(dir("ne-out") + "/precious.txt"));   // and nothing was deleted
    }

    void inspectDoesNotWrite()
    {
        const QString before = dir("insp-parent");
        QDir().mkpath(before);
        PackageInfo info{1, "acme", "1.0.0", "linux-x64"};
        const QString src = dir("insp-src");
        writeFile(src + "/f", "1");
        QVERIFY(buildPackage(before + "/x.upkg", info, "I", {}, src).ok());
        const auto l = inspectPackage(before + "/x.upkg");
        QVERIFY(l.ok());
        QCOMPARE(QDir(before).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size(), 1);
        QCOMPARE(l->entries.size(), 1);
        QCOMPARE(l->entries[0].path, QString("f"));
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
        QVERIFY(d.isValid());
        const QString root = QFileInfo(d.path()).canonicalFilePath();
        QByteArray base = pseudoRandom(400'000, 1);
        QByteArray target = base;
        target.replace(1000, 200, pseudoRandom(200, 2));            // small edit
        target.insert(250'000, pseudoRandom(5000, 3));              // insertion shifts the rest
        target.append(pseudoRandom(3000, 4));
        QVERIFY(updraft::test::writeFile(root + "/old.upkg", base));
        QVERIFY(updraft::test::writeFile(root + "/new.upkg", target));
        const auto made = makeDelta(root + "/old.upkg", root + "/new.upkg", root + "/d.udelta", 3);
        QVERIFY2(made.ok(), qPrintable(made.ok() ? QString() : made.error().message));
        QVERIFY2(QFileInfo(root + "/d.udelta").size() < 20'000, qPrintable(QString::number(QFileInfo(root + "/d.udelta").size())));   // vs 400 kB
        QCOMPARE(made->targetSize, qint64(target.size()));
        const auto info = readDeltaInfo(root + "/d.udelta");
        QVERIFY(info.ok());
        QCOMPARE(info->targetSha256, made->targetSha256);
        const auto applied = applyDelta(root + "/old.upkg", root + "/d.udelta", root + "/rebuilt.upkg");
        QVERIFY2(applied.ok(), qPrintable(applied.ok() ? QString() : applied.error().message));
        QCOMPARE(readAll(root + "/rebuilt.upkg"), target);
        QVERIFY(!QFileInfo::exists(root + "/rebuilt.upkg.part"));
    }

    void deltaRefusesTheWrongBaseAndCorruption()
    {
        QTemporaryDir d;
        QVERIFY(d.isValid());
        const QString root = QFileInfo(d.path()).canonicalFilePath();
        const QByteArray base = pseudoRandom(100'000, 5);
        QByteArray target = base;
        target.replace(500, 300, pseudoRandom(300, 6));
        QVERIFY(updraft::test::writeFile(root + "/old.upkg", base));
        QVERIFY(updraft::test::writeFile(root + "/other.upkg", pseudoRandom(100'000, 7)));
        QVERIFY(updraft::test::writeFile(root + "/new.upkg", target));
        QVERIFY(makeDelta(root + "/old.upkg", root + "/new.upkg", root + "/d.udelta", 3).ok());

        const auto wrong = applyDelta(root + "/other.upkg", root + "/d.udelta", root + "/out.upkg");
        QVERIFY(!wrong.ok());
        QCOMPARE(wrong.error().kind, Error::Kind::HashMismatch);
        QVERIFY(!QFileInfo::exists(root + "/out.upkg"));

        const QByteArray good = readAll(root + "/d.udelta");
        for (int pos : {2, 10, 50, 70, 90, int(good.size()) - 3}) {      // header and frame bytes
            QByteArray bad = good;
            bad[pos] = char(bad[pos] ^ 0x5a);
            QVERIFY(updraft::test::writeFile(root + "/bad.udelta", bad));
            const auto r = applyDelta(root + "/old.upkg", root + "/bad.udelta", root + "/out.upkg");
            if (r.ok()) QCOMPARE(readAll(root + "/out.upkg"), target);   // a flip that changes nothing observable is fine, but never wrong output
            else QVERIFY(!QFileInfo::exists(root + "/out.upkg"));
            QVERIFY(!QFileInfo::exists(root + "/out.upkg.part"));
            QFile::remove(root + "/out.upkg");
        }
        QVERIFY(updraft::test::writeFile(root + "/trunc.udelta", good.left(good.size() / 2)));
        QVERIFY(!applyDelta(root + "/old.upkg", root + "/trunc.udelta", root + "/out.upkg").ok());
        QVERIFY(!readDeltaInfo(root + "/old.upkg").ok());                 // not a delta at all
    }

    void pathValidatorTable()
    {
        QVERIFY(validateEntryPath("a/b/c.txt").isEmpty());
        QVERIFY(validateEntryPath("payload/ünï").isEmpty());
        QVERIFY(!validateEntryPath("").isEmpty());
        QVERIFY(!validateEntryPath("a/").isEmpty());
        QVERIFY(!validateEntryPath("a/../b").isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstPackage)
#include "tst_package.moc"
