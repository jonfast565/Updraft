// Mutation fuzzing of keys.json, which anyone on the way may change: a machine learns the true keys from it, or nothing.
#include "KeyLine.h"
#include "Test.h"
#include "updraft/base/Fs.h"
#include "updraft/keys/KeyBackup.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/model/TrustedKeys.h"
#include "updraft/rotation/RotationRecord.h"

#include "FuzzSupport.h"

using namespace updraft;
using test::KeyLine;

class TstFuzzKeys {
public:
    void aMangledFileAddsNoKey()
    {
        test::Random rng(0x6E75);
        KeyLine k(3);
        k.add(0, 1);
        k.retire(1, 0, {std::string(64, 'a')});
        k.add(1, 2);
        const std::string good = k.file();
        const std::vector<std::string> states[] = {{k.pub(0)}, {k.pub(0), k.pub(1)}, {k.pub(1)}, {k.pub(1), k.pub(2)}};   // the only ones there ever were
        int refused = 0;
        for (int i = 0; i < kTextIters; ++i) {
            TrustedKeys t(k.text(0), {}, {});
            std::string why;
            if (t.adopt(mutate(rng, good), &why) == TrustedKeys::Adopted::Refused) { ++refused; REQUIRE(!why.empty()); }
            REQUIRE(std::find(std::begin(states), std::end(states), t.publisher()) != std::end(states));
        }
        REQUIRE(refused > kTextIters / 2);
    }

    void aMangledRecordTrustsNoStranger()
    {
        test::Random rng(0x5E7);
        KeyLine k(2);
        k.add(0, 1);
        k.retire(1, 0);
        TrustedKeys t(k.text(0), {}, {});
        std::string why;
        REQUIRE(t.adopt(k.file(), &why) == TrustedKeys::Adopted::Changed);
        const std::string saved = t.toJson();
        for (int i = 0; i < kTextIters; ++i) {
            const TrustedKeys m(k.text(0), {}, mutate(rng, saved));
            for (const std::string &key : m.publisher()) REQUIRE((key == k.pub(0) || key == k.pub(1)));
        }
    }

    // A backup opens to the keys that were put in, or not at all.
    void aMangledBackup()
    {
        test::Random rng(0xBAC);
        base::ScratchDir dir;
        std::string why;
        const std::string file = dir.path() + "/backup", code = keys::RecoveryCode::make();
        const auto pair = base::Crypto::generateKeyPair();
        keys::KeyRing ring(std::make_shared<secret_store::MemoryStore>(), {});
        REQUIRE(ring.add(pair.secretKey, keys::Role::Commands, &why));
        REQUIRE(keys::KeyBackup::write(ring, keys::RecoveryCode::publicKey(code), file).empty());
        const std::string good = *base::Fs::readFile(file, 1 << 20);
        for (int i = 0; i < 300; ++i) {
            REQUIRE(base::Fs::writeFileAtomic(file, mutate(rng, good)));
            why.clear();
            const auto got = keys::KeyBackup::open(file, code, &why);
            if (!got) REQUIRE(!why.empty());
            else REQUIRE((got->size() == 1 && got->front().key == pair.secretKey));
        }
        for (int i = 0; i < kTextIters; ++i)
            if (const auto read = keys::RecoveryCode::read(mutate(rng, code))) REQUIRE(keys::RecoveryCode::read(*read) == read);
    }

    void aMangledRecordOfARotation()
    {
        test::Random rng(0x207);
        rotation::RotationRecord r;
        r.on = true;
        r.server = "https://fleet.example.com";
        r.recovery = keys::RecoveryCode::publicKey(keys::RecoveryCode::make());
        r.backup = "/safe/keys";
        r.repos = {"acme/app"};
        r.excused = {"silent"};
        r.introduced = "2026-12-23T10:00:00Z";
        const std::string good = r.dump();
        REQUIRE(rotation::RotationRecord::parse(good, nullptr)->dump() == good);
        for (int i = 0; i < kTextIters; ++i) {
            std::string why;
            const auto got = rotation::RotationRecord::parse(mutate(rng, good), &why);
            if (!got) REQUIRE(!why.empty());
            else REQUIRE((got->serial >= 0 && rotation::RotationRecord::parse(got->dump(), &why)));
        }
    }
};

UPDRAFT_CASE(TstFuzzKeys, aMangledFileAddsNoKey)
UPDRAFT_CASE(TstFuzzKeys, aMangledRecordTrustsNoStranger)
UPDRAFT_CASE(TstFuzzKeys, aMangledBackup)
UPDRAFT_CASE(TstFuzzKeys, aMangledRecordOfARotation)
