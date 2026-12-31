// How a machine gets its key vouched for, renews it, and proves who sends a request: nobody on the way can stand in for
// it.
#include "support/Test.h"
#include "updraft/base/Text.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/MachineProof.h"

using namespace updraft;
using base::Crypto;
using base::Text;

namespace
{

const std::string kMachine(32, 'a');
const std::string kOther(32, 'b');
const std::string kRun(16, '1');
const std::string kRealm = "realm-1";

std::string secret()
{
    return Crypto::generateKeyPair().secretKey;
}

std::string pub(const std::string& s)
{
    return s.substr(32);
}

}

class TstMachineKey
{
public:
    void aCodeIsReadAsItWasWritten()
    {
        const std::string alex = secret();
        const std::string open = Crypto::randomBytes(EnrollCode::kHalf);
        std::string why;
        const auto code = EnrollCode::from(open, alex);

        REQUIRE(code);

        const std::string text = code->text();

        for (const std::string& typed : { text, Text::lower(text), Text::replaceAll(text, "-", " ") })
        {
            const auto read = EnrollCode::parse(typed, &why);

            REQUIRE_MESSAGE(read, why);
            REQUIRE((read->open() == open && read->secret() == code->secret()));
        }

        for (std::size_t i = 0; i < text.size(); ++i)
        {
            // one wrong letter anywhere
            if (text[i] == '-')
            {
                continue;
            }

            std::string slip = text;
            slip[i] = slip[i] == 'A' ? 'B' : 'A';

            REQUIRE_MESSAGE(!EnrollCode::parse(slip, &why), slip);
        }

        for (const std::string& bad : { std::string(), text.substr(0, 20), text + "AAAAA", std::string(5000, 'A') })
        {
            REQUIRE(!EnrollCode::parse(bad, &why));
        }

        REQUIRE((!EnrollCode::from("short", alex) && !EnrollCode::from(open, "short")));
    }

    // The console works the secret half out again from what the server has, and nobody else can.
    void whatAMachineSaysOfItself()
    {
        UPDRAFT_COMPARE(MachineKey::idFor("root", "MACHINE-1"), Crypto::sha256Hex("cm9vdA==|MACHINE-1").substr(0, 32));
        REQUIRE(MachineKey::idFor("root", "MACHINE-1") != MachineKey::idFor("other", "MACHINE-1"));

        const auto code = EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), secret());
        const std::string me = MachineKey::idFor("root", "MACHINE-1");
        const std::string key = secret();
        const auto sent = code->request(me, key);
        std::string why;
        const auto statement = MachineKey::parse(sent["statement"].asString(), &why);

        REQUIRE_MESSAGE((statement && statement->machine() == me && statement->key() == key.substr(32)), why);
        REQUIRE(EnrollCode::checks(sent["check"].asString(), code->secret(), me, key.substr(32)));
        UPDRAFT_COMPARE(Crypto::fromBase64(sent["code"].asString(), EnrollCode::kHalf).value_or(""), code->open());
        REQUIRE(sent.dump().find(Crypto::toBase64(code->secret())) == std::string::npos);

        const base::TimePoint made = base::Time::now();

        REQUIRE((MachineKey::beforeOpens(made, made + std::chrono::hours(24 * 31)) &&
                 !MachineKey::beforeOpens(made, made + std::chrono::hours(24 * 31 + 1))));
    }

    void aKeyPutInItsPlaceIsFoundOut()
    {
        const std::string alex = secret();
        const std::string sam = secret();
        const std::string own = secret();
        const std::string servers = secret();
        const auto code = *EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), alex);
        const std::string check = EnrollCode::check(code.secret(), kMachine, pub(own));
        const std::string again = EnrollCode::secretFor(code.hash(), alex);

        UPDRAFT_COMPARE(again, code.secret());
        REQUIRE(EnrollCode::checks(check, again, kMachine, pub(own)));
        REQUIRE(!EnrollCode::checks(check, again, kMachine, pub(servers)));
        REQUIRE(!EnrollCode::checks(check, again, kOther, pub(own)));
        REQUIRE(!EnrollCode::checks(check, EnrollCode::secretFor(code.hash(), sam), kMachine, pub(own)));
        REQUIRE(!EnrollCode::checks(check, "", kMachine, pub(own)));

        // what the server knows does not hold the other half
        REQUIRE((!Text::contains(code.hash(), Crypto::toHex(code.secret())) &&
                 EnrollCode::hashOf(code.open()) == code.hash()));

        // the key of a system that can't make one: the same each time, another for each machine
        REQUIRE((code.keyFor(kMachine).secretKey == code.keyFor(kMachine).secretKey &&
                 code.keyFor(kMachine).publicKey != code.keyFor(kOther).publicKey));
        REQUIRE(MachineKey::parse(MachineKey::make(kMachine, code.keyFor(kMachine).secretKey), nullptr));
    }

    void renewalsAreAChain()
    {
        std::vector<std::string> keys;
        std::vector<MachineKey> chain;
        std::string why;

        for (int i = 0; i < 4; ++i)
        {
            keys.push_back(secret());

            const auto key =
                MachineKey::parse(MachineKey::make(kMachine, keys[i], i ? keys[i - 1] : std::string()), &why);

            REQUIRE_MESSAGE(key, why);
            chain.push_back(*key);
        }

        for (int from = 0; from < 4; ++from)
        {
            UPDRAFT_COMPARE(MachineKey::latest(pub(keys[from]), kMachine, chain), pub(keys[3]));
        }

        UPDRAFT_COMPARE(MachineKey::latest(pub(keys[0]), kOther, chain), pub(keys[0]));

        const std::string thief = secret();
        auto cut = chain;

        cut.erase(cut.begin() + 1); // a link is missing: no further than that
        cut.push_back(*MachineKey::parse(MachineKey::make(kMachine, thief), &why));
        UPDRAFT_COMPARE(MachineKey::latest(pub(keys[0]), kMachine, cut), pub(keys[0]));
        REQUIRE((MachineKey::make(kMachine, "short").empty() && MachineKey::make(kMachine, thief, "short").empty()));

        // signed by the key before, but not by the one it names
        const std::string statement =
            base::Json().set("machine", kMachine).set("key", Crypto::toBase64(pub(thief))).dump();

        const Signatures by
        {
            {
                *Signature::make(DocumentKind::Machine, statement, keys[3])
            }
        };

        REQUIRE(!MachineKey::parse(base::Json()
                                       .set("format", 1)
                                       .set("statement", Crypto::toBase64(statement))
                                       .set("signatures", by.toJson())
                                       .dump(),
                                   &why));
        REQUIRE(Text::contains(why, "not signed with the key it names"));
    }

    void aProofIsForOneRequest()
    {
        const std::string own = secret();
        MachineProof machineProof;
        machineProof.machine = kMachine;
        machineProof.run = kRun;
        machineProof.counter = 1766534400000;

        const MachineProof::Request request
        {
            "POST",
            "/v1/report",
            "{}"
        };

        const std::string header = machineProof.header(request, kRealm, own);
        const auto read = MachineProof::parse(header);

        REQUIRE(read);
        REQUIRE((read->machine == kMachine && read->run == kRun && read->counter == machineProof.counter));
        REQUIRE(read->by(pub(own), request, kRealm));
        REQUIRE(!read->by(pub(secret()), request, kRealm));
        REQUIRE(!read->by(pub(own), request, "realm-2"));
        REQUIRE(read->by(pub(own), { "POST", "/behind/a/proxy/v1/report", "{}" }, kRealm));

        for (const MachineProof::Request& other :
        {
            MachineProof::Request
            {
                "GET",
                request.path,
                request.body
            },
            { request.method, "/v1/live", request.body },
            { request.method, request.path, "{} " }
        })
        {
            REQUIRE(!read->by(pub(own), other, kRealm));
        }

        for (const std::string& other :
             {
                 Text::replaceAll(header, kMachine, kOther), Text::replaceAll(header, kRun, std::string(16, '2')),
                 Text::replaceAll(header, "1766534400000", "1766534400001")
             })
        {
            const auto proof = MachineProof::parse(other);

            REQUIRE((proof && !proof->by(pub(own), request, kRealm)));
        }

        for (const std::string& bad :
             {
                 std::string(), std::string("Bearer x"), header + ".x", header.substr(0, header.size() - 4),
                 Text::replaceAll(header, "1766534400000", "01"), Text::replaceAll(header, "1766534400000", "-1"),
                 Text::replaceAll(header, "1766534400000", "9999999999999999")
             })
        {
            REQUIRE_MESSAGE(!MachineProof::parse(bad), bad);
        }

        // a statement can't pass as a proof, nor the other way round: the kinds differ
        REQUIRE(Signature::kindName(DocumentKind::Proof) != Signature::kindName(DocumentKind::Machine));
    }
};

UPDRAFT_CASE(TstMachineKey, aCodeIsReadAsItWasWritten)
UPDRAFT_CASE(TstMachineKey, whatAMachineSaysOfItself)
UPDRAFT_CASE(TstMachineKey, aKeyPutInItsPlaceIsFoundOut)
UPDRAFT_CASE(TstMachineKey, renewalsAreAChain)
UPDRAFT_CASE(TstMachineKey, aProofIsForOneRequest)
