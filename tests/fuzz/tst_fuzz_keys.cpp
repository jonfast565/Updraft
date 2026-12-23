// Mutation fuzzing of keys.json, which anyone on the way may change: a machine learns the true keys from it, or nothing.
#include "KeyLine.h"
#include "Test.h"
#include "updraft/model/TrustedKeys.h"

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
};

UPDRAFT_CASE(TstFuzzKeys, aMangledFileAddsNoKey)
UPDRAFT_CASE(TstFuzzKeys, aMangledRecordTrustsNoStranger)
