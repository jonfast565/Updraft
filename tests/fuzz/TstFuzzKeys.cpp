// Mutation fuzzing of the trust file, its record, certificate requests and key backups: anyone on the way may change
// them.
#include "FuzzSupport.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/certs/MachineVouch.h"
#include "updraft/certs/RenewalRound.h"
#include "updraft/fleet/MachineSelector.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyBackup.h"
#include "updraft/keys/RecoveryCode.h"
#include "updraft/model/AssignedRecord.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/Grant.h"
#include "updraft/model/GrantNumbers.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/MachineProof.h"
#include "updraft/model/SealedPost.h"
#include "updraft/model/SettingsFile.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/secret_store/MemoryStore.h"

using namespace updraft;

class TstFuzzKeys
{
public:
    // What the root signs is read only after its signature; the reader still has to stand anything, and take only what
    // it would write.
    void aMangledTrustFile()
    {
        test::Random rng(0x6E75);
        test::TestFleet fleet;

        fleet.person("alex", { "release", "command:run-script" }, "Alex from IT");
        fleet.person("sam", { "command:run-script" });
        fleet.service("server", { "policy", "software" });
        fleet.file.twoPersonActions = { "run-script" };
        fleet.file.revoked = { "eve" };
        fleet.file.keptReleases = { std::string(64, 'a') };

        const std::string good = fleet.json();
        const std::string sig = fleet.sig();
        const Trust before = fleet.trust();
        int refused = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string bad = mutate(rng, good);
            std::string why;

            const auto read = TrustFile::parse(bad, &why);
            if (!read)
            {
                ++refused;
                REQUIRE(!why.empty());
            }
            else
            {
                REQUIRE(read->problem().empty());
            }

            Trust trust = before;

            REQUIRE((bad == good || trust.take(bad, sig, &why) == Trust::Taken::Refused));
            REQUIRE(trust.json() == good);
            REQUIRE((sig == mutate(rng, sig) || trust.file()->accounts.size() == 3));
        }

        REQUIRE(refused > kTextIters / 2);
    }

    // What a setup program goes by: it may refuse a mangled one, or take the very text that was signed.
    void aMangledProof()
    {
        test::Random rng(0xCA44);
        test::TestFleet fleet;
        const std::string pat = fleet.person("pat", { "release" });
        const std::string text = R"({"sha256":"ab","size":12})";
        const std::string root = fleet.root.front().key();

        fleet.changeRoot();

        const std::string good = CarriedProof::make(DocumentKind::Package, text, pat, fleet.carried());
        std::string why;

        REQUIRE_MESSAGE(CarriedProof::check(DocumentKind::Package, Right::kRelease, good, root, &why), why);

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string bad = mutate(rng, good);

            why.clear();

            const auto read = CarriedProof::check(DocumentKind::Package, Right::kRelease, bad, root, &why);
            if (!read)
            {
                REQUIRE(!why.empty());
            }
            else
            {
                REQUIRE((read->text == text && read->signer == "pat"));
            }

            (void)CarriedProof::textOf(bad);
            (void)Trust::rootKeyInText(mutate(rng, fleet.root.front().pem()));
        }
    }

    void aMangledRecordTrustsNoStranger()
    {
        test::Random rng(0x5E7);
        test::TestFleet fleet;

        fleet.person("alex", { "release" });

        const Trust currentTrust = fleet.trust();
        const std::string saved = currentTrust.toJson();
        const std::string key = fleet.file.accounts[0].certificates[0].key;
        for (int i = 0; i < kTextIters; ++i)
        {
            Trust trust(fleet.root.front().key(), certs::Certificate::checkedBy(fleet.root.front()));

            trust.restore(mutate(rng, saved));

            if (!trust.file())
            {
                continue;
            }

            REQUIRE((trust.file()->accounts.size() == 1 && trust.file()->accounts[0].certificates[0].key == key));
        }
    }

    // A renewal round comes from the server, or from a stick somebody carried: whatever is done to it, nobody gets in
    // who has no proof.
    void aMangledRoundRenewsNobodyElse()
    {
        test::Random rng(0x90D);
        test::TestFleet fleet;
        const std::string alex = fleet.person("alex", { "release" });

        fleet.person("sam", { "command:run-script" });

        const std::string next = base::Crypto::generateKeyPair().secretKey;
        const std::string thief = base::Crypto::generateKeyPair().secretKey;
        certs::RenewalRound renewalRound;
        renewalRound.json = fleet.json();
        renewalRound.signature = fleet.sig();

        for (const std::string& text :
             { certs::Renewal::make("alex", next, alex), certs::Renewal::make("sam", thief, thief) })
        {
            renewalRound.texts.push_back(text);
            renewalRound.requests.push_back(*certs::Renewal::parse(text, nullptr));
        }

        const std::string good = renewalRound.toJson().dump();
        const std::string wanted = keys::ApprovalKey::publicKeyOf(next);
        const Trust known = fleet.trust();
        const auto from = fleet.start;
        int renewed = 0;

        for (int i = 0; i < kTextIters / 4; ++i)
        {
            const auto parsed = base::Json::parse(i ? mutate(rng, good) : good);
            std::string why;
            const auto round = parsed ? certs::RenewalRound::parse(*parsed, &why) : std::nullopt;

            if (!round)
            {
                continue;
            }

            auto edited =
                round->edit(*certs::Issuer::with(fleet.root.front(), fleet.rootPair.secretKey, &why), known, &why);

            if (!edited)
            {
                REQUIRE(!why.empty());
                continue;
            }

            const auto done = round->renewAll(&*edited, { from, from + 90 * test::TestFleet::kDay });

            REQUIRE((done.renewed.empty() || done.renewed == std::vector<std::string>{ "alex" }));
            UPDRAFT_COMPARE(edited->file().find("sam")->certificates.size(), std::size_t(1));

            for (const AccountCertificate& c : edited->file().find("alex")->certificates)
            {
                REQUIRE((c.key == wanted || c.key == fleet.account("alex").certificates[0].key));
            }

            renewed += !done.renewed.empty();
        }

        REQUIRE(renewed > 0);
    }

    // The catalogue is read after its signature, and by whoever makes one from text of others: all of it, or none with
    // a reason. Whatever is read says the same when it is written again, and a grant counts only as the words that were
    // signed.
    void aMangledCatalogue()
    {
        test::Random rng(0xCA7A);
        test::TestFleet fleet;
        const std::string pat = fleet.person("pat", { "grant" });

        Grant grant
        {
            "firefox",
            3,
            fleet.start,
            Grant::Kind::Release,
            "acme/firefox",
            Grant::Vendor
            {
                { "download.example.org" },
                { "MPL-2.0" }
            },
            {}
        };

        Catalog catalog;
        catalog.serial = 4;
        catalog.issued = fleet.start;
        catalog.validDays = 30;
        catalog.expires = fleet.start + 30 * test::TestFleet::kDay;

        catalog.categories =
        {
            {
                "browsers",
                "Browsers",
                ""
            },
            {
                "beta",
                "Beta",
                "browsers"
            }
        };

        Catalog::Package package;
        package.id = "firefox";
        package.name = "Firefox";
        package.summary = "Web browser";
        package.description = "Two\nlines";
        package.homepage = "https://example.org/firefox";
        package.category = "beta";
        package.icon = std::string(64, 'a');
        package.tags = { "web" };
        package.platforms = { "macos-arm64" };
        package.audience = { "lab" };
        package.approval = true;
        package.grant = grant.dump();
        package.grantSignatures = Signatures::file(DocumentKind::Grant, package.grant, pat);

        catalog.packages = { package };

        catalog.collections =
        {
            {
                "new",
                "New developer",
                "To start with",
                { "firefox" }
            }
        };

        const std::string good = catalog.dump();

        UPDRAFT_COMPARE(catalog.problem(), std::string());

        const Trust trust = fleet.trust();
        const auto now = base::Time::now();
        int refused = 0;
        int counts = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            std::string why;
            const auto read = Catalog::parse(i ? mutate(rng, good) : good, &why);

            if (!read)
            {
                ++refused;
                REQUIRE(!why.empty());
                continue;
            }

            const auto again = Catalog::parse(read->dump(), &why);

            REQUIRE_MESSAGE(again, why);
            UPDRAFT_COMPARE(again->dump(), read->dump());

            for (const auto& one : read->packages)
            {
                if (!Catalog::grantOf(one, trust, "aa", now, &why))
                {
                    REQUIRE(!why.empty());
                    continue;
                }

                ++counts;
                REQUIRE((one.grant == package.grant && one.id == "firefox"));
            }

            GrantNumbers numbers;
            const std::string saved = mutate(rng, R"({"firefox":3})");

            REQUIRE((numbers.restore(saved) || numbers.toJson().empty()));
        }

        REQUIRE((refused > kTextIters / 2 && counts > 0));
    }

    // Changes to a policy come from the network, and the server signs what they make: all of a list or nothing, and
    // only a policy that is one.
    void aMangledListOfChanges()
    {
        test::Random rng(0xC4A);
        const std::string good =
            R"([{"do":"promote","product":"app","channel":"stable","version":"2.0.0","rollout":5},{"do":"pin","product":"app","who":"host-group:lab","version":"1.0.0"},)"
            R"({"do":"recall","product":"app","version":"1.5.0"},{"do":"expire","days":30}])";
        int refused = 0;
        int made = 0;
        const std::string key = base::Crypto::generateKeyPair().secretKey;
        const auto now = base::Time::now();

        const auto shown = [&](publish::PolicyEditor e)
        {
            std::string bad;
            const auto done = e.finish(key, &bad, now);

            return done ? done->json : bad;
        };

        const std::string before = shown(publish::PolicyEditor::empty());
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto list = base::Json::parse(i ? mutate(rng, good) : good);
            std::string why;
            const auto changes = list ? publish::PolicyChanges::parse(*list, &why) : std::nullopt;

            if (!changes)
            {
                ++refused;
                REQUIRE((!list || !why.empty()));
                continue;
            }

            auto editor = publish::PolicyEditor::empty();
            if (!changes->apply(&editor).empty())
            {
                ++refused;
                UPDRAFT_COMPARE(shown(editor), before);
                continue;
            }

            ++made;
            REQUIRE(!changes->describe().empty());
        }

        REQUIRE((refused > 0 && made > 0));
    }

    void aMangledRequest()
    {
        test::Random rng(0x207);
        const auto pair = base::Crypto::generateKeyPair();
        const std::string good = certs::Request::make("alex", pair.secretKey);
        for (int i = 0; i < kTextIters; ++i)
        {
            std::string why;
            const auto request = certs::Request::parse(mutate(rng, good), &why);
            if (!request)
            {
                REQUIRE(!why.empty());
            }
            else
            {
                REQUIRE((request->name() == "alex" &&
                         request->key() == pair.publicKey)); // signed with its own key: another name or key breaks that
            }
        }
    }

    // Whatever is done to a certificate: it is not the root's any more, unless it is still the same one. Trust files
    // hold them, so they come from outside.
    void aMangledCertificate()
    {
        test::Random rng(0x509);
        test::TestFleet fleet;

        fleet.person("alex", { "release" });

        const certs::Certificate& root = fleet.root.front();
        const std::string good = fleet.file.accounts[0].certificates[0].x509;
        const std::string pem = root.pem();
        std::string why;

        REQUIRE(certs::Certificate::parse(good, &why));

        int read = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            why.clear();

            const std::string bad = mutate(rng, good);
            const auto certificate = certs::Certificate::parse(bad, &why);
            if (!certificate)
            {
                REQUIRE(!why.empty());
            }
            else if (bad != good)
            {
                ++read;
                REQUIRE(!certificate->issuedBy(root));
            }

            const auto otherRoot = certs::Certificate::parseRoot(mutate(rng, pem), &why);
            if (otherRoot)
            {
                REQUIRE(otherRoot->key() == root.key());
            }
        }

        REQUIRE(read < kTextIters);
    }

    // No damaged chain leads to a root that did not sign it, and no damaged renewal proves anything about another key.
    void aMangledChainAndRenewal()
    {
        test::Random rng(0x2007);
        test::TestFleet fleet;
        const std::string alex = fleet.person("alex", { "release" });
        const Trust before = fleet.trust();

        fleet.changeRoot();
        ++fleet.file.serial;

        const auto next = base::Crypto::generateKeyPair();
        const std::string roots = fleet.roots();
        const std::string renewal = certs::Renewal::make("alex", next.secretKey, alex);
        for (int i = 0; i < kTextIters / 2; ++i)
        {
            std::string why;

            Trust trust = before;
            if (trust.take(fleet.json(), fleet.sig(), &why, mutate(rng, roots)) == Trust::Taken::Changed)
            {
                REQUIRE(trust.root() == fleet.root.back().key());
            }
            else
            {
                REQUIRE((trust.root() == before.root() && !why.empty()));
            }

            why.clear();

            const auto parsedRenewal = certs::Renewal::parse(mutate(rng, renewal), &why);
            if (!parsedRenewal)
            {
                REQUIRE(!why.empty());
            }
            else if (parsedRenewal->provenBy(fleet.file))
            {
                REQUIRE(parsedRenewal->request().key() == next.publicKey);
            }
        }
    }

    // Whatever a machine sends or is given, damaged: nothing counts that was not signed as it stands.
    void aMangledMachine()
    {
        test::Random rng(0x3003);
        test::TestFleet fleet;
        const std::string alex = fleet.person("alex", { "enroll", "protected-settings" });
        const std::string id(32, 'a');
        const std::string other = base::Crypto::generateKeyPair().publicKey;
        const std::string realm(32, 'd');
        const Trust trust = fleet.trust();
        const auto pair = base::Crypto::generateKeyPair();
        const auto now = base::Time::now();
        const auto code = *EnrollCode::from(base::Crypto::randomBytes(EnrollCode::kHalf), alex);
        const std::string statement = MachineKey::make(id, pair.secretKey);

        const MachineProof::Request request
        {
            "POST",
            "/v1/report",
            "{}"
        };

        MachineProof proof;
        proof.machine = id;
        proof.run = "00000000000000aa";
        proof.counter = 7;
        const std::string header = proof.header(request, realm, pair.secretKey);
        const auto mine = certs::Certificate::parse(fleet.account("alex").certificates.front().x509, nullptr);
        const std::string vouch = certs::MachineVouch::make(id, pair.publicKey, "Front desk", *mine, alex, now);
        const std::string file = SettingsFile
        {
            SettingsSchema::Part::Protected, 3, id, now, *base::Json::parse(R"({"terminal":{"shell":"/bin/sh"}})")
        }
                                     .dump();
        const std::string sig = Signatures::file(DocumentKind::Settings, file, alex);
        SettingsKeeper keeper;
        std::string why;

        REQUIRE(SettingsFile::open(file, sig, trust, id, now, &why));
        REQUIRE(keeper.offer(*SettingsFile::parse(file, &why)));

        const std::string kept = keeper.dump();
        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto parsedCode = EnrollCode::parse(mutate(rng, code.text()), &why))
            {
                REQUIRE(
                    (parsedCode->hash() == code.hash() && parsedCode->secret() == code.secret())); // a slip is noticed
            }

            if (const auto key = MachineKey::parse(mutate(rng, statement), &why))
            {
                REQUIRE((key->machine() == id && key->key() == pair.publicKey));
            }

            if (const auto parsedProof = MachineProof::parse(mutate(rng, header));
                parsedProof && parsedProof->by(pair.publicKey, request, realm))
            {
                REQUIRE((parsedProof->machine == id && parsedProof->run == proof.run && parsedProof->counter == 7));
            }

            if (const auto parsedVouch = certs::MachineVouch::parse(mutate(rng, vouch), &why);
                parsedVouch && parsedVouch->problem(trust, fleet.root).empty())
            {
                REQUIRE((parsedVouch->machine() == id && parsedVouch->key() == pair.publicKey &&
                         parsedVouch->name() == "Front desk"));
            }

            const std::string changed = mutate(rng, file);

            if (const auto parsed = SettingsFile::parse(changed, &why))
            {
                REQUIRE(SettingsSchema::problem(parsed->settings, parsed->part).empty());
            }

            if (SettingsFile::open(changed, sig, trust, id, now, &why))
            {
                REQUIRE(changed == file);
            }

            if (const auto opened = SettingsFile::open(file, mutate(rng, sig), trust, id, now, &why))
            {
                REQUIRE(opened->serial == 3);
            }

            const auto parsed = SettingsKeeper::parse(mutate(rng, kept));
            const base::Json over = parsed.over(base::Json(base::Json::Object{}));
            for (const auto& [key, value] : over.object())
            {
                REQUIRE((key == "terminal" && value.isObject()));
            }
        }

        REQUIRE(!EnrollCode::checks(EnrollCode::check(code.secret(), id, pair.publicKey), code.secret(), id, other));
    }

    // Software put on a machine: what is read is well-formed, and what is chosen by a damaged selector is still a
    // choice.
    void aMangledAssignment()
    {
        test::Random rng(0xA551);
        const std::string id(32, 'a');
        const std::string file =
            SettingsFile
            {
                SettingsSchema::Part::Software, 3, id, base::Time::now(),
                *base::Json::parse(
                    R"({"assigned":{"fix":{"number":7,"required":true},"tool":{"number":8,"required":false}},"declined":["cow"]})")
            }
                .dump();
        const std::string record = R"({"fix":{"number":7,"tries":2,"done":false,"last":"2026-12-24T10:00:00Z"}})";
        const std::string chosen =
            R"({"except":{"machines":["aaaaaaaa"]},"groups":["lab"],"smart":["full"],"tags":["role.kiosk"]})";
        const fleet::SmartGroups::Conditions none;
        std::string why;
        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto parsed = SettingsFile::parse(mutate(rng, file), &why);
                parsed && parsed->part == SettingsSchema::Part::Software)
            {
                const auto items = AssignedSoftware::parse(parsed->settings["assigned"], &why);

                REQUIRE(items);

                for (const auto& [package, item] : *items)
                {
                    REQUIRE((Grant::validId(package) && item.number > 0));
                }
            }

            const AssignedRecord assignedRecord = AssignedRecord::parse(mutate(rng, record));

            REQUIRE(AssignedRecord::parse(assignedRecord.dump()).dump() == assignedRecord.dump());

            if (const auto otherParsed = base::Json::parse(mutate(rng, chosen)))
            {
                if (const auto parsed = fleet::MachineSelector::parse(*otherParsed, &why))
                {
                    REQUIRE((!parsed->include.empty() &&
                             *fleet::MachineSelector::parse(parsed->toJson(), &why) == *parsed));
                    parsed->matches({ id, { "lab" }, {}, {} }, none);
                }
            }
        }
    }

    // A backup opens to the keys that were put in, or not at all.
    void aMangledSealedPost()
    {
        test::Random rng(0x3E3E);
        const auto pc = base::Crypto::generateKeyPair();
        const auto server = base::Crypto::generateKeyPair();

        const SealedPost::Request ask
        {
            "/v1/report",
            "Updraft-Machine x",
            "{\"reports\":[]}"
        };

        const auto sent = SealedPost::seal(ask, pc.secretKey, server.publicKey);

        REQUIRE(sent);

        std::string why;
        std::string key;
        const auto shared = base::Crypto::agree(server.secretKey, pc.publicKey);
        const auto good = SealedPost::parse(sent->text, &why);

        REQUIRE((good && SealedPost::open(*good, shared, &key)->body == ask.body && key == sent->answerKey));

        const std::string answer =
            SealedPost::answer({ 200, base::Json().set("ok", true), std::string(32, 'r'), "00000000000000aa" }, key);

        REQUIRE(SealedPost::openAnswer(answer, sent->answerKey, &why));

        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto post = SealedPost::parse(mutate(rng, sent->text), &why))
            {
                const auto otherPost = SealedPost::open(*post, base::Crypto::agree(server.secretKey, post->from), &key);
                if (otherPost)
                {
                    REQUIRE((post->from == pc.publicKey && otherPost->path == ask.path &&
                             otherPost->authorization == ask.authorization && otherPost->body == ask.body));
                }
            }

            if (const auto otherAnswer = SealedPost::openAnswer(mutate(rng, answer), sent->answerKey, &why))
            {
                REQUIRE((otherAnswer->status == 200 && otherAnswer->random == std::string(32, 'r') &&
                         otherAnswer->body["ok"].asBool()));
            }
        }

        REQUIRE((!SealedPost::openAnswer(answer, std::string(32, 'k'), &why) &&
                 !SealedPost::openAnswer(sent->text, sent->answerKey, &why)));
        REQUIRE((!SealedPost::seal(ask, pc.secretKey, std::string(32, '\0')) &&
                 !SealedPost::seal(ask, "short", server.publicKey))); // keys nobody can agree with
    }

    void aMangledBackup()
    {
        test::Random rng(0xBAC);
        base::ScratchDir dir;
        std::string why;
        const std::string file = dir.path() + "/backup";
        const std::string code = keys::RecoveryCode::make();
        const auto pair = base::Crypto::generateKeyPair();
        keys::KeyRing ring(std::make_shared<secret_store::MemoryStore>(), {});

        REQUIRE(ring.add(pair.secretKey, &why));
        REQUIRE(keys::KeyBackup::write(ring, keys::RecoveryCode::publicKey(code), file).empty());

        const std::string good = *base::Fs::readFile(file, 1 << 20);
        for (int i = 0; i < 300; ++i)
        {
            REQUIRE(base::Fs::writeFileAtomic(file, mutate(rng, good)));
            why.clear();

            const auto got = keys::KeyBackup::open(file, code, &why);
            if (!got)
            {
                REQUIRE(!why.empty());
            }
            else
            {
                REQUIRE((got->size() == 1 && got->front().key == pair.secretKey));
            }
        }

        for (int i = 0; i < kTextIters; ++i)
        {
            if (const auto read = keys::RecoveryCode::read(mutate(rng, code)))
            {
                REQUIRE(keys::RecoveryCode::read(*read) == read);
            }
        }
    }
};

UPDRAFT_CASE(TstFuzzKeys, aMangledTrustFile)
UPDRAFT_CASE(TstFuzzKeys, aMangledProof)
UPDRAFT_CASE(TstFuzzKeys, aMangledRecordTrustsNoStranger)
UPDRAFT_CASE(TstFuzzKeys, aMangledMachine)
UPDRAFT_CASE(TstFuzzKeys, aMangledAssignment)
UPDRAFT_CASE(TstFuzzKeys, aMangledSealedPost)
UPDRAFT_CASE(TstFuzzKeys, aMangledBackup)
UPDRAFT_CASE(TstFuzzKeys, aMangledRoundRenewsNobodyElse)
UPDRAFT_CASE(TstFuzzKeys, aMangledCatalogue)
UPDRAFT_CASE(TstFuzzKeys, aMangledListOfChanges)
UPDRAFT_CASE(TstFuzzKeys, aMangledRequest)
UPDRAFT_CASE(TstFuzzKeys, aMangledChainAndRenewal)
UPDRAFT_CASE(TstFuzzKeys, aMangledCertificate)
