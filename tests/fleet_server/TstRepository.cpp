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
                publish::ExternalInput e;
                e.platform = platform;
                e.file = path;
                e.installer.type = InstallerSpec::Type::Msi;
                in.externals.push_back(e);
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
            const auto a = Fetch::run("GET", s->base() + "/updates/" + place, {}, {});
            return a.status == 200 ? a.body : std::string();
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
        Bench b;
        const std::string path = b.file("app.msi", 300'000);
        const BuiltManifest m = Bench::approvedBy(b.alex, { { "windows-x64", path } });
        std::vector<std::int64_t> steps;
        ServerPublisher::Host host;
        host.progress = [&](std::int64_t sent, std::int64_t all)
        {
            CHECK_EQ(all, 300'000);
            steps.push_back(sent);
        };

        const auto r = b.publisher(host).release(m, { path }, b.alex);
        REQUIRE_MESSAGE(r, r.error().message);
        CHECK_EQ(r->tag, "v1.0.0");
        CHECK_EQ(steps.size(), 5);
        CHECK(std::ranges::is_sorted(steps));
        CHECK_EQ(b.published("releases/app/v1.0.0/app.msi"), *Fs::readFile(path, 1 << 20));
        CHECK_EQ(b.published("releases/app/v1.0.0/manifest.json"), m.json);
        CHECK(!b.published("releases/app/v1.0.0/index.json").empty());
        CHECK_EQ(b.incoming(), 0);
        CHECK(b.recorded("release-uploaded", "app 1.0.0"));
        const Json list = b.releases();
        REQUIRE(list.size() == 1);
        CHECK_EQ(list[0]["by"].asString(), "alex");
        CHECK_EQ(list[0]["platforms"][0].asString(), "windows-x64");
        CHECK(!list[0].contains("problem"));
        CHECK(!list[0]["used"].asBool());
        // the same once more changes nothing
        CHECK(b.publisher().release(m, { path }, b.alex));
        CHECK_EQ(b.begin(m).body["done"].asBool(), true);
    }

    // Two people upload the same release, one of them with one system more. What the first put in place is no longer
    // waited for by the second.
    void twoUploadsOfOneRelease()
    {
        Bench b;
        const std::string win = b.file("app.msi", 300'000);
        const std::string arm = b.file("app-arm.msi", 1000);
        const BuiltManifest one = Bench::approvedBy(b.alex, { { "windows-x64", win } });
        const BuiltManifest both = Bench::approvedBy(b.alex, { { "windows-x64", win }, { "windows-arm64", arm } });
        CHECK_EQ(b.begin(both).body["files"].size(), 2);
        REQUIRE(b.publisher().release(one, { win }, b.alex));
        const auto again = b.begin(both);
        CHECK_EQ(again.status, 200);
        CHECK_EQ(again.body["files"].size(), 1); // the other one is there
        CHECK_EQ(b.put(again.body["id"].asString(), 0, 0, *Fs::readFile(arm, 1 << 20)).status, 200);
        CHECK_EQ(b.begin(both).body["done"].asBool(), true);
        CHECK_EQ(b.published("releases/app/v1.0.0/manifest.json"), both.json);
        CHECK_EQ(b.incoming(), 0);
    }

    // Also over a restart of the server, and with a manifest that was made anew.
    void goesOnWhereItStopped()
    {
        Bench b;
        const std::string path = b.file("app.msi", 300'000);
        BuiltManifest m = Bench::approvedBy(b.alex, { { "windows-x64", path } });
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

        const auto stopped = b.publisher(host).release(m, { path }, b.alex);
        REQUIRE(!stopped);
        CHECK(stopped.error().kind == base::Error::Kind::Cancelled);
        CHECK_EQ(b.published("releases/app/v1.0.0/manifest.json"), "");
        CHECK_EQ(b.begin(m).body["files"][0]["have"].asInt(), 131'072);
        b.again();
        ManifestInput in;
        in.product = "app";
        in.version = "1.0.0";
        in.released = "2026-12-24T08:00:00Z";
        publish::ExternalInput e;
        e.platform = "windows-x64";
        e.file = path;
        e.installer.type = InstallerSpec::Type::Msi;
        in.externals = { e };
        const auto anew = ManifestBuilder::build(in, b.alex);
        REQUIRE(anew);
        parts = -100;
        const auto r = b.publisher(host).release(*anew, { path }, b.alex);
        REQUIRE_MESSAGE(r, r.error().message);
        CHECK_EQ(parts, -97); // 3 of 5
        CHECK_EQ(b.published("releases/app/v1.0.0/app.msi"), *Fs::readFile(path, 1 << 20));
    }

    void onlyWhatWasSigned()
    {
        Bench b;
        const std::string path = b.file("app.msi", 100'000);
        const std::string bytes = *Fs::readFile(path, 1 << 20);
        const BuiltManifest m = Bench::approvedBy(b.alex, { { "windows-x64", path } });
        const std::string id = b.begin(m).body["id"].asString();
        REQUIRE(id.size() == 32);
        CHECK_EQ(b.put(id, 1, 0, "x").status, 400);
        CHECK_EQ(b.put(id, 0, 5, "x").status, 409);
        CHECK_EQ(b.put("nope", 0, 0, "x").status, 404);
        CHECK_EQ(b.put(id, 0, 0, bytes.substr(0, 60'000)).status, 200);
        CHECK_EQ(b.put(id, 0, 0, bytes.substr(0, 60'000)).status, 409);
        CHECK_EQ(b.put(id, 0, 60'000, bytes.substr(0, 60'000)).status, 400); // too much
        CHECK_EQ(b.put(id, 0, 60'000, std::string(40'000, 'z')).status, 422);
        CHECK_EQ(b.begin(m).body["files"][0]["have"].asInt(), 0);
        CHECK_EQ(b.published("releases/app/v1.0.0/app.msi"), "");
        CHECK_EQ(b.published(".incoming/" + Crypto::sha256Hex(bytes)), "");
        CHECK_EQ(b.s->call("DELETE", "/admin/uploads/" + id, b.admin).status, 200);
        CHECK_EQ(b.incoming(), 0);

        // signed by somebody who may not publish, by nobody known, or changed afterwards
        const std::string pam = b.fleet.person("pam", { "policy" });
        b.publishFleet();
        BuiltManifest changed = m;
        changed.json = Text::replaceAll(m.json, "1.0.0", "1.0.1");

        for (const BuiltManifest& bad :
             {
                 Bench::approvedBy(pam, { { "windows-x64", path } }),
                 Bench::approvedBy(Crypto::generateKeyPair().secretKey, { { "windows-x64", path } }), changed
             })
        {
            const auto a = b.begin(bad);
            CHECK_EQ(a.status, 400);
            CHECK_MESSAGE(Text::contains(a.body["message"].asString(), "Machines would refuse this release"), a.text);
        }

        CHECK(b.recorded("signing-refused", "release:"));
        CHECK_EQ(b.post("/admin/uploads", Bench::asked(m, "../x")).status, 400);
        CHECK_EQ(b.post("/admin/uploads", Bench::asked(m, ".x")).status, 400);

        for (const char* name : { "signing.key", "a.pem" })
        {
            CHECK_EQ(b.begin(Bench::approvedBy(b.alex, { { "windows-x64", b.file(name, 100) } })).status, 400);
        }

        CHECK_EQ(b.begin(Bench::approvedBy(
                             b.alex, { { "windows-x64", path }, { "windows-arm64", b.file("twin.msi", 100'000) } }))
                     .status,
                 400);
    }

    void whoMayDoWhat()
    {
        Bench b;
        const BuiltManifest m = Bench::approvedBy(b.alex, { { "windows-x64", b.file("app.msi", 1000) } });
        b.s->add("olga", Role::Operator);
        b.s->add("vera", Role::Viewer);
        const std::string op = b.s->token("olga");
        const std::string viewer = b.s->token("vera");
        CHECK_EQ(b.s->call("GET", "/admin/releases", op).status, 200);
        CHECK_EQ(b.s->call("GET", "/admin/releases", viewer).status, 200);
        CHECK_EQ(b.s->call("POST", "/admin/uploads", viewer, Bench::asked(m)).status, 403);
        CHECK_EQ(b.s->call("POST", "/admin/uploads", op, Bench::asked(m)).status, 200);
        CHECK_EQ(b.s->call("POST", "/admin/icons", "shared").status, 403);
        CHECK_EQ(b.s->call("DELETE", "/admin/releases/app/v1.0.0", "shared").status, 403);
        CHECK_EQ(b.s->call("POST", "/admin/icons", op).status, 403);
        CHECK_EQ(b.s->call("DELETE", "/admin/releases/app/v1.0.0", op).status, 403);
        CHECK_EQ(b.s->call("POST", "/admin/uploads", "", Bench::asked(m)).status, 401);
        CHECK_EQ(b.s->call("POST", "/admin/uploads", "shared", Bench::asked(m)).status,
                 200); // a build system: who signed it is what counts
        b.repository.on = false;
        b.again();
        CHECK_EQ(b.begin(m).status, 409);
        CHECK_EQ(b.post("/admin/icons", Json::Object()).status, 409);
        CHECK_EQ(b.s->call("GET", "/admin/releases", b.admin).body["upload"].asBool(), false);
    }

    void whatIsPublishedStays()
    {
        Bench b;
        const std::string win = b.file("app.msi", 90'000);
        const std::string arm = b.file("app-arm.msi", 80'000, 'y');
        REQUIRE(b.publisher().release(Bench::approvedBy(b.alex, { { "windows-x64", win } }), { win }, b.alex));
        // another system joins it, and is signed again with the first
        const auto more =
            b.publisher().release(Bench::approvedBy(b.alex, { { "windows-arm64", arm } }), { arm }, b.alex);
        REQUIRE_MESSAGE(more, more.error().message);
        const std::string json = b.published("releases/app/v1.0.0/manifest.json");
        const auto both = Manifest::fromJson(json);
        REQUIRE(both);
        CHECK(both->artifactFor("windows-x64"));
        CHECK(both->artifactFor("windows-arm64"));
        CHECK_EQ(b.now().vouched(DocumentKind::Release, Right::kRelease, json,
                                 b.published("releases/app/v1.0.0/manifest.json.sig"), Time::now()),
                 "");
        CHECK_EQ(b.releases()[0]["platforms"].size(), 2);
        // a changed one does not, whoever signs it
        const std::string other = (Fs::makeDirs(b.dir.path() + "/other"), b.file("other/app.msi", 70'000, 'z'));
        const BuiltManifest changed = Bench::approvedBy(b.alex, { { "windows-x64", other } });
        const auto refused = b.publisher().release(changed, { other }, b.alex);
        REQUIRE(!refused);
        CHECK(Text::contains(refused.error().message, "Give it a new version"));
        CHECK_EQ(b.begin(changed).status, 409);
        const std::string robin = b.fleet.person("robin", { "release" });
        b.publishFleet();
        const auto theirs =
            b.publisher().release(Bench::approvedBy(robin, { { "macos-arm64", other } }), { other }, robin);
        REQUIRE(!theirs);
        CHECK(Text::contains(theirs.error().message, "approved with another key"));
        CHECK_EQ(b.published("releases/app/v1.0.0/manifest.json"), json);

        // removed once no policy names it
        b.admit();
        REQUIRE(b.change(Bench::promote("1.0.0")).status == 200);
        CHECK(b.releases()[0]["used"].asBool());
        CHECK_EQ(b.s->call("DELETE", "/admin/releases/app/v1.0.0", b.admin).status, 409);
        REQUIRE(b.change(Json(Json::Array
        {
            Json()
                .set("do", "promote")
                .set("product", "app")
                .set("channel", "stable")
                .set("version", "2.0.0")
        }))
                    .status == 200);

        const Json now = b.releases();
        if (now[0]["used"].asBool())
        {
            CHECK_EQ(b.s->call("DELETE", "/admin/releases/app/v1.0.0", b.admin).status,
                     409); // what machines would go back to
        }

        CHECK_EQ(b.s->call("DELETE", "/admin/releases/app/v9", b.admin).status, 404);
        CHECK_EQ(b.s->call("DELETE", "/admin/releases/app/..", b.admin).status, 404);
        REQUIRE(b.publisher().release(Bench::approvedBy(b.alex, { { "windows-x64", win } }, "3.0.0", "tool"), { win },
                                      b.alex));
        CHECK_EQ(b.s->call("DELETE", "/admin/releases/tool/v3.0.0", b.admin).status, 200);
        CHECK(!std::filesystem::exists(Fs::path(b.updates + "/releases/tool")));
        CHECK(b.recorded("release-removed", "tool v3.0.0"));
    }

    void onlyAsMuchAsThereIsRoomFor()
    {
        Bench b(185'000);
        const std::string first = b.file("a.msi", 90'000);
        const std::string second = b.file("b.msi", 100'000, 'y');
        const BuiltManifest one = Bench::approvedBy(b.alex, { { "windows-x64", first } });
        const BuiltManifest two = Bench::approvedBy(b.alex, { { "windows-x64", second } }, "2.0.0");
        const std::string id = b.begin(one).body["id"].asString();
        REQUIRE(!id.empty());
        const auto full = b.begin(two); // what still comes counts, too
        CHECK_EQ(full.status, 507);
        CHECK(Text::contains(full.body["message"].asString(), "There is no room"));
        CHECK_EQ(b.s->call("DELETE", "/admin/uploads/" + id, b.admin).status, 200);
        CHECK_EQ(b.begin(two).status, 200);
        Repository::Options o;
        CHECK_EQ(Repository::Options::problem(o, "", ""), "");
        o.on = true;
        CHECK(!Repository::Options::problem(o, "/updates", "").empty());
        CHECK(!Repository::Options::problem(o, "", "/root.pem").empty());
        CHECK(!Repository::Options::limitFrom("0", &o));
        CHECK(Repository::Options::limitFrom("5", &o));
        CHECK_EQ(o.limit, std::int64_t(5) << 30);
    }

    void picturesOfTheCatalogue()
    {
        Bench b;
        b.fleet.person("pam", { "grant", "software" });
        b.publishFleet();
        b.admit();
        pictures::Picture p(64, 64);

        for (int i = 0; i < 64; ++i)
        {
            p.set(i, i, 200, 10, 10, 255);
        }

        const auto f = pictures::IconFiles::of(p);
        const auto icon = b.publisher().icon(f.png, f.plain);
        REQUIRE_MESSAGE(icon, icon.error().message);
        CHECK_EQ(b.published(SoftwareIcon::place(icon->png, false)), f.png);
        CHECK_EQ(b.published(SoftwareIcon::place(icon->plain, true)), f.plain);
        CHECK(b.recorded("icon-uploaded", icon->png.substr(0, 12)));
        CHECK_EQ(b.publisher().icon("<svg/>", f.plain).error().httpStatus, 400);
        CHECK_EQ(b.publisher().icon(f.png, f.plain + "x").error().httpStatus, 400);
        REQUIRE(Fs::writeFileAtomic(b.updates + "/icons/notes.txt", "x"));
        CHECK_EQ(b.published("icons/notes.txt"), "");
        // one the server hasn't got is not put into the catalogue
        const Json describe =
            Json().set("do", "describe").set("package", "app").set("fields", Json().set("icon", std::string(64, 'a')));
        const auto missing =
            b.post("/admin/catalog", Json().set("base", "").set("changes", Json(Json::Array{ describe })));
        CHECK_EQ(missing.status, 400);
        CHECK(Text::contains(missing.body["message"].asString(), "is not on this server"));
    }

    void fromTheCommandLineAndThePackager()
    {
        Bench b;
        const std::string pam = b.fleet.person("pam", { "grant", "release" });
        b.publishFleet();
        b.admit();
        const auto key = [&](const std::string& name, const std::string& secret)
        {
            REQUIRE(
                Fs::writeFileAtomic(b.dir.path() + "/" + name, Crypto::toBase64(secret), Fs::Access::Private, nullptr));
            return b.dir.path() + "/" + name;
        };

        const std::string pamKey = key("pam.key", pam);
        std::string said;
        const auto run = [&](std::vector<std::string> args, const base::Process::Options& o = {})
        {
            const auto r = base::Process::run(UPDRAFTCTL_EXE, args, o);
            said = r.output + r.errorOutput;
            return r.exitCode;
        };

        const std::string script = b.file("setup.msi", 5000);
        const std::string spec = b.dir.path() + "/spec.json";
        REQUIRE_MESSAGE(
            run({ "external", "add", script, "--platform", "windows-x64", "--type", "msi", "-o", spec }) == 0, said);

        const std::vector<std::string> server
        {
            "--server", b.s->base(), "--fleet-token-file", ::updraft::test::tokenFile(b.admin), "--root", b.rootFile
        };

        base::Process::Options own; // this fleet, not the one this computer may know
        own.environment = base::Environment::system();
        b.fleet.tell(b.dir.path() + "/told", &*own.environment);
        REQUIRE_MESSAGE(run(
        {
            "release", "create", "--to", "server:" + b.s->base(), "--fleet-token-file",
            ::updraft::test::tokenFile(b.admin), "--key", pamKey, "--product", "notes", "--version", "1.2.0",
            "--external", spec
        },
                            own) == 0,
                        said);
        CHECK(Text::contains(said, "released notes 1.2.0"));
        CHECK_EQ(b.published("releases/notes/v1.2.0/setup.msi").size(), 5000);

        pictures::Picture p(48, 48);

        for (int i = 0; i < 48; ++i)
        {
            p.set(i, 5, 0, 0, 255, 255);
        }

        REQUIRE(Fs::writeFileAtomic(b.dir.path() + "/icon.png", p.toPng()));
        const auto catalog = [&](std::vector<std::string> args)
        {
            args.insert(args.begin(), "catalog");
            args.insert(args.end(), server.begin(), server.end());
            return run(args);
        };

        REQUIRE_MESSAGE(catalog(
        {
            "grant", "notes", "--vendor-installer", "--name", "Notes", "--key", pamKey, "--picture",
            b.dir.path() + "/icon.png"
        }) == 0,
                        said);
        auto c = Catalog::parse(b.published("catalog.json"), &said);
        REQUIRE_MESSAGE(c, said);
        const auto f = pictures::IconFiles::of(p);
        CHECK_EQ(c->find("notes")->icon, f.pngHash());
        CHECK_EQ(c->find("notes")->iconPlain, f.plainHash());
        CHECK_EQ(b.published(SoftwareIcon::place(f.plainHash(), true)), f.plain);
        CHECK(catalog({ "set", "notes", "--picture", spec }) != 0);
        REQUIRE_MESSAGE(catalog({ "set", "notes", "--picture", "" }) == 0, said);
        CHECK_EQ(Catalog::parse(b.published("catalog.json"), nullptr)->find("notes")->iconPlain, "");
        // the same picture beside a folder
        const std::string folder = b.dir.path() + "/other";
        REQUIRE(Fs::makeDirs(folder));
        const publish::PolicyPublisher there({ publish::Destination::Kind::Folder, folder }, {});
        const auto put = there.publishIcon(f.png, f.plain);
        REQUIRE_MESSAGE(put, put.error().message);
        CHECK_EQ(Fs::readFile(folder + "/" + SoftwareIcon::place(put->plain, true), 1 << 20).value_or(""), f.plain);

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

        const auto made = packager::Packager(host).toServer(found, recipe, { b.s->base(), b.admin }, pam);
        REQUIRE_MESSAGE(made.ok(), made.error);
        CHECK_EQ(part, 1.0);
        CHECK(!b.published("releases/packed/v2.0.0/manifest.json").empty());
        CHECK(!packager::Packager().toServer(found, recipe, { b.s->base(), "" }, pam).ok());
        CHECK(!packager::Packager().toServer(found, recipe, { "http://example.org", "t" }, pam).ok());
    }

    // What is there under a name says itself which release it is: another one is never signed again as this one.
    void anotherReleaseIsNotJoined()
    {
        Bench b;
        const std::string path = b.file("app.msi", 1000);
        const BuiltManifest there = Bench::approvedBy(b.alex, { { "windows-x64", path } }, "9.0.0");
        const BuiltManifest mine = Bench::approvedBy(b.alex, { { "windows-arm64", path } });
        const auto joined = publish::ReleaseJoin::add(there.json, there.signature, mine, b.alex);
        REQUIRE(!joined);
        CHECK_EQ(joined.error().message, "app 9.0.0 is there under this name, not app 1.0.0");
        CHECK(publish::ReleaseJoin::add(mine.json, mine.signature,
                                        Bench::approvedBy(b.alex, { { "windows-x64", path } }), b.alex));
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
