// .deb and .rpm written by updraftctl: our own readers check the container formats (structure, digests, payload), and
// /bin/sh runs the maintainer scripts against a scratch root so removal vs upgrade is proven, not assumed.
#include "NativePackaging.h"
#include "updraft/base/Text.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

using namespace updraft::nativepkg;

namespace {

// The writer works on std::string; the readers below on Qt types.
QByteArray buildDeb(const Spec &s, QString *why)
{
    std::string w;
    const std::string b = LinuxPackage::buildDeb(s, &w);
    *why = QString::fromStdString(w);
    return QByteArray::fromStdString(b);
}
QByteArray buildRpm(const Spec &s, QString *why)
{
    std::string w;
    const std::string b = LinuxPackage::buildRpm(s, &w);
    *why = QString::fromStdString(w);
    return QByteArray::fromStdString(b);
}
QString nativeVersion(const char *v) { return QString::fromStdString(LinuxPackage::nativeVersion(v)); }
QString debianName(const char *v) { return QString::fromStdString(LinuxPackage::debianName(v)); }
QString setupDirFor(const char *v) { return QString::fromStdString(LinuxPackage::setupDirFor(v)); }
QByteArray bytes(const std::string &s) { return QByteArray::fromStdString(s); }

QByteArray elf(quint16 machine)
{
    QByteArray b(64, '\0');
    b.replace(0, 4, "\x7f""ELF");
    b[4] = 2; b[5] = 1;
    b[18] = char(machine & 0xff); b[19] = char(machine >> 8);
    return b + "fake";
}

Spec sample()
{
    Spec s;
    s.product = "Acme_Tool";
    s.name = "Acme Tool";
    s.version = "1.2.0-beta.1";
    s.description = "Acme Tool";
    s.maintainer = "Ops <ops@example.com>";
    s.arch = "amd64";
    s.stub = elf(0x3E).toStdString();
    s.upkg = QByteArray("not really a package, but bytes\n").repeated(40).toStdString();
    s.sets = {"EDITION=pro", "NAME=O'Brien"};
    s.sections = "MAIN,DOCS";
    s.instDir = "/opt/acme-tool";
    return s;
}

bool writeFile(const QString &path, const QByteArray &d, bool exec = false)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(d) != d.size()) return false;
    if (exec) f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
    return true;
}

// a stand-in for updraft-setup that records how it was called
const QByteArray kAgentJson1 = R"({"report":{"url":"https://fleet.example/v1/report"}})";
const QByteArray kAgentJson2 = R"({"report":{"url":"https://fleet.example/v1/report","token":"t"}})";
const QByteArray kFakeSetup = "#!/bin/sh\necho \"$@\" >> \"$UPDRAFT_PKG_ROOT/calls.log\"\n";

int runSh(const QString &script, const QStringList &args, const QString &root, QByteArray *output = nullptr)
{
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("UPDRAFT_PKG_ROOT", root);
    p.setProcessEnvironment(env);
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start("/bin/sh", QStringList{script} + args);
    p.waitForFinished(20000);
    if (output) *output = p.readAll();
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
}

struct ArMember { QString name; QByteArray data; };

bool readAr(const QByteArray &b, QList<ArMember> *out, QString *why)
{
    if (!b.startsWith("!<arch>\n")) { *why = "no ar magic"; return false; }
    int pos = 8;
    while (pos < b.size()) {
        if (pos + 60 > b.size() || b.mid(pos + 58, 2) != "`\n") { *why = "bad member header at " + QString::number(pos); return false; }
        const QString name = QString::fromLatin1(b.mid(pos, 16)).trimmed();
        bool ok = false;
        const int size = b.mid(pos + 48, 10).trimmed().toInt(&ok);
        if (!ok || pos + 60 + size > b.size()) { *why = "bad size"; return false; }
        out->append({name, b.mid(pos + 60, size)});
        pos += 60 + size + (size % 2);
    }
    return true;
}

// ustar: name -> data; directories are listed with a trailing '/'
bool readTar(const QByteArray &t, QMap<QString, QByteArray> *files, QMap<QString, int> *modes)
{
    int pos = 0;
    while (pos + 512 <= t.size()) {
        const QByteArray h = t.mid(pos, 512);
        if (h.count('\0') == 512) return true;
        QString name = QString::fromLatin1(h.left(100)).section(QChar(0), 0, 0);
        const QString prefix = QString::fromLatin1(h.mid(345, 155)).section(QChar(0), 0, 0);
        if (!prefix.isEmpty()) name = prefix + '/' + name;
        const int size = h.mid(124, 12).trimmed().toInt(nullptr, 8);
        (*files)[name] = t.mid(pos + 512, size);
        if (modes) (*modes)[name] = h.mid(100, 8).trimmed().toInt(nullptr, 8);
        pos += 512 + (size + 511) / 512 * 512;
    }
    return false;
}

struct Ent { int type = 0, count = 0; QByteArray data; };
struct Hdr {
    QMap<int, Ent> e;
    QByteArray raw;   // the whole header, as the digests cover it
    int end = 0;
};

quint32 u32(const QByteArray &b, int p) { return (quint32(quint8(b[p])) << 24) | (quint32(quint8(b[p + 1])) << 16) | (quint32(quint8(b[p + 2])) << 8) | quint32(quint8(b[p + 3])); }

bool readHdr(const QByteArray &b, int pos, int region, Hdr *h, QString *why)
{
    if (b.mid(pos, 8) != QByteArray("\x8e\xad\xe8\x01\0\0\0\0", 8)) { *why = "bad header magic"; return false; }
    const int n = int(u32(b, pos + 8)), dl = int(u32(b, pos + 12));
    const int idx = pos + 16, store = idx + n * 16;
    if (store + dl > b.size()) { *why = "header overruns the file"; return false; }
    for (int i = 0; i < n; ++i) {
        const int tag = int(u32(b, idx + i * 16)), type = int(u32(b, idx + i * 16 + 4)), off = int(u32(b, idx + i * 16 + 8)), cnt = int(u32(b, idx + i * 16 + 12));
        if (i == 0) {
            // the region entry: its trailer sits at its offset and says how many entries the region covers
            if (tag != region || type != 7 || cnt != 16) { *why = "no region entry"; return false; }
            if (int(u32(b, store + off)) != region || int(u32(b, store + off + 8)) != -(n * 16)) { *why = "bad region trailer"; return false; }
            continue;
        }
        if (off < 0 || off > dl) { *why = QString("entry %1 offset out of range").arg(tag); return false; }
        h->e[tag] = {type, cnt, b.mid(store + off, dl - off)};
    }
    h->end = store + dl;
    h->raw = b.mid(pos, h->end - pos);
    return true;
}

QStringList strs(const Ent &e)
{
    QStringList l;
    int p = 0;
    for (int i = 0; i < e.count; ++i) {
        const int z = e.data.indexOf('\0', p);
        l << QString::fromUtf8(e.data.mid(p, z - p));
        p = z + 1;
    }
    return l;
}
QList<quint32> ints(const Ent &e) { QList<quint32> l; for (int i = 0; i < e.count; ++i) l << u32(e.data, i * 4); return l; }
QString str(const Ent &e) { return strs(e).value(0); }

} // namespace

class TstLinuxPackaging : public QObject {
public:
    void namesAndVersionsMapToWhatDpkgAndRpmAccept()
    {
        UPDRAFT_COMPARE(nativeVersion("1.2.0"), QString("1.2.0"));
        UPDRAFT_COMPARE(nativeVersion("1.2.0-beta.1"), QString("1.2.0~beta.1"));   // sorts before 1.2.0
        UPDRAFT_COMPARE(nativeVersion("2.0.0-rc-2"), QString("2.0.0~rc.2"));
        UPDRAFT_COMPARE(debianName("Acme_Tool"), QString("acme-tool"));
        UPDRAFT_COMPARE(debianName("a"), QString("a-app"));
        UPDRAFT_COMPARE(debianName("Notes+Pro 2"), QString("notes+pro-2"));
        UPDRAFT_COMPARE(setupDirFor("Acme_Tool"), QString("/usr/lib/updraft/setup/acme-tool"));
        const std::string a = updraft::base::Text::join(LinuxPackage::silentSetupArguments({"A=b c", "N=O'Brien"}, "MAIN,DOCS"), " ");
        UPDRAFT_COMPARE(QString::fromStdString(a), QString("/S --set 'A=b c' --set 'N=O'\\''Brien' --sections 'MAIN,DOCS'"));
    }

    void debHasTheMembersAndFilesDpkgExpects()
    {
        const Spec s = sample();
        QString why;
        const QByteArray deb = buildDeb(s, &why);
        REQUIRE_MESSAGE(!deb.isEmpty(), qPrintable(why));
        QList<ArMember> m;
        REQUIRE_MESSAGE(readAr(deb, &m, &why), qPrintable(why));
        UPDRAFT_COMPARE(m.size(), 3);
        UPDRAFT_COMPARE(m[0].name, QString("debian-binary"));      // dpkg wants these first, in this order, with no '/' suffix
        UPDRAFT_COMPARE(m[0].data, QByteArray("2.0\n"));
        UPDRAFT_COMPARE(m[1].name, QString("control.tar"));
        UPDRAFT_COMPARE(m[2].name, QString("data.tar"));

        QMap<QString, QByteArray> ctl, data;
        QMap<QString, int> ctlModes;
        REQUIRE(readTar(m[1].data, &ctl, &ctlModes));
        REQUIRE(readTar(m[2].data, &data, nullptr));
        const QString control = QString::fromUtf8(ctl["./control"]);
        REQUIRE_MESSAGE((control.contains("Package: acme-tool\n") && control.contains("Version: 1.2.0~beta.1\n") && control.contains("Architecture: amd64\n") &&
                     control.contains("Maintainer: Ops <ops@example.com>\n") && control.contains("Installed-Size: 2\n")), qPrintable(control));
        UPDRAFT_COMPARE(ctlModes["./postinst"], 0755);
        UPDRAFT_COMPARE(ctlModes["./prerm"], 0755);
        const QString dir = "./usr/lib/updraft/setup/acme-tool/";
        UPDRAFT_COMPARE(data[dir + "setup.upkg"], bytes(s.upkg));
        UPDRAFT_COMPARE(data[dir + "updraft-setup"], bytes(s.stub));
        REQUIRE(data.contains("./usr/lib/updraft/setup/"));
        // every file's md5 is listed
        for (const QString &name : {QString("setup.upkg"), QString("updraft-setup")}) {
            const QString line = QString::fromLatin1(QCryptographicHash::hash(data[dir + name], QCryptographicHash::Md5).toHex()) + "  usr/lib/updraft/setup/acme-tool/" + name;
            REQUIRE_MESSAGE(QString::fromUtf8(ctl["./md5sums"]).contains(line), qPrintable(line));
        }
        REQUIRE(!data.contains(dir + "agent.json"));   // only with --agent-config
    }

    // the whole point of the hooks: remove uninstalls the product, upgrade must not
    void debScriptsRunSetupOnConfigureAndUninstallOnlyOnRemove()
    {
        const Spec s = sample();
        QString why;
        QList<ArMember> m;
        REQUIRE(readAr(buildDeb(s, &why), &m, &why));
        QMap<QString, QByteArray> ctl;
        REQUIRE(readTar(m[1].data, &ctl, nullptr));
        QTemporaryDir root;
        const QString setupDir = root.path() + "/usr/lib/updraft/setup/acme-tool";
        REQUIRE(writeFile(setupDir + "/updraft-setup", kFakeSetup, true));
        REQUIRE(writeFile(root.path() + "/postinst", ctl["./postinst"]));
        REQUIRE(writeFile(root.path() + "/prerm", ctl["./prerm"]));
        auto calls = [&] { QFile f(root.path() + "/calls.log"); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); };

        UPDRAFT_COMPARE(runSh(root.path() + "/postinst", {"configure"}, root.path()), 0);
        UPDRAFT_COMPARE(calls().trimmed(), QString("--package %1/setup.upkg --log %2/var/log/updraft/acme-tool-setup.log /S --set EDITION=pro --set NAME=O'Brien --sections MAIN,DOCS")
                                        .arg(setupDir, root.path()));
        REQUIRE(QFileInfo(root.path() + "/var/log/updraft").isDir());
        QFile::remove(root.path() + "/calls.log");

        for (const QString &verb : {"upgrade", "failed-upgrade", "deconfigure"}) {
            UPDRAFT_COMPARE(runSh(root.path() + "/prerm", {verb, "1.3.0"}, root.path()), 0);
            REQUIRE_MESSAGE(calls().isEmpty(), qPrintable(verb + " must not uninstall the product"));
        }
        UPDRAFT_COMPARE(runSh(root.path() + "/prerm", {"remove"}, root.path()), 0);
        REQUIRE_MESSAGE(calls().contains("--uninstall /opt/acme-tool /S"), qPrintable(calls()));
        // postinst ignores everything but configure (e.g. abort-upgrade)
        QFile::remove(root.path() + "/calls.log");
        UPDRAFT_COMPARE(runSh(root.path() + "/postinst", {"abort-upgrade"}, root.path()), 0);
        REQUIRE(calls().isEmpty());
    }

    void rpmContainerIsConsistent()
    {
        Spec s = sample();
        s.arch = "x86_64";
        s.agentConfig = kAgentJson2.toStdString();
        QString why;
        const QByteArray rpm = buildRpm(s, &why);
        REQUIRE_MESSAGE(!rpm.isEmpty(), qPrintable(why));
        UPDRAFT_COMPARE(u32(rpm, 0), quint32(0xedabeedb));
        UPDRAFT_COMPARE(rpm.mid(4, 2), QByteArray("\x03\x00", 2));
        UPDRAFT_COMPARE(QString::fromLatin1(rpm.mid(10, 66)).section(QChar(0), 0, 0), QString("acme-tool-1.2.0~beta.1-1"));

        Hdr sig, main;
        REQUIRE_MESSAGE(readHdr(rpm, 96, 62, &sig, &why), qPrintable(why));
        const int mainPos = (sig.end + 7) / 8 * 8;              // the signature header is padded to 8 bytes
        REQUIRE_MESSAGE(readHdr(rpm, mainPos, 63, &main, &why), qPrintable(why));
        QByteArray payload = rpm.mid(main.end);

        // the signature header's digests really cover this header and payload
        UPDRAFT_COMPARE(str(sig.e[273]), QString::fromLatin1(QCryptographicHash::hash(main.raw, QCryptographicHash::Sha256).toHex()));
        UPDRAFT_COMPARE(str(sig.e[269]), QString::fromLatin1(QCryptographicHash::hash(main.raw, QCryptographicHash::Sha1).toHex()));
        UPDRAFT_COMPARE(sig.e[1004].data.left(16), QCryptographicHash::hash(main.raw + payload, QCryptographicHash::Md5));
        UPDRAFT_COMPARE(int(ints(sig.e[1000]).value(0)), main.raw.size() + payload.size());

        UPDRAFT_COMPARE(str(main.e[1000]), QString("acme-tool"));
        UPDRAFT_COMPARE(str(main.e[1001]), QString("1.2.0~beta.1"));
        UPDRAFT_COMPARE(str(main.e[1022]), QString("x86_64"));
        UPDRAFT_COMPARE(str(main.e[1021]), QString("linux"));
        UPDRAFT_COMPARE(str(main.e[1124]), QString("cpio"));
        UPDRAFT_COMPARE(ints(main.e[5011]).value(0), 8u);   // SHA-256 file digests
        UPDRAFT_COMPARE(str(main.e[1125]), QString("gzip"));   // rpm has no "identity" payload: a real rpm refused it
        UPDRAFT_COMPARE(strs(main.e[5092]).value(0), QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex()));   // the payload digest rpm insists on
        UPDRAFT_COMPARE(ints(main.e[5093]).value(0), 8u);
        // unwrap the gzip: stored deflate blocks, then crc32 and size
        REQUIRE(payload.startsWith(QByteArray("\x1f\x8b\x08", 3)));
        QByteArray raw;
        {
            int q = 10;
            for (bool last = false; !last;) {
                last = payload[q] & 1;
                UPDRAFT_COMPARE(int(payload[q] & 6), 0);   // stored block
                const int n = quint8(payload[q + 1]) | (quint8(payload[q + 2]) << 8);
                raw += payload.mid(q + 5, n);
                q += 5 + n;
            }
            UPDRAFT_COMPARE(int(quint8(payload[q + 4])) | (quint8(payload[q + 5]) << 8) | (quint8(payload[q + 6]) << 16) | (quint8(payload[q + 7]) << 24), int(raw.size()));
        }
        UPDRAFT_COMPARE(int(ints(sig.e[1007]).value(0)), raw.size());   // the uncompressed size
        payload = raw;

        // file list: dirnames + basenames reassemble to the paths, in the order of the payload
        const QStringList dirs = strs(main.e[1118]), bases = strs(main.e[1117]), digests = strs(main.e[1035]);
        const QList<quint32> dirIdx = ints(main.e[1116]), sizes = ints(main.e[1028]);
        QStringList paths;
        for (int i = 0; i < bases.size(); ++i) paths << dirs[int(dirIdx[i])] + bases[i];
        const QString base = "/usr/lib/updraft/setup/acme-tool";
        UPDRAFT_COMPARE(paths, (QStringList{base, base + "/agent.json", base + "/setup.upkg", base + "/updraft-setup"}));

        int pos = 0, i = 0;
        QMap<QString, QByteArray> contents;
        for (;; ++i) {
            REQUIRE_MESSAGE(payload.mid(pos, 6) == "070701", "cpio newc magic");
            const quint32 size = payload.mid(pos + 6 + 6 * 8, 8).toUInt(nullptr, 16), nameSize = payload.mid(pos + 6 + 11 * 8, 8).toUInt(nullptr, 16);
            const QString name = QString::fromUtf8(payload.mid(pos + 110, int(nameSize) - 1));
            int p = pos + 110 + int(nameSize);
            p = (p + 3) / 4 * 4;
            if (name == "TRAILER!!!") break;
            REQUIRE(i < paths.size());
            UPDRAFT_COMPARE(name, "." + paths[i]);
            contents[paths[i]] = payload.mid(p, int(size));
            UPDRAFT_COMPARE(int(size), int(sizes[i]));
            if (!digests[i].isEmpty()) UPDRAFT_COMPARE(digests[i], QString::fromLatin1(QCryptographicHash::hash(contents[paths[i]], QCryptographicHash::Sha256).toHex()));
            pos = (p + int(size) + 3) / 4 * 4;
        }
        UPDRAFT_COMPARE(i, int(paths.size()));
        UPDRAFT_COMPARE(contents[base + "/setup.upkg"], bytes(s.upkg));
    }

    void rpmModesAndRequiresFollowTheFormat()
    {
        Spec s = sample();
        s.arch = "x86_64";
        QString why;
        const QByteArray rpm = buildRpm(s, &why);
        Hdr sig, main;
        REQUIRE(readHdr(rpm, 96, 62, &sig, &why));
        REQUIRE_MESSAGE(readHdr(rpm, (sig.end + 7) / 8 * 8, 63, &main, &why), qPrintable(why));
        const Ent &modes = main.e[1030];
        UPDRAFT_COMPARE(modes.type, 3);
        const auto mode = [&](int i) { return (quint16(quint8(modes.data[i * 2])) << 8) | quint16(quint8(modes.data[i * 2 + 1])); };
        UPDRAFT_COMPARE(int(mode(0)), 040755);    // the product's own folder
        UPDRAFT_COMPARE(int(mode(1)), 0100644);   // setup.upkg
        UPDRAFT_COMPARE(int(mode(2)), 0100755);   // updraft-setup
        const QStringList req = strs(main.e[1049]);
        REQUIRE((req.contains("rpmlib(PayloadFilesHavePrefix)") && req.contains("rpmlib(FileDigests)") && req.contains("/bin/sh")));
        UPDRAFT_COMPARE(str(main.e[1086]), QString("/bin/sh"));
    }

    // %preun gets the number of versions left: only 0 (a real erase) may uninstall; 1 is an upgrade
    void rpmScriptsUninstallOnlyOnRealErase()
    {
        Spec s = sample();
        s.arch = "x86_64";
        s.agentConfig = "{\"a\":1}";
        QString why;
        const QByteArray rpm = buildRpm(s, &why);
        Hdr sig, main;
        REQUIRE(readHdr(rpm, 96, 62, &sig, &why));
        REQUIRE(readHdr(rpm, (sig.end + 7) / 8 * 8, 63, &main, &why));
        QTemporaryDir root;
        const QString setupDir = root.path() + "/usr/lib/updraft/setup/acme-tool";
        REQUIRE(writeFile(setupDir + "/updraft-setup", kFakeSetup, true));
        REQUIRE(writeFile(setupDir + "/agent.json", "{\"a\":1}"));
        REQUIRE(writeFile(root.path() + "/post", str(main.e[1024]).toUtf8()));
        REQUIRE(writeFile(root.path() + "/preun", str(main.e[1025]).toUtf8()));
        auto calls = [&] { QFile f(root.path() + "/calls.log"); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); };

        // %post: install ($1 = 1) and upgrade ($1 = 2) both (re)run the setup, and the agent config is placed once
        UPDRAFT_COMPARE(runSh(root.path() + "/post", {"1"}, root.path()), 0);
        REQUIRE(calls().contains("/S --set EDITION=pro"));
        UPDRAFT_COMPARE(QFile(root.path() + "/etc/updraft/agent.json").size(), qint64(7));
        REQUIRE(writeFile(root.path() + "/etc/updraft/agent.json", "{\"mine\":true}"));   // an admin's own config
        UPDRAFT_COMPARE(runSh(root.path() + "/post", {"2"}, root.path()), 0);
        QFile f(root.path() + "/etc/updraft/agent.json");
        REQUIRE(f.open(QIODevice::ReadOnly));
        UPDRAFT_COMPARE(f.readAll(), QByteArray("{\"mine\":true}"));
        QFile::remove(root.path() + "/calls.log");

        UPDRAFT_COMPARE(runSh(root.path() + "/preun", {"1"}, root.path()), 0);
        REQUIRE_MESSAGE(calls().isEmpty(), "an upgrade must not uninstall the product");
        UPDRAFT_COMPARE(runSh(root.path() + "/preun", {"0"}, root.path()), 0);
        REQUIRE_MESSAGE(calls().contains("--uninstall /opt/acme-tool /S"), qPrintable(calls()));
    }

    // the command: it works out the install folder from the script and refuses what cannot work on the target
    void commandChecksStubArchitectureAndPackageTarget()
    {
        QTemporaryDir d;
        REQUIRE(writeFile(d.path() + "/payload/a.txt", "hi"));
        REQUIRE(writeFile(d.path() + "/t.uds", "Product \"acme-tool\"\nName \"Acme Tool\"\nVersion 1.2.0-beta.1\nRequestExecutionLevel admin\n"
                                              "InstallDir \"$APPDIR/acme-tool\"\nSection \"m\" MAIN /required\n  File \"a.txt\"\nSectionEnd\n"));
        auto ctl = [&](const QStringList &a, QString *text) {
            QProcess p;
            p.setProcessChannelMode(QProcess::MergedChannels);
            p.start(UPDRAFTCTL_EXE, a);
            p.waitForFinished(30000);
            *text = QString::fromUtf8(p.readAll());
            return p.exitCode();
        };
        QString t;
        UPDRAFT_COMPARE(ctl({"package", d.path() + "/t.uds", "--payload", d.path() + "/payload", "-p", "linux-x64", "-o", d.path() + "/lin.upkg"}, &t), 0);
        UPDRAFT_COMPARE(ctl({"package", d.path() + "/t.uds", "--payload", d.path() + "/payload", "-p", "linux-arm64", "-o", d.path() + "/arm.upkg"}, &t), 0);
        UPDRAFT_COMPARE(ctl({"package", d.path() + "/t.uds", "--payload", d.path() + "/payload", "-p", "macos-arm64", "-o", d.path() + "/mac.upkg"}, &t), 0);
        REQUIRE(writeFile(d.path() + "/setup-x64", elf(0x3E)));
        REQUIRE(writeFile(d.path() + "/setup-arm", elf(0xB7)));
        REQUIRE(writeFile(d.path() + "/setup-mac", QByteArray("\xcf\xfa\xed\xfe") + QByteArray(80, '\0')));
        REQUIRE(writeFile(d.path() + "/agent.json", kAgentJson1));
        REQUIRE(writeFile(d.path() + "/bad.json", "[1]"));

        // a per-user script cannot be wrapped: the package installs as root and would use root's home folder
        REQUIRE(writeFile(d.path() + "/u.uds", "Product \"acme-user\"\nName \"Acme User\"\nVersion 1.0.0\nInstallDir \"$APPDIR/acme-user\"\nSection \"m\" MAIN /required\n  File \"a.txt\"\nSectionEnd\n"));
        UPDRAFT_COMPARE(ctl({"package", d.path() + "/u.uds", "--payload", d.path() + "/payload", "-p", "linux-x64", "-o", d.path() + "/user.upkg"}, &t), 0);
        for (const char *kind : {"deb", "rpm"}) {
            UPDRAFT_COMPARE(ctl({kind, d.path() + "/user.upkg", "-o", d.path() + "/u.out", "--stub", d.path() + "/setup-x64"}, &t), 1);
            REQUIRE_MESSAGE((t.contains("RequestExecutionLevel admin") && !QFileInfo::exists(d.path() + "/u.out")), qPrintable(t));
        }

        UPDRAFT_COMPARE(ctl({"deb", d.path() + "/lin.upkg", "-o", d.path() + "/a.deb", "--stub", d.path() + "/setup-x64", "--agent-config", d.path() + "/agent.json"}, &t), 0);
        REQUIRE_MESSAGE(t.contains("acme-tool 1.2.0~beta.1, amd64"), qPrintable(t));
        QList<ArMember> m;
        QString why;
        QFile deb(d.path() + "/a.deb");
        REQUIRE(deb.open(QIODevice::ReadOnly));
        REQUIRE(readAr(deb.readAll(), &m, &why));
        QMap<QString, QByteArray> data, ctlFiles;
        REQUIRE(readTar(m[2].data, &data, nullptr));
        REQUIRE(readTar(m[1].data, &ctlFiles, nullptr));
        REQUIRE(data.contains("./usr/lib/updraft/setup/acme-tool/agent.json"));
        REQUIRE_MESSAGE(QString::fromUtf8(ctlFiles["./prerm"]).contains("--uninstall '/opt/acme-tool'"), "the install folder comes from the script's $APPDIR");

        UPDRAFT_COMPARE(ctl({"rpm", d.path() + "/arm.upkg", "-o", d.path() + "/a.rpm", "--stub", d.path() + "/setup-arm"}, &t), 0);
        REQUIRE_MESSAGE(t.contains("aarch64"), qPrintable(t));
        // wrong stub for the architecture, a macOS program, a package for another OS, mismatched --arch, a bad agent config
        REQUIRE(ctl({"deb", d.path() + "/lin.upkg", "-o", d.path() + "/b.deb", "--stub", d.path() + "/setup-arm"}, &t) != 0);
        REQUIRE_MESSAGE(t.contains("not a little-endian Linux"), qPrintable(t));
        REQUIRE(ctl({"deb", d.path() + "/lin.upkg", "-o", d.path() + "/b.deb", "--stub", d.path() + "/setup-mac"}, &t) != 0);
        REQUIRE(ctl({"deb", d.path() + "/mac.upkg", "-o", d.path() + "/b.deb", "--stub", d.path() + "/setup-x64"}, &t) != 0);
        REQUIRE_MESSAGE(t.contains("needs a linux package"), qPrintable(t));
        REQUIRE(ctl({"deb", d.path() + "/lin.upkg", "-o", d.path() + "/b.deb", "--stub", d.path() + "/setup-x64", "--arch", "arm64"}, &t) != 0);
        REQUIRE(ctl({"deb", d.path() + "/lin.upkg", "-o", d.path() + "/b.deb", "--stub", d.path() + "/setup-x64", "--agent-config", d.path() + "/bad.json"}, &t) != 0);
        REQUIRE(ctl({"deb", d.path() + "/lin.upkg", "-o", d.path() + "/b.deb"}, &t) != 0);   // --stub is required
        REQUIRE(!QFileInfo::exists(d.path() + "/b.deb"));
    }

    void withoutAnInstallFolderNothingIsUninstalled()
    {
        Spec s = sample();
        s.instDir.clear();
        UPDRAFT_COMPARE(LinuxPackage::preRemoveBody(s), std::string(":\n"));
    }
};

UPDRAFT_CASE(TstLinuxPackaging, namesAndVersionsMapToWhatDpkgAndRpmAccept)
UPDRAFT_CASE(TstLinuxPackaging, debHasTheMembersAndFilesDpkgExpects)
UPDRAFT_CASE(TstLinuxPackaging, debScriptsRunSetupOnConfigureAndUninstallOnlyOnRemove)
UPDRAFT_CASE(TstLinuxPackaging, rpmContainerIsConsistent)
UPDRAFT_CASE(TstLinuxPackaging, rpmModesAndRequiresFollowTheFormat)
UPDRAFT_CASE(TstLinuxPackaging, rpmScriptsUninstallOnlyOnRealErase)
UPDRAFT_CASE(TstLinuxPackaging, commandChecksStubArchitectureAndPackageTarget)
UPDRAFT_CASE(TstLinuxPackaging, withoutAnInstallFolderNothingIsUninstalled)
