#include "SetupFixture.h"
#include "support/Bytes.h"
#include "support/DateTime.h"
#include "support/Dir.h"
#include "support/File.h"
#include "support/FileInfo.h"
#include "support/Process.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/package/PackageSignature.h"
#include "updraft/package/Sfx.h"
#include "updraft/setup/ElevatedInstall.h"
#include "updraft/setup/Elevation.h"
#include "updraft/setup/SetupOptions.h"
#include "updraft/setup/SetupSession.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::setup;

class TstSetup
{
    ::updraft::test::TempDir m_dir;
    std::string root;
    std::string upkg;

    // Windows starts only a program whose name says so
#ifdef _WIN32
    static constexpr const char* kExe = ".exe";
#else
    static constexpr const char* kExe = "";
#endif
#ifdef UPDRAFT_SETUP_EXE
    // a single-file installer runs from anywhere: on Windows the static stub, which needs no DLLs beside it (the Qt
    // setup finds its libraries through rpath elsewhere)
#ifdef _WIN32
    static constexpr const char* kSfxStub = UPDRAFT_SETUP_STATIC_EXE;
#else
    static constexpr const char* kSfxStub = UPDRAFT_SETUP_EXE;
#endif
#endif
    static int run(const std::string& exe, const std::vector<std::string>& args, std::string* output = nullptr)
    {
        ::updraft::test::Process p;

        p.start(exe, args);
        p.waitForFinished(60000);

        if (output)
        {
            *output = std::string(p.readAllStandardOutput() + p.readAllStandardError());
        }

        return p.exitStatus() == ::updraft::test::Process::NormalExit ? p.exitCode() : -1;
    }

    // A minimal PE image: MZ header, "PE\0\0", optional header magic and an (empty) certificate-table entry.
    static std::string fakePe(bool pe32plus)
    {
        std::string text(0x400, '\0');
        text[0] = 'M';
        text[1] = 'Z';

        ::updraft::test::Bytes::toLittleEndian<std::uint32_t>(0x80, text.data() + 0x3c);
        memcpy(text.data() + 0x80, "PE\0\0", 4);
        ::updraft::test::Bytes::toLittleEndian<std::uint16_t>(pe32plus ? 0x20b : 0x10b, text.data() + 0x80 + 24);
        return text;
    }

    static int certDirOffset(bool pe32plus) { return 0x80 + 24 + (pe32plus ? 112 : 96) + 4 * 8; }

    // What signtool does: pad to 8 bytes, append the certificate table, point data directory 4 at it.
    static std::string authenticodeSign(std::string exe, bool pe32plus, const std::string& cert)
    {
        while (std::ssize(exe) % 8)
        {
            exe += '\0';
        }

        const int dir = certDirOffset(pe32plus);

        ::updraft::test::Bytes::toLittleEndian<std::uint32_t>(std::uint32_t(exe.size()), exe.data() + dir);
        ::updraft::test::Bytes::toLittleEndian<std::uint32_t>(std::uint32_t(cert.size()), exe.data() + dir + 4);
        return exe + cert;
    }

public:
    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = ::updraft::test::FileInfo(m_dir.path()).canonicalFilePath();
        upkg = root + "/hello.upkg";

        std::string why;

        REQUIRE_MESSAGE(buildHelloPackage(upkg, &why), (why).c_str());
    }

    void parsesNsisAndGnuArguments()
    {
        auto options = SetupOptions::parse(
            { "/S", "--package", "a.upkg", "--dry-run", "--sections", "A,B", "--log", "l.txt", "/D=/opt/my app/dir" });

        REQUIRE(options.error.empty());
        REQUIRE((options.silent && options.dryRun && options.sectionsGiven));
        UPDRAFT_COMPARE(options.package, std::string("a.upkg"));
        UPDRAFT_COMPARE(options.sections, (std::vector<std::string>{ "A", "B" }));
        UPDRAFT_COMPARE(options.instDir, std::string("/opt/my app/dir"));
        UPDRAFT_COMPARE(SetupOptions::parse({ "--uninstall", "/x" }).uninstallDir, std::string("/x"));
        REQUIRE(!SetupOptions::parse({ "--nonsense" }).error.empty());
        REQUIRE(!SetupOptions::parse({ "--package" }).error.empty());
        REQUIRE(SetupOptions::parse({ "--help" }).help);
    }

    void sfxRoundTripAndTamper()
    {
        const std::string stub = root + "/stub.bin";

        REQUIRE(updraft::test::writeFile(stub, std::string(5000, 'x')));

        const std::string sfx = root + "/installer.bin";

        REQUIRE(pkg::Sfx::write(std::string(stub), std::string(upkg), std::string(sfx)).ok());

        const auto found = pkg::Sfx::find(std::string(sfx));

        REQUIRE(found.ok());
        UPDRAFT_COMPARE(found->size, ::updraft::test::FileInfo(upkg).size());
        UPDRAFT_COMPARE(found->offset, std::int64_t(5000));
        REQUIRE(pkg::Sfx::copyPackage(std::string(sfx), std::string(root + "/out.upkg")).ok());
        UPDRAFT_COMPARE(updraft::test::readAll(root + "/out.upkg"), updraft::test::readAll(upkg));
        REQUIRE(pkg::Package::inspect((root + "/out.upkg")).ok());
        UPDRAFT_COMPARE(pkg::Sfx::find(std::string(stub)).error().kind, base::Error::Kind::NotFound);
        REQUIRE(!pkg::Sfx::write(std::string(sfx), std::string(upkg), std::string(root + "/twice.bin"))
                     .ok()); // refuses to wrap an installer in an installer

        // an oversized length in the trailer is rejected, not trusted
        std::string bad = updraft::test::readAll(sfx);

        bad.replace(std::ssize(bad) - 16, 8, ::updraft::test::TextOps::fromHex("ffffffffffffff7f"));
        REQUIRE(updraft::test::writeFile(root + "/bad.bin", bad));
        UPDRAFT_COMPARE(pkg::Sfx::find(std::string(root + "/bad.bin")).error().kind, base::Error::Kind::Parse);
    }

    void sessionInstallsRecordsAndUninstalls()
    {
        SetupOptions options;
        options.package = upkg;
        options.sandbox = root + "/sb1";
        options.instDir = root + "/sb1/inst";
        options.logFile = root + "/sb1.log";
        SetupSession session(options);
        std::string err;

        REQUIRE_MESSAGE(session.load(&err), err.c_str());
        UPDRAFT_COMPARE(session.program().product, std::string("hello-app"));
        UPDRAFT_COMPARE(session.installDir(), options.instDir);
        REQUIRE(!session.needsElevation());

        const auto result = session.install(nullptr);

        REQUIRE_MESSAGE(result.ok, (result.error).c_str());

        const std::string inst = options.instDir;

        REQUIRE(::updraft::test::FileInfo::exists(inst + "/bin"));
        REQUIRE(::updraft::test::FileInfo::exists(inst + "/.updraft/install-log.json"));
        REQUIRE(::updraft::base::Text::contains(std::string(updraft::test::readAll(options.logFile)), "Installing"));

        // each line starts with the local time as Qt's ISO date wrote it
        const std::string firstLine =
            ::updraft::test::TextOps::section(std::string(updraft::test::readAll(options.logFile)), '\n', 0, 0);
        const ::updraft::test::DateTime stamp = ::updraft::test::DateTime::fromString(
            ::updraft::test::TextOps::section(firstLine, ' ', 0, 0), ::updraft::test::DateTime::ISODate);

        REQUIRE_MESSAGE((stamp.isValid() && std::abs(stamp.secsTo(::updraft::test::DateTime::currentDateTime())) < 300),
                        (firstLine).c_str());
        UPDRAFT_COMPARE(::updraft::test::TextOps::section(firstLine, ' ', 0, 0),
                        stamp.toString(::updraft::test::DateTime::ISODate));

        SetupOptions setupOptions;
        setupOptions.sandbox = options.sandbox;
        setupOptions.uninstall = true;
        SetupSession us(setupOptions);

        REQUIRE_MESSAGE(us.loadInstalled(options.instDir, &err), err.c_str());

        const auto ur = us.uninstall(nullptr);

        REQUIRE_MESSAGE(ur.ok, (ur.error).c_str());
        REQUIRE_MESSAGE(!::updraft::test::FileInfo::exists(inst),
                        "the installation directory and its record should be gone");

        const std::string sb = options.sandbox;

        REQUIRE((!::updraft::test::FileInfo::exists(sb + "/home/Desktop/Hello App") &&
                 !::updraft::test::FileInfo::exists(sb + "/home/Desktop/Hello App.command")));
    }

    void dryRunChangesNothing()
    {
        SetupOptions options;
        options.package = upkg;
        options.sandbox = root + "/sb2";
        options.instDir = root + "/sb2/inst";
        options.dryRun = true;
        SetupSession session(options);
        std::string err;

        REQUIRE_MESSAGE(session.load(&err), err.c_str());
        REQUIRE(session.install(nullptr).ok);
        REQUIRE(!::updraft::test::FileInfo::exists(options.instDir));
    }

    // What the wizard hands to the setup that runs with an administrator's rights, and what it makes of its answer.
    void aSecondSetupInstallsWhatWasChosen()
    {
        SetupOptions options;
        options.package = upkg;
        options.sandbox = root + "/elevated";
        options.instDir = root + "/elevated/inst";
        SetupSession session(options);
        std::string err;

        REQUIRE_MESSAGE(session.load(&err), err.c_str());
        REQUIRE(!ElevatedInstall::isNeeded(session)); // a sandbox needs nobody's rights

        const auto args = ElevatedInstall::arguments(session);

        const auto after = [&args](const std::string& flag)
        {
            const auto it = std::ranges::find(args, flag);

            return it == args.end() || it + 1 == args.end() ? std::string() : *(it + 1);
        };

        REQUIRE((args.size() > 2 && args[0] == "/S" && args[1] == "--elevated"));
        UPDRAFT_COMPARE(after("--sha256"), session.packageSha256()); // the file the wizard saw, and no other
        UPDRAFT_COMPARE(after("--dir"), session.installDir());
        UPDRAFT_COMPARE(after("--sections"), ::updraft::base::Text::join(session.selectedSections(), ","));

        REQUIRE(ElevatedInstall::resultOf(0, "warning: a font is missing\n").ok);
        UPDRAFT_COMPARE(ElevatedInstall::resultOf(0, "warning: a font is missing\n").warnings.size(), std::size_t(1));
        REQUIRE(ElevatedInstall::resultOf(2, "").cancelled);
        UPDRAFT_COMPARE(ElevatedInstall::resultOf(1, "updraft-setup: the disk is full\n").error,
                        std::string("the disk is full"));
        UPDRAFT_COMPARE(ElevatedInstall::resultOf(7, "").error, std::string("setup ended with 7"));
    }

    void packageHashIsCheckedOnAPrivateCopy()
    {
        ::updraft::test::File in(upkg);

        REQUIRE(in.open(::updraft::test::File::ReadOnly));

        const std::string good =
            std::string(::updraft::base::Crypto::toHex(::updraft::base::Crypto::sha256(in.readAll())));
        SetupOptions options;
        options.package = upkg;
        options.sandbox = root + "/sha";
        options.expectedSha256 = std::string(64, '0');
        std::string err;

        {
            SetupSession session(options);

            REQUIRE(!session.load(&err));
            REQUIRE_MESSAGE(updraft::base::Text::contains(err, "refusing"), err.c_str());
        }

        options.expectedSha256 = ::updraft::base::Text::upperUnicode(good);

        SetupSession session(options);

        REQUIRE_MESSAGE(session.load(&err), err.c_str());
        UPDRAFT_COMPARE(session.packageSha256(), good);
        REQUIRE(updraft::base::Text::contains(SetupOptions::parse({ "--sha256", "xyz" }).error, "64 hex"));
        UPDRAFT_COMPARE(SetupOptions::parse({ "--sha256", good }).expectedSha256, good);
    }

    void elevatedRelaunchKeepsArgumentsIntact()
    {
        // --elevated used to go after /D=, which swallows the rest of the command line
        const std::vector<std::string> child =
            Elevation::childArguments({ "/S", "--set", "K=a b", "/D=C:\\Program Files\\Acme" }, std::string(64, 'a'));

        UPDRAFT_COMPARE(child.front(), std::string("--elevated"));

        const SetupOptions options = SetupOptions::parse(child);

        REQUIRE_MESSAGE(options.error.empty(), options.error.c_str());
        REQUIRE((options.elevated && options.silent));
        UPDRAFT_COMPARE(options.instDir, std::string("C:\\Program Files\\Acme"));
        UPDRAFT_COMPARE(options.expectedSha256, std::string(64, 'a'));
        UPDRAFT_COMPARE(options.vars.at("K"), std::string("a b"));

        // an explicit --sha256 is not doubled, a stray --elevated is not repeated
        UPDRAFT_COMPARE(Elevation::childArguments({ "--sha256", "x", "--elevated" }, "y"),
                        (std::vector<std::string>{ "--elevated", "--sha256", "x" }));

        // Windows: CommandLineToArgvW rules
        UPDRAFT_COMPARE(
            updraft::base::Process::windowsCommandLine({ "plain", "a b", "", "say \"hi\"", "C:\\a b\\", "C:\\x\\y" }),
            std::string("plain \"a b\" \"\" \"say \\\"hi\\\"\" \"C:\\a b\\\\\" C:\\x\\y"));
    }

    void installerTrailerWithAHugeSizeIsRefused()
    {
        const std::string exe = root + "/bad-trailer.bin";
        ::updraft::test::File f(exe);

        REQUIRE(f.open(::updraft::test::File::WriteOnly));
        f.write(std::string(64, 'x'));

        char t[16];

        ::updraft::test::Bytes::toLittleEndian<std::uint64_t>(std::uint64_t(1) << 63 | 8,
                                                              t); // negative when read as qint64
        memcpy(t + 8, "UDSFX001", 8);
        f.write(t, 16);
        f.close();

        const auto found = pkg::Sfx::find(std::string(exe));

        REQUIRE(!found.ok());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(std::string(found.error().message), "corrupt"),
                        found.error().message.c_str());
    }

    void refusesMissingPackage()
    {
        SetupOptions options;
        options.package = root + "/missing.upkg";
        SetupSession session(options);
        std::string err;

        REQUIRE(!session.load(&err));
        REQUIRE(!err.empty());

        SetupSession embedded
        {
            SetupOptions{}
        }; // this test executable carries no package

        REQUIRE(!embedded.load(&err));
        REQUIRE_MESSAGE(updraft::base::Text::contains(err, "embedded"), err.c_str());
    }

#ifdef UPDRAFT_SETUP_EXE
    void silentCliInstallsAndUninstalls()
    {
        const std::string sb = root + "/sb3";
        const std::string inst = sb + "/inst";
        std::string out;

        UPDRAFT_COMPARE(run(UPDRAFT_SETUP_EXE, { "/S", "--package", upkg, "--sandbox", sb, "/D=" + inst }, &out), 0);
        REQUIRE(::updraft::test::FileInfo::exists(inst + "/bin"));
        UPDRAFT_COMPARE(run(UPDRAFT_SETUP_EXE, { "/S", "--sandbox", sb, "--uninstall", inst }, &out), 0);
        REQUIRE(!::updraft::test::FileInfo::exists(inst));
        UPDRAFT_COMPARE(run(UPDRAFT_SETUP_EXE, { "/S", "--package", root + "/nope.upkg" }, &out), 1);
        UPDRAFT_COMPARE(run(UPDRAFT_SETUP_EXE, { "--bogus" }, &out), 3);
    }

#ifdef UPDRAFT_SETUP_STATIC_EXE
    // The static stub links no updraft_* library, so the single file installs from an empty directory with no library
    // path.
    void staticStubIsSelfContained()
    {
        const std::string dir = root + "/lone";

        REQUIRE(::updraft::test::Dir().mkpath(dir));

        const std::string sfx = dir + "/hello-setup";

        REQUIRE(pkg::Sfx::write(std::string(UPDRAFT_SETUP_STATIC_EXE), std::string(upkg), std::string(sfx)).ok());

#if defined(__APPLE__) || defined(__linux__)
        {
            ::updraft::test::Process p;

            p.start(
#ifdef __APPLE__
                "otool", { "-L", sfx }
#else
                "ldd", { sfx }
#endif
            );

            if (p.waitForFinished(15000))
            {
                const std::string libs = std::string(p.readAllStandardOutput());

                REQUIRE_MESSAGE(!::updraft::base::Text::contains(libs, "updraft_"), (libs).c_str());
            }
        }
#endif

        ::updraft::test::Process p;
        ::updraft::base::Environment env = ::updraft::base::Environment::system();

        for (const char* v : { "DYLD_LIBRARY_PATH", "DYLD_FALLBACK_LIBRARY_PATH", "LD_LIBRARY_PATH" })
        {
            env.remove(v);
        }

        p.setProcessEnvironment(env);
        p.setWorkingDirectory(dir);

        const std::string sb = root + "/sb5";
        const std::string inst = sb + "/inst";

        p.start(sfx, { "/S", "--sandbox", sb, "/D=" + inst });
        REQUIRE(p.waitForFinished(30000));
        UPDRAFT_COMPARE(p.exitCode(), 0);
        REQUIRE_MESSAGE(::updraft::test::FileInfo::exists(inst + "/bin"),
                        (std::string(p.readAllStandardError())).c_str());

        // no wizard in this stub: an interactive launch is refused, not a crash
        ::updraft::test::Process q;

        q.start(sfx, { "--sandbox", sb });
        REQUIRE(q.waitForFinished(30000));
        UPDRAFT_COMPARE(q.exitCode(), 3);
    }
#endif

    void signedWindowsInstallerStillFindsItsPackage()
    {
        for (const bool plus : { true, false })
        {
            const std::string stub = root + "/fake.exe";
            const std::string sfx = root + "/fake-setup.exe";

            REQUIRE(updraft::test::writeFile(stub, fakePe(plus)));
            REQUIRE(pkg::Sfx::write(std::string(stub), std::string(upkg), std::string(sfx)).ok());

            const auto plain = pkg::Sfx::find(std::string(sfx));

            REQUIRE(plain.ok());
            UPDRAFT_COMPARE(plain->size, ::updraft::test::FileInfo(upkg).size());

            // sign it: the certificate table now follows the trailer (with alignment padding in between)
            std::string exe = updraft::test::readAll(sfx);
            exe += "x"; // make the trailer end at an odd offset so padding is really exercised

            REQUIRE(updraft::test::writeFile(sfx, exe));

            // (the odd byte would break an unsigned file: that is why the stub is re-appended properly below)
            REQUIRE(updraft::test::writeFile(
                sfx, authenticodeSign(
                         updraft::test::readAll(root + "/fake-setup.exe").substr(0, plain->offset + plain->size + 16),
                         plus, std::string(1203, 'C'))));

            const auto signedPkg = pkg::Sfx::find(std::string(sfx));

            REQUIRE_MESSAGE(signedPkg.ok(), (signedPkg.ok() ? "" : signedPkg.error().message.c_str()));
            UPDRAFT_COMPARE(signedPkg->offset, plain->offset);
            UPDRAFT_COMPARE(signedPkg->size, plain->size);
            REQUIRE(pkg::Sfx::copyPackage(std::string(sfx), std::string(root + "/out.upkg")).ok());
            UPDRAFT_COMPARE(updraft::test::readAll(root + "/out.upkg"), updraft::test::readAll(upkg));

            // a certificate entry pointing outside the file is ignored (and then there is no trailer at the end)
            std::string bad = updraft::test::readAll(sfx);

            ::updraft::test::Bytes::toLittleEndian<std::uint32_t>(std::uint32_t(std::ssize(bad) + 100),
                                                                  bad.data() + certDirOffset(plus));
            REQUIRE(updraft::test::writeFile(sfx, bad));
            REQUIRE(!pkg::Sfx::find(std::string(sfx)).ok());
        }
    }

    void signCommandRunsAfterTheAppendAndMustNotDamageIt()
    {
        const std::string stub = root + "/s-stub.exe";
        const std::string sfx = root + "/s-setup.exe";

        REQUIRE(updraft::test::writeFile(stub, fakePe(true)));

        std::string out;

        // harmless "signer"
        UPDRAFT_COMPARE(run(UPDRAFTCTL_EXE,
                            {
                                "sfx", upkg, "--stub", stub, "-o", sfx, "--sign-cmd",
                                ::updraft::base::Text::qtArg(std::string("%1 -E touch {file}"), CMAKE_COMMAND_PATH)
                            },
                            &out),
                        0);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(out, "signed"), (out).c_str());
        REQUIRE(pkg::Sfx::find(std::string(sfx)).ok());

        // a "signer" that replaces the file: the installer is rejected
        UPDRAFT_COMPARE(
            run(UPDRAFTCTL_EXE,
                {
                    "sfx", upkg, "--stub", stub, "-o", sfx, "--sign-cmd",
                    ::updraft::test::TextOps::args(std::string("%1 -E copy %2 {file}"), { CMAKE_COMMAND_PATH, stub })
                },
                &out),
            1);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(out, "damaged"), (out).c_str());

        // a failing signer fails the build
        UPDRAFT_COMPARE(run(UPDRAFTCTL_EXE,
                            {
                                "sfx", upkg, "--stub", stub, "-o", sfx, "--sign-cmd",
                                ::updraft::base::Text::qtArg(std::string("%1 -E false {file}"), CMAKE_COMMAND_PATH)
                            },
                            &out),
                        1);

        // the command must name the installer
        UPDRAFT_COMPARE(run(UPDRAFTCTL_EXE, { "sfx", upkg, "--stub", stub, "-o", sfx, "--sign-cmd", "true" }, &out), 2);
    }

    void singleFileInstaller()
    {
        const std::string sfx = root + "/hello-setup" + kExe;

        REQUIRE(pkg::Sfx::write(std::string(kSfxStub), std::string(upkg), std::string(sfx)).ok());

        const std::string sb = root + "/sb4";
        const std::string inst = sb + "/inst";
        std::string out;

        UPDRAFT_COMPARE(run(sfx, { "/S", "--sandbox", sb, "/D=" + inst }, &out), 0);
        REQUIRE_MESSAGE(::updraft::test::FileInfo::exists(inst + "/bin"), (out).c_str());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(out, "not signature-checked"),
                        (out).c_str()); // no key anywhere: said, not silent
    }

    void packagesApprovedUnderARoot()
    {
        ::updraft::test::File in(upkg);

        REQUIRE(in.open(::updraft::test::File::ReadOnly));

        const std::string bytes = in.readAll();
        const std::string hash = std::string(::updraft::base::Crypto::toHex(::updraft::base::Crypto::sha256(bytes)));
        test::TestFleet fleet;
        const std::string pat = fleet.person("pat", { Right::kRelease });
        const std::string pem = root + "/root.pem";

        REQUIRE(updraft::test::writeFile(pem, fleet.root.front().pem()));

        const std::string sig = pkg::PackageSignature::sign(hash, bytes.size(), pat, fleet.carried());
        const std::string signedPkg = root + "/signed.upkg";

        ::updraft::test::File::remove(signedPkg);
        REQUIRE(::updraft::test::File::copy(upkg, signedPkg));

        std::string out;

        // --package + FILE.sig
        REQUIRE(updraft::test::writeFile(signedPkg + ".sig", sig));
        UPDRAFT_COMPARE(run(UPDRAFT_SETUP_EXE,
                            {
                                "/S", "--package", signedPkg, "--root", pem, "--sandbox", root + "/sig1",
                                "/D=" + root + "/sig1/inst"
                            },
                            &out),
                        0);
        REQUIRE_MESSAGE(!::updraft::base::Text::contains(out, "not signature-checked"), (out).c_str());
        ::updraft::test::File::remove(signedPkg + ".sig");
        REQUIRE(run(UPDRAFT_SETUP_EXE,
                    {
                        "/S", "--package", signedPkg, "--root", pem, "--sandbox", root + "/sig2",
                        "/D=" + root + "/sig2/inst"
                    },
                    &out) != 0);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(out, "not approved"), (out).c_str());
        REQUIRE(!::updraft::test::FileInfo::exists(root + "/sig2/inst"));

        // single-file installer with the signature embedded (UDSFX002); stripping it (UDSFX001) is refused
        const std::string sfx = root + "/signed-setup" + kExe;
        const std::string bare = root + "/unsigned-setup" + kExe;

        REQUIRE(
            pkg::Sfx::write(std::string(kSfxStub), std::string(upkg), std::string(sfx), std::string_view(sig)).ok());
        REQUIRE(pkg::Sfx::write(std::string(kSfxStub), std::string(upkg), std::string(bare)).ok());

        const auto found = pkg::Sfx::find(std::string(sfx));

        REQUIRE((found.ok() && found->size == std::ssize(bytes) && found->sigSize == std::ssize(sig)));
        UPDRAFT_COMPARE(std::string(*pkg::Sfx::readSignature(std::string(sfx))), sig);
        UPDRAFT_COMPARE(
            run(sfx, { "/S", "--root", pem, "--sandbox", root + "/sig3", "/D=" + root + "/sig3/inst" }, &out), 0);
        REQUIRE_MESSAGE(::updraft::test::FileInfo::exists(root + "/sig3/inst/bin"), (out).c_str());
        REQUIRE(run(bare, { "/S", "--root", pem, "--sandbox", root + "/sig4", "/D=" + root + "/sig4/inst" }, &out) !=
                0);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(out, "not approved"), (out).c_str());

        // a signature for another package does not transfer
        REQUIRE(pkg::Sfx::write(std::string(kSfxStub), std::string(upkg), std::string(root + "/wrong-setup" + kExe),
                                pkg::PackageSignature::sign(std::string(64, '0'), bytes.size(), pat, fleet.carried()))
                    .ok());
        REQUIRE(run(root + "/wrong-setup" + kExe,
                    { "/S", "--root", pem, "--sandbox", root + "/sig5", "/D=" + root + "/sig5/inst" }, &out) != 0);
        REQUIRE_MESSAGE(::updraft::base::Text::contains(out, "different package"), (out).c_str());
    }
#endif
};

UPDRAFT_CASE(TstSetup, parsesNsisAndGnuArguments)
UPDRAFT_CASE(TstSetup, sfxRoundTripAndTamper)
UPDRAFT_CASE(TstSetup, sessionInstallsRecordsAndUninstalls)
UPDRAFT_CASE(TstSetup, dryRunChangesNothing)
UPDRAFT_CASE(TstSetup, aSecondSetupInstallsWhatWasChosen)
UPDRAFT_CASE(TstSetup, packageHashIsCheckedOnAPrivateCopy)
UPDRAFT_CASE(TstSetup, elevatedRelaunchKeepsArgumentsIntact)
UPDRAFT_CASE(TstSetup, installerTrailerWithAHugeSizeIsRefused)
UPDRAFT_CASE(TstSetup, refusesMissingPackage)
#ifdef UPDRAFT_SETUP_EXE
// the wizard app (built only with Qt Widgets)
UPDRAFT_CASE(TstSetup, silentCliInstallsAndUninstalls)

#ifdef UPDRAFT_SETUP_STATIC_EXE
UPDRAFT_CASE(TstSetup, staticStubIsSelfContained)
#endif
UPDRAFT_CASE(TstSetup, signedWindowsInstallerStillFindsItsPackage)
UPDRAFT_CASE(TstSetup, signCommandRunsAfterTheAppendAndMustNotDamageIt)
UPDRAFT_CASE(TstSetup, singleFileInstaller)
UPDRAFT_CASE(TstSetup, packagesApprovedUnderARoot)
#endif
