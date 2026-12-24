// The trust file: who may tell a machine what to do. Everything the root did not say is refused.
#include "Test.h"
#include "TestFleet.h"

using namespace updraft;
using base::Crypto;
using test::TestFleet;

class TstTrust {
public:
    static std::string signedBy(const std::string &secret, DocumentKind kind, const std::string &text) { return Signatures::file(kind, text, secret); }

    void rightsDecide()
    {
        TestFleet f;
        const auto alex = f.person("alex", {"release"}), server = f.service("server", {"policy", "software"});
        const Trust t = f.trust();
        const auto now = base::Time::now();
        CHECK_EQ(t.verifyRelease("m", signedBy(alex, DocumentKind::Release, "m"), "aa", now), "");
        CHECK_EQ(t.verifyPolicy("p", signedBy(server, DocumentKind::Policy, "p"), "aa", now), "");
        CHECK_EQ(t.verifyPolicy("p", signedBy(alex, DocumentKind::Policy, "p"), "aa", now), "alex may not sign this: it needs the right 'policy'");
        CHECK_EQ(t.verifyRelease("m", signedBy(server, DocumentKind::Release, "m"), "aa", now), "server may not sign this: it needs the right 'release'");
        // the root signs trust files and nothing else
        CHECK_EQ(t.verifyPolicy("p", signedBy(f.rootPair.secretKey, DocumentKind::Policy, "p"), "aa", now), "signed by a key this machine does not trust");
        CHECK_EQ(t.verifyRelease("m", signedBy(f.rootPair.secretKey, DocumentKind::Release, "m"), "aa", now), "signed by a key this machine does not trust");
        CHECK_EQ(t.signersOf(DocumentKind::Command, "c", {*Signature::make(DocumentKind::Command, "c", f.rootPair.secretKey)}, now).error, "signed by a key this machine does not trust");
        // one kind is never taken for another, though the same key may sign both
        f.account("alex").may = {"policy", "release"};
        f.file.serial = 2;
        const Trust both = f.trust();
        CHECK_EQ(both.verifyPolicy("x", signedBy(alex, DocumentKind::Release, "x"), "aa", now), "signature verification failed");
        CHECK_EQ(both.verifyPolicy("other", signedBy(alex, DocumentKind::Policy, "x"), "aa", now), "signature verification failed");
    }

    void scopeDecides()
    {
        TestFleet f;
        const auto server = f.service("berlin", {"policy"});
        f.account("berlin").allMachines = false;
        f.account("berlin").machines = {"aa", "bb"};
        const Trust t = f.trust();
        const std::string sig = signedBy(server, DocumentKind::Policy, "p");
        CHECK_EQ(t.verifyPolicy("p", sig, "bb", base::Time::now()), "");
        CHECK_EQ(t.verifyPolicy("p", sig, "cc", base::Time::now()), "berlin may not sign for this machine");
    }

    void datesDecide()
    {
        TestFleet f;
        const auto alex = f.person("alex", {"release"}, "Alex from IT");
        const Trust t = f.trust();
        const std::string sig = signedBy(alex, DocumentKind::Release, "m");
        CHECK(t.verifyRelease("m", sig, "aa", f.start + 89 * TestFleet::kDay).empty());
        CHECK(t.verifyRelease("m", sig, "aa", f.start + 90 * TestFleet::kDay).find("Alex from IT's certificate ended ") == 0);
        CHECK(t.verifyRelease("m", sig, "aa", f.start - TestFleet::kDay).find("this computer's clock is wrong") == 0);
        // a release the root vouches for outlives its signer
        f.file.keptReleases = {Crypto::sha256Hex("m")};
        f.file.accounts.clear();
        f.file.serial = 2;
        const Trust later = f.trust();
        CHECK_EQ(later.verifyRelease("m", sig, "aa", f.start + 900 * TestFleet::kDay), "");
        CHECK_EQ(later.verifyRelease("n", signedBy(alex, DocumentKind::Release, "n"), "aa", base::Time::now()), "signed by a key this machine does not trust");
        CHECK_NE(later.verifyPolicy("m", sig, "aa", base::Time::now()), "");
    }

    void onlyNewerFilesCount()
    {
        TestFleet f;
        f.person("alex", {"release"});
        const std::string first = f.json(), firstSig = f.sig();
        Trust t = f.trust();
        std::string why;
        CHECK(t.take(first, firstSig, &why) == Trust::Taken::Same);
        f.file.revoked = {"alex"};
        f.file.accounts.clear();
        CHECK(t.take(f.json(), f.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(why, "trust.json changed without a new serial");
        f.file.serial = 2;
        CHECK(t.take(f.json(), f.sig(), &why) == Trust::Taken::Changed);
        CHECK(t.take(first, firstSig, &why) == Trust::Taken::Same);   // an old one brings nobody back
        CHECK(!t.file()->find("alex"));

        Trust again(f.root.front().key());
        again.restore(t.toJson());
        CHECK_EQ(again.problem(), "");
        CHECK_EQ(again.serial(), 2);
        TestFleet other;
        Trust fresh(other.root.front().key());
        fresh.restore(t.toJson());                                    // set up again with another root
        CHECK((fresh.problem().empty() && !fresh.file()));
        CHECK(fresh.take(f.json(), f.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(why, "trust.json is not signed by this machine's root");
    }

    void aDamagedRecordTrustsNobody()
    {
        TestFleet f;
        const auto alex = f.person("alex", {"release"});
        Trust t(f.root.front().key());
        t.restore("unreadable");
        std::string why;
        CHECK(t.take(f.json(), f.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(t.verifyRelease("m", signedBy(alex, DocumentKind::Release, "m"), "aa", base::Time::now()), "the record of trusted accounts is damaged");
        CHECK_EQ(Trust().verifyRelease("m", signedBy(alex, DocumentKind::Release, "m"), "aa", base::Time::now()), "no trust file yet");
    }

    static std::string problemAfter(const std::function<void(TestFleet &)> &change)
    {
        TestFleet f;
        f.person("alex", {"release", "command:run-script"});
        f.service("server", {"policy"});
        change(f);
        return f.file.problem();
    }

    void whatIsRefusedAsAWhole()
    {
        CHECK_EQ(problemAfter([](TestFleet &) {}), "");
        CHECK_EQ(problemAfter([](TestFleet &f) { f.account("server").may.push_back("command:run-script"); }), "server: a service can't hold command:run-script");
        CHECK_EQ(problemAfter([](TestFleet &f) { f.account("server").may.push_back("command:made-up-later"); }), "server: a service can't hold command:made-up-later");
        CHECK_EQ(problemAfter([](TestFleet &f) { f.account("server").may.push_back("grant"); }), "server: a service can't hold grant");
        CHECK_EQ(problemAfter([](TestFleet &f) { f.account("server").may.push_back("release"); }), "server: one service can't hold release and policy");
        CHECK_EQ(problemAfter([](TestFleet &f) { f.account("alex").may.push_back("activation"); }), "alex: a person can't hold activation");
        CHECK_EQ(problemAfter([](TestFleet &f) { f.account("alex").certificates.push_back(f.account("server").certificates[0]); }), "server: a key is listed twice");
        CHECK_EQ(problemAfter([](TestFleet &f) { f.certify("alex"); f.certify("alex"); }), "alex must have one certificate, or two while it is renewed");
        CHECK_EQ(problemAfter([](TestFleet &f) { f.account("server").label = "ALEX"; }), "server: its name looks the same as another account's");
        CHECK_EQ(problemAfter([](TestFleet &f) { f.file.revoked = {"alex"}; }), "alex was revoked: its id can't be used again");
        CHECK_EQ(problemAfter([](TestFleet &f) { f.account("alex").id = "server"; }), "server is listed twice");
        TestFleet f;
        f.person("alex", {"release"});
        f.account("alex").certificates[0].key = f.rootPair.publicKey;
        Trust t(f.rootPair.publicKey);
        std::string why;
        CHECK(t.take(f.json(), f.sig(), &why) == Trust::Taken::Refused);
        CHECK_EQ(why, "trust.json is not valid: the root can't be an account");
    }

    // What must not stand in the way of an urgent revocation.
    void whatIsOnlyWarnedAbout()
    {
        TestFleet f;
        f.person("alex", {"command:run-script", "a-right-of-tomorrow"});
        f.service("server", {"policy", "another-new-one"});
        f.file.cosign = {"run-script", "an-action-of-tomorrow"};
        CHECK_EQ(f.file.problem(), "");
        const auto w = f.file.warnings(base::Time::now());
        CHECK_EQ(w.size(), 2u);
        CHECK_EQ(w.front(), "run-script needs two people, and 1 may sign it");
        CHECK_EQ(f.file.warnings(f.start + 200 * TestFleet::kDay).size(), 4u);
    }

    void certificatesMustMatch()
    {
        const auto refused = [](const std::function<void(TestFleet &)> &change) {
            TestFleet f;
            f.person("alex", {"release"});
            f.service("server", {"policy"});
            change(f);
            Trust t(f.root.front().key(), certs::Certificate::checkedBy(f.root.front()));
            std::string why;
            CHECK(t.take(f.json(), f.sig(), &why) == Trust::Taken::Refused);
            return why.substr(why.rfind(": ") + 2);
        };
        CHECK_EQ(refused([](TestFleet &f) { f.account("alex").certificates[0].until += TestFleet::kDay; }), "the trust file says something else about it");
        CHECK_EQ(refused([](TestFleet &f) { f.account("alex").certificates[0].key = Crypto::generateKeyPair().publicKey; }), "the trust file says something else about it");
        CHECK_EQ(refused([](TestFleet &f) { f.account("alex").id = "alexa"; }), "it is for 'alex'");
        CHECK_EQ(refused([](TestFleet &f) { f.account("alex").kind = Account::Kind::Service; }), "it is of another kind");
        CHECK_EQ(refused([](TestFleet &f) { TestFleet g; g.person("alex", {}); f.account("alex").certificates = g.account("alex").certificates; }), "it was not issued by the root itself");
        CHECK_EQ(refused([](TestFleet &f) { f.account("alex").certificates[0].x509 = "nonsense"; }), "it is not a certificate");
    }

    void twoCertificatesAreOneSigner()
    {
        TestFleet f;
        const auto old = f.person("alex", {"release"}), next = f.certify("alex");
        const Trust t = f.trust();
        const std::vector<Signature> both{*Signature::make(DocumentKind::Command, "c", old), *Signature::make(DocumentKind::Command, "c", next)};
        CHECK_EQ(t.signersOf(DocumentKind::Command, "c", both, base::Time::now()).signers.size(), 1u);
    }
};

UPDRAFT_CASE(TstTrust, rightsDecide)
UPDRAFT_CASE(TstTrust, scopeDecides)
UPDRAFT_CASE(TstTrust, datesDecide)
UPDRAFT_CASE(TstTrust, onlyNewerFilesCount)
UPDRAFT_CASE(TstTrust, aDamagedRecordTrustsNobody)
UPDRAFT_CASE(TstTrust, whatIsRefusedAsAWhole)
UPDRAFT_CASE(TstTrust, whatIsOnlyWarnedAbout)
UPDRAFT_CASE(TstTrust, certificatesMustMatch)
UPDRAFT_CASE(TstTrust, twoCertificatesAreOneSigner)
