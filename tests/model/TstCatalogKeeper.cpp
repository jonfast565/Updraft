// Which catalogue a machine takes over, and which of its grants count: the one rule of the agent and of the clients for
// old systems.
#include "support/Test.h"
#include "support/TestCatalogue.h"
#include "support/TestFleet.h"
#include "updraft/base/Text.h"
#include "updraft/model/CatalogKeeper.h"
#include "updraft/model/CheckedGrants.h"

#include <memory>

using namespace updraft;
using base::Text;
using test::TestCatalogue;
using test::TestFleet;

class TstCatalogKeeper
{
    // `old`: a client for old systems, which remembers the signatures it looked at.
    struct Machine
    {
        explicit Machine(bool old = false)
            : remembers(old)
        {
            restart();
        }

        void restart()
        {
            const auto newNumber = []
            {
                return std::string("aaaaaaaa");
            };

            const auto saveSerials = [this](std::string* why)
            {
                if (full)
                {
                    *why = "the disk is full";
                }
                else
                {
                    savedSerials = serials.toJson(), savedNumbers = numbers.toJson();
                }

                return !full;
            };

            keeper = std::make_unique<CatalogKeeper>(
                trust, newNumber, CatalogKeeper::Records
                {
                    serials,
                    numbers,
                    remembers ? &checked : nullptr
                },
                saveSerials);
        }

        std::string take(const std::pair<std::string, std::string>& file)
        {
            const std::string why = keeper->take(file.first, file.second, now);
            const std::string kept = keeper->judge(now);

            return why.empty() ? kept : why;
        }

        std::string why(const std::string& id = "fix")
        {
            std::string text;

            return keeper->grant(id, now, &text) ? "" : text;
        }

        void newTrust(TestFleet& f)
        {
            ++f.file.serial;
            trust = f.trust();
        }

        bool remembers;
        bool full = false;
        Trust trust;
        AcceptedSerials serials{ Right::kSoftware };
        GrantNumbers numbers;
        CheckedGrants checked;
        std::string savedSerials;
        std::string savedNumbers;
        base::TimePoint now = base::Time::now();
        std::unique_ptr<CatalogKeeper> keeper;
    };

    struct World
    {
        explicit World(bool old = false)
            : m(old)
        {
            m.trust = f.trust();
        }

        std::pair<std::string, std::string> offer(Grant g = TestCatalogue::release())
        {
            c.offer("fix", std::move(g), pat, f.start);
            return next();
        }

        std::pair<std::string, std::string> next() { return c.next(server, f.start); }

        TestFleet f;
        std::string pat = f.person("pat", { Right::kGrant });
        std::string server = f.service("server", { Right::kSoftware, Right::kPolicy });
        std::string second = f.service("second", { Right::kSoftware });
        TestCatalogue c;
        Machine m;
    };

    static bool contains(const std::string& s, std::string_view part) { return Text::contains(s, part); }

public:
    void takesNewerOnesOnly()
    {
        World world;

        CHECK(contains(world.m.why(), "no software catalogue"));

        const auto first = world.offer();
        const auto second = world.next();

        CHECK_EQ(world.m.take(second), "");
        CHECK_EQ(world.m.why(), "");
        CHECK(contains(world.m.why("other"), "not in the software catalogue"));
        CHECK(contains(world.m.take(first), "is older"));
        CHECK_EQ(world.m.keeper->current()->serial, 2);
        CHECK_EQ(world.m.take(second), "");

        --world.c.catalog.serial;
        world.c.catalog.packages[0].name = "Another";
        CHECK(contains(world.m.take(world.next()), "without a new number"));
        CHECK(contains(world.m.take(world.c.next(world.pat, world.f.start)), "is not accepted")); // may not sign one
        CHECK(!world.m.take({ second.first + " ", second.second }).empty());                      // not what was signed

        const std::string junk = "{}";

        CHECK(contains(world.m.take({ junk, Signatures::file(DocumentKind::Catalog, junk, world.server) }),
                       "is invalid"));
        CHECK_EQ(world.m.keeper->find("fix")->name, "The fix");
        CHECK_EQ(world.m.why(), "");
    }

    void aWithdrawnGrantStaysAway()
    {
        for (const bool old : { false, true })
        {
            World world(old);

            CHECK_EQ(world.m.take(world.offer()), "");

            const Catalog::Package before = world.c.catalog.packages[0];
            Grant gone;
            gone.kind = Grant::Kind::Withdrawn;

            CHECK_EQ(world.m.take(world.offer(gone)), "");
            CHECK(contains(world.m.why(), "withdrawn"));
            CHECK((world.m.keeper->withdrawn("fix") && !world.m.keeper->withdrawn("other")));
            world.c.catalog.packages[0] = before; // a server that was taken over offers the old grant again
            CHECK_EQ(world.m.take(world.next()), "");
            CHECK(contains(world.m.why(), "older than one that was seen"));
            CHECK(world.m.keeper->withdrawn("fix"));
            CHECK_EQ(world.m.take(world.offer()), ""); // number 3, by a person
            CHECK_EQ(world.m.why(), "");
            CHECK(!world.m.keeper->withdrawn("fix"));
        }
    }

    // Whoever withdrew it may have left since: it only forbids, so that needs nobody to vouch for it any more.
    void aWithdrawalOutlivesItsApprover()
    {
        for (const bool old : { false, true })
        {
            World world(old);
            Grant gone;
            gone.kind = Grant::Kind::Withdrawn;

            CHECK_EQ(world.m.take(world.offer(gone)), "");
            world.f.account("pat").may = { Right::kRelease };
            world.m.newTrust(world.f);
            CHECK_EQ(world.m.keeper->judge(world.m.now), "");
            CHECK(!world.m.why().empty());
            CHECK(world.m.keeper->withdrawn("fix"));
        }
    }

    // Asked again, a grant that could not be written down counts as little as the first time.
    void whatIsNotRememberedDoesNotCount()
    {
        for (const bool old : { false, true })
        {
            World world(old);

            CHECK_EQ(world.m.take(world.offer()), "");

            const auto file = world.offer();

            CHECK_EQ(world.m.keeper->take(file.first, file.second, world.m.now), "");
            world.m.full = true;

            const std::string before = world.m.numbers.toJson();
            for (int i = 0; i < 2; ++i)
            {
                CHECK(contains(world.m.keeper->judge(world.m.now), "the disk is full"));
                CHECK(contains(world.m.why(), "the disk is full"));
                CHECK_EQ(world.m.numbers.toJson(), before);
            }

            CHECK(contains(world.m.keeper->take(world.next().first, world.next().second, world.m.now),
                           "is not accepted")); // two different files

            const auto third = world.next();

            CHECK(contains(world.m.keeper->take(third.first, third.second, world.m.now), "the disk is full"));
            CHECK_EQ(world.m.keeper->current()->serial, 2);
            world.m.full = false;
            CHECK_EQ(world.m.take(third), "");
            CHECK_EQ(world.m.why(), "");
            CHECK_EQ(world.m.savedNumbers, world.m.numbers.toJson());
        }
    }

    // After a start: what is stored counts only when it is what was accepted last.
    void whatWasStored()
    {
        World world;
        const auto first = world.offer();
        const auto second = world.next();

        CHECK_EQ(world.m.take(first), "");
        world.m.restart();
        CHECK(world.m.keeper->restore(first.first));
        CHECK(!world.m.keeper->grant("fix", world.m.now)); // nobody has looked at its grants yet
        CHECK_EQ(world.m.keeper->judge(world.m.now), "");
        CHECK_EQ(world.m.why(), "");
        CHECK_EQ(world.m.take(second), "");
        world.m.restart();

        for (const std::string& text : { first.first, second.first + " ", std::string("junk"), std::string() })
        {
            CHECK(!world.m.keeper->restore(text));
            CHECK(!world.m.keeper->current());
        }

        CHECK(world.m.keeper->restore(second.first));
    }

    void whenTheTrustFileChanges()
    {
        for (const bool old : { false, true })
        {
            World world(old);
            const auto file = world.offer();

            CHECK_EQ(world.m.take(file), "");
            world.f.account("pat").may = { Right::kRelease }; // no longer lets software in
            world.m.newTrust(world.f);
            CHECK_EQ(world.m.keeper->judge(world.m.now), "");
            CHECK(!world.m.why().empty());
            world.f.account("pat").may = { Right::kGrant };
            world.f.account("server").may = { Right::kPolicy }; // the catalogue's signer goes: it counts no more
            world.m.newTrust(world.f);
            CHECK(!world.m.keeper->current());
            CHECK(!world.m.take(file).empty());
            CHECK_EQ(world.m.take({ file.first, Signatures::file(DocumentKind::Catalog, file.first, world.second) }),
                     ""); // the same one, signed again
            CHECK_EQ(world.m.why(), "");
        }
    }

    void oneThatExpired()
    {
        World world;
        world.c.catalog.expires = world.f.start + std::chrono::hours(1);

        CHECK_EQ(world.m.take(world.offer(TestCatalogue::system({ { "apt", "fix-it" } }))), "");
        CHECK_EQ(world.m.keeper->systemNames("apt", world.m.now).at("fix-it"), "fix");
        CHECK(world.m.keeper->systemNames("dnf", world.m.now).empty());
        world.m.now += std::chrono::hours(1);
        CHECK(contains(world.m.why(), "expired"));
        CHECK(world.m.keeper->systemNames("apt", world.m.now).empty());
        CHECK(world.m.keeper->current()); // still there to look at
    }

    // Looking at a signature takes an old computer seconds, so one that was good counts for a month; everywhere else a
    // certificate's end counts at once.
    void signaturesThatWereLookedAt()
    {
        for (const bool old : { false, true })
        {
            World world(old);
            world.f.lasts = 10 * TestFleet::kDay;
            const std::string kim = world.f.person("kim", { Right::kGrant });

            world.m.newTrust(world.f);
            world.c.offer("fix", TestCatalogue::release(), kim, world.f.start);
            CHECK_EQ(world.m.take(world.next()), "");
            CHECK_EQ(world.m.checked.good.size(), old ? 1u : 0u);

            const base::TimePoint first = world.m.now;

            world.m.now = first + 20 * TestFleet::kDay;
            world.m.keeper->judge(world.m.now);
            CHECK_EQ(world.m.why().empty(), old);
            world.m.now = first + 31 * TestFleet::kDay;
            world.m.keeper->judge(world.m.now);
            CHECK(!world.m.why().empty());
            CHECK(world.m.checked.good.empty());
        }
    }
};

UPDRAFT_CASE(TstCatalogKeeper, takesNewerOnesOnly)
UPDRAFT_CASE(TstCatalogKeeper, aWithdrawnGrantStaysAway)
UPDRAFT_CASE(TstCatalogKeeper, aWithdrawalOutlivesItsApprover)
UPDRAFT_CASE(TstCatalogKeeper, whatIsNotRememberedDoesNotCount)
UPDRAFT_CASE(TstCatalogKeeper, whatWasStored)
UPDRAFT_CASE(TstCatalogKeeper, whenTheTrustFileChanges)
UPDRAFT_CASE(TstCatalogKeeper, oneThatExpired)
UPDRAFT_CASE(TstCatalogKeeper, signaturesThatWereLookedAt)
