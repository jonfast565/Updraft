#pragma once
// The console's Software page against a real in-process fleet server that signs.
#include "../../support/TestFleet.h"
#include "../../support/ThisComputer.h"
#include "../support/FleetPeople.h"
#include "updraft/base/Fs.h"
#include "updraft/certs/RenewalRound.h"

namespace updraft::test
{

using namespace updraft::fleet_ui;
using base::Fs;
using base::Json;
using software_ui::SoftwareShelf;

// What a fleet server with a repository and a service account of its own needs.
struct Fleet
{
    QTemporaryDir files;
    TestFleet fleet;
    std::string alex =
        fleet.person("alex", { "grant", "software", "release", "policy", "command:install" }, "Alex from IT");
    ThisComputer here{ fleet };

    std::string path(const char* name) const { return files.filePath(name).toStdString(); }

    void serve(AccountsServer& s) const
    {
        REQUIRE((Fs::makeDirs(path("updates")) && Fs::writeFileAtomic(path("root.pem"), fleet.root.front().pem())));
        REQUIRE((Fs::writeFileAtomic(path("updates/trust.json"), fleet.json()) &&
                 Fs::writeFileAtomic(path("updates/trust.json.sig"), fleet.sig())));
        s.options().updates.folder = path("updates");
        s.options().rootFile = path("root.pem");
        s.options().approver = { "server-berlin", path("signer") };
        s.options().repository.on = true;
    }
};

struct World : Fleet, FleetPeople
{
    Publishing publishing;

    SoftwareDesk* software() const { return desk()->software(); }

    CatalogDesk* catalog() const { return software()->catalog(); }

    CatalogStore* store() const { return catalog()->store(); }

    SortingDesk* sorting() const { return software()->sorting(); }

    World()
        : FleetPeople(
              [this](AccountsServer& s)
              {
                  serve(s);
              })
    {
        std::string why;
        REQUIRE_MESSAGE(keys::KeyRing::shared().add(alex, &why), why);
        core.follow(&publishing);
        desk()->setPublishing(&publishing);
        desk()->setPlace(ConsoleDesk::Software);
    }

    void machine(int i, const std::string& products) const
    {
        report(R"({"type":"state","machine":"00000000000000)" + std::to_string(10 + i) +
               R"(","platform":"macos-arm64","agent":"1.2.0","products":[)" + products + "]}");
    }

    static std::string product(const std::string& name, const std::string& version)
    {
        return R"({"product":")" + name + R"(","installed":")" + version +
               R"(","channel":"stable","install_mode":"auto"})";
    }

    // The root says that this server may sign.
    void admit()
    {
        s.add("ada", accounts::Role::Admin);
        const std::string token = s.token("ada");
        s.enrol(token);
        std::string why;
        const auto r = certs::RenewalRound::parse(s.call("GET", "/admin/requests", token).body, &why);
        REQUIRE_MESSAGE(r, why);
        auto e = r->edit(*certs::Issuer::with(fleet.root.back(), fleet.rootPair.secretKey, &why),
                         certs::Certificate::trustIn(fleet.root.front()), &why);
        REQUIRE_MESSAGE(e, why);
        const auto from = std::chrono::floor<std::chrono::seconds>(base::Time::now()) - std::chrono::minutes(5);
        UPDRAFT_COMPARE(e->add(r->requests.at(0).request(),
                               { Account::Kind::Service, "Berlin", { "policy", "settings", "software" }, {} },
                               { from, from + std::chrono::hours(24 * 90) }),
                        std::string());
        const auto next = e->finish(base::Time::now(), &why);
        REQUIRE_MESSAGE(next, why);
        const auto a = s.call("POST", "/admin/trust", token, r->answer(*next, r->roots));
        REQUIRE_MESSAGE(a.status == 200, a.text);
    }

    void go(const QString& who = "alice")
    {
        admit();
        machine(0, product("notes", "2.1.0") + "," + product("viewer", "1.0.0"));
        machine(1, product("notes", "2.0.0"));

        if (who == u"alice")
        {
            enterTwice(who);
        }
        else
        {
            enter(who);
        }

        UPDRAFT_TRY(publishing.byServer(), 10000);
        UPDRAFT_TRY_COMPARE(int(store()->state()), int(CatalogStore::Ready), 10000);
        UPDRAFT_TRY_COMPARE(catalog()->shelf()->state() == SoftwareShelf::Loading, false, 5000);
    }

    void approve() const
    {
        UPDRAFT_TRY(QuickLook::item(w(), "approveSheet") || !desk()->approving()->title().isEmpty(), 5000);
        UPDRAFT_COMPARE(desk()->approving()->whyNot(), QString());
        desk()->approving()->approve();
    }

    void offer(const QString& id, const QVariantMap& more = {}) const
    {
        PackageForm* f = catalog()->form();
        catalog()->offer(id);

        for (auto it = more.cbegin(); it != more.cend(); ++it)
        {
            f->set(it.key(), it.value());
        }

        UPDRAFT_COMPARE(f->whyNot(), QString());
        f->save();
        approve();
        UPDRAFT_TRY_MESSAGE(store()->catalog().find(id.toStdString()), qPrintable(f->refused()), 10000);
    }

    const Catalog::Package& package(const char* id) const
    {
        const auto* p = store()->catalog().find(id);
        REQUIRE(p);
        return *p;
    }
};

} // namespace updraft::test
