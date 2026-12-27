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
                }, saveSerials);
        }

        std::string take(const std::pair<std::string, std::string>& file)
        {
            const std::string why = keeper->take(file.first, file.second, now);
            const std::string kept = keeper->judge(now);
            return why.empty() ? kept : why;
        }

        std::string why(const std::string& id = "fix")
        {
            std::string w;
            return keeper->grant(id, now, &w) ? "" : w;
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
        World w;
        CHECK(contains(w.m.why(), "no software catalogue"));
        const auto first = w.offer();
        const auto second = w.next();
        CHECK_EQ(w.m.take(second), "");
        CHECK_EQ(w.m.why(), "");
        CHECK(contains(w.m.why("other"), "not in the software catalogue"));
        CHECK(contains(w.m.take(first), "is older"));
        CHECK_EQ(w.m.keeper->current()->serial, 2);
        CHECK_EQ(w.m.take(second), "");

        --w.c.catalog.serial;
        w.c.catalog.packages[0].name = "Another";
        CHECK(contains(w.m.take(w.next()), "without a new number"));
        CHECK(contains(w.m.take(w.c.next(w.pat, w.f.start)), "is not accepted")); // may not sign one
        CHECK(!w.m.take({ second.first + " ", second.second }).empty());          // not what was signed
        const std::string junk = "{}";
        CHECK(contains(w.m.take({ junk, Signatures::file(DocumentKind::Catalog, junk, w.server) }), "is invalid"));
        CHECK_EQ(w.m.keeper->find("fix")->name, "The fix");
        CHECK_EQ(w.m.why(), "");
    }

    void aWithdrawnGrantStaysAway()
    {
        for (const bool old : { false, true })
        {
            World w(old);
            CHECK_EQ(w.m.take(w.offer()), "");
            const Catalog::Package before = w.c.catalog.packages[0];
            Grant gone;
            gone.kind = Grant::Kind::Withdrawn;
            CHECK_EQ(w.m.take(w.offer(gone)), "");
            CHECK(contains(w.m.why(), "withdrawn"));
            CHECK((w.m.keeper->withdrawn("fix") && !w.m.keeper->withdrawn("other")));
            w.c.catalog.packages[0] = before; // a server that was taken over offers the old grant again
            CHECK_EQ(w.m.take(w.next()), "");
            CHECK(contains(w.m.why(), "older than one that was seen"));
            CHECK(w.m.keeper->withdrawn("fix"));
            CHECK_EQ(w.m.take(w.offer()), ""); // number 3, by a person
            CHECK_EQ(w.m.why(), "");
            CHECK(!w.m.keeper->withdrawn("fix"));
        }
    }

    // Whoever withdrew it may have left since: it only forbids, so that needs nobody to vouch for it any more.
    void aWithdrawalOutlivesItsApprover()
    {
        for (const bool old : { false, true })
        {
            World w(old);
            Grant gone;
            gone.kind = Grant::Kind::Withdrawn;
            CHECK_EQ(w.m.take(w.offer(gone)), "");
            w.f.account("pat").may = { Right::kRelease };
            w.m.newTrust(w.f);
            CHECK_EQ(w.m.keeper->judge(w.m.now), "");
            CHECK(!w.m.why().empty());
            CHECK(w.m.keeper->withdrawn("fix"));
        }
    }

    // Asked again, a grant that could not be written down counts as little as the first time.
    void whatIsNotRememberedDoesNotCount()
    {
        for (const bool old : { false, true })
        {
            World w(old);
            CHECK_EQ(w.m.take(w.offer()), "");
            const auto file = w.offer();
            CHECK_EQ(w.m.keeper->take(file.first, file.second, w.m.now), "");
            w.m.full = true;

            const std::string before = w.m.numbers.toJson();
            for (int i = 0; i < 2; ++i)
            {
                CHECK(contains(w.m.keeper->judge(w.m.now), "the disk is full"));
                CHECK(contains(w.m.why(), "the disk is full"));
                CHECK_EQ(w.m.numbers.toJson(), before);
            }

            CHECK(contains(w.m.keeper->take(w.next().first, w.next().second, w.m.now),
                           "is not accepted")); // two different files
            const auto third = w.next();
            CHECK(contains(w.m.keeper->take(third.first, third.second, w.m.now), "the disk is full"));
            CHECK_EQ(w.m.keeper->current()->serial, 2);
            w.m.full = false;
            CHECK_EQ(w.m.take(third), "");
            CHECK_EQ(w.m.why(), "");
            CHECK_EQ(w.m.savedNumbers, w.m.numbers.toJson());
        }
    }

    // After a start: what is stored counts only when it is what was accepted last.
    void whatWasStored()
    {
        World w;
        const auto first = w.offer();
        const auto second = w.next();
        CHECK_EQ(w.m.take(first), "");
        w.m.restart();
        CHECK(w.m.keeper->restore(first.first));
        CHECK(!w.m.keeper->grant("fix", w.m.now)); // nobody has looked at its grants yet
        CHECK_EQ(w.m.keeper->judge(w.m.now), "");
        CHECK_EQ(w.m.why(), "");
        CHECK_EQ(w.m.take(second), "");
        w.m.restart();

        for (const std::string& text : { first.first, second.first + " ", std::string("junk"), std::string() })
        {
            CHECK(!w.m.keeper->restore(text));
            CHECK(!w.m.keeper->current());
        }

        CHECK(w.m.keeper->restore(second.first));
    }

    void whenTheTrustFileChanges()
    {
        for (const bool old : { false, true })
        {
            World w(old);
            const auto file = w.offer();
            CHECK_EQ(w.m.take(file), "");
            w.f.account("pat").may = { Right::kRelease }; // no longer lets software in
            w.m.newTrust(w.f);
            CHECK_EQ(w.m.keeper->judge(w.m.now), "");
            CHECK(!w.m.why().empty());
            w.f.account("pat").may = { Right::kGrant };
            w.f.account("server").may = { Right::kPolicy }; // the catalogue's signer goes: it counts no more
            w.m.newTrust(w.f);
            CHECK(!w.m.keeper->current());
            CHECK(!w.m.take(file).empty());
            CHECK_EQ(w.m.take({ file.first, Signatures::file(DocumentKind::Catalog, file.first, w.second) }),
                     ""); // the same one, signed again
            CHECK_EQ(w.m.why(), "");
        }
    }

    void oneThatExpired()
    {
        World w;
        w.c.catalog.expires = w.f.start + std::chrono::hours(1);
        CHECK_EQ(w.m.take(w.offer(TestCatalogue::system({ { "apt", "fix-it" } }))), "");
        CHECK_EQ(w.m.keeper->systemNames("apt", w.m.now).at("fix-it"), "fix");
        CHECK(w.m.keeper->systemNames("dnf", w.m.now).empty());
        w.m.now += std::chrono::hours(1);
        CHECK(contains(w.m.why(), "expired"));
        CHECK(w.m.keeper->systemNames("apt", w.m.now).empty());
        CHECK(w.m.keeper->current()); // still there to look at
    }

    // Looking at a signature takes an old computer seconds, so one that was good counts for a month; everywhere else a
    // certificate's end counts at once.
    void signaturesThatWereLookedAt()
    {
        for (const bool old : { false, true })
        {
            World w(old);
            w.f.lasts = 10 * TestFleet::kDay;
            const std::string kim = w.f.person("kim", { Right::kGrant });
            w.m.newTrust(w.f);
            w.c.offer("fix", TestCatalogue::release(), kim, w.f.start);
            CHECK_EQ(w.m.take(w.next()), "");
            CHECK_EQ(w.m.checked.good.size(), old ? 1u : 0u);
            const base::TimePoint first = w.m.now;
            w.m.now = first + 20 * TestFleet::kDay;
            w.m.keeper->judge(w.m.now);
            CHECK_EQ(w.m.why().empty(), old);
            w.m.now = first + 31 * TestFleet::kDay;
            w.m.keeper->judge(w.m.now);
            CHECK(!w.m.why().empty());
            CHECK(w.m.checked.good.empty());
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
