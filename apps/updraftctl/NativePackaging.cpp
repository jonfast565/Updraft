#include "NativePackaging.h"
#include "updraft/core/QtText.h"

#include "updraft/package/Package.h"
#include "updraft/core/QtText.h"
#include "updraft/package/Tar.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Program.h"
#include "updraft/uds/SystemContext.h"

#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QTextStream>
#include <algorithm>
#include <cstdio>

using namespace updraft;

namespace {
constexpr int kOk = 0, kFail = 1, kUsage = 2;
QTextStream &out() { static QTextStream s(stdout); return s; }
QTextStream &err() { static QTextStream s(stderr); return s; }

void be16(QByteArray &b, quint16 v) { b.append(char(v >> 8)); b.append(char(v & 0xff)); }
void be32(QByteArray &b, quint32 v) { be16(b, quint16(v >> 16)); be16(b, quint16(v & 0xffff)); }
QByteArray hex(const QByteArray &d, QCryptographicHash::Algorithm a) { return QCryptographicHash::hash(d, a).toHex(); }
} // namespace

namespace updraft::nativepkg {

QStringList silentSetupArguments(const QStringList &sets, const QString &sections)
{
    QStringList a{QStringLiteral("/S")};
    for (const QString &s : sets) a << QStringLiteral("--set") << QtText::shellQuote(s);
    if (!sections.isEmpty()) a << QStringLiteral("--sections") << QtText::shellQuote(sections);
    return a;
}

QString nativeVersion(const QString &semver)
{
    const int dash = semver.indexOf(u'-');
    if (dash < 0) return semver;
    QString rest = semver.mid(dash + 1);
    rest.replace(u'-', u'.');
    return semver.left(dash) + u'~' + rest;
}

QString debianName(const QString &product)
{
    QString n = product.toLower();
    n.replace(QRegularExpression(QStringLiteral("[^a-z0-9+.-]")), QStringLiteral("-"));
    if (n.size() < 2) n += QStringLiteral("-app");
    if (!n.front().isLetterOrNumber()) n.prepend(u'p');
    return n;
}

QString setupDirFor(const QString &product) { return QStringLiteral("/usr/lib/updraft/setup/") + debianName(product); }

QList<FileEntry> payloadFiles(const Spec &s)
{
    const QString dir = setupDirFor(s.product);
    QList<FileEntry> v;
    QString acc;
    for (const QString &part : dir.split(u'/', Qt::SkipEmptyParts)) {
        acc += u'/' + part;
        v.append(FileEntry{acc, 0755, {}, true});
    }
    v.append(FileEntry{dir + QStringLiteral("/updraft-setup"), 0755, s.stub, false});
    v.append(FileEntry{dir + QStringLiteral("/setup.upkg"), 0644, s.upkg, false});
    if (!s.signature.isEmpty()) v.append(FileEntry{dir + QStringLiteral("/setup.upkg.sig"), 0644, s.signature, false});
    if (!s.agentConfig.isEmpty()) v.append(FileEntry{dir + QStringLiteral("/agent.json"), 0600, s.agentConfig, false});
    std::sort(v.begin(), v.end(), [](const FileEntry &a, const FileEntry &b) { return a.path < b.path; });
    return v;
}

// UPDRAFT_PKG_ROOT is a test hook: it prefixes every path so the scripts can run unprivileged against a scratch tree.
static QString scriptPreamble(const Spec &s)
{
    return QStringLiteral("ROOT=\"${UPDRAFT_PKG_ROOT:-}\"\nD=\"$ROOT%1\"\nLOG=\"$ROOT/var/log/updraft/%2\"\n")
        .arg(setupDirFor(s.product), debianName(s.product));
}

QString postInstallBody(const Spec &s)
{
    QString b = scriptPreamble(s);
    b += QStringLiteral("mkdir -p \"$ROOT/var/log/updraft\"\n");
    if (!s.agentConfig.isEmpty())
        b += QStringLiteral("# enroll this machine: an agent config that is already there is never replaced\n"
                            "if [ -f \"$D/agent.json\" ] && [ ! -e \"$ROOT/etc/updraft/agent.json\" ]; then\n"
                            "  mkdir -p \"$ROOT/etc/updraft\"\n"
                            "  cp \"$D/agent.json\" \"$ROOT/etc/updraft/agent.json\"\n"
                            "  chmod 600 \"$ROOT/etc/updraft/agent.json\"\n"
                            "fi\n");
    b += QStringLiteral("\"$D/updraft-setup\" --package \"$D/setup.upkg\" --log \"$LOG-setup.log\" %1\n")
             .arg(silentSetupArguments(s.sets, s.sections).join(u' '));
    return b;
}

QString preRemoveBody(const Spec &s)
{
    if (s.instDir.isEmpty()) return QStringLiteral(":\n");
    return scriptPreamble(s) +
           QStringLiteral("\"$D/updraft-setup\" --uninstall %1 /S --log \"$LOG-uninstall.log\" || echo \"updraft: the product could not be fully removed (see $LOG-uninstall.log)\" >&2\n")
               .arg(QtText::shellQuote(s.instDir));
}

// ------------------------------------------------------------------ deb

static QByteArray arMember(const QString &name, const QByteArray &data)
{
    auto field = [](const QByteArray &v, int n) { return v.left(n).leftJustified(n, ' '); };
    QByteArray m;   // names carry no trailing '/', as dpkg-deb writes them
    m += field(name.toLatin1(), 16) + field("0", 12) + field("0", 6) + field("0", 6) + field("100644", 8) +
         field(QByteArray::number(data.size()), 10) + "`\n";
    m += data;
    if (data.size() % 2) m += '\n';
    return m;
}

static bool tarOf(const QList<FileEntry> &files, const QString &prefix, QByteArray *tar, QString *error)
{
    QByteArray buf;
    pkg::TarWriter w([&](const char *d, qint64 n) { buf.append(d, int(n)); return true; });
    pkg::TarEntry root;
    root.path = ".";
    root.type = '5';
    root.mode = 0755;
    std::string err;
    if (!w.addEntry(root, &err)) { *error = QString::fromStdString(err); return false; }
    for (const FileEntry &f : files) {
        pkg::TarEntry e;
        e.path = (prefix + f.path).toStdString();
        e.type = f.dir ? '5' : '0';
        e.mode = f.mode;
        e.data = f.data.toStdString();
        if (!f.dir && f.data.isEmpty()) e.size = -1;
        if (!w.addEntry(e, &err)) { *error = QString::fromStdString(err); return false; }
    }
    if (!w.finish()) { *error = QStringLiteral("write failed"); return false; }
    *tar = buf;
    return true;
}

QByteArray buildDeb(const Spec &s, QString *error)
{
    const QList<FileEntry> files = payloadFiles(s);
    qint64 bytes = 0;
    QString md5s;
    for (const FileEntry &f : files)
        if (!f.dir) {
            bytes += f.data.size();
            md5s += QString::fromLatin1(hex(f.data, QCryptographicHash::Md5)) + QStringLiteral("  ") + f.path.mid(1) + u'\n';
        }
    const QString control =
        QStringLiteral("Package: %1\nVersion: %2\nArchitecture: %3\nMaintainer: %4\nInstalled-Size: %5\nSection: misc\nPriority: optional\nDescription: %6\n")
            .arg(debianName(s.product), nativeVersion(s.version), s.arch, s.maintainer).arg((bytes + 1023) / 1024).arg(s.description);
    const QString shebang = QStringLiteral("#!/bin/sh\nset -e\n");
    // dpkg runs prerm with "remove" for a real removal and "upgrade" while replacing the package: only the first removes the product
    const QString postinst = shebang + QStringLiteral("case \"$1\" in\nconfigure)\n") + postInstallBody(s) + QStringLiteral(";;\nesac\nexit 0\n");
    const QString prerm = shebang + QStringLiteral("case \"$1\" in\nremove)\n") + preRemoveBody(s) + QStringLiteral(";;\nesac\nexit 0\n");
    QList<FileEntry> ctl{{QStringLiteral("/control"), 0644, control.toUtf8(), false},
                         {QStringLiteral("/md5sums"), 0644, md5s.toUtf8(), false},
                         {QStringLiteral("/postinst"), 0755, postinst.toUtf8(), false},
                         {QStringLiteral("/prerm"), 0755, prerm.toUtf8(), false}};
    QByteArray controlTar, dataTar;
    if (!tarOf(ctl, QStringLiteral("."), &controlTar, error)) return {};
    if (!tarOf(files, QStringLiteral("."), &dataTar, error)) return {};
    // uncompressed members are valid for dpkg (1.10.24 and later); the .upkg inside is zstd already
    return QByteArray("!<arch>\n") + arMember(QStringLiteral("debian-binary"), "2.0\n") + arMember(QStringLiteral("control.tar"), controlTar) +
           arMember(QStringLiteral("data.tar"), dataTar);
}

// ------------------------------------------------------------------ rpm

namespace {
enum RpmType { kInt16 = 3, kInt32 = 4, kString = 6, kBin = 7, kStringArray = 8, kI18n = 9 };

class RpmHeader {
public:
    void string(int tag, const QString &v, bool i18n = false) { put(tag, i18n ? kI18n : kString, 1, v.toUtf8() + '\0'); }
    void strings(int tag, const QStringList &v)
    {
        QByteArray d;
        for (const QString &s : v) d += s.toUtf8() + '\0';
        put(tag, kStringArray, int(v.size()), d);
    }
    void int32(int tag, const QList<quint32> &v)
    {
        QByteArray d;
        for (quint32 x : v) be32(d, x);
        put(tag, kInt32, int(v.size()), d);
    }
    void int16(int tag, const QList<quint16> &v)
    {
        QByteArray d;
        for (quint16 x : v) be16(d, x);
        put(tag, kInt16, int(v.size()), d);
    }
    void bin(int tag, const QByteArray &v) { put(tag, kBin, int(v.size()), v); }

    // regionTag: 62 (signature header) or 63 (main header). The region entry makes rpm treat the header as one signed unit.
    QByteArray build(int regionTag) const
    {
        QList<Entry> sorted = m_entries;
        std::sort(sorted.begin(), sorted.end(), [](const Entry &a, const Entry &b) { return a.tag < b.tag; });
        QByteArray store, index;
        for (const Entry &e : sorted) {
            const int align = e.type == kInt16 ? 2 : e.type == kInt32 ? 4 : 1;
            while (store.size() % align) store.append('\0');
            be32(index, quint32(e.tag)); be32(index, quint32(e.type)); be32(index, quint32(store.size())); be32(index, quint32(e.count));
            store += e.data;
        }
        const int nindex = int(sorted.size()) + 1;   // including the region entry
        QByteArray region;
        be32(region, quint32(regionTag)); be32(region, kBin);
        be32(region, quint32(-(nindex * 16))); be32(region, 16);
        QByteArray regionIndex;
        be32(regionIndex, quint32(regionTag)); be32(regionIndex, kBin); be32(regionIndex, quint32(store.size())); be32(regionIndex, 16);
        store += region;
        QByteArray h;
        h.append("\x8e\xad\xe8\x01", 4);
        h.append(QByteArray(4, '\0'));
        be32(h, quint32(nindex)); be32(h, quint32(store.size()));
        return h + regionIndex + index + store;
    }

private:
    struct Entry { int tag, type, count; QByteArray data; };
    void put(int tag, int type, int count, const QByteArray &d) { m_entries.append({tag, type, count, d}); }
    QList<Entry> m_entries;
};

QByteArray cpioEntry(quint32 ino, quint32 mode, const QString &name, const QByteArray &data)
{
    const QByteArray nm = name.toUtf8() + '\0';
    auto f = [](quint32 v) { return QByteArray::number(v, 16).rightJustified(8, '0').toUpper(); };
    QByteArray h = "070701" + f(ino) + f(mode) + f(0) + f(0) + f(1) + f(0) + f(quint32(data.size())) + f(0) + f(0) + f(0) + f(0) + f(quint32(nm.size())) + f(0);
    h += nm;
    while (h.size() % 4) h.append('\0');
    h += data;
    while (h.size() % 4) h.append('\0');
    return h;
}

quint32 crc32Of(const QByteArray &d)
{
    static const auto table = [] {
        std::array<quint32, 256> t{};
        for (quint32 i = 0; i < 256; ++i) { quint32 c = i; for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; }
        return t;
    }();
    quint32 c = 0xFFFFFFFFu;
    for (const char b : d) c = table[(c ^ quint8(b)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

// A valid gzip stream made of stored (uncompressed) deflate blocks: rpm has no "identity" payload, and the .upkg inside is
// compressed already, so there is nothing to gain from deflating it.
QByteArray gzipStored(const QByteArray &data)
{
    QByteArray out("\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\x03", 10);
    auto le = [](quint32 v, int n) { QByteArray b; for (int i = 0; i < n; ++i) b.append(char((v >> (8 * i)) & 0xFF)); return b; };
    qsizetype pos = 0;
    do {
        const qsizetype n = std::min<qsizetype>(65535, data.size() - pos);
        out.append(char(pos + n >= data.size() ? 1 : 0));
        out += le(quint32(n), 2) + le(quint32(~quint32(n) & 0xFFFF), 2);
        out += data.mid(pos, n);
        pos += n;
    } while (pos < data.size());
    return out + le(crc32Of(data), 4) + le(quint32(data.size()), 4);
}
} // namespace

QByteArray buildRpm(const Spec &s, QString *error)
{
    Q_UNUSED(error)
    const QString name = debianName(s.product), version = nativeVersion(s.version);
    QList<FileEntry> files;
    for (const FileEntry &f : payloadFiles(s))
        if (!f.dir || f.path == setupDirFor(s.product)) files.append(f);   // shared parents (/usr/lib …) belong to the system

    // payload and the per-file tags
    QByteArray payload;
    QStringList dirnames, basenames, digests, linktos, langs, users, groups;
    QList<quint32> sizes, mtimes, flags, dirIdx, inodes, devices, verify;
    QList<quint16> modes, rdevs;
    qint64 total = 0;
    quint32 ino = 1;
    for (const FileEntry &f : files) {
        const int slash = f.path.lastIndexOf(u'/');
        const QString dn = f.path.left(slash + 1), bn = f.path.mid(slash + 1);
        int di = int(dirnames.indexOf(dn));
        if (di < 0) { dirnames << dn; di = int(dirnames.size()) - 1; }
        dirIdx << quint32(di);
        basenames << bn;
        const quint32 mode = (f.dir ? 040000u : 0100000u) | quint32(f.mode);
        modes << quint16(mode);
        sizes << (f.dir ? 0u : quint32(f.data.size()));
        digests << (f.dir ? QString() : QString::fromLatin1(hex(f.data, QCryptographicHash::Sha256)));
        linktos << QString(); langs << QString(); users << QStringLiteral("root"); groups << QStringLiteral("root");
        mtimes << 0u; flags << 0u; inodes << ino; devices << 1u; verify << 0xffffffffu; rdevs << quint16(0);
        total += f.dir ? 0 : f.data.size();
        payload += cpioEntry(ino, mode, QStringLiteral(".") + f.path, f.dir ? QByteArray() : f.data);   // every file in the header is in the archive, directories too
        ++ino;
    }
    payload += cpioEntry(0, 0, QStringLiteral("TRAILER!!!"), {});
    const quint32 uncompressedPayload = quint32(payload.size());   // the signature header's payload size is the uncompressed one
    payload = gzipStored(payload);

    const QString post = QStringLiteral("#!/bin/sh\nset -e\n") + postInstallBody(s);
    // $1 is the number of installed versions after this transaction: 0 only when the last one is being removed
    const QString preun = QStringLiteral("#!/bin/sh\nif [ \"$1\" -eq 0 ]; then\n") + preRemoveBody(s) + QStringLiteral("fi\nexit 0\n");

    RpmHeader h;
    h.string(1000, name);
    h.string(1001, version);
    h.string(1002, QStringLiteral("1"));
    h.string(1004, s.description, true);
    h.string(1005, s.description, true);
    h.int32(1006, {0u});
    h.string(1007, QStringLiteral("localhost"));
    h.int32(1009, {quint32(total)});
    h.string(1014, QStringLiteral("Proprietary"));
    h.string(1016, QStringLiteral("Applications/System"), true);
    h.string(1021, QStringLiteral("linux"));
    h.string(1022, s.arch);
    h.string(1024, post);
    h.string(1025, preun);
    h.string(1086, QStringLiteral("/bin/sh"));
    h.string(1087, QStringLiteral("/bin/sh"));
    h.int32(1028, sizes);
    h.int16(1030, modes);
    h.int16(1033, rdevs);
    h.int32(1034, mtimes);
    h.strings(1035, digests);
    h.strings(1036, linktos);
    h.int32(1037, flags);
    h.strings(1039, users);
    h.strings(1040, groups);
    h.int32(1045, verify);
    h.int32(1095, devices);
    h.int32(1096, inodes);
    h.strings(1097, langs);
    h.int32(1116, dirIdx);
    h.strings(1117, basenames);
    h.strings(1118, dirnames);
    h.string(1124, QStringLiteral("cpio"));
    h.string(1125, QStringLiteral("gzip"));
    h.string(1126, QStringLiteral("9"));
    h.int32(5011, {8u});   // file digests are SHA-256
    // modern rpm refuses a package with no payload digest ("no digest"): SHA-256 of the payload as stored
    h.strings(5092, {QString::fromLatin1(hex(payload, QCryptographicHash::Sha256))});
    h.int32(5093, {8u});
    h.strings(1047, {name});
    h.int32(1112, {8u});
    h.strings(1113, {version + QStringLiteral("-1")});
    h.strings(1049, {QStringLiteral("/bin/sh"), QStringLiteral("rpmlib(CompressedFileNames)"), QStringLiteral("rpmlib(PayloadFilesHavePrefix)"), QStringLiteral("rpmlib(FileDigests)")});
    h.int32(1048, {0u, 0x1000000u | 0xAu, 0x1000000u | 0xAu, 0x1000000u | 0xAu});
    h.strings(1050, {QString(), QStringLiteral("3.0.4-1"), QStringLiteral("4.0-1"), QStringLiteral("4.6.0-1")});
    const QByteArray header = h.build(63);

    RpmHeader sig;
    sig.string(269, QString::fromLatin1(hex(header, QCryptographicHash::Sha1)));
    sig.string(273, QString::fromLatin1(hex(header, QCryptographicHash::Sha256)));
    sig.int32(1000, {quint32(header.size() + payload.size())});
    sig.bin(1004, QCryptographicHash::hash(header + payload, QCryptographicHash::Md5));
    sig.int32(1007, {uncompressedPayload});
    QByteArray sigBlob = sig.build(62);
    while (sigBlob.size() % 8) sigBlob.append('\0');

    QByteArray lead;
    be32(lead, 0xedabeedb);
    lead.append(char(3)); lead.append(char(0));
    be16(lead, 0);                                    // binary package
    be16(lead, s.arch == u"aarch64" ? 19 : 1);
    lead += (name + u'-' + version + QStringLiteral("-1")).toLatin1().left(65).leftJustified(66, '\0');
    be16(lead, 1);                                    // linux
    be16(lead, 5);                                    // header-style signature
    lead += QByteArray(16, '\0');
    return lead + sigBlob + header + payload;
}

} // namespace updraft::nativepkg

// ------------------------------------------------------------------ commands

namespace {

bool elfMatches(const QByteArray &b, const QString &arch)
{
    if (b.size() < 20 || b.left(4) != "\x7f""ELF" || b[5] != 1) return false;
    const quint16 machine = quint16(quint8(b[18])) | quint16(quint8(b[19])) << 8;
    return (arch == u"amd64" || arch == u"x86_64") ? machine == 0x3E : machine == 0xB7;
}

uds::SystemContext linuxRootContext()
{
    uds::SystemContext c;
    c.home = QStringLiteral("/root");
    c.temp = QStringLiteral("/tmp");
    c.programFiles = c.programFiles64 = c.appDirAdmin = QStringLiteral("/opt");
    c.appDirUser = QStringLiteral("/root/.local/opt");
    c.appData = QStringLiteral("/root/.config");
    c.localAppData = QStringLiteral("/root/.local/share");
    c.desktop = QStringLiteral("/root/Desktop");
    c.startMenuPrograms = c.localAppData + QStringLiteral("/applications");
    c.commonStartMenuPrograms = QStringLiteral("/usr/local/share/applications");
    c.programData = QStringLiteral("/var/lib");
    return c;
}

int cmdLinuxPackage(const QStringList &args, bool rpm)
{
    using namespace nativepkg;
    QCommandLineParser p;
    p.addOptions({{{"o", "output"}, "Output file", "file"},
                  {"stub", "The Linux updraft-setup program for the target architecture (required)", "file"},
                  {"arch", rpm ? "x86_64 or aarch64 (default: from the package's target)" : "amd64 or arm64 (default: from the package's target)", "arch"},
                  {"set", "Answer for the silent install: NAME=VALUE (repeatable)", "n=v"},
                  {"sections", "Sections to install (comma list)", "ids"},
                  {"agent-config", "An agent config to put in /etc/updraft/agent.json when there is none (fleet enrolment)", "file"},
                  {"maintainer", "Maintainer line (deb) ", "text"},
                  {"signature", "Detached package signature (default: PKG.sig when present)", "file"}});
    if (!p.parse(args)) { err() << "error: " << p.errorText() << "\n"; return kUsage; }
    if (p.positionalArguments().size() != 1 || !p.isSet("output") || !p.isSet("stub")) {
        err() << "usage: updraftctl " << (rpm ? "rpm" : "deb") << " FILE.upkg -o OUT --stub updraft-setup [--arch A] [--set N=V]... [--sections a,b] [--agent-config F]\n";
        return kUsage;
    }
    const QString pkgPath = p.positionalArguments().at(0);
    QTemporaryDir work;
    const auto c = pkg::Package::extract((pkgPath).toStdString(), (work.filePath(QStringLiteral("pkg"))).toStdString());
    if (!c) { err() << "error: " << pkgPath << ": " << c.error().message << "\n"; return kFail; }
    QString perr;
    const auto prog = uds::Program::fromJson(QJsonDocument::fromJson(QtBytes::fromStd(c->installScript)).object(), &perr);
    if (!prog) { err() << "error: " << pkgPath << ": install script: " << perr << "\n"; return kFail; }
    if (!prog->target.startsWith(QStringLiteral("linux-"))) {
        err() << "error: the package is for " << prog->target << "; a " << (rpm ? "rpm" : "deb") << " needs a linux package (updraftctl package -p linux-x64 …)\n";
        return kFail;
    }
    if (prog->execLevel != u"admin") {
        err() << "error: this script installs for the current user (RequestExecutionLevel user), but a " << (rpm ? "rpm" : "deb")
              << " installs as root, so it would put the product in root's home folder. Use `RequestExecutionLevel admin` "
                 "(with InstallDir \"$APPDIR/...\" the product lands in /opt).\n";
        return kFail;
    }
    const bool arm = prog->target == u"linux-arm64";
    Spec s;
    s.arch = p.isSet("arch") ? p.value("arch") : rpm ? (arm ? QStringLiteral("aarch64") : QStringLiteral("x86_64")) : (arm ? QStringLiteral("arm64") : QStringLiteral("amd64"));
    const QStringList ok = rpm ? QStringList{"x86_64", "aarch64"} : QStringList{"amd64", "arm64"};
    if (!ok.contains(s.arch)) { err() << "error: --arch must be " << ok.join(u" or ") << "\n"; return kUsage; }
    if (arm != (s.arch == u"arm64" || s.arch == u"aarch64")) { err() << "error: --arch " << s.arch << " does not match the package's target " << prog->target << "\n"; return kUsage; }
    auto readFile = [](const QString &path, QByteArray *d) { QFile f(path); if (!f.open(QIODevice::ReadOnly)) return false; *d = f.readAll(); return true; };
    if (!readFile(p.value("stub"), &s.stub)) { err() << "error: cannot read " << p.value("stub") << "\n"; return kFail; }
    if (!elfMatches(s.stub, s.arch)) { err() << "error: " << p.value("stub") << " is not a little-endian Linux (ELF) program for " << s.arch << "\n"; return kFail; }
    if (!readFile(pkgPath, &s.upkg)) { err() << "error: cannot read " << pkgPath << "\n"; return kFail; }
    const QString sigPath = p.isSet("signature") ? p.value("signature") : pkgPath + QStringLiteral(".sig");
    if (QFileInfo::exists(sigPath) && !readFile(sigPath, &s.signature)) { err() << "error: cannot read " << sigPath << "\n"; return kFail; }
    if (p.isSet("agent-config")) {
        if (!readFile(p.value("agent-config"), &s.agentConfig)) { err() << "error: cannot read " << p.value("agent-config") << "\n"; return kFail; }
        if (!QJsonDocument::fromJson(s.agentConfig).isObject()) { err() << "error: " << p.value("agent-config") << " is not a JSON object\n"; return kFail; }
    }
    for (const QString &kv : p.values("set"))
        if (!kv.contains(u'=') || kv.startsWith(u'=')) { err() << "error: --set needs NAME=VALUE (got '" << kv << "')\n"; return kUsage; }
    s.sets = p.values("set");
    s.sections = p.value("sections");
    s.product = prog->product;
    s.name = prog->name.isEmpty() ? prog->product : prog->name;
    s.version = prog->version;
    s.description = s.name;
    s.maintainer = p.isSet("maintainer") ? p.value("maintainer") : QStringLiteral("Unknown <root@localhost>");
    // where the setup (running as root) will install: needed to remove it again
    uds::RunOptions ro;
    ro.system = linuxRootContext();
    ro.allowForeignTarget = true;
    QString derr;
    s.instDir = uds::Interpreter::defaultInstallDir(*prog, ro, &derr);
    if (s.instDir.isEmpty()) err() << "warning: cannot work out the install folder (" << derr << "); removing the package will not uninstall the product\n";

    QString berr;
    const QByteArray bytes = rpm ? buildRpm(s, &berr) : buildDeb(s, &berr);
    if (bytes.isEmpty()) { err() << "error: " << berr << "\n"; return kFail; }
    const QString outPath = QFileInfo(p.value("output")).absoluteFilePath();
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(bytes) != bytes.size()) { err() << "error: cannot write " << outPath << "\n"; return kFail; }
    out() << "wrote " << outPath << " (" << debianName(s.product) << " " << nativeVersion(s.version) << ", " << s.arch << ")\n";
    return kOk;
}

} // namespace

int cmdDeb(const QStringList &args) { return cmdLinuxPackage(args, false); }
int cmdRpm(const QStringList &args) { return cmdLinuxPackage(args, true); }
