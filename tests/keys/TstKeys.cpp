// The signing keys saved on an operator's computer: which one signs, what a refusing or damaged store does, and
// `updraftctl key`. Never the real Keychain: the store is in memory, and says it lasts.
#include "../../apps/updraftctl/KeyCommand.h"
#include "Bench.h"
#include "Store.h"
#include "support/RootText.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/Rights.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyBackup.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/RecoveryCode.h"
#include "updraft/model/KeyFingerprint.h"

#include <algorithm>
#include <cctype>
#include <sstream>

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Text;
using keys::KeyRef;
using keys::KeyRing;
using keys::ApprovalKey;

class TstKeys
{
public:
    void whichKeyApproves()
    {
        Bench bench;

        REQUIRE(!bench.ring()->approver());
        REQUIRE(!bench.ring()->approvalKey().ok());
        REQUIRE_MESSAGE(bench.ring()->add(bench.a, &bench.why), bench.why);
        UPDRAFT_COMPARE(bench.ring()->approvalKey().key, bench.a);
    }

    void askingWhetherOneIsSavedReadsNoSecret()
    {
        Bench bench;

        REQUIRE(bench.ring()->add(bench.a, &bench.why));

        const auto ring = bench.ring();

        bench.store->reads = 0;
        REQUIRE((ring->approver() && ring->all().size() == 1));
        UPDRAFT_COMPARE(bench.store->reads, 0);
        REQUIRE((ring->approvalKey().ok() && ring->approvalKey().ok()));
        UPDRAFT_COMPARE(bench.store->reads, 1); // then held

        const std::string text = *Fs::readFile(bench.file, 65536);

        REQUIRE(!Text::contains(text, Crypto::toBase64(bench.a)));
        REQUIRE(!Text::contains(text, Crypto::toBase64(bench.a).substr(0, 40)));
    }

    void anotherKeyRetiresTheFirst()
    {
        Bench bench;

        REQUIRE((bench.ring()->add(bench.a, &bench.why) && bench.ring()->add(bench.b, &bench.why)));

        const auto ring = bench.ring();

        UPDRAFT_COMPARE(ring->approvalKey().key, bench.b);
        UPDRAFT_COMPARE(int(ring->all().size()), 2);

        const auto opening = ring->openingKeys();

        REQUIRE(
            (opening.size() == 2 && std::ranges::count(opening, bench.a) == 1)); // still opens what was sealed to it
        REQUIRE(ring->add(bench.a, &bench.why));                                 // and may come back
        UPDRAFT_COMPARE(ring->approvalKey().key, bench.a);
        UPDRAFT_COMPARE(int(ring->all().size()), 2);
        bench.store->stuck = true;
        REQUIRE((!ring->remove(Bench::pub(bench.a), &bench.why) && Text::contains(bench.why, "could not be removed")));
        UPDRAFT_COMPARE(int(ring->all().size()), 2); // not said to be gone, and can be tried again
        bench.store->stuck = false;
        REQUIRE(ring->remove(Bench::pub(bench.a), &bench.why));
        REQUIRE((!ring->approver() && !bench.store->get(Bench::entry(bench.a)))); // a retired key does not step in
        REQUIRE(!ring->remove(Bench::pub(bench.a), &bench.why));
    }

    void aRefusalIsNotAskedTwice()
    {
        Bench bench;

        REQUIRE(bench.ring()->add(bench.a, &bench.why));

        const auto ring = bench.ring();

        bench.store->refuse = true;
        bench.store->reads = 0;

        for (int i = 0; i < 3; ++i)
        {
            const auto approvalKey = ring->approvalKey();

            REQUIRE((!approvalKey.ok() && approvalKey.refused &&
                     Text::contains(approvalKey.error, "refused by the test store")));
        }

        UPDRAFT_COMPARE(bench.store->reads, 1);
        REQUIRE(ring->approver()); // refused is not gone
        bench.store->refuse = false;
        REQUIRE(!ring->approvalKey().ok());
        ring->askAgain();
        REQUIRE(ring->approvalKey().ok());
    }

    void whatIsDamagedIsSaidAndNotWrittenOver()
    {
        Bench bench;

        REQUIRE(bench.ring()->add(bench.a, &bench.why));
        bench.store->set(Bench::entry(bench.a), Crypto::toBase64(bench.b)); // another key under its name
        REQUIRE(Text::contains(bench.ring()->approvalKey().error, "damaged"));
        bench.store->remove(Bench::entry(bench.a));
        REQUIRE(Text::contains(bench.ring()->approvalKey().error, "no longer in"));

        const std::string good = *Fs::readFile(bench.file, 65536);
        for (std::size_t cut = 0; cut + 2 < good.size(); cut += 7)
        {
            // every way to lose the end of it
            REQUIRE(Fs::writeFileAtomic(bench.file, good.substr(0, cut)));

            std::string problem;

            REQUIRE((bench.ring()->all(&problem).empty() && !problem.empty()));
            REQUIRE((!bench.ring()->add(bench.b, &bench.why) && !bench.ring()->approvalKey().ok()));
            UPDRAFT_COMPARE(*Fs::readFile(bench.file, 65536), good.substr(0, cut));
        }

        for (const char* bad :
             {
                 R"({"keys":[{}]})", R"({"keys":[{"root_certificate":")" UPDRAFT_TEST_ROOT R"(","state":"active"}]})",
                 R"({"keys":{}})", "[]"
             })
        {
            REQUIRE(Fs::writeFileAtomic(bench.file, bad));

            std::string problem;

            REQUIRE((bench.ring()->all(&problem).empty() && !problem.empty()));
        }
    }

    void whatIsNotSavedChangesNothing()
    {
        Bench bench;

        REQUIRE(bench.ring()->add(bench.a, &bench.why));
        bench.store->full = true;
        REQUIRE(!bench.ring()->add(bench.b, &bench.why));
        UPDRAFT_COMPARE(bench.ring()->approvalKey().key, bench.a);

        for (const std::string& bad :
             { std::string(), std::string("short"), std::string(64, 'x'), bench.a.substr(0, 32) + bench.b.substr(32) })
        {
            REQUIRE(!bench.ring()->add(bad, &bench.why));
        }
    }

    void theOrderOfLooking()
    {
        Bench bench;

        KeyRing::use(bench.ring());
        REQUIRE(Text::contains(ApprovalKey::find({}).error, "key import"));
        REQUIRE(KeyRing::shared().add(bench.a, &bench.why));
        UPDRAFT_COMPARE(ApprovalKey::find({}).key, bench.a);
        UPDRAFT_COMPARE(ApprovalKey::find(bench.put("b.key", Crypto::toBase64(bench.b) + "\n")).key, bench.b);
        REQUIRE(!ApprovalKey::find(bench.dir.filePath("nothing"))
                     .ok());                  // a file that can't be read is not replaced by the saved key
        REQUIRE(!ApprovalKey::load({}).ok()); // nor is "none chosen"
        UPDRAFT_COMPARE(ApprovalKey::load(KeyRef::saved()).key, bench.a);
        REQUIRE(KeyRef::file({}).none());
        bench.store->refuse = true;
        KeyRing::use(bench.ring());
        REQUIRE(Text::contains(ApprovalKey::find({}).error, "--key FILE"));
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    void theCommandLine()
    {
        Bench bench;
        const auto ring = bench.ring();
        std::ostringstream out;
        std::ostringstream err;
        std::string typed = "ghp_madeUp";

        const auto run = [&](const std::vector<std::string>& args)
        {
            out.str({});
            err.str({});

            const auto typeKey = [&](const std::string&, std::string*)
            {
                return std::optional<std::string>(typed);
            };

            return KeyCommand::run(args, { *ring, out, err, typeKey });
        };

        const std::string file = bench.put("a.key", Crypto::toBase64(bench.a));
        const std::string print = fleet::KeyFingerprint::of(Bench::pub(bench.a));

        UPDRAFT_COMPARE(run({ "show" }), 0);
        REQUIRE(Text::contains(out.str(), "no approval key"));
        UPDRAFT_COMPARE(run({ "import", bench.put("bad.key", "nonsense") }), 1);
        UPDRAFT_COMPARE(run({ "import", file, "--for", "commands" }),
                        2); // a key has no purpose of its own: its account has
        bench.store->lasts = false;
        UPDRAFT_COMPARE(run({ "import", file }), 1);
        bench.store->lasts = true;
        UPDRAFT_COMPARE(run({ "import", file }), 0);
        REQUIRE((Text::contains(out.str(), print) && !Text::contains(out.str(), Crypto::toBase64(bench.a)) &&
                 Fs::existsAny(file)));

        for (const std::vector<std::string>& args : { std::vector<std::string>{ "show" }, { "show", "--json" } })
        {
            UPDRAFT_COMPARE(run(args), 0);
            REQUIRE((Text::contains(out.str(), print) && Text::contains(out.str(), "active") &&
                     !Text::contains(out.str(), Crypto::toBase64(bench.a).substr(0, 40))));
        }

        UPDRAFT_COMPARE(run({ "remove", print.substr(0, 4), "--yes" }), 1);
        UPDRAFT_COMPARE(run({ "remove", print.substr(0, 12) }), 2);
        REQUIRE(ring->approver());
        UPDRAFT_COMPARE(run({ "remove", print.substr(0, 12), "--yes" }), 0);
        REQUIRE(ring->all().empty());
        UPDRAFT_COMPARE(run({ "github" }), 0);
        REQUIRE(!Text::contains(out.str(), typed));
        UPDRAFT_COMPARE(bench.ring()->githubToken("https://api.github.com"), typed);
        UPDRAFT_COMPARE(bench.ring()->githubToken("https://ghe.example/api/v3"),
                        std::string()); // a token goes to one address only
        UPDRAFT_COMPARE(run({ "show" }), 0);
        REQUIRE((Text::contains(out.str(), "GitHub token for https://api.github.com") &&
                 !Text::contains(out.str(), typed)));
        UPDRAFT_COMPARE(run({ "import", file }), 0);
        REQUIRE(bench.ring()->hasGithubToken("https://api.github.com")); // saving a key keeps it
        UPDRAFT_COMPARE(run({ "github", "--forget" }), 0);
        REQUIRE((!bench.ring()->hasGithubToken("https://api.github.com") &&
                 !bench.store->get("github token https://api.github.com") && bench.ring()->all().size() == 1));
        typed = "two\r\nlines";
        UPDRAFT_COMPARE(run({ "github" }), 1);
    }

    void aBackupFromTheCommandLine()
    {
        Bench bench;
        const auto ring = bench.ring();
        std::ostringstream out;
        std::ostringstream err;
        std::string typed;

        const auto echo = [&](const std::string&, std::string*)
        {
            // types what was shown
            if (typed.empty())
            {
                typed = err.str().substr(err.str().find("\n\n    ") + 6, 44);
            }

            return std::optional<std::string>(typed);
        };

        const auto run = [&](KeyRing& r, const std::vector<std::string>& args)
        {
            return KeyCommand::run(args, { r, out, err, echo });
        };

        const std::string file = bench.dir.filePath("copy");

        UPDRAFT_COMPARE(run(*ring, { "backup", file }), 1); // nothing to back up
        REQUIRE(ring->add(bench.a, &bench.why));
        err.str({});
        UPDRAFT_COMPARE(run(*ring, { "backup", file }), 0);

        KeyRing other(std::make_shared<Store>(), bench.dir.filePath("other.json"));

        UPDRAFT_COMPARE(run(other, { "restore", file }), 0);
        UPDRAFT_COMPARE(other.secretOf(Bench::pub(bench.a)).key, bench.a);
        typed = keys::RecoveryCode::make();
        UPDRAFT_COMPARE(run(other, { "restore", file }), 1);
        UPDRAFT_COMPARE(run(*ring, { "backup", bench.dir.filePath("never") }),
                        1); // typed wrong: a code nobody wrote down opens nothing
        REQUIRE(!Fs::existsAny(bench.dir.filePath("never")));
    }

    void theNextKey()
    {
        Bench bench;
        auto ring = bench.ring();

        REQUIRE(!ring->activateNext(&bench.why));
        REQUIRE((ring->add(bench.a, &bench.why) && ring->addNext(bench.b, &bench.why)));
        REQUIRE(!ring->addNext(Crypto::generateKeyPair().secretKey, &bench.why)); // two at most
        ring = bench.ring();
        REQUIRE((ring->approver()->publicKey == Bench::pub(bench.a) && ring->next()->publicKey == Bench::pub(bench.b)));
        REQUIRE(ring->activateNext(&bench.why));
        REQUIRE((ring->approver()->publicKey == Bench::pub(bench.b) && !ring->next()));
        UPDRAFT_COMPARE(ring->secretOf(Bench::pub(bench.a)).key, bench.a);
        UPDRAFT_COMPARE(ring->openingKeys().size(), std::size_t(2));
    }

    void theRecoveryCode()
    {
        const std::string code = keys::RecoveryCode::make();

        UPDRAFT_COMPARE(code.size(), std::size_t(44));

        std::string typed;

        for (const char c : code)
        {
            typed += c == '-' ? ' ' : c == '0' ? 'o' : c == '1' ? 'l' : char(std::tolower(c));
        }

        UPDRAFT_COMPARE(keys::RecoveryCode::read(typed).value_or(""), code);
        UPDRAFT_COMPARE(keys::RecoveryCode::publicKey(typed), keys::RecoveryCode::publicKey(code));

        std::string wrong = code;
        wrong[0] = wrong[0] == 'A' ? 'B' : 'A';

        REQUIRE((!keys::RecoveryCode::read(wrong) && !keys::RecoveryCode::read("") &&
                 keys::RecoveryCode::publicKey(wrong).empty()));
        REQUIRE(keys::RecoveryCode::make() != code);
    }

    // Kept only when a person says so, and never mixed up with the keys that sign everyday things.
    void theRootsKeyIsApart()
    {
        Bench bench;
        const std::string root = Crypto::generateKeyPair().secretKey;
        const std::string pub = Bench::pub(root);
        const auto ring = bench.ring();

        REQUIRE((ring->add(bench.a, &bench.why) && !ring->hasRootKey(pub)));
        REQUIRE_MESSAGE(ring->saveRootKey(root, true, &bench.why), bench.why);

        const auto again = bench.ring();

        bench.store->reads = 0;
        REQUIRE((again->hasRootKey(pub) && !again->hasRootKey(Bench::pub(bench.b))));
        UPDRAFT_COMPARE(bench.store->reads, 0);
        UPDRAFT_COMPARE(again->rootKey(pub).key, root);
        REQUIRE(!again->rootKey(Bench::pub(bench.b)).ok());
        REQUIRE((again->all().size() == 1 && again->approver()->publicKey == Bench::pub(bench.a) &&
                 again->openingKeys() == std::vector<std::string>{ bench.a }));

        const std::string code = keys::RecoveryCode::make();
        const std::string file = bench.dir.filePath("backup");

        UPDRAFT_COMPARE(keys::KeyBackup::write(*again, keys::RecoveryCode::publicKey(code), file), std::string());

        const auto entries = keys::KeyBackup::open(file, code, &bench.why);

        REQUIRE((entries && entries->size() == 1));

        bench.store->stuck = true;
        REQUIRE(!bench.ring()->removeRootKey(&bench.why)); // still there, and said so
        REQUIRE(bench.ring()->hasRootKey(pub));
        bench.store->stuck = false;
        REQUIRE_MESSAGE(bench.ring()->removeRootKey(&bench.why), bench.why);
        REQUIRE((!bench.ring()->hasRootKey(pub) && !bench.ring()->rootKey(pub).ok()));
        UPDRAFT_COMPARE(bench.ring()->approvalKey().key, bench.a);
        bench.store->full = true;
        REQUIRE(!bench.ring()->saveRootKey(root, true, &bench.why));
        REQUIRE(!bench.ring()->hasRootKey(pub));
    }

    // Forgotten after 30 days, but never the only copy: a fleet without its root key can't be changed any more.
    void theRootsKeyIsForgottenAgain()
    {
        Bench bench;
        const std::string root = Crypto::generateKeyPair().secretKey;
        const std::string pub = Bench::pub(root);
        const std::chrono::hours day{ 24 };
        const auto start = base::Time::now();

        const auto later = [&](int days)
        {
            auto ring = bench.ring();

            auto clock = [=]
            {
                return start + days * day;
            };

            ring->setClock(std::move(clock));
            return ring;
        };

        REQUIRE((bench.ring()->add(bench.a, &bench.why) && later(0)->saveRootKey(root, true, &bench.why)));
        REQUIRE((later(29)->forgetOldRoot(&bench.why) && later(29)->rootKey(pub).key == root));
        REQUIRE((!later(31)->hasRootKey(pub) && !later(31)->rootKey(pub).ok())); // before anybody took it away
        bench.store->stuck = true;
        REQUIRE((!later(31)->forgetOldRoot(&bench.why) && !bench.why.empty()));
        REQUIRE((later(31)->savedRoot() && !later(31)->hasRootKey(pub))); // still there, and not handed out
        bench.store->stuck = false;
        REQUIRE((later(31)->forgetOldRoot(&bench.why) && !later(31)->savedRoot() &&
                 later(31)->approvalKey().key == bench.a));

        REQUIRE(later(0)->saveRootKey(root, false, &bench.why));
        REQUIRE((later(31)->forgetOldRoot(&bench.why) && later(31)->rootKey(pub).key == root));
        REQUIRE(!later(1)->removeRootKey(&bench.why));
        REQUIRE(!later(1)->saveRootKey(bench.b, true, &bench.why)); // another fleet's would take its place
        REQUIRE(!later(1)->copyRootTo(bench.dir.filePath("no/such/folder/root.key")).empty());
        REQUIRE(!later(1)->savedRoot()->copied);

        const std::string copy = bench.dir.filePath("copy.key");

        UPDRAFT_COMPARE(later(1)->copyRootTo(copy), std::string());
        REQUIRE((base::TrustedPath::isPrivate(copy) && keys::ApprovalKey::load(keys::KeyRef::file(copy)).key == root));
        REQUIRE((later(1)->savedRoot()->copied && !later(31)->hasRootKey(pub) && later(1)->removeRootKey(&bench.why)));
        REQUIRE(later(0)->saveRootKey(root, false, &bench.why)); // first copied when its time was up long ago
        UPDRAFT_COMPARE(later(40)->copyRootTo(copy), std::string());
        REQUIRE((later(40)->forgetOldRoot(&bench.why) && later(69)->hasRootKey(pub) && !later(71)->hasRootKey(pub)));
    }

    // Without a date that makes sense it stays, and has to be copied; the approval keys beside it work.
    void aRootWithoutADate()
    {
        for (const char* date : { "", "soon", "2999-01-01T00:00:00Z" })
        {
            Bench bench;
            const std::string root = Crypto::generateKeyPair().secretKey;
            const std::string pub = Bench::pub(root);

            REQUIRE((bench.ring()->add(bench.a, &bench.why) && bench.ring()->saveRootKey(root, true, &bench.why)));

            auto index = *base::Json::parse(*Fs::readFile(bench.file, 1 << 16));

            REQUIRE(Fs::writeFileAtomic(bench.file, index.set("root_saved", date).dump()));

            const auto ring = bench.ring();

            REQUIRE((ring->approvalKey().key == bench.a && ring->savedRoot() && !ring->savedRoot()->copied &&
                     ring->hasRootKey(pub)));
            UPDRAFT_COMPARE(ring->copyRootTo(bench.dir.filePath("copy")), std::string());
            REQUIRE((ring->savedRoot()->copied && ring->savedRoot()->left > std::chrono::hours(29 * 24)));
        }
    }

    void whoseKeyItIs()
    {
        Bench bench;
        const auto ring = bench.ring();

        REQUIRE((ring->add(bench.a, &bench.why) && ring->holds(KeyFingerprint::of(Bench::pub(bench.a))) &&
                 !ring->holds(KeyFingerprint::of(Bench::pub(bench.b))) && !ring->holds("")));
        REQUIRE((ring->add(bench.b, &bench.why) &&
                 !ring->holds(KeyFingerprint::of(Bench::pub(bench.a))))); // a retired one may be anybody's by now
    }

    void theBackup()
    {
        Bench bench;
        const auto ring = bench.ring();
        const std::string code = keys::RecoveryCode::make();
        const std::string to = keys::RecoveryCode::publicKey(code);
        const std::string file = bench.dir.filePath("backup");

        REQUIRE((ring->add(bench.a, &bench.why) && ring->addNext(bench.b, &bench.why)));
        UPDRAFT_COMPARE(keys::KeyBackup::write(*ring, to, file), std::string());
        REQUIRE(keys::KeyBackup::covers(*ring, to, file));

        const std::string text = *Fs::readFile(file, 1 << 20);

        for (const std::string& k : { bench.a, bench.b })
        {
            REQUIRE(!Text::contains(text, Crypto::toBase64(k)));
        }

        REQUIRE(!Text::contains(text, code));
        REQUIRE(ring->activateNext(&bench.why));
        REQUIRE(!keys::KeyBackup::covers(*ring, to, file)); // out of date
        REQUIRE((!keys::KeyBackup::open(file, keys::RecoveryCode::make(), &bench.why) &&
                 Text::contains(bench.why, "another backup")));

        const auto entries = keys::KeyBackup::open(file, code, &bench.why);

        REQUIRE(entries);

        KeyRing other(std::make_shared<Store>(), bench.dir.filePath("other.json"));
        const std::string own = Crypto::generateKeyPair().secretKey;

        REQUIRE(other.add(own, &bench.why));
        UPDRAFT_COMPARE(other.restore(*entries, &bench.why).value_or(-1), 2);
        UPDRAFT_COMPARE(other.approver()->publicKey, Bench::pub(own)); // what is in use here stays in use
        UPDRAFT_COMPARE(other.openingKeys().size(), std::size_t(3));
        UPDRAFT_COMPARE(other.restore(*entries, &bench.why).value_or(-1), 0);
        bench.store->refuse = true;
        REQUIRE(!keys::KeyBackup::write(*bench.ring(), to, file).empty());
        REQUIRE(*Fs::readFile(file, 1 << 20) == text); // the good one stays
    }
};

UPDRAFT_CASE(TstKeys, whichKeyApproves)
UPDRAFT_CASE(TstKeys, askingWhetherOneIsSavedReadsNoSecret)
UPDRAFT_CASE(TstKeys, anotherKeyRetiresTheFirst)
UPDRAFT_CASE(TstKeys, aRefusalIsNotAskedTwice)
UPDRAFT_CASE(TstKeys, whatIsDamagedIsSaidAndNotWrittenOver)
UPDRAFT_CASE(TstKeys, whatIsNotSavedChangesNothing)
UPDRAFT_CASE(TstKeys, theOrderOfLooking)
UPDRAFT_CASE(TstKeys, theCommandLine)
UPDRAFT_CASE(TstKeys, aBackupFromTheCommandLine)
UPDRAFT_CASE(TstKeys, theNextKey)
UPDRAFT_CASE(TstKeys, theRecoveryCode)
UPDRAFT_CASE(TstKeys, theRootsKeyIsApart)
UPDRAFT_CASE(TstKeys, theRootsKeyIsForgottenAgain)
UPDRAFT_CASE(TstKeys, aRootWithoutADate)
UPDRAFT_CASE(TstKeys, whoseKeyItIs)
UPDRAFT_CASE(TstKeys, theBackup)
