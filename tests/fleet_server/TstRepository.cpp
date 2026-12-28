// The fleet server's repository: releases and icons sent to it, stopped and gone on with, and what it never takes.
#include "ApprovalBench.h"
#include "support/Fetch.h"
#include "support/TestUtil.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Process.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/InstallerSpec.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/SoftwareIcon.h"
#include "updraft/packager/Packager.h"
#include "updraft/pictures/IconFiles.h"
#include "updraft/publish/ManifestBuilder.h"
#include "updraft/publish/ReleaseFolder.h"
#include "updraft/publish/ReleaseJoin.h"
#include "updraft/publish/ServerPublisher.h"

#include <filesystem>

using namespace updraft;
using accounts::Role;
using base::Crypto;
using base::Fs;
using base::Json;
using base::Text;
using base::Time;
using publish::BuiltManifest;
using publish::ManifestBuilder;
using publish::ManifestInput;
using publish::ServerPublisher;
using test::AccountsServer;
using test::Fetch;

class TstRepository
{
    struct Bench : test::ApprovalBench
    {
        explicit Bench(std::int64_t limit = 0)
        {
            repository.on = true;
            repository.keepFree = 0;

            if (limit)
            {
                repository.limit = limit;
            }

            maxRequest = 128 * 1024; // parts of 64 KiB
            again();
        }

        void again()
        {
            s.reset();
            open();
        }

        std::string file(const std::string& name, std::size_t size, char with = 'x')
        {
            const std::string path = dir.path() + "/" + name;
            std::string bytes(size, with);

            for (std::size_t i = 0; i < size; i += 997)
            {
                bytes[i] = char(i / 997);
            }

            REQUIRE(Fs::writeFileAtomic(path, bytes));
            return path;
        }

        static BuiltManifest approvedBy(const std::string& key,
                                        const std::vector<std::pair<std::string, std::string>>& files,
                                        const std::string& version = "1.0.0", const std::string& product = "app")
        {
            ManifestInput in;
            in.product = product;
            in.version = version;

            for (const auto& [platform, path] : files)
            {
                publish::ExternalInput input;
                input.platform = platform;
                input.file = path;
                input.installer.type = InstallerSpec::Type::Msi;

                in.externals.push_back(input);
            }

            const auto built = ManifestBuilder::build(in, key);

            REQUIRE_MESSAGE(built, built.error().message);
            return *built;
        }

        static Json asked(const BuiltManifest& m, const std::string& tag = {})
        {
            return Json().set("manifest", m.json).set("signature", m.signature).set("tag", tag);
        }

        AccountsServer::Answer begin(const BuiltManifest& m) { return post("/admin/uploads", asked(m)); }

        Fetch::Answer put(const std::string& id, int n, std::int64_t at, const std::string& bytes)
        {
            return Fetch::run(
                "PUT", s->base() + "/admin/uploads/" + id + "/" + std::to_string(n) + "?at=" + std::to_string(at),
                admin, bytes);
        }

        ServerPublisher publisher(ServerPublisher::Host host = {})
        {
            return ServerPublisher({ s->base(), admin }, std::move(host));
        }

        Json releases() { return s->call("GET", "/admin/releases", admin).body["releases"]; }

        std::string published(const std::string& place)
        {
            const auto result = Fetch::run("GET", s->base() + "/updates/" + place, {}, {});

            return result.status == 200 ? result.body : std::string();
        }

        std::size_t incoming() const
        {
            std::error_code ec;
            std::size_t n = 0;

            for ([[maybe_unused]] const auto& one :
                 std::filesystem::directory_iterator(Fs::path(updates + "/.incoming"), ec))
            {
                ++n;
            }

            return n;
        }
    };

public:
    void aReleaseArrivesInParts()
    {
        Bench bench;
        const std::string path = bench.file("app.msi", 300'000);
        const BuiltManifest manifest = Bench::approvedBy(bench.alex, { { "windows-x64", path } });
        std::vector<std::int64_t> steps;
        ServerPublisher::Host host;

        host.progress = [&](std::int64_t sent, std::int64_t all)
        {
            CHECK_EQ(all, 300'000);
            steps.push_back(sent);
        };

        const auto release = bench.publisher(host).release(manifest, { path }, bench.alex);

        REQUIRE_MESSAGE(release, release.error().message);
        CHECK_EQ(release->tag, "v1.0.0");
        CHECK_EQ(steps.size(), 5);
        CHECK(std::ranges::is_sorted(steps));
        CHECK_EQ(bench.published("releases/app/v1.0.0/app.msi"), *Fs::readFile(path, 1 << 20));
        CHECK_EQ(bench.published("releases/app/v1.0.0/manifest.json"), manifest.json);
        CHECK(!bench.published("releases/app/v1.0.0/index.json").empty());
        CHECK_EQ(bench.incoming(), 0);
        CHECK(bench.recorded("release-uploaded", "app 1.0.0"));

        const Json list = bench.releases();

        REQUIRE(list.size() == 1);
        CHECK_EQ(list[0]["by"].asString(), "alex");
        CHECK_EQ(list[0]["platforms"][0].asString(), "windows-x64");
        CHECK(!list[0].contains("problem"));
        CHECK(!list[0]["used"].asBool());

        // the same once more changes nothing
        CHECK(bench.publisher().release(manifest, { path }, bench.alex));
        CHECK_EQ(bench.begin(manifest).body["done"].asBool(), true);
    }

    // Two people upload the same release, one of them with one system more. What the first put in place is no longer
    // waited for by the second.
    void twoUploadsOfOneRelease()
    {
        Bench bench;
        const std::string win = bench.file("app.msi", 300'000);
        const std::string arm = bench.file("app-arm.msi", 1000);
        const BuiltManifest one = Bench::approvedBy(bench.alex, { { "windows-x64", win } });
        const BuiltManifest both = Bench::approvedBy(bench.alex, { { "windows-x64", win }, { "windows-arm64", arm } });

        CHECK_EQ(bench.begin(both).body["files"].size(), 2);
        REQUIRE(bench.publisher().release(one, { win }, bench.alex));

        const auto again = bench.begin(both);

        CHECK_EQ(again.status, 200);
        CHECK_EQ(again.body["files"].size(), 1); // the other one is there
        CHECK_EQ(bench.put(again.body["id"].asString(), 0, 0, *Fs::readFile(arm, 1 << 20)).status, 200);
        CHECK_EQ(bench.begin(both).body["done"].asBool(), true);
        CHECK_EQ(bench.published("releases/app/v1.0.0/manifest.json"), both.json);
        CHECK_EQ(bench.incoming(), 0);
    }

    // Also over a restart of the server, and with a manifest that was made anew.
    void goesOnWhereItStopped()
    {
        Bench bench;
        const std::string path = bench.file("app.msi", 300'000);
        BuiltManifest manifest = Bench::approvedBy(bench.alex, { { "windows-x64", path } });
        int parts = 0;
        ServerPublisher::Host host;

        host.progress = [&](std::int64_t, std::int64_t)
        {
            ++parts;
        };

        host.cancelled = [&]
        {
            return parts >= 2;
        };

        const auto stopped = bench.publisher(host).release(manifest, { path }, bench.alex);

        REQUIRE(!stopped);
        CHECK(stopped.error().kind == base::Error::Kind::Cancelled);
        CHECK_EQ(bench.published("releases/app/v1.0.0/manifest.json"), "");
        CHECK_EQ(bench.begin(manifest).body["files"][0]["have"].asInt(), 131'072);
        bench.again();

        ManifestInput in;
        in.product = "app";
        in.version = "1.0.0";
        in.released = "2026-12-24T08:00:00Z";
        publish::ExternalInput input;
        input.platform = "windows-x64";
        input.file = path;
        input.installer.type = InstallerSpec::Type::Msi;
        in.externals = { input };
        const auto anew = ManifestBuilder::build(in, bench.alex);

        REQUIRE(anew);
        parts = -100;

        const auto release = bench.publisher(host).release(*anew, { path }, bench.alex);

        REQUIRE_MESSAGE(release, release.error().message);
        CHECK_EQ(parts, -97); // 3 of 5
        CHECK_EQ(bench.published("releases/app/v1.0.0/app.msi"), *Fs::readFile(path, 1 << 20));
    }

    void onlyWhatWasSigned()
    {
        Bench bench;
        const std::string path = bench.file("app.msi", 100'000);
        const std::string bytes = *Fs::readFile(path, 1 << 20);
        const BuiltManifest manifest = Bench::approvedBy(bench.alex, { { "windows-x64", path } });
        const std::string id = bench.begin(manifest).body["id"].asString();

        REQUIRE(id.size() == 32);
        CHECK_EQ(bench.put(id, 1, 0, "x").status, 400);
        CHECK_EQ(bench.put(id, 0, 5, "x").status, 409);
        CHECK_EQ(bench.put("nope", 0, 0, "x").status, 404);
        CHECK_EQ(bench.put(id, 0, 0, bytes.substr(0, 60'000)).status, 200);
        CHECK_EQ(bench.put(id, 0, 0, bytes.substr(0, 60'000)).status, 409);
        CHECK_EQ(bench.put(id, 0, 60'000, bytes.substr(0, 60'000)).status, 400); // too much
        CHECK_EQ(bench.put(id, 0, 60'000, std::string(40'000, 'z')).status, 422);
        CHECK_EQ(bench.begin(manifest).body["files"][0]["have"].asInt(), 0);
        CHECK_EQ(bench.published("releases/app/v1.0.0/app.msi"), "");
        CHECK_EQ(bench.published(".incoming/" + Crypto::sha256Hex(bytes)), "");
        CHECK_EQ(bench.s->call("DELETE", "/admin/uploads/" + id, bench.admin).status, 200);
        CHECK_EQ(bench.incoming(), 0);

        // signed by somebody who may not publish, by nobody known, or changed afterwards
        const std::string pam = bench.fleet.person("pam", { "policy" });

        bench.publishFleet();

        BuiltManifest changed = manifest;
        changed.json = Text::replaceAll(manifest.json, "1.0.0", "1.0.1");

        for (const BuiltManifest& bad :
             {
                 Bench::approvedBy(pam, { { "windows-x64", path } }),
                 Bench::approvedBy(Crypto::generateKeyPair().secretKey, { { "windows-x64", path } }), changed
             })
        {
            const auto first = bench.begin(bad);

            CHECK_EQ(first.status, 400);
            CHECK_MESSAGE(Text::contains(first.body["message"].asString(), "Machines would refuse this release"),
                          first.text);
        }

        CHECK(bench.recorded("signing-refused", "release:"));
        CHECK_EQ(bench.post("/admin/uploads", Bench::asked(manifest, "../x")).status, 400);
        CHECK_EQ(bench.post("/admin/uploads", Bench::asked(manifest, ".x")).status, 400);

        for (const char* name : { "signing.key", "a.pem" })
        {
            CHECK_EQ(bench.begin(Bench::approvedBy(bench.alex, { { "windows-x64", bench.file(name, 100) } })).status,
                     400);
        }

        CHECK_EQ(bench
                     .begin(Bench::approvedBy(
                         bench.alex, { { "windows-x64", path }, { "windows-arm64", bench.file("twin.msi", 100'000) } }))
                     .status,
                 400);
    }

    void whoMayDoWhat()
    {
        Bench bench;
        const BuiltManifest manifest =
            Bench::approvedBy(bench.alex, { { "windows-x64", bench.file("app.msi", 1000) } });

        bench.s->add("olga", Role::Operator);
        bench.s->add("vera", Role::Viewer);

        const std::string op = bench.s->token("olga");
        const std::string viewer = bench.s->token("vera");

        CHECK_EQ(bench.s->call("GET", "/admin/releases", op).status, 200);
        CHECK_EQ(bench.s->call("GET", "/admin/releases", viewer).status, 200);
        CHECK_EQ(bench.s->call("POST", "/admin/uploads", viewer, Bench::asked(manifest)).status, 403);
        CHECK_EQ(bench.s->call("POST", "/admin/uploads", op, Bench::asked(manifest)).status, 200);
        CHECK_EQ(bench.s->call("POST", "/admin/icons", "shared").status, 403);
        CHECK_EQ(bench.s->call("DELETE", "/admin/releases/app/v1.0.0", "shared").status, 403);
        CHECK_EQ(bench.s->call("POST", "/admin/icons", op).status, 403);
        CHECK_EQ(bench.s->call("DELETE", "/admin/releases/app/v1.0.0", op).status, 403);
        CHECK_EQ(bench.s->call("POST", "/admin/uploads", "", Bench::asked(manifest)).status, 401);
        CHECK_EQ(bench.s->call("POST", "/admin/uploads", "shared", Bench::asked(manifest)).status,
                 200); // a build system: who signed it is what counts
        bench.repository.on = false;
        bench.again();
        CHECK_EQ(bench.begin(manifest).status, 409);
        CHECK_EQ(bench.post("/admin/icons", Json::Object()).status, 409);
        CHECK_EQ(bench.s->call("GET", "/admin/releases", bench.admin).body["upload"].asBool(), false);
    }

    void whatIsPublishedStays()
    {
        Bench bench;
        const std::string win = bench.file("app.msi", 90'000);
        const std::string arm = bench.file("app-arm.msi", 80'000, 'y');

        REQUIRE(
            bench.publisher().release(Bench::approvedBy(bench.alex, { { "windows-x64", win } }), { win }, bench.alex));

        // another system joins it, and is signed again with the first
        const auto more =
            bench.publisher().release(Bench::approvedBy(bench.alex, { { "windows-arm64", arm } }), { arm }, bench.alex);

        REQUIRE_MESSAGE(more, more.error().message);

        const std::string json = bench.published("releases/app/v1.0.0/manifest.json");
        const auto both = Manifest::fromJson(json);

        REQUIRE(both);
        CHECK(both->artifactFor("windows-x64"));
        CHECK(both->artifactFor("windows-arm64"));
        CHECK_EQ(bench.now().vouched(DocumentKind::Release, Right::kRelease, json,
                                     bench.published("releases/app/v1.0.0/manifest.json.sig"), Time::now()),
                 "");
        CHECK_EQ(bench.releases()[0]["platforms"].size(), 2);

        // a changed one does not, whoever signs it
        const std::string other = (Fs::makeDirs(bench.dir.path() + "/other"), bench.file("other/app.msi", 70'000, 'z'));
        const BuiltManifest changed = Bench::approvedBy(bench.alex, { { "windows-x64", other } });
        const auto refused = bench.publisher().release(changed, { other }, bench.alex);

        REQUIRE(!refused);
        CHECK(Text::contains(refused.error().message, "Give it a new version"));
        CHECK_EQ(bench.begin(changed).status, 409);

        const std::string robin = bench.fleet.person("robin", { "release" });

        bench.publishFleet();

        const auto theirs =
            bench.publisher().release(Bench::approvedBy(robin, { { "macos-arm64", other } }), { other }, robin);

        REQUIRE(!theirs);
        CHECK(Text::contains(theirs.error().message, "approved with another key"));
        CHECK_EQ(bench.published("releases/app/v1.0.0/manifest.json"), json);

        // removed once no policy names it
        bench.admit();
        REQUIRE(bench.change(Bench::promote("1.0.0")).status == 200);
        CHECK(bench.releases()[0]["used"].asBool());
        CHECK_EQ(bench.s->call("DELETE", "/admin/releases/app/v1.0.0", bench.admin).status, 409);
        REQUIRE(bench
                    .change(Json(Json::Array
                    {
                        Json()
                            .set("do", "promote")
                            .set("product", "app")
                            .set("channel", "stable")
                            .set("version", "2.0.0")
                    }))
                    .status == 200);

        const Json now = bench.releases();
        if (now[0]["used"].asBool())
        {
            CHECK_EQ(bench.s->call("DELETE", "/admin/releases/app/v1.0.0", bench.admin).status,
                     409); // what machines would go back to
        }

        CHECK_EQ(bench.s->call("DELETE", "/admin/releases/app/v9", bench.admin).status, 404);
        CHECK_EQ(bench.s->call("DELETE", "/admin/releases/app/..", bench.admin).status, 404);
        REQUIRE(bench.publisher().release(Bench::approvedBy(bench.alex, { { "windows-x64", win } }, "3.0.0", "tool"),
                                          { win }, bench.alex));
        CHECK_EQ(bench.s->call("DELETE", "/admin/releases/tool/v3.0.0", bench.admin).status, 200);
        CHECK(!std::filesystem::exists(Fs::path(bench.updates + "/releases/tool")));
        CHECK(bench.recorded("release-removed", "tool v3.0.0"));
    }

    void onlyAsMuchAsThereIsRoomFor()
    {
        Bench bench(185'000);
        const std::string first = bench.file("a.msi", 90'000);
        const std::string second = bench.file("b.msi", 100'000, 'y');
        const BuiltManifest one = Bench::approvedBy(bench.alex, { { "windows-x64", first } });
        const BuiltManifest two = Bench::approvedBy(bench.alex, { { "windows-x64", second } }, "2.0.0");
        const std::string id = bench.begin(one).body["id"].asString();

        REQUIRE(!id.empty());

        const auto full = bench.begin(two); // what still comes counts, too

        CHECK_EQ(full.status, 507);
        CHECK(Text::contains(full.body["message"].asString(), "There is no room"));
        CHECK_EQ(bench.s->call("DELETE", "/admin/uploads/" + id, bench.admin).status, 200);
        CHECK_EQ(bench.begin(two).status, 200);

        Repository::Options options;

        CHECK_EQ(Repository::Options::problem(options, "", ""), "");
        options.on = true;
        CHECK(!Repository::Options::problem(options, "/updates", "").empty());
        CHECK(!Repository::Options::problem(options, "", "/root.pem").empty());
        CHECK(!Repository::Options::limitFrom("0", &options));
        CHECK(Repository::Options::limitFrom("5", &options));
        CHECK_EQ(options.limit, std::int64_t(5) << 30);
    }

    void picturesOfTheCatalogue()
    {
        Bench bench;

        bench.fleet.person("pam", { "grant", "software" });
        bench.publishFleet();
        bench.admit();

        pictures::Picture picture(64, 64);

        for (int i = 0; i < 64; ++i)
        {
            picture.set(i, i, 200, 10, 10, 255);
        }

        const auto files = pictures::IconFiles::of(picture);
        const auto icon = bench.publisher().icon(files.png, files.plain);

        REQUIRE_MESSAGE(icon, icon.error().message);
        CHECK_EQ(bench.published(SoftwareIcon::place(icon->png, false)), files.png);
        CHECK_EQ(bench.published(SoftwareIcon::place(icon->plain, true)), files.plain);
        CHECK(bench.recorded("icon-uploaded", icon->png.substr(0, 12)));
        CHECK_EQ(bench.publisher().icon("<svg/>", files.plain).error().httpStatus, 400);
        CHECK_EQ(bench.publisher().icon(files.png, files.plain + "x").error().httpStatus, 400);
        REQUIRE(Fs::writeFileAtomic(bench.updates + "/icons/notes.txt", "x"));
        CHECK_EQ(bench.published("icons/notes.txt"), "");

        // one the server hasn't got is not put into the catalogue
        const Json describe =
            Json().set("do", "describe").set("package", "app").set("fields", Json().set("icon", std::string(64, 'a')));
        const auto missing =
            bench.post("/admin/catalog", Json().set("base", "").set("changes", Json(Json::Array{ describe })));

        CHECK_EQ(missing.status, 400);
        CHECK(Text::contains(missing.body["message"].asString(), "is not on this server"));
    }

    void fromTheCommandLineAndThePackager()
    {
        Bench bench;
        const std::string pam = bench.fleet.person("pam", { "grant", "release" });

        bench.publishFleet();
        bench.admit();

        const auto key = [&](const std::string& name, const std::string& secret)
        {
            REQUIRE(Fs::writeFileAtomic(bench.dir.path() + "/" + name, Crypto::toBase64(secret), Fs::Access::Private,
                                        nullptr));
            return bench.dir.path() + "/" + name;
        };

        const std::string pamKey = key("pam.key", pam);
        std::string said;

        const auto run = [&](std::vector<std::string> args, const base::Process::Options& o = {})
        {
            const auto result = base::Process::run(UPDRAFTCTL_EXE, args, o);

            said = result.output + result.errorOutput;
            return result.exitCode;
        };

        const std::string script = bench.file("setup.msi", 5000);
        const std::string spec = bench.dir.path() + "/spec.json";

        REQUIRE_MESSAGE(
            run({ "external", "add", script, "--platform", "windows-x64", "--type", "msi", "-o", spec }) == 0, said);

        const std::vector<std::string> server
        {
            "--server", bench.s->base(), "--fleet-token-file", ::updraft::test::tokenFile(bench.admin), "--root",
            bench.rootFile
        };

        base::Process::Options own; // this fleet, not the one this computer may know
        own.environment = base::Environment::system();

        bench.fleet.tell(bench.dir.path() + "/told", &*own.environment);
        REQUIRE_MESSAGE(run(
        {
            "release", "create", "--to", "server:" + bench.s->base(), "--fleet-token-file",
            ::updraft::test::tokenFile(bench.admin), "--key", pamKey, "--product", "notes", "--version", "1.2.0",
            "--external", spec
        },
                            own) == 0,
                        said);
        CHECK(Text::contains(said, "released notes 1.2.0"));
        CHECK_EQ(bench.published("releases/notes/v1.2.0/setup.msi").size(), 5000);

        pictures::Picture picture(48, 48);

        for (int i = 0; i < 48; ++i)
        {
            picture.set(i, 5, 0, 0, 255, 255);
        }

        REQUIRE(Fs::writeFileAtomic(bench.dir.path() + "/icon.png", picture.toPng()));

        const auto catalog = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), "catalog");
            args.insert(args.end(), server.begin(), server.end());
            return run(args);
        };

        REQUIRE_MESSAGE(catalog(
        {
            "grant", "notes", "--vendor-installer", "--name", "Notes", "--key", pamKey, "--picture",
            bench.dir.path() + "/icon.png"
        }) == 0,
                        said);

        auto parsedCatalog = Catalog::parse(bench.published("catalog.json"), &said);

        REQUIRE_MESSAGE(parsedCatalog, said);

        const auto files = pictures::IconFiles::of(picture);

        CHECK_EQ(parsedCatalog->find("notes")->icon, files.pngHash());
        CHECK_EQ(parsedCatalog->find("notes")->iconPlain, files.plainHash());
        CHECK_EQ(bench.published(SoftwareIcon::place(files.plainHash(), true)), files.plain);
        CHECK(catalog({ "set", "notes", "--picture", spec }) != 0);
        REQUIRE_MESSAGE(catalog({ "set", "notes", "--picture", "" }) == 0, said);
        CHECK_EQ(Catalog::parse(bench.published("catalog.json"), nullptr)->find("notes")->iconPlain, "");

        // the same picture beside a folder
        const std::string folder = bench.dir.path() + "/other";

        REQUIRE(Fs::makeDirs(folder));

        const publish::PolicyPublisher there({ publish::Destination::Kind::Folder, folder }, {});
        const auto put = there.publishIcon(files.png, files.plain);

        REQUIRE_MESSAGE(put, put.error().message);
        CHECK_EQ(Fs::readFile(folder + "/" + SoftwareIcon::place(put->plain, true), 1 << 20).value_or(""), files.plain);

        // what the packager calls
        packager::Finding found;
        found.kind = packager::Finding::Kind::Installer;
        found.path = script;
        found.type = InstallerSpec::Type::Msi;
        found.platforms = { "windows-x64" };
        packager::Recipe recipe = packager::Recipe::suggest(found);
        recipe.product = "packed";
        recipe.name = "Packed";
        recipe.version = "2.0.0";
        double part = 0;
        packager::Packager::Host host;

        host.part = [&](double d)
        {
            part = d;
        };

        const auto made = packager::Packager(host).toServer(found, recipe, { bench.s->base(), bench.admin }, pam);

        REQUIRE_MESSAGE(made.ok(), made.error);
        CHECK_EQ(part, 1.0);
        CHECK(!bench.published("releases/packed/v2.0.0/manifest.json").empty());
        CHECK(!packager::Packager().toServer(found, recipe, { bench.s->base(), "" }, pam).ok());
        CHECK(!packager::Packager().toServer(found, recipe, { "http://example.org", "t" }, pam).ok());
    }

    // What is there under a name says itself which release it is: another one is never signed again as this one.
    void anotherReleaseIsNotJoined()
    {
        Bench bench;
        const std::string path = bench.file("app.msi", 1000);
        const BuiltManifest there = Bench::approvedBy(bench.alex, { { "windows-x64", path } }, "9.0.0");
        const BuiltManifest mine = Bench::approvedBy(bench.alex, { { "windows-arm64", path } });
        const auto joined = publish::ReleaseJoin::add(there.json, there.signature, mine, bench.alex);

        REQUIRE(!joined);
        CHECK_EQ(joined.error().message, "app 9.0.0 is there under this name, not app 1.0.0");
        CHECK(publish::ReleaseJoin::add(mine.json, mine.signature,
                                        Bench::approvedBy(bench.alex, { { "windows-x64", path } }), bench.alex));
    }
};

UPDRAFT_CASE(TstRepository, anotherReleaseIsNotJoined)
UPDRAFT_CASE(TstRepository, aReleaseArrivesInParts)
UPDRAFT_CASE(TstRepository, twoUploadsOfOneRelease)
UPDRAFT_CASE(TstRepository, goesOnWhereItStopped)
UPDRAFT_CASE(TstRepository, onlyWhatWasSigned)
UPDRAFT_CASE(TstRepository, whoMayDoWhat)
UPDRAFT_CASE(TstRepository, whatIsPublishedStays)
UPDRAFT_CASE(TstRepository, onlyAsMuchAsThereIsRoomFor)
UPDRAFT_CASE(TstRepository, picturesOfTheCatalogue)
UPDRAFT_CASE(TstRepository, fromTheCommandLineAndThePackager)
