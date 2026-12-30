// One entry of the system's store for all secrets: how often it asks, what a refusal does, and how keys move in.
#include "Store.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/secret_store/Vault.h"

using namespace updraft;
using base::Crypto;
using base::Fs;
using secret_store::Vault;

class TstVault
{
public:
    struct Made
    {
        Store* entries = nullptr;
        std::unique_ptr<Vault> vault;
    };

    static Made make(const test::TempDir& dir, const std::string& key = {})
    {
        auto entries = std::make_unique<Store>();
        Store* seen = entries.get();

        if (!key.empty())
        {
            seen->keep(Vault::kEntry, key, "");
        }

        return { seen, std::make_unique<Vault>(std::move(entries), dir.path() + "/secrets") };
    }

    static std::string file(const test::TempDir& dir, const std::string& name)
    {
        return dir.path() + "/secrets/" + Crypto::sha256Hex(name);
    }

    void oneQuestionForAll()
    {
        const test::TempDir dir;
        Made first = make(dir);

        REQUIRE(!first.vault->get("signing key a"));
        REQUIRE(!first.entries->get(Vault::kEntry)); // looking makes nothing

        for (const char* name : { "signing key a", "root b", "session https://fleet", "device ann https://fleet" })
        {
            REQUIRE(first.vault->set(name, std::string("secret of ") + name));
        }

        const std::string key = first.entries->get(Vault::kEntry).value();
        const std::string sealed = Fs::readFile(file(dir, "root b"), 4096).value();

        REQUIRE(sealed.find("secret") == std::string::npos);
        REQUIRE(base::TrustedPath::isPrivate(file(dir, "root b")));

        Made next = make(dir, key); // the program started anew

        for (const char* name : { "signing key a", "root b", "session https://fleet", "device ann https://fleet" })
        {
            UPDRAFT_COMPARE(next.vault->get(name).value(), std::string("secret of ") + name);
        }

        UPDRAFT_COMPARE(next.entries->reads, 1);
        REQUIRE(next.vault->remove("root b"));
        REQUIRE(!Fs::existsAny(file(dir, "root b")));
        REQUIRE(!next.vault->get("root b"));
    }

    void noIsAnAnswerUntilAPersonTriesAgain()
    {
        const test::TempDir dir;
        Made first = make(dir);

        REQUIRE(first.vault->set("signing key a", "x"));

        Made next = make(dir, first.entries->get(Vault::kEntry).value());

        next.entries->refuse = true;

        REQUIRE(next.vault->read("signing key a").refused);
        REQUIRE(next.vault->read("signing key a").refused);
        REQUIRE(!next.vault->set("session https://fleet", "y"));
        UPDRAFT_COMPARE(next.entries->reads, 1);
        next.entries->refuse = false;
        next.vault->askAgain();
        UPDRAFT_COMPARE(next.vault->get("signing key a").value(), "x");
    }

    void keysMoveInAndSignInsDoNot()
    {
        const test::TempDir dir;
        Made made = make(dir);

        made.entries->keep("signing key a", "x", "");
        made.entries->keep("session https://fleet", "y", "");
        REQUIRE(!made.vault->get("session https://fleet"));
        UPDRAFT_COMPARE(made.entries->reads, 0); // nothing was asked about it
        UPDRAFT_COMPARE(made.vault->get("signing key a").value(), "x");
        REQUIRE(!made.entries->get("signing key a"));
        UPDRAFT_COMPARE(made.vault->get("signing key a").value(), "x");
    }

    void aKeyThatCannotMoveStaysWhereItIs()
    {
        const test::TempDir dir;
        Made made = make(dir);

        made.entries->keep("root b", "x", "");
        made.entries->full = true;
        UPDRAFT_COMPARE(made.vault->get("root b").value(), "x");
        UPDRAFT_COMPARE(made.entries->get("root b").value(), "x");
    }

    void whatWasChangedDoesNotOpen()
    {
        const test::TempDir dir;
        Made made = make(dir);

        REQUIRE(made.vault->set("signing key a", "x"));
        REQUIRE(made.vault->set("signing key b", "y"));
        REQUIRE(Fs::writeFileAtomic(file(dir, "signing key a"), Fs::readFile(file(dir, "signing key b"), 4096).value(),
                                    Fs::Access::Private, nullptr)); // another's in its place
        REQUIRE(!made.vault->get("signing key a"));
        REQUIRE(Fs::writeFileAtomic(file(dir, "signing key b"), "", Fs::Access::Private, nullptr));
        REQUIRE(!made.vault->get("signing key b"));
        REQUIRE(made.vault->set("signing key b", "z"));
        UPDRAFT_COMPARE(made.vault->get("signing key b").value(), "z");
    }
};

UPDRAFT_CASE(TstVault, oneQuestionForAll)
UPDRAFT_CASE(TstVault, noIsAnAnswerUntilAPersonTriesAgain)
UPDRAFT_CASE(TstVault, keysMoveInAndSignInsDoNot)
UPDRAFT_CASE(TstVault, aKeyThatCannotMoveStaysWhereItIs)
UPDRAFT_CASE(TstVault, whatWasChangedDoesNotOpen)
