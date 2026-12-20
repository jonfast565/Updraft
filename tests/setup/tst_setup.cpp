#include "SetupFixture.h"
#include "updraft/core/Result.h"
#include "updraft/core/QtText.h"
#include "../support/TestUtil.h"
#include "updraft/package/Sfx.h"
#include "updraft/package/PackageSignature.h"
#include "updraft/core/Crypto.h"
#include "updraft/setup/Elevation.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/setup/SetupOptions.h"
#include "updraft/setup/SetupSession.h"
#include <QCryptographicHash>

#include <QProcess>
#include <QtEndian>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

using namespace updraft;
using namespace updraft::setup;

class TstSetup : public QObject {
    QTemporaryDir m_dir;
    QString root, upkg;

    static int run(const QString &exe, const QStringList &args, QString *output = nullptr)
    {
        QProcess p;
        p.start(exe, args);
        p.waitForFinished(60000);
        if (output) *output = QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError());
        return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    }

    // A minimal PE image: MZ header, "PE\0\0", optional header magic and an (empty) certificate-table entry.
    static QByteArray fakePe(bool pe32plus)
    {
        QByteArray b(0x400, '\0');
        b[0] = 'M'; b[1] = 'Z';
        qToLittleEndian<quint32>(0x80, b.data() + 0x3c);
        memcpy(b.data() + 0x80, "PE\0\0", 4);
        qToLittleEndian<quint16>(pe32plus ? 0x20b : 0x10b, b.data() + 0x80 + 24);
        return b;
    }
    static int certDirOffset(bool pe32plus) { return 0x80 + 24 + (pe32plus ? 112 : 96) + 4 * 8; }
    // What signtool does: pad to 8 bytes, append the certificate table, point data directory 4 at it.
    static QByteArray authenticodeSign(QByteArray exe, bool pe32plus, const QByteArray &cert)
    {
        while (exe.size() % 8) exe.append('\0');
        const int dir = certDirOffset(pe32plus);
        qToLittleEndian<quint32>(quint32(exe.size()), exe.data() + dir);
        qToLittleEndian<quint32>(quint32(cert.size()), exe.data() + dir + 4);
        return exe + cert;
    }

public:
    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = QFileInfo(m_dir.path()).canonicalFilePath();
        upkg = root + "/hello.upkg";
        QString why;
        REQUIRE_MESSAGE(buildHelloPackage(upkg, &why), qPrintable(why));
    }

    void parsesNsisAndGnuArguments()
    {
        auto o = SetupOptions::parse({"/S", "--package", "a.upkg", "--dry-run", "--sections", "A,B", "--log", "l.txt", "/D=/opt/my app/dir"});
        REQUIRE(o.error.empty());
        REQUIRE((o.silent && o.dryRun && o.sectionsGiven));
        UPDRAFT_COMPARE(o.package, std::string("a.upkg"));
        UPDRAFT_COMPARE(o.sections, (std::vector<std::string>{"A", "B"}));
        UPDRAFT_COMPARE(o.instDir, std::string("/opt/my app/dir"));
        UPDRAFT_COMPARE(SetupOptions::parse({"--uninstall", "/x"}).uninstallDir, std::string("/x"));
        REQUIRE(!SetupOptions::parse({"--nonsense"}).error.empty());
        REQUIRE(!SetupOptions::parse({"--package"}).error.empty());
        REQUIRE(SetupOptions::parse({"--help"}).help);
    }

    void sfxRoundTripAndTamper()
    {
        const QString stub = root + "/stub.bin";
        REQUIRE(updraft::test::writeFile(stub, QByteArray(5000, 'x')));
        const QString sfx = root + "/installer.bin";
        REQUIRE(pkg::Sfx::write(QString(stub).toStdString(), QString(upkg).toStdString(), QString(sfx).toStdString()).ok());
        const auto e = pkg::Sfx::find(QString(sfx).toStdString());
        REQUIRE(e.ok());
        UPDRAFT_COMPARE(e->size, QFileInfo(upkg).size());
        UPDRAFT_COMPARE(e->offset, qint64(5000));
        REQUIRE(pkg::Sfx::copyPackage(QString(sfx).toStdString(), QString(root + "/out.upkg").toStdString()).ok());
        UPDRAFT_COMPARE(updraft::test::readAll(root + "/out.upkg"), updraft::test::readAll(upkg));
        REQUIRE(pkg::Package::inspect((root + "/out.upkg").toStdString()).ok());
        UPDRAFT_COMPARE(pkg::Sfx::find(QString(stub).toStdString()).error().kind, base::Error::Kind::NotFound);
        REQUIRE(!pkg::Sfx::write(QString(sfx).toStdString(), QString(upkg).toStdString(), QString(root + "/twice.bin").toStdString()).ok());   // refuses to wrap an installer in an installer
        // an oversized length in the trailer is rejected, not trusted
        QByteArray bad = updraft::test::readAll(sfx);
        bad.replace(bad.size() - 16, 8, QByteArray::fromHex("ffffffffffffff7f"));
        REQUIRE(updraft::test::writeFile(root + "/bad.bin", bad));
        UPDRAFT_COMPARE(pkg::Sfx::find(QString(root + "/bad.bin").toStdString()).error().kind, base::Error::Kind::Parse);
    }

    void sessionInstallsRecordsAndUninstalls()
    {
        SetupOptions o;
        o.package = updraft::test::u8(upkg);
        o.sandbox = updraft::test::u8(root + "/sb1");
        o.instDir = updraft::test::u8(root + "/sb1/inst");
        o.logFile = updraft::test::u8(root + "/sb1.log");
        SetupSession s(o);
        std::string err;
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        UPDRAFT_COMPARE(s.program().product, std::string("hello-app"));
        UPDRAFT_COMPARE(s.installDir(), o.instDir);
        REQUIRE(!s.needsElevation());
        const auto r = s.install(nullptr);
        REQUIRE_MESSAGE(r.ok, qPrintable(updraft::test::q(r.error)));
        const QString inst = updraft::test::q(o.instDir);
        REQUIRE(QFileInfo::exists(inst + "/bin"));
        REQUIRE(QFileInfo::exists(inst + "/.updraft/install-log.json"));
        REQUIRE(QString::fromUtf8(updraft::test::readAll(updraft::test::q(o.logFile))).contains("Installing"));
        // each line starts with the local time as Qt's ISO date wrote it
        const QString firstLine = QString::fromUtf8(updraft::test::readAll(updraft::test::q(o.logFile))).section('\n', 0, 0);
        const QDateTime stamp = QDateTime::fromString(firstLine.section(' ', 0, 0), Qt::ISODate);
        REQUIRE_MESSAGE((stamp.isValid() && qAbs(stamp.secsTo(QDateTime::currentDateTime())) < 300), qPrintable(firstLine));
        UPDRAFT_COMPARE(firstLine.section(' ', 0, 0), stamp.toString(Qt::ISODate));

        SetupOptions u;
        u.sandbox = updraft::test::u8(o.sandbox);
        u.uninstall = true;
        SetupSession us(u);
        REQUIRE_MESSAGE(us.loadInstalled(o.instDir, &err), err.c_str());
        const auto ur = us.uninstall(nullptr);
        REQUIRE_MESSAGE(ur.ok, qPrintable(updraft::test::q(ur.error)));
        REQUIRE_MESSAGE(!QFileInfo::exists(inst), "the installation directory and its record should be gone");
        const QString sb = updraft::test::q(o.sandbox);
        REQUIRE((!QFileInfo::exists(sb + "/home/Desktop/Hello App") && !QFileInfo::exists(sb + "/home/Desktop/Hello App.command")));
    }

    void dryRunChangesNothing()
    {
        SetupOptions o;
        o.package = updraft::test::u8(upkg);
        o.sandbox = updraft::test::u8(root + "/sb2");
        o.instDir = updraft::test::u8(root + "/sb2/inst");
        o.dryRun = true;
        SetupSession s(o);
        std::string err;
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        REQUIRE(s.install(nullptr).ok);
        REQUIRE(!QFileInfo::exists(updraft::test::q(o.instDir)));
    }

    // ---------- security ----------
    void packageHashIsCheckedOnAPrivateCopy()
    {
        QFile in(upkg);
        REQUIRE(in.open(QIODevice::ReadOnly));
        const QString good = QString::fromLatin1(QCryptographicHash::hash(in.readAll(), QCryptographicHash::Sha256).toHex());
        SetupOptions o;
        o.package = updraft::test::u8(upkg);
        o.sandbox = updraft::test::u8(root + "/sha");
        o.expectedSha256 = updraft::test::u8(QString(64, u'0'));
        std::string err;
        {
            SetupSession s(o);
            REQUIRE(!s.load(&err));
            REQUIRE_MESSAGE(updraft::base::Text::contains(err, "refusing"), err.c_str());
        }
        o.expectedSha256 = updraft::test::u8(good.toUpper());
        SetupSession s(o);
        REQUIRE_MESSAGE(s.load(&err), err.c_str());
        UPDRAFT_COMPARE(updraft::test::q(s.packageSha256()), good);
        REQUIRE(updraft::base::Text::contains(SetupOptions::parse({"--sha256", "xyz"}).error, "64 hex"));
        UPDRAFT_COMPARE(updraft::test::q(SetupOptions::parse({"--sha256", good.toStdString()}).expectedSha256), good);
    }

    void elevatedRelaunchKeepsArgumentsIntact()
    {
        // --elevated used to go after /D=, which swallows the rest of the command line
        const QStringList child = updraft::test::q(Elevation::childArguments({"/S", "--set", "K=a b", "/D=C:\\Program Files\\Acme"}, std::string(64, 'a')));
        UPDRAFT_COMPARE(child.first(), QString("--elevated"));
        const SetupOptions o = SetupOptions::parse(updraft::test::u8(child));
        REQUIRE_MESSAGE(o.error.empty(), o.error.c_str());
        REQUIRE((o.elevated && o.silent));
        UPDRAFT_COMPARE(o.instDir, std::string("C:\\Program Files\\Acme"));
        UPDRAFT_COMPARE(o.expectedSha256, std::string(64, 'a'));
        UPDRAFT_COMPARE(o.vars.at("K"), std::string("a b"));
        // an explicit --sha256 is not doubled, a stray --elevated is not repeated
        UPDRAFT_COMPARE(updraft::test::q(Elevation::childArguments({"--sha256", "x", "--elevated"}, "y")), (QStringList{"--elevated", "--sha256", "x"}));
        // Windows: CommandLineToArgvW rules
        UPDRAFT_COMPARE(updraft::base::Process::windowsCommandLine({"plain", "a b", "", "say \"hi\"", "C:\\a b\\", "C:\\x\\y"}), std::string("plain \"a b\" \"\" \"say \\\"hi\\\"\" \"C:\\a b\\\\\" C:\\x\\y"));
    }

    void installerTrailerWithAHugeSizeIsRejected()
    {
        const QString exe = root + "/bad-trailer.bin";
        QFile f(exe);
        REQUIRE(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(64, 'x'));
        char t[16];
        qToLittleEndian<quint64>(quint64(1) << 63 | 8, t);   // negative when read as qint64
        memcpy(t + 8, "UDSFX001", 8);
        f.write(t, 16);
        f.close();
        const auto r = pkg::Sfx::find(QString(exe).toStdString());
        REQUIRE(!r.ok());
        REQUIRE_MESSAGE(QtBytes::text(r.error().message).contains("corrupt"), r.error().message.c_str());
    }

    void rejectsMissingPackage()
    {
        SetupOptions o;
        o.package = updraft::test::u8(root + "/missing.upkg");
        SetupSession s(o);
        std::string err;
        REQUIRE(!s.load(&err));
        REQUIRE(!err.empty());
        SetupSession embedded{SetupOptions{}};   // this test executable carries no package
        REQUIRE(!embedded.load(&err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "embedded"), err.c_str());
    }

#ifdef UPDRAFT_SETUP_EXE
    void silentCliInstallsAndUninstalls()
    {
        const QString sb = root + "/sb3", inst = sb + "/inst";
        QString out;
        UPDRAFT_COMPARE(run(UPDRAFT_SETUP_EXE, {"/S", "--package", upkg, "--sandbox", sb, "/D=" + inst}, &out), 0);
        REQUIRE(QFileInfo::exists(inst + "/bin"));
        UPDRAFT_COMPARE(run(UPDRAFT_SETUP_EXE, {"/S", "--sandbox", sb, "--uninstall", inst}, &out), 0);
        REQUIRE(!QFileInfo::exists(inst));
        UPDRAFT_COMPARE(run(UPDRAFT_SETUP_EXE, {"/S", "--package", root + "/nope.upkg"}, &out), 1);
        UPDRAFT_COMPARE(run(UPDRAFT_SETUP_EXE, {"--bogus"}, &out), 3);
    }

#ifdef UPDRAFT_SETUP_STATIC_EXE
    // The static stub links no updraft_* library, so the single file installs from an empty directory with no library path.
    void staticStubIsSelfContained()
    {
        const QString dir = root + "/lone";
        REQUIRE(QDir().mkpath(dir));
        const QString sfx = dir + "/hello-setup";
        REQUIRE(pkg::Sfx::write(QString(UPDRAFT_SETUP_STATIC_EXE).toStdString(), QString(upkg).toStdString(), QString(sfx).toStdString()).ok());
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
        {
            QProcess p;
            p.start(
#ifdef Q_OS_MACOS
                "otool", {"-L", sfx}
#else
                "ldd", {sfx}
#endif
            );
            if (p.waitForFinished(15000)) {
                const QString libs = QString::fromLocal8Bit(p.readAllStandardOutput());
                REQUIRE_MESSAGE(!libs.contains("updraft_"), qPrintable(libs));
            }
        }
#endif
        QProcess p;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        for (const char *v : {"DYLD_LIBRARY_PATH", "DYLD_FALLBACK_LIBRARY_PATH", "LD_LIBRARY_PATH"}) env.remove(v);
        p.setProcessEnvironment(env);
        p.setWorkingDirectory(dir);
        const QString sb = root + "/sb5", inst = sb + "/inst";
        p.start(sfx, {"/S", "--sandbox", sb, "/D=" + inst});
        REQUIRE(p.waitForFinished(30000));
        UPDRAFT_COMPARE(p.exitCode(), 0);
        REQUIRE_MESSAGE(QFileInfo::exists(inst + "/bin"), qPrintable(QString::fromLocal8Bit(p.readAllStandardError())));
        // no wizard in this stub: an interactive launch is refused, not a crash
        QProcess q;
        q.start(sfx, {"--sandbox", sb});
        REQUIRE(q.waitForFinished(30000));
        UPDRAFT_COMPARE(q.exitCode(), 3);
    }
#endif

    void signedWindowsInstallerStillFindsItsPackage()
    {
        for (const bool plus : {true, false}) {
            const QString stub = root + "/fake.exe", sfx = root + "/fake-setup.exe";
            REQUIRE(updraft::test::writeFile(stub, fakePe(plus)));
            REQUIRE(pkg::Sfx::write(QString(stub).toStdString(), QString(upkg).toStdString(), QString(sfx).toStdString()).ok());
            const auto plain = pkg::Sfx::find(QString(sfx).toStdString());
            REQUIRE(plain.ok());
            UPDRAFT_COMPARE(plain->size, QFileInfo(upkg).size());
            // sign it: the certificate table now follows the trailer (with alignment padding in between)
            QByteArray exe = updraft::test::readAll(sfx);
            exe.append("x");   // make the trailer end at an odd offset so padding is really exercised
            REQUIRE(updraft::test::writeFile(sfx, exe));
            // (the odd byte would break an unsigned file: that is why the stub is re-appended properly below)
            REQUIRE(updraft::test::writeFile(sfx, authenticodeSign(updraft::test::readAll(root + "/fake-setup.exe").left(plain->offset + plain->size + 16), plus, QByteArray(1203, 'C'))));
            const auto signedPkg = pkg::Sfx::find(QString(sfx).toStdString());
            REQUIRE_MESSAGE(signedPkg.ok(), (signedPkg.ok() ? "" : signedPkg.error().message.c_str()));
            UPDRAFT_COMPARE(signedPkg->offset, plain->offset);
            UPDRAFT_COMPARE(signedPkg->size, plain->size);
            REQUIRE(pkg::Sfx::copyPackage(QString(sfx).toStdString(), QString(root + "/out.upkg").toStdString()).ok());
            UPDRAFT_COMPARE(updraft::test::readAll(root + "/out.upkg"), updraft::test::readAll(upkg));
            // a certificate entry pointing outside the file is ignored (and then there is no trailer at the end)
            QByteArray bad = updraft::test::readAll(sfx);
            qToLittleEndian<quint32>(quint32(bad.size() + 100), bad.data() + certDirOffset(plus));
            REQUIRE(updraft::test::writeFile(sfx, bad));
            REQUIRE(!pkg::Sfx::find(QString(sfx).toStdString()).ok());
        }
    }

    void signCommandRunsAfterTheAppendAndMustNotDamageIt()
    {
        const QString stub = root + "/s-stub.exe", sfx = root + "/s-setup.exe";
        REQUIRE(updraft::test::writeFile(stub, fakePe(true)));
        QString out;
        // harmless "signer"
        UPDRAFT_COMPARE(run(UPDRAFTCTL_EXE, {"sfx", upkg, "--stub", stub, "-o", sfx, "--sign-cmd", QString("%1 -E touch {file}").arg(CMAKE_COMMAND_PATH)}, &out), 0);
        REQUIRE_MESSAGE(out.contains("signed"), qPrintable(out));
        REQUIRE(pkg::Sfx::find(QString(sfx).toStdString()).ok());
        // a "signer" that replaces the file: the installer is rejected
        UPDRAFT_COMPARE(run(UPDRAFTCTL_EXE, {"sfx", upkg, "--stub", stub, "-o", sfx, "--sign-cmd", QString("%1 -E copy %2 {file}").arg(CMAKE_COMMAND_PATH, stub)}, &out), 1);
        REQUIRE_MESSAGE(out.contains("damaged"), qPrintable(out));
        // a failing signer fails the build
        UPDRAFT_COMPARE(run(UPDRAFTCTL_EXE, {"sfx", upkg, "--stub", stub, "-o", sfx, "--sign-cmd", QString("%1 -E false {file}").arg(CMAKE_COMMAND_PATH)}, &out), 1);
        // the command must name the installer
        UPDRAFT_COMPARE(run(UPDRAFTCTL_EXE, {"sfx", upkg, "--stub", stub, "-o", sfx, "--sign-cmd", "true"}, &out), 2);
    }

    void singleFileInstaller()
    {
        const QString sfx = root + "/hello-setup";
        REQUIRE(pkg::Sfx::write(QString(UPDRAFT_SETUP_EXE).toStdString(), QString(upkg).toStdString(), QString(sfx).toStdString()).ok());
        const QString sb = root + "/sb4", inst = sb + "/inst";
        QString out;
        UPDRAFT_COMPARE(run(sfx, {"/S", "--sandbox", sb, "/D=" + inst}, &out), 0);
        REQUIRE_MESSAGE(QFileInfo::exists(inst + "/bin"), qPrintable(out));
        REQUIRE_MESSAGE(out.contains("not signature-checked"), qPrintable(out));   // no key anywhere: said, not silent
    }

    void signedPackagesWithAPublicKey()
    {
        QFile in(upkg);
        REQUIRE(in.open(QIODevice::ReadOnly));
        const QByteArray bytes = in.readAll();
        const QString hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        const auto kp = crypto::generateKeyPair();
        const QString pub = crypto::toBase64(kp.publicKey);
        const QByteArray sig = QtBytes::fromStd(pkg::PackageSignature::sign((hash).toStdString(), bytes.size(), QtBytes::view(kp.secretKey)));
        const QString signedPkg = root + "/signed.upkg";
        QFile::remove(signedPkg);
        REQUIRE(QFile::copy(upkg, signedPkg));
        QString out;

        // --package + FILE.sig
        REQUIRE(updraft::test::writeFile(signedPkg + ".sig", sig));
        UPDRAFT_COMPARE(run(UPDRAFT_SETUP_EXE, {"/S", "--package", signedPkg, "--public-key", pub, "--sandbox", root + "/sig1", "/D=" + root + "/sig1/inst"}, &out), 0);
        REQUIRE_MESSAGE(!out.contains("not signature-checked"), qPrintable(out));
        QFile::remove(signedPkg + ".sig");
        REQUIRE(run(UPDRAFT_SETUP_EXE, {"/S", "--package", signedPkg, "--public-key", pub, "--sandbox", root + "/sig2", "/D=" + root + "/sig2/inst"}, &out) != 0);
        REQUIRE_MESSAGE(out.contains("not signed"), qPrintable(out));
        REQUIRE(!QFileInfo::exists(root + "/sig2/inst"));

        // single-file installer with the signature embedded (UDSFX002); stripping it (UDSFX001) is refused
        const QString sfx = root + "/signed-setup", bare = root + "/unsigned-setup";
        REQUIRE(pkg::Sfx::write(QString(UPDRAFT_SETUP_EXE).toStdString(), QString(upkg).toStdString(), QString(sfx).toStdString(), QtBytes::view(sig)).ok());
        REQUIRE(pkg::Sfx::write(QString(UPDRAFT_SETUP_EXE).toStdString(), QString(upkg).toStdString(), QString(bare).toStdString()).ok());
        const auto e = pkg::Sfx::find(QString(sfx).toStdString());
        REQUIRE((e.ok() && e->size == bytes.size() && e->sigSize == sig.size()));
        UPDRAFT_COMPARE(QtBytes::fromStd(*pkg::Sfx::readSignature(QString(sfx).toStdString())), sig);
        UPDRAFT_COMPARE(run(sfx, {"/S", "--public-key", pub, "--sandbox", root + "/sig3", "/D=" + root + "/sig3/inst"}, &out), 0);
        REQUIRE_MESSAGE(QFileInfo::exists(root + "/sig3/inst/bin"), qPrintable(out));
        REQUIRE(run(bare, {"/S", "--public-key", pub, "--sandbox", root + "/sig4", "/D=" + root + "/sig4/inst"}, &out) != 0);
        REQUIRE_MESSAGE(out.contains("not signed"), qPrintable(out));
        // a signature for another package does not transfer
        REQUIRE(pkg::Sfx::write(QString(UPDRAFT_SETUP_EXE).toStdString(), QString(upkg).toStdString(), QString(root + "/wrong-setup").toStdString(), QtBytes::view(QtBytes::fromStd(pkg::PackageSignature::sign((QString(64, u'0')).toStdString(), bytes.size(), QtBytes::view(kp.secretKey))))).ok());
        REQUIRE(run(root + "/wrong-setup", {"/S", "--public-key", pub, "--sandbox", root + "/sig5", "/D=" + root + "/sig5/inst"}, &out) != 0);
        REQUIRE_MESSAGE(out.contains("different package"), qPrintable(out));
    }
#endif
};

UPDRAFT_CASE(TstSetup, parsesNsisAndGnuArguments)
UPDRAFT_CASE(TstSetup, sfxRoundTripAndTamper)
UPDRAFT_CASE(TstSetup, sessionInstallsRecordsAndUninstalls)
UPDRAFT_CASE(TstSetup, dryRunChangesNothing)
UPDRAFT_CASE(TstSetup, packageHashIsCheckedOnAPrivateCopy)
UPDRAFT_CASE(TstSetup, elevatedRelaunchKeepsArgumentsIntact)
UPDRAFT_CASE(TstSetup, installerTrailerWithAHugeSizeIsRejected)
UPDRAFT_CASE(TstSetup, rejectsMissingPackage)
UPDRAFT_CASE(TstSetup, silentCliInstallsAndUninstalls)
UPDRAFT_CASE(TstSetup, staticStubIsSelfContained)
UPDRAFT_CASE(TstSetup, signedWindowsInstallerStillFindsItsPackage)
UPDRAFT_CASE(TstSetup, signCommandRunsAfterTheAppendAndMustNotDamageIt)
UPDRAFT_CASE(TstSetup, singleFileInstaller)
UPDRAFT_CASE(TstSetup, signedPackagesWithAPublicKey)
