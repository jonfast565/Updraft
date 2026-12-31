// Applications on Mac disk images: what is copied, what is refused, an application that is open, and the way back. The
// images are made here with the system's own hdiutil; the applications are signed ad hoc, so no certificate is needed.
#include "AgentFixture.h"
#include "AppImageRunning.h"
#include "Fixture.h"
#include "Place.h"
#include "support/MacMaker.h"
#include "TestEngine.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_install/PendingRelease.h"
#include "updraft/agent_run/AppImage.h"
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/agent_run/OpenPrograms.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/mac_apps/CodeSign.h"

#include <filesystem>
#include <string>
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

}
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

        Place place;
        const std::string folder = place.make.folder("demo-1");
        const std::string app = Maker::app(folder, "Demo", "org.example.demo", "1");

        fs::permissions(app + "/Contents/Resources/version", fs::perms(04666),
                        fs::perm_options::replace); // open to all, and set-user-id
        REQUIRE(
            Maker::tool("/usr/bin/xattr",
            {
                "-wx", "com.apple.FinderInfo", "0000000000000000001000000000000000000000000000000000000000000000", app
            }));

        const std::string image = place.make.image("demo-1");

        REQUIRE(!image.empty());

        const auto result = place.install(image);

        REQUIRE_MESSAGE(result.ok, result.error.c_str());
        UPDRAFT_COMPARE(place.version(), std::string("1"));

        const std::string there = place.root + "/Applications/Demo.app";

        REQUIRE(Maker::tool("/usr/bin/codesign", { "--verify", "--strict", there }));
        UPDRAFT_COMPARE(int(fs::status(there + "/Contents/Resources/version").permissions()), 0644);
        REQUIRE(fs::exists(there + "/Contents/MacOS/Demo"));
        REQUIRE(Fs::ownerCanExecute(there + "/Contents/MacOS/Demo", fs::status(there + "/Contents/MacOS/Demo")));
        REQUIRE(place.nothingLeft());
        UPDRAFT_COMPARE(AppImage::identifier(there), std::string("org.example.demo"));
    }

    void anEarlierVersionIsReplacedAndKept()
    {
        UPDRAFT_MAC_ONLY();

        Place place;

        Maker::app(place.root + "/Applications", "Demo", "org.example.demo", "by hand");

        const auto result = place.install(place.make.demo("2"));

        REQUIRE_MESSAGE(result.ok, result.error.c_str());
        UPDRAFT_COMPARE(place.version(), std::string("2"));
        UPDRAFT_COMPARE(readAll(place.root + "/area/replaced/Demo.app/Contents/Resources/version"),
                        std::string("by hand"));
        REQUIRE(place.nothingLeft());
    }

    void somethingElseOfThatNameStays()
    {
        UPDRAFT_MAC_ONLY();

        Place place;

        Maker::app(place.root + "/Applications", "Demo", "com.other.demo", "other");

        const std::string image = place.make.demo("1");
        auto result = place.install(image);

        REQUIRE(!result.ok);
        REQUIRE_MESSAGE(Text::contains(result.error, "something else called Demo.app"), result.error.c_str());
        UPDRAFT_COMPARE(place.version(), std::string("other"));

        // a link is not followed either, even to the same application
        fs::rename(place.root + "/Applications/Demo.app", place.root + "/elsewhere.app");
        Maker::app(place.root, "same", "org.example.demo", "same");
        fs::create_symlink(place.root + "/same.app", place.root + "/Applications/Demo.app");
        result = place.install(image);
        REQUIRE(!result.ok);
        REQUIRE(fs::is_symlink(place.root + "/Applications/Demo.app"));
        REQUIRE(place.nothingLeft());
    }

    void anUnclearImageIsRefused()
    {
        UPDRAFT_MAC_ONLY();

        Place place;

        const auto refused = [&place](const std::string& image, const char* why)
        {
            REQUIRE_MESSAGE(!image.empty(), why);

            const auto result = place.install(image);

            REQUIRE_MESSAGE(!result.ok, why);
            REQUIRE_MESSAGE(Text::contains(result.error, why), result.error.c_str());
            REQUIRE_MESSAGE(place.nothingLeft(), why);
            REQUIRE_MESSAGE(!Fs::existsAny(place.root + "/Applications/Demo.app"), why);
        };

        writeFile(place.make.folder("none") + "/Read Me.txt", "nothing here");
        Maker::app(place.make.folder("none") + "/In a folder", "Demo", "org.example.demo", "1");
        refused(place.make.image("none"), "no application");

        for (const char* name : { "Demo", "Other" })
        {
            Maker::app(place.make.folder("two"), name, std::string("org.example.") + name, "1");
        }

        refused(place.make.image("two"), "more than one application");

        const std::string good = readAll(place.make.demo("1"));
        const std::string cut = place.root + "/cut.dmg";
        const std::string noise = place.root + "/noise.dmg";
        const std::string licence = place.root + "/licence.dmg";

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

        Place place;

        writeFile(place.root + "/x.dmg", "encrcdsa and what follows");

        const auto result = place.install(place.root + "/x.dmg");

        REQUIRE((!result.ok && Text::contains(result.error, "encrypted")));
    }

    void anApplicationThatIsNotAsSignedIsRefused()
    {
        UPDRAFT_MAC_ONLY();

        Place place;

        Maker::app(place.make.folder("unsigned"), "Demo", "org.example.demo", "1", false);

        const std::string changed = Maker::app(place.make.folder("changed"), "Demo", "org.example.demo", "1");

        writeFile(changed + "/Contents/Resources/version", "changed afterwards");

        for (const char* name : { "unsigned", "changed" })
        {
            const auto result = place.install(place.make.image(name));

            REQUIRE_MESSAGE(!result.ok, name);
            REQUIRE_MESSAGE(Text::contains(result.error, "not validly signed"), result.error.c_str());
            REQUIRE(!Fs::existsAny(place.root + "/Applications/Demo.app"));
        }

        const std::string good = place.make.demo("1");
        auto result = place.install(good, "ABCDE12345"); // signed, but by nobody Apple knows

        REQUIRE_MESSAGE((!result.ok && Text::contains(result.error, "not the ABCDE12345")), result.error.c_str());
        result = place.install(good, "x\" or true //");
        REQUIRE_MESSAGE((!result.ok && Text::contains(result.error, "not a Team ID")), result.error.c_str());
        REQUIRE(!Fs::existsAny(place.root + "/Applications/Demo.app"));
    }

    // A vendor's real signature, on an application this Mac happens to have. What a file says about its signer counts
    // for nothing once it was changed.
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

        Place place;
        const std::string alone = place.root + "/program"; // out of its application, its signature no longer fits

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

        Place place;

        REQUIRE(place.install(place.make.demo("1")).ok);

        const std::string there = place.root + "/Applications/Demo.app";
        const std::string next = place.make.demo("2");

        {
            AppImageRunning open(there + "/Contents/MacOS/Demo");

            UPDRAFT_TRY(OpenPrograms::under(there), 5000);

            const auto result = place.install(next);

            REQUIRE(!result.ok);
            UPDRAFT_COMPARE(result.inUse, there);
            UPDRAFT_COMPARE(place.version(), std::string("1"));
            REQUIRE(place.nothingLeft());
        }

        UPDRAFT_TRY(!OpenPrograms::under(there), 5000);
        REQUIRE(place.install(next).ok);
        UPDRAFT_COMPARE(place.version(), std::string("2"));
    }

    // Through the whole agent: 1, then 2 while 1 is open, then back to 1.
    void anAgentWaitsForTheApplicationAndGoesBack()
    {
        UPDRAFT_MAC_ONLY();

        Fixture fixture;

        REQUIRE(fixture.init());

        const Maker make(fixture.root);
        for (const std::string v : { "1.0.0", "2.0.0" })
        {
            release(fixture, v, make.demo(v));
        }

        AgentConfig config = fixture.config();

        fixture.allowVendor();

        TestEngine engine(config);

        engine.setOpenAppInterval(std::chrono::milliseconds(200));

        {
            std::string err;

            REQUIRE_MESSAGE(engine.start(&err), err.c_str());
        }

        fixture.setPolicy(1, "1.0.0");
        REQUIRE(runUntilIdle(engine));
        UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));

        const std::string app = fixture.root + "/home/Applications/Demo.app"; // a per-user agent: the user's own folder

        const auto version = [&]
        {
            return readAll(app + "/Contents/Resources/version");
        };

        UPDRAFT_COMPARE(version(), std::string("1.0.0"));

        std::string err;

        {
            AppImageRunning open(app + "/Contents/MacOS/Demo");

            UPDRAFT_TRY(OpenPrograms::under(app), 5000);
            fixture.setPolicy(2, "2.0.0");
            REQUIRE(runUntilIdle(engine));

            const auto held = PendingRelease::load(engine.db(), "acme-app");

            UPDRAFT_COMPARE(held.reason(), std::string("in-use"));
            UPDRAFT_COMPARE(held.text("app"), app);
            UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"));
            REQUIRE_MESSAGE(engine.approve("acme-app", {}, "now", &err), err.c_str()); // asking again changes nothing
            UPDRAFT_TRY(!engine.busy(), 20000);
            UPDRAFT_COMPARE(PendingRelease::load(engine.db(), "acme-app").reason(), std::string("in-use"));
            UPDRAFT_COMPARE(version(), std::string("1.0.0"));
        }

        UPDRAFT_TRY_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"),
                            20000); // by itself, once it is closed
        UPDRAFT_COMPARE(version(), std::string("2.0.0"));
        REQUIRE(PendingRelease::load(engine.db(), "acme-app").empty());

        {
            AppImageRunning open(app + "/Contents/MacOS/Demo");

            UPDRAFT_TRY(OpenPrograms::under(app), 5000);
            REQUIRE_MESSAGE(engine.rollback("acme-app", {}, &err), err.c_str());
            UPDRAFT_TRY(!engine.busy(), 20000);
            UPDRAFT_COMPARE(fixture.installed(engine.db()), std::string("2.0.0"));
        }

        const auto asked = [&]
        {
            return fixture.gh.requestsMatching("/dl/" + std::to_string(fixture.pkgAssetId["1.0.0"])).size();
        };

        const auto downloads = asked();

        REQUIRE(downloads > 0);
        REQUIRE_MESSAGE(engine.rollback("acme-app", {}, &err), err.c_str());
        UPDRAFT_TRY_COMPARE(fixture.installed(engine.db()), std::string("1.0.0"), 20000);
        UPDRAFT_COMPARE(version(), std::string("1.0.0"));
        UPDRAFT_COMPARE(asked(), downloads); // the image was still here
    }

private:
    static void release(Fixture& f, const std::string& version, const std::string& image)
    {
        REQUIRE(!image.empty());

        const std::string bytes = readAll(image);
        const std::string tag = "v" + version;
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
