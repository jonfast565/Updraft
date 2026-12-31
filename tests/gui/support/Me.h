// +--------------------------------------------------------------------------------------------------+
// | File:        Me.h                                                                                |
// | Description: The person at the console: an account that may approve every command, with its      |
// |              fleet known on this computer.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The person at the console: an account that may sign every command, known on this computer. Keys as Qt code takes
// them.
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/ThisComputer.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/secret_store/MemoryStore.h"

#include <QByteArray>

namespace updraft::test
{

struct Me
{
    Operator who;
    TestFleet fleet;
    ThisComputer here;
    QByteArray publicKey;
    QByteArray secretKey;

    explicit Me(const std::string& label = "Alex from IT")
        : who(Operator::everything(label)),
          fleet(make(who)),
          here(fleet),
          publicKey(QByteArray::fromStdString(who.pair.publicKey)),
          secretKey(QByteArray::fromStdString(who.pair.secretKey))
    {}

    std::string sign(const fleet::Command& c) const { return Operators::sign(c, who); }

    // This person's key is kept on this computer from here on; other keys are not.
    void saveKey() const
    {
        std::string why;

        keys::KeyRing::use(
            std::make_unique<keys::KeyRing>(std::make_shared<secret_store::MemoryStore>(), std::string()));
        REQUIRE_MESSAGE(keys::KeyRing::shared().add(who.pair.secretKey, &why), why);
    }

    // root_certificate, as a machine's settings hold it.
    std::string rootText() const { return base::Crypto::toBase64(fleet.root.front().der()); }

    // A fleet server that has this fleet's trust file, in `folder`, and gives it to its machines.
    template <typename Options>
    void serve(const std::string& folder, Options* o) const
    {
        base::Environment none;

        fleet.tell(folder, &none);
        o->rootFile = folder + "/root.pem";
        o->updates.folder = folder;
    }

private:
    static TestFleet make(const Operator& who) // also publishes, and vouches for machines
    {
        TestFleet testFleet = Operators::fleet({ &who });

        for (const char* right : { Right::kPolicy, Right::kRelease, Right::kEnroll })
        {
            testFleet.account(who.id()).may.emplace_back(right);
        }

        return testFleet;
    }
};

} // namespace updraft::test
