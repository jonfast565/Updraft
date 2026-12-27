// Applications on Mac disk images: what is copied, what is refused, an application that is open, and the way back. The images
// are made here with the system's own hdiutil; the applications are signed ad hoc, so no certificate is needed.
#include "AgentFixture.h"
#include "MacMaker.h"
#include "updraft/agent/AppImage.h"
#include "updraft/agent/ExternalInstaller.h"
#include "updraft/mac_apps/CodeSign.h"
#include "updraft/agent/OpenPrograms.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <csignal>
#include <sys/stat.h>
#endif

using updraft::base::Fs;
using updraft::base::Process;
using updraft::base::Text;
namespace fs = std::filesystem;

namespace
{

using Maker = updraft::test::MacMaker;

struct Place
{
    ::updraft::test::TempDir dir;
    std::string root = ::updraft::test::FileInfo(dir.path()).canonicalFilePath();
    Maker make{ root };
    std::vector<std::string> lines;

    ExternalInstaller::Host host()
    {
        ExternalInstaller::Host h;
        h.apps = { root + "/Applications", root + "/area", true };
        h.line = [this](const std::string& l)
        {
            lines.push_back(l);
        };

        return h;
    }

    ExternalResult install(const std::string& image, const std::string& team = {})
    {
        InstallerSpec spec;
        spec.type = InstallerSpec::Type::Dmg;

        if (!team.empty())
        {
            spec.signer = InstallerSpec::Signer
            {
                {},
                team
            };
        }

        const std::string bytes = readAll(image);
        return ExternalInstaller::run(spec, image, ::updraft::base::Crypto::sha256Hex(bytes), std::ssize(bytes),
                                      "macos", host());
    }

    std::string version(const std::string& app = "Demo") const
    {
        return readAll(root + "/Applications/" + app + ".app/Contents/Resources/version");
    }

    bool nothingLeft() const { return !Fs::existsAny(root + "/area/image") && !Fs::existsAny(root + "/area/new"); }
};

// The installed application, open for as long as this lives.
class Running
{
public:
    explicit Running(const std::string& program)
    {
        m_thread = std::thread(
            [this, program]
            {
                Process::Options o;
                o.cancelled = [this]
                {
                    return m_stop.load();
                };

                Process::run(program, { "60" }, o);
            });
    }

    ~Running()
    {
        m_stop = true;
        m_thread.join();
    }

private:
    std::atomic<bool> m_stop{ false };
    std::thread m_thread;
};

} // namespace

#ifdef __APPLE__
#define UPDRAFT_MAC_ONLY()
#else
#define UPDRAFT_MAC_ONLY() UPDRAFT_SKIP("disk images are macOS only")
#endif

class TstAppImage
{
public:
    void theApplicationIsCopied()
    {
        UPDRAFT_MAC_ONLY();
        Place p;
        const std::string f = p.make.folder("demo-1");
        const std::string app = Maker::app(f, "Demo", "org.example.demo", "1");
        fs::permissions(app + "/Contents/Resources/version", fs::perms(04666),
                        fs::perm_options::replace); // open to all, and set-user-id
        REQUIRE(
            Maker::tool("/usr/bin/xattr",
            {
                "-wx", "com.apple.FinderInfo", "0000000000000000001000000000000000000000000000000000000000000000", app
            }));
        const std::string image = p.make.image("demo-1");
        REQUIRE(!image.empty());
        const auto r = p.install(image);
        REQUIRE_MESSAGE(r.ok, r.error.c_str());
        UPDRAFT_COMPARE(p.version(), std::string("1"));
        const std::string there = p.root + "/Applications/Demo.app";
        REQUIRE(Maker::tool("/usr/bin/codesign", { "--verify", "--strict", there }));
        UPDRAFT_COMPARE(int(fs::status(there + "/Contents/Resources/version").permissions()), 0644);
        REQUIRE(fs::exists(there + "/Contents/MacOS/Demo"));
        REQUIRE(Fs::ownerCanExecute(there + "/Contents/MacOS/Demo", fs::status(there + "/Contents/MacOS/Demo")));
        REQUIRE(p.nothingLeft());
        UPDRAFT_COMPARE(AppImage::identifier(there), std::string("org.example.demo"));
    }

    void anEarlierVersionIsReplacedAndKept()
    {
        UPDRAFT_MAC_ONLY();
        Place p;
        Maker::app(p.root + "/Applications", "Demo", "org.example.demo", "by hand");
        const auto r = p.install(p.make.demo("2"));
        REQUIRE_MESSAGE(r.ok, r.error.c_str());
        UPDRAFT_COMPARE(p.version(), std::string("2"));
        UPDRAFT_COMPARE(readAll(p.root + "/area/replaced/Demo.app/Contents/Resources/version"), std::string("by hand"));
        REQUIRE(p.nothingLeft());
    }

    void somethingElseOfThatNameStays()
    {
        UPDRAFT_MAC_ONLY();
        Place p;
        Maker::app(p.root + "/Applications", "Demo", "com.other.demo", "other");
        const std::string image = p.make.demo("1");
        auto r = p.install(image);
        REQUIRE(!r.ok);
        REQUIRE_MESSAGE(Text::contains(r.error, "something else called Demo.app"), r.error.c_str());
        UPDRAFT_COMPARE(p.version(), std::string("other"));
        // a link is not followed either, even to the same application
        fs::rename(p.root + "/Applications/Demo.app", p.root + "/elsewhere.app");
        Maker::app(p.root, "same", "org.example.demo", "same");
        fs::create_symlink(p.root + "/same.app", p.root + "/Applications/Demo.app");
        r = p.install(image);
        REQUIRE(!r.ok);
        REQUIRE(fs::is_symlink(p.root + "/Applications/Demo.app"));
        REQUIRE(p.nothingLeft());
    }

    void anUnclearImageIsRefused()
    {
        UPDRAFT_MAC_ONLY();
        Place p;
        const auto refused = [&p](const std::string& image, const char* why)
        {
            REQUIRE_MESSAGE(!image.empty(), why);
            const auto r = p.install(image);
            REQUIRE_MESSAGE(!r.ok, why);
            REQUIRE_MESSAGE(Text::contains(r.error, why), r.error.c_str());
            REQUIRE_MESSAGE(p.nothingLeft(), why);
            REQUIRE_MESSAGE(!Fs::existsAny(p.root + "/Applications/Demo.app"), why);
        };

        writeFile(p.make.folder("none") + "/Read Me.txt", "nothing here");
        Maker::app(p.make.folder("none") + "/In a folder", "Demo", "org.example.demo", "1");
        refused(p.make.image("none"), "no application");

        for (const char* name : { "Demo", "Other" })
        {
            Maker::app(p.make.folder("two"), name, std::string("org.example.") + name, "1");
        }

        refused(p.make.image("two"), "more than one application");
        const std::string good = readAll(p.make.demo("1"));
        const std::string cut = p.root + "/cut.dmg", noise = p.root + "/noise.dmg", licence = p.root + "/licence.dmg";
        writeFile(cut, good.substr(0, good.size() / 2));
        refused(cut, "cannot be opened");
        writeFile(noise, "not an image at all");
        refused(noise, "cannot be opened");
        writeFile(licence, good);
        REQUIRE(Maker::tool("/usr/bin/hdiutil",
                            { "udifrez", "-xml", UPDRAFT_SOURCE_DIR "/tests/agent/data/licence.plist", "", licence }));
        refused(licence, "licence");
    }

    void anEncryptedImageIsRefused()
    {
        UPDRAFT_MAC_ONLY();
        Place p;
        writeFile(p.root + "/x.dmg", "encrcdsa and what follows");
        const auto r = p.install(p.root + "/x.dmg");
        REQUIRE((!r.ok && Text::contains(r.error, "encrypted")));
    }

    void anApplicationThatIsNotAsSignedIsRefused()
    {
        UPDRAFT_MAC_ONLY();
        Place p;
        Maker::app(p.make.folder("unsigned"), "Demo", "org.example.demo", "1", false);
        const std::string changed = Maker::app(p.make.folder("changed"), "Demo", "org.example.demo", "1");
        writeFile(changed + "/Contents/Resources/version", "changed afterwards");

        for (const char* name : { "unsigned", "changed" })
        {
            const auto r = p.install(p.make.image(name));
            REQUIRE_MESSAGE(!r.ok, name);
            REQUIRE_MESSAGE(Text::contains(r.error, "not validly signed"), r.error.c_str());
            REQUIRE(!Fs::existsAny(p.root + "/Applications/Demo.app"));
        }

        const std::string good = p.make.demo("1");
        auto r = p.install(good, "ABCDE12345"); // signed, but by nobody Apple knows
        REQUIRE_MESSAGE((!r.ok && Text::contains(r.error, "not the ABCDE12345")), r.error.c_str());
        r = p.install(good, "x\" or true //");
        REQUIRE_MESSAGE((!r.ok && Text::contains(r.error, "not a Team ID")), r.error.c_str());
        REQUIRE(!Fs::existsAny(p.root + "/Applications/Demo.app"));
    }

    // A vendor's real signature, on an application this Mac happens to have. What a file says about its signer counts for
    // nothing once it was changed.
    void aVendorsSignatureIsChecked()
    {
        UPDRAFT_MAC_ONLY();
        const auto [app, team] = smallSignedApplication();

        if (app.empty())
        {
            UPDRAFT_SKIP("no small application signed by a vendor to look at");
        }

        MESSAGE("looking at " << app << ", team " << team);
        std::string why;
        REQUIRE_MESSAGE(ExternalInstaller::verifySigner({ {}, team }, app, "macos", &why), why.c_str());
        REQUIRE(!ExternalInstaller::verifySigner({ {}, "ABCDE12345" }, app, "macos", &why));
        REQUIRE_MESSAGE(Text::contains(why, "signed by team " + team), why.c_str());
        Place p;
        const std::string alone = p.root + "/program"; // out of its application, its signature no longer fits
        fs::copy_file(programOf(app), alone);
        UPDRAFT_COMPARE(
            mac_apps::CodeSign::teamIdFrom(Process::run("/usr/bin/codesign", { "-dv", "--verbose=2", alone }).output),
            team);
        REQUIRE(!ExternalInstaller::verifySigner({ {}, team }, alone, "macos", &why));
        REQUIRE_MESSAGE(Text::contains(why, "not validly signed"), why.c_str());
    }

    void anOpenApplicationIsNotReplaced()
    {
        UPDRAFT_MAC_ONLY();
        Place p;
        REQUIRE(p.install(p.make.demo("1")).ok);
        const std::string there = p.root + "/Applications/Demo.app", next = p.make.demo("2");

        {
            Running open(there + "/Contents/MacOS/Demo");
            UPDRAFT_TRY(OpenPrograms::under(there), 5000);
            const auto r = p.install(next);
            REQUIRE(!r.ok);
            UPDRAFT_COMPARE(r.inUse, there);
            UPDRAFT_COMPARE(p.version(), std::string("1"));
            REQUIRE(p.nothingLeft());
        }

        UPDRAFT_TRY(!OpenPrograms::under(there), 5000);
        REQUIRE(p.install(next).ok);
        UPDRAFT_COMPARE(p.version(), std::string("2"));
    }

    // Through the whole agent: 1, then 2 while 1 is open, then back to 1.
    void anAgentWaitsForTheApplicationAndGoesBack()
    {
        UPDRAFT_MAC_ONLY();
        Fixture f;
        REQUIRE(f.init());

        const Maker make(f.root);
        for (const std::string v : { "1.0.0", "2.0.0" })
        {
            release(f, v, make.demo(v));
        }

        AgentConfig c = f.config();
        f.allowVendor();
        TestEngine e(c);
        e.setOpenAppInterval(std::chrono::milliseconds(200));

        {
            std::string err;
            REQUIRE_MESSAGE(e.start(&err), err.c_str());
        }

        f.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(e));
        UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
        const std::string app = f.root + "/home/Applications/Demo.app"; // a per-user agent: the user's own folder
        const auto version = [&]
        {
            return readAll(app + "/Contents/Resources/version");
        };

        UPDRAFT_COMPARE(version(), std::string("1.0.0"));
        std::string err;

        {
            Running open(app + "/Contents/MacOS/Demo");
            UPDRAFT_TRY(OpenPrograms::under(app), 5000);
            f.setPolicy(2, "2.0.0");
            REQUIRE(runUntilIdle(e));
            const auto held = PendingRelease::load(e.db(), "acme-app");
            UPDRAFT_COMPARE(held.reason(), std::string("in-use"));
            UPDRAFT_COMPARE(held.text("app"), app);
            UPDRAFT_COMPARE(f.installed(e.db()), std::string("1.0.0"));
            REQUIRE_MESSAGE(e.approve("acme-app", {}, "now", &err), err.c_str()); // asking again changes nothing
            UPDRAFT_TRY(!e.busy(), 20000);
            UPDRAFT_COMPARE(PendingRelease::load(e.db(), "acme-app").reason(), std::string("in-use"));
            UPDRAFT_COMPARE(version(), std::string("1.0.0"));
        }

        UPDRAFT_TRY_COMPARE(f.installed(e.db()), std::string("2.0.0"), 20000); // by itself, once it is closed
        UPDRAFT_COMPARE(version(), std::string("2.0.0"));
        REQUIRE(PendingRelease::load(e.db(), "acme-app").empty());

        {
            Running open(app + "/Contents/MacOS/Demo");
            UPDRAFT_TRY(OpenPrograms::under(app), 5000);
            REQUIRE_MESSAGE(e.rollback("acme-app", {}, &err), err.c_str());
            UPDRAFT_TRY(!e.busy(), 20000);
            UPDRAFT_COMPARE(f.installed(e.db()), std::string("2.0.0"));
        }

        const auto asked = [&]
        {
            return f.gh.requestsMatching("/dl/" + std::to_string(f.pkgAssetId["1.0.0"])).size();
        };

        const auto downloads = asked();
        REQUIRE(downloads > 0);
        REQUIRE_MESSAGE(e.rollback("acme-app", {}, &err), err.c_str());
        UPDRAFT_TRY_COMPARE(f.installed(e.db()), std::string("1.0.0"), 20000);
        UPDRAFT_COMPARE(version(), std::string("1.0.0"));
        UPDRAFT_COMPARE(asked(), downloads); // the image was still here
    }

private:
    static void release(Fixture& f, const std::string& version, const std::string& image)
    {
        REQUIRE(!image.empty());
        const std::string bytes = readAll(image), tag = "v" + version;
        const std::string manifest =
            "{\"product\":\"acme-app\",\"version\":\"" + version +
            "\",\"released\":\"2026-12-01T10:00:00Z\",\"artifacts\":[{\"platform\":\"" + Fixture::host() +
            "\",\"asset\":\"demo.dmg\",\"size\":" + std::to_string(bytes.size()) + ",\"sha256\":\"" +
            ::updraft::base::Crypto::sha256Hex(bytes) + "\",\"installer\":{\"type\":\"dmg\"}}]}";
        f.pkgAssetId[version] = f.gh.addAsset("acme", "app", tag, "demo.dmg", bytes);
        f.gh.addAsset("acme", "app", tag, "manifest.json", manifest);
        f.gh.addAsset("acme", "app", tag, "manifest.json.sig",
                      std::string(Signatures::file(DocumentKind::Release, std::string_view(manifest),
                                                   std::string_view(f.keys.secretKey))));
    }

    static std::string programOf(const std::string& app)
    {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(app + "/Contents/MacOS", ec))
        {
            if (e.is_regular_file(ec))
            {
                return e.path().string();
            }
        }

        return {};
    }

    static std::pair<std::string, std::string> smallSignedApplication()
    {
        constexpr int kMostFiles = 600;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator("/Applications", ec))
        {
            const std::string app = e.path().string();

            if (e.path().extension() != ".app" || e.is_symlink(ec) || programOf(app).empty())
            {
                continue;
            }

            int files = 0;

            for (fs::recursive_directory_iterator it(app, ec), end; !ec && it != end && files <= kMostFiles;
                 it.increment(ec))
            {
                ++files;
            }

            if (ec || files > kMostFiles)
            {
                continue;
            }

            const std::string team =
                mac_apps::CodeSign::teamIdFrom(Process::run("/usr/bin/codesign", { "-dv", "--verbose=2", app }).output);
            std::string why;
            if (!team.empty() && ExternalInstaller::verifySigner({ {}, team }, app, "macos", &why))
            {
                return { app, team };
            }
        }

        return {};
    }
};

UPDRAFT_CASE(TstAppImage, theApplicationIsCopied)
UPDRAFT_CASE(TstAppImage, anEarlierVersionIsReplacedAndKept)
UPDRAFT_CASE(TstAppImage, somethingElseOfThatNameStays)
UPDRAFT_CASE(TstAppImage, anUnclearImageIsRefused)
UPDRAFT_CASE(TstAppImage, anEncryptedImageIsRefused)
UPDRAFT_CASE(TstAppImage, anApplicationThatIsNotAsSignedIsRefused)
UPDRAFT_CASE(TstAppImage, aVendorsSignatureIsChecked)
UPDRAFT_CASE(TstAppImage, anOpenApplicationIsNotReplaced)
UPDRAFT_CASE(TstAppImage, anAgentWaitsForTheApplicationAndGoesBack)
