// +--------------------------------------------------------------------------------------------------+
// | File:        World.h                                                                             |
// | Description: The console's software page on a server with a repository, a catalogue and a        |
// |              service account that may approve.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/FleetPeople.h"
#include "Fleet.h"
#include "updraft/certs/RenewalRound.h"

// The console's Software page against a real in-process fleet server that signs.
namespace updraft::test
{

using namespace updraft::fleet_ui;
using base::Json;
using software_ui::SoftwareShelf;

struct World : Fleet, FleetPeople
{
    Publishing publishing;

    SoftwareDesk* software() const { return desk()->software(); }

    CatalogDesk* catalog() const { return software()->catalog(); }

    CatalogStore* store() const { return catalog()->store(); }

    SortingDesk* sorting() const { return software()->sorting(); }

    explicit World(const std::string& api = {})
        : Fleet(api),
          FleetPeople(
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

        s.enroll(token);

        std::string why;
        const auto round = certs::RenewalRound::parse(s.call("GET", "/admin/requests", token).body, &why);

        REQUIRE_MESSAGE(round, why);

        auto edited = round->edit(*certs::Issuer::with(fleet.root.back(), fleet.rootPair.secretKey, &why),
                                  certs::Certificate::trustIn(fleet.root.front()), &why);

        REQUIRE_MESSAGE(edited, why);

        const auto from = std::chrono::floor<std::chrono::seconds>(base::Time::now()) - std::chrono::minutes(5);

        UPDRAFT_COMPARE(edited->add(round->requests.at(0).request(),
                                    { Account::Kind::Service, "Berlin", { "policy", "settings", "software" }, {} },
                                    { from, from + std::chrono::hours(24 * 90) }),
                        std::string());

        const auto next = edited->finish(base::Time::now(), &why);

        REQUIRE_MESSAGE(next, why);

        const auto answer = s.call("POST", "/admin/trust", token, round->answer(*next, round->roots));

        REQUIRE_MESSAGE(answer.status == 200, answer.text);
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
        PackageForm* form = catalog()->form();

        catalog()->offer(id);

        for (auto it = more.cbegin(); it != more.cend(); ++it)
        {
            form->set(it.key(), it.value());
        }

        UPDRAFT_COMPARE(form->whyNot(), QString());
        form->save();
        approve();
        UPDRAFT_TRY_MESSAGE(store()->catalog().find(id.toStdString()), qPrintable(form->refused()), 10000);
    }

    const Catalog::Package& package(const char* id) const
    {
        const auto* found = store()->catalog().find(id);

        REQUIRE(found);
        return *found;
    }
};

} // namespace updraft::test
