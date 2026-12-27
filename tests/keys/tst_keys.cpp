// The signing keys saved on an operator's computer: which one signs, what a refusing or damaged store does, and
// `updraftctl key`. Never the real Keychain: the store is in memory, and says it lasts.
#include "RootText.h"
#include "Files.h"
#include "KeyCommand.h"
#include "Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/fleet/Approvers.h"
#include "updraft/keys/KeyBackup.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/Signatures.h"

#include <algorithm>
#include <sstream>

using namespace updraft;
using base::Crypto;
using base::Fs;
using base::Text;
using keys::KeyRef;
using keys::KeyRing;
using keys::ApprovalKey;
using keys::State;

namespace
{

struct Store final : secret_store::MemoryStore
{
    bool refuse = false, full = false, lasts = true;
    int reads = 0;
    bool stuck = false; // nothing can be removed

    bool remove(const std::string& name) override { return !stuck && MemoryStore::remove(name); }

    Answer read(const std::string& name) override
    {
        ++reads;
        return refuse ? Answer{ std::nullopt, true } : MemoryStore::read(name);
    }

    bool keep(const std::string& name, const std::string& secret, const std::string& label) override
    {
        return !full && MemoryStore::keep(name, secret, label);
    }

    bool persistent() const override { return lasts; }

    std::string describe() const override { return "the test store"; }
};

struct Bench
{
    test::TempDir dir;
    std::shared_ptr<Store> store = std::make_shared<Store>();
    std::string file = dir.filePath("kept/keys.json"), why;
    std::string a = Crypto::generateKeyPair().secretKey, b = Crypto::generateKeyPair().secretKey;

    std::unique_ptr<KeyRing> ring() const
    {
        return std::make_unique<KeyRing>(store, file);
    } // as another run of a program sees it

    static std::string pub(const std::string& key) { return ApprovalKey::publicKeyOf(key); }

    static std::string entry(const std::string& key) { return "signing key " + Crypto::toBase64(pub(key)); }

    std::string put(const std::string& name, const std::string& text) const
    {
        REQUIRE(Fs::writeFileAtomic(dir.filePath(name), text));
        return dir.filePath(name);
    }
};

} // namespace

class TstKeys
{
public:
    void whichKeyApproves()
    {
        Bench t;
        REQUIRE(!t.ring()->approver());
        REQUIRE(!t.ring()->approvalKey().ok());
        REQUIRE_MESSAGE(t.ring()->add(t.a, &t.why), t.why);
        UPDRAFT_COMPARE(t.ring()->approvalKey().key, t.a);
    }

    void askingWhetherOneIsSavedReadsNoSecret()
    {
        Bench t;
        REQUIRE(t.ring()->add(t.a, &t.why));
        const auto r = t.ring();
        t.store->reads = 0;
        REQUIRE((r->approver() && r->all().size() == 1));
        UPDRAFT_COMPARE(t.store->reads, 0);
        REQUIRE((r->approvalKey().ok() && r->approvalKey().ok()));
        UPDRAFT_COMPARE(t.store->reads, 1); // then held
        const std::string text = *Fs::readFile(t.file, 65536);
        REQUIRE(!Text::contains(text, Crypto::toBase64(t.a)));
        REQUIRE(!Text::contains(text, Crypto::toBase64(t.a).substr(0, 40)));
    }

    void anotherKeyRetiresTheFirst()
    {
        Bench t;
        REQUIRE((t.ring()->add(t.a, &t.why) && t.ring()->add(t.b, &t.why)));
        const auto r = t.ring();
        UPDRAFT_COMPARE(r->approvalKey().key, t.b);
        UPDRAFT_COMPARE(int(r->all().size()), 2);
        const auto opening = r->openingKeys();
        REQUIRE((opening.size() == 2 &&
                 std::count(opening.begin(), opening.end(), t.a) == 1)); // still opens what was sealed to it
        REQUIRE(r->add(t.a, &t.why));                                    // and may come back
        UPDRAFT_COMPARE(r->approvalKey().key, t.a);
        UPDRAFT_COMPARE(int(r->all().size()), 2);
        t.store->stuck = true;
        REQUIRE((!r->remove(Bench::pub(t.a), &t.why) && Text::contains(t.why, "could not be removed")));
        UPDRAFT_COMPARE(int(r->all().size()), 2); // not said to be gone, and can be tried again
        t.store->stuck = false;
        REQUIRE(r->remove(Bench::pub(t.a), &t.why));
        REQUIRE((!r->approver() && !t.store->get(Bench::entry(t.a)))); // a retired key does not step in
        REQUIRE(!r->remove(Bench::pub(t.a), &t.why));
    }

    void aRefusalIsNotAskedTwice()
    {
        Bench t;
        REQUIRE(t.ring()->add(t.a, &t.why));
        const auto r = t.ring();
        t.store->refuse = true;
        t.store->reads = 0;

        for (int i = 0; i < 3; ++i)
        {
            const auto l = r->approvalKey();
            REQUIRE((!l.ok() && l.refused && Text::contains(l.error, "refused by the test store")));
        }

        UPDRAFT_COMPARE(t.store->reads, 1);
        REQUIRE(r->approver()); // refused is not gone
        t.store->refuse = false;
        REQUIRE(!r->approvalKey().ok());
        r->askAgain();
        REQUIRE(r->approvalKey().ok());
    }

    void whatIsDamagedIsSaidAndNotWrittenOver()
    {
        Bench t;
        REQUIRE(t.ring()->add(t.a, &t.why));
        t.store->set(Bench::entry(t.a), Crypto::toBase64(t.b)); // another key under its name
        REQUIRE(Text::contains(t.ring()->approvalKey().error, "damaged"));
        t.store->remove(Bench::entry(t.a));
        REQUIRE(Text::contains(t.ring()->approvalKey().error, "no longer in"));

        const std::string good = *Fs::readFile(t.file, 65536);
        for (std::size_t cut = 0; cut + 2 < good.size(); cut += 7)
        { // every way to lose the end of it
            REQUIRE(Fs::writeFileAtomic(t.file, good.substr(0, cut)));
            std::string problem;
            REQUIRE((t.ring()->all(&problem).empty() && !problem.empty()));
            REQUIRE((!t.ring()->add(t.b, &t.why) && !t.ring()->approvalKey().ok()));
            UPDRAFT_COMPARE(*Fs::readFile(t.file, 65536), good.substr(0, cut));
        }

        for (const char* bad :
             {
                 R"({"keys":[{}]})", R"({"keys":[{"root_certificate":")" UPDRAFT_TEST_ROOT R"(","state":"active"}]})",
                 R"({"keys":{}})", "[]"
             })
        {
            REQUIRE(Fs::writeFileAtomic(t.file, bad));
            std::string problem;
            REQUIRE((t.ring()->all(&problem).empty() && !problem.empty()));
        }
    }

    void whatIsNotSavedChangesNothing()
    {
        Bench t;
        REQUIRE(t.ring()->add(t.a, &t.why));
        t.store->full = true;
        REQUIRE(!t.ring()->add(t.b, &t.why));
        UPDRAFT_COMPARE(t.ring()->approvalKey().key, t.a);

        for (const std::string& bad :
             { std::string(), std::string("short"), std::string(64, 'x'), t.a.substr(0, 32) + t.b.substr(32) })
        {
            REQUIRE(!t.ring()->add(bad, &t.why));
        }
    }

    void theOrderOfLooking()
    {
        Bench t;
        KeyRing::use(t.ring());
        REQUIRE(Text::contains(ApprovalKey::find({}).error, "key import"));
        REQUIRE(KeyRing::shared().add(t.a, &t.why));
        UPDRAFT_COMPARE(ApprovalKey::find({}).key, t.a);
        UPDRAFT_COMPARE(ApprovalKey::find(t.put("b.key", Crypto::toBase64(t.b) + "\n")).key, t.b);
        REQUIRE(!ApprovalKey::find(t.dir.filePath("nothing"))
                     .ok());                  // a file that can't be read is not replaced by the saved key
        REQUIRE(!ApprovalKey::load({}).ok()); // nor is "none chosen"
        UPDRAFT_COMPARE(ApprovalKey::load(KeyRef::saved()).key, t.a);
        REQUIRE(KeyRef::file({}).none());
        t.store->refuse = true;
        KeyRing::use(t.ring());
        REQUIRE(Text::contains(ApprovalKey::find({}).error, "--key FILE"));
        KeyRing::use(std::make_unique<KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
    }

    void theCommandLine()
    {
        Bench t;
        const auto ring = t.ring();
        std::ostringstream out, err;
        std::string typed = "ghp_madeUp";
        const auto run = [&](const std::vector<std::string>& args)
        {
            out.str({});
            err.str({});
            return KeyCommand::run(args,
            {
                *ring,
                out,
                err,
                [&](const std::string&, std::string*)
                {
                return std::optional<std::string>(typed);
                }
            });
        };

        const std::string file = t.put("a.key", Crypto::toBase64(t.a)),
                          print = fleet::KeyFingerprint::of(Bench::pub(t.a));
        UPDRAFT_COMPARE(run({ "show" }), 0);
        REQUIRE(Text::contains(out.str(), "no approval key"));
        UPDRAFT_COMPARE(run({ "import", t.put("bad.key", "nonsense") }), 1);
        UPDRAFT_COMPARE(run({ "import", file, "--for", "commands" }),
                        2); // a key has no purpose of its own: its account has
        t.store->lasts = false;
        UPDRAFT_COMPARE(run({ "import", file }), 1);
        t.store->lasts = true;
        UPDRAFT_COMPARE(run({ "import", file }), 0);
        REQUIRE((Text::contains(out.str(), print) && !Text::contains(out.str(), Crypto::toBase64(t.a)) &&
                 Fs::existsAny(file)));

        for (const std::vector<std::string>& args : { std::vector<std::string>{ "show" }, { "show", "--json" } })
        {
            UPDRAFT_COMPARE(run(args), 0);
            REQUIRE((Text::contains(out.str(), print) && Text::contains(out.str(), "active") &&
                     !Text::contains(out.str(), Crypto::toBase64(t.a).substr(0, 40))));
        }

        UPDRAFT_COMPARE(run({ "remove", print.substr(0, 4), "--yes" }), 1);
        UPDRAFT_COMPARE(run({ "remove", print.substr(0, 12) }), 2);
        REQUIRE(ring->approver());
        UPDRAFT_COMPARE(run({ "remove", print.substr(0, 12), "--yes" }), 0);
        REQUIRE(ring->all().empty());
        UPDRAFT_COMPARE(run({ "github" }), 0);
        REQUIRE(!Text::contains(out.str(), typed));
        UPDRAFT_COMPARE(t.ring()->githubToken("https://api.github.com"), typed);
        UPDRAFT_COMPARE(t.ring()->githubToken("https://ghe.example/api/v3"),
                        std::string()); // a token goes to one address only
        UPDRAFT_COMPARE(run({ "show" }), 0);
        REQUIRE((Text::contains(out.str(), "GitHub token for https://api.github.com") &&
                 !Text::contains(out.str(), typed)));
        UPDRAFT_COMPARE(run({ "import", file }), 0);
        REQUIRE(t.ring()->hasGithubToken("https://api.github.com")); // saving a key keeps it
        UPDRAFT_COMPARE(run({ "github", "--forget" }), 0);
        REQUIRE((!t.ring()->hasGithubToken("https://api.github.com") &&
                 !t.store->get("github token https://api.github.com") && t.ring()->all().size() == 1));
        typed = "two\r\nlines";
        UPDRAFT_COMPARE(run({ "github" }), 1);
    }

    void aBackupFromTheCommandLine()
    {
        Bench t;
        const auto ring = t.ring();
        std::ostringstream out, err;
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

        const std::string file = t.dir.filePath("copy");
        UPDRAFT_COMPARE(run(*ring, { "backup", file }), 1); // nothing to back up
        REQUIRE(ring->add(t.a, &t.why));
        err.str({});
        UPDRAFT_COMPARE(run(*ring, { "backup", file }), 0);
        KeyRing other(std::make_shared<Store>(), t.dir.filePath("other.json"));
        UPDRAFT_COMPARE(run(other, { "restore", file }), 0);
        UPDRAFT_COMPARE(other.secretOf(Bench::pub(t.a)).key, t.a);
        typed = keys::RecoveryCode::make();
        UPDRAFT_COMPARE(run(other, { "restore", file }), 1);
        UPDRAFT_COMPARE(run(*ring, { "backup", t.dir.filePath("never") }),
                        1); // typed wrong: a code nobody wrote down opens nothing
        REQUIRE(!Fs::existsAny(t.dir.filePath("never")));
    }

    void theNextKey()
    {
        Bench t;
        auto r = t.ring();
        REQUIRE(!r->activateNext(&t.why));
        REQUIRE((r->add(t.a, &t.why) && r->addNext(t.b, &t.why)));
        REQUIRE(!r->addNext(Crypto::generateKeyPair().secretKey, &t.why)); // two at most
        r = t.ring();
        REQUIRE((r->approver()->publicKey == Bench::pub(t.a) && r->next()->publicKey == Bench::pub(t.b)));
        REQUIRE(r->activateNext(&t.why));
        REQUIRE((r->approver()->publicKey == Bench::pub(t.b) && !r->next()));
        UPDRAFT_COMPARE(r->secretOf(Bench::pub(t.a)).key, t.a);
        UPDRAFT_COMPARE(r->openingKeys().size(), std::size_t(2));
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
        Bench t;
        const std::string root = Crypto::generateKeyPair().secretKey, pub = Bench::pub(root);
        const auto r = t.ring();
        REQUIRE((r->add(t.a, &t.why) && !r->hasRootKey(pub)));
        REQUIRE_MESSAGE(r->saveRootKey(root, true, &t.why), t.why);
        const auto again = t.ring();
        t.store->reads = 0;
        REQUIRE((again->hasRootKey(pub) && !again->hasRootKey(Bench::pub(t.b))));
        UPDRAFT_COMPARE(t.store->reads, 0);
        UPDRAFT_COMPARE(again->rootKey(pub).key, root);
        REQUIRE(!again->rootKey(Bench::pub(t.b)).ok());
        REQUIRE((again->all().size() == 1 && again->approver()->publicKey == Bench::pub(t.a) &&
                 again->openingKeys() == std::vector<std::string>{ t.a }));

        const std::string code = keys::RecoveryCode::make(), file = t.dir.filePath("backup");
        UPDRAFT_COMPARE(keys::KeyBackup::write(*again, keys::RecoveryCode::publicKey(code), file), std::string());
        const auto entries = keys::KeyBackup::open(file, code, &t.why);
        REQUIRE((entries && entries->size() == 1));

        t.store->stuck = true;
        REQUIRE(!t.ring()->removeRootKey(&t.why)); // still there, and said so
        REQUIRE(t.ring()->hasRootKey(pub));
        t.store->stuck = false;
        REQUIRE_MESSAGE(t.ring()->removeRootKey(&t.why), t.why);
        REQUIRE((!t.ring()->hasRootKey(pub) && !t.ring()->rootKey(pub).ok()));
        UPDRAFT_COMPARE(t.ring()->approvalKey().key, t.a);
        t.store->full = true;
        REQUIRE(!t.ring()->saveRootKey(root, true, &t.why));
        REQUIRE(!t.ring()->hasRootKey(pub));
    }

    // Forgotten after 30 days, but never the only copy: a fleet without its root key can't be changed any more.
    void theRootsKeyIsForgottenAgain()
    {
        Bench t;
        const std::string root = Crypto::generateKeyPair().secretKey, pub = Bench::pub(root);
        const std::chrono::hours day{ 24 };
        const auto start = base::Time::now();
        const auto later = [&](int days)
        {
            auto r = t.ring();
            r->setClock(
                [=]
                {
                    return start + days * day;
                });
            return r;
        };

        REQUIRE((t.ring()->add(t.a, &t.why) && later(0)->saveRootKey(root, true, &t.why)));
        REQUIRE((later(29)->forgetOldRoot(&t.why) && later(29)->rootKey(pub).key == root));
        REQUIRE((!later(31)->hasRootKey(pub) && !later(31)->rootKey(pub).ok())); // before anybody took it away
        t.store->stuck = true;
        REQUIRE((!later(31)->forgetOldRoot(&t.why) && !t.why.empty()));
        REQUIRE((later(31)->savedRoot() && !later(31)->hasRootKey(pub))); // still there, and not handed out
        t.store->stuck = false;
        REQUIRE((later(31)->forgetOldRoot(&t.why) && !later(31)->savedRoot() && later(31)->approvalKey().key == t.a));

        REQUIRE(later(0)->saveRootKey(root, false, &t.why));
        REQUIRE((later(31)->forgetOldRoot(&t.why) && later(31)->rootKey(pub).key == root));
        REQUIRE(!later(1)->removeRootKey(&t.why));
        REQUIRE(!later(1)->saveRootKey(t.b, true, &t.why)); // another fleet's would take its place
        REQUIRE(!later(1)->copyRootTo(t.dir.filePath("no/such/folder/root.key")).empty());
        REQUIRE(!later(1)->savedRoot()->copied);
        const std::string copy = t.dir.filePath("copy.key");
        UPDRAFT_COMPARE(later(1)->copyRootTo(copy), std::string());
        REQUIRE((base::TrustedPath::isPrivate(copy) && keys::ApprovalKey::load(keys::KeyRef::file(copy)).key == root));
        REQUIRE((later(1)->savedRoot()->copied && !later(31)->hasRootKey(pub) && later(1)->removeRootKey(&t.why)));
        REQUIRE(later(0)->saveRootKey(root, false, &t.why)); // first copied when its time was up long ago
        UPDRAFT_COMPARE(later(40)->copyRootTo(copy), std::string());
        REQUIRE((later(40)->forgetOldRoot(&t.why) && later(69)->hasRootKey(pub) && !later(71)->hasRootKey(pub)));
    }

    // Without a date that makes sense it stays, and has to be copied; the approval keys beside it work.
    void aRootWithoutADate()
    {
        for (const char* date : { "", "soon", "2999-01-01T00:00:00Z" })
        {
            Bench t;
            const std::string root = Crypto::generateKeyPair().secretKey, pub = Bench::pub(root);
            REQUIRE((t.ring()->add(t.a, &t.why) && t.ring()->saveRootKey(root, true, &t.why)));
            auto index = *base::Json::parse(*Fs::readFile(t.file, 1 << 16));
            REQUIRE(Fs::writeFileAtomic(t.file, index.set("root_saved", date).dump()));
            const auto r = t.ring();
            REQUIRE((r->approvalKey().key == t.a && r->savedRoot() && !r->savedRoot()->copied && r->hasRootKey(pub)));
            UPDRAFT_COMPARE(r->copyRootTo(t.dir.filePath("copy")), std::string());
            REQUIRE((r->savedRoot()->copied && r->savedRoot()->left > std::chrono::hours(29 * 24)));
        }
    }

    void whoseKeyItIs()
    {
        Bench t;
        const auto r = t.ring();
        REQUIRE((r->add(t.a, &t.why) && r->holds(KeyFingerprint::of(Bench::pub(t.a))) &&
                 !r->holds(KeyFingerprint::of(Bench::pub(t.b))) && !r->holds("")));
        REQUIRE((r->add(t.b, &t.why) &&
                 !r->holds(KeyFingerprint::of(Bench::pub(t.a))))); // a retired one may be anybody's by now
    }

    void theBackup()
    {
        Bench t;
        const auto r = t.ring();
        const std::string code = keys::RecoveryCode::make(), to = keys::RecoveryCode::publicKey(code),
                          file = t.dir.filePath("backup");
        REQUIRE((r->add(t.a, &t.why) && r->addNext(t.b, &t.why)));
        UPDRAFT_COMPARE(keys::KeyBackup::write(*r, to, file), std::string());
        REQUIRE(keys::KeyBackup::covers(*r, to, file));
        const std::string text = *Fs::readFile(file, 1 << 20);

        for (const std::string& k : { t.a, t.b })
        {
            REQUIRE(!Text::contains(text, Crypto::toBase64(k)));
        }

        REQUIRE(!Text::contains(text, code));
        REQUIRE(r->activateNext(&t.why));
        REQUIRE(!keys::KeyBackup::covers(*r, to, file)); // out of date
        REQUIRE((!keys::KeyBackup::open(file, keys::RecoveryCode::make(), &t.why) &&
                 Text::contains(t.why, "another backup")));

        const auto entries = keys::KeyBackup::open(file, code, &t.why);
        REQUIRE(entries);
        KeyRing other(std::make_shared<Store>(), t.dir.filePath("other.json"));
        const std::string own = Crypto::generateKeyPair().secretKey;
        REQUIRE(other.add(own, &t.why));
        UPDRAFT_COMPARE(other.restore(*entries, &t.why).value_or(-1), 2);
        UPDRAFT_COMPARE(other.approver()->publicKey, Bench::pub(own)); // what is in use here stays in use
        UPDRAFT_COMPARE(other.openingKeys().size(), std::size_t(3));
        UPDRAFT_COMPARE(other.restore(*entries, &t.why).value_or(-1), 0);
        t.store->refuse = true;
        REQUIRE(!keys::KeyBackup::write(*t.ring(), to, file).empty());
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
